/**
 * @file    data_layer.c
 * @brief   数据层模块实现
 *
 * 核心功能：
 *   1. 环形缓冲区（Ring Buffer）管理接收/发送数据
 *   2. 从 socket 接收数据到缓冲区
 *   3. 从缓冲区发送数据到 socket
 *   4. 从缓冲区解析协议帧（解决粘包/拆包问题）
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>

#include "data_layer.h"
#include "protocol.h"
#include "logger.h"

/* ========== 环形缓冲区实现 ========== */

int ringbuf_init(ring_buffer_t *rb, int size)
{
    rb->buffer = calloc(1, size);
    if (!rb->buffer) return -1;
    rb->size = size;
    rb->read_pos = 0;
    rb->write_pos = 0;
    rb->count = 0;
    return 0;
}

void ringbuf_destroy(ring_buffer_t *rb)
{
    free(rb->buffer);
    rb->buffer = NULL;
    rb->size = 0;
}

int ringbuf_write(ring_buffer_t *rb, const uint8_t *data, int len)
{
    int free_space = rb->size - rb->count;
    int write_len = (len < free_space) ? len : free_space;

    for (int i = 0; i < write_len; i++) {
        rb->buffer[rb->write_pos] = data[i];
        rb->write_pos = (rb->write_pos + 1) % rb->size;
    }
    rb->count += write_len;

    if (write_len < len) {
        LOG_WARN("Ring buffer full, dropped %d bytes", len - write_len);
    }
    return write_len;
}

int ringbuf_read(ring_buffer_t *rb, uint8_t *data, int len)
{
    int read_len = (len < rb->count) ? len : rb->count;

    for (int i = 0; i < read_len; i++) {
        data[i] = rb->buffer[rb->read_pos];
        rb->read_pos = (rb->read_pos + 1) % rb->size;
    }
    rb->count -= read_len;
    return read_len;
}

int ringbuf_available(const ring_buffer_t *rb)
{
    return rb->count;
}

int ringbuf_free_space(const ring_buffer_t *rb)
{
    return rb->size - rb->count;
}

void ringbuf_reset(ring_buffer_t *rb)
{
    rb->read_pos = 0;
    rb->write_pos = 0;
    rb->count = 0;
}

/* ========== 设备缓冲区管理 ========== */

int data_layer_init_device_buffer(device_buffer_t *dbuf)
{
    memset(dbuf, 0, sizeof(*dbuf));

    if (ringbuf_init(&dbuf->rx_buf, MAX_BUFFER_SIZE) < 0) return -1;
    if (ringbuf_init(&dbuf->tx_buf, MAX_BUFFER_SIZE) < 0) {
        ringbuf_destroy(&dbuf->rx_buf);
        return -1;
    }

    proto_parser_init(&dbuf->parser);
    return 0;
}

void data_layer_destroy_device_buffer(device_buffer_t *dbuf)
{
    ringbuf_destroy(&dbuf->rx_buf);
    ringbuf_destroy(&dbuf->tx_buf);
}

/* ========== 数据接收 ========== */
int data_layer_recv(int fd, device_buffer_t *dbuf)
{
    uint8_t tmp[1024];
    int free_space = ringbuf_free_space(&dbuf->rx_buf);

    if (free_space <= 0) {
        LOG_WARN("fd=%d rx buffer full", fd);
        return 0;
    }

    int read_max = (sizeof(tmp) < free_space) ? sizeof(tmp) : free_space;
    ssize_t n = recv(fd, tmp, read_max, 0);

    if (n > 0) {
        ringbuf_write(&dbuf->rx_buf, tmp, n);
    } else if (n == 0) {
        /* 对端正常关闭连接 */
        return 0;
    } else {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return 1; /* 非阻塞模式，暂无数据 */
        }
        LOG_WARN("recv error on fd=%d: %s", fd, strerror(errno));
        return -1;
    }

    return n;
}

/* ========== 数据发送 ========== */
int data_layer_send(int fd, device_buffer_t *dbuf)
{
    int avail = ringbuf_available(&dbuf->tx_buf);
    if (avail <= 0) return 0;

    uint8_t tmp[1024];
    int send_len = (avail < (int)sizeof(tmp)) ? avail : (int)sizeof(tmp);
    int n = ringbuf_read(&dbuf->tx_buf, tmp, send_len);

    ssize_t sent = send(fd, tmp, n, MSG_NOSIGNAL);
    if (sent < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            /* 写回缓冲区头部，等待下次发送 */
            ringbuf_write(&dbuf->tx_buf, tmp, n);
            return 0;
        }
        LOG_WARN("send error on fd=%d: %s", fd, strerror(errno));
        return -1;
    }

    /* 如果有部分未发送，写回 */
    if (sent < n) {
        LOG_DEBUG("Partial send on fd=%d: %zd/%d bytes", fd, sent, n);
        ringbuf_write(&dbuf->tx_buf, tmp + sent, n - sent);
    }

    return sent;
}

/* ========== 从接收缓冲区解析协议帧 ========== */
int data_layer_parse_frames(device_buffer_t *dbuf,
                            proto_frame_t *frames, int max_frames)
{
    int frame_count = 0;
    int avail = ringbuf_available(&dbuf->rx_buf);

    if (avail <= 0) return 0;

    /* 逐字节取出解析 */
    for (int i = 0; i < avail && frame_count < max_frames; i++) {
        uint8_t byte;
        ringbuf_read(&dbuf->rx_buf, &byte, 1);

        int ret = proto_parse_byte(&dbuf->parser, byte, &frames[frame_count]);
        if (ret == 1) {
            frame_count++;
        } else if (ret < 0) {
            LOG_DEBUG("Protocol parse error, skipping byte");
        }
    }

    return frame_count;
}
