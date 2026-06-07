/**
 * @file    data_layer.h
 * @brief   数据层模块 - 数据收发与缓冲管理
 *
 * 实现环形缓冲区，解决 TCP 粘包/拆包问题
 */

#ifndef DATA_LAYER_H
#define DATA_LAYER_H

#include <stdint.h>

/* 环形缓冲区 */
typedef struct {
    uint8_t *buffer;
    int     size;
    int     read_pos;
    int     write_pos;
    int     count;
} ring_buffer_t;

/* 设备数据缓冲（每个连接一个） */
typedef struct {
    ring_buffer_t rx_buf;   /* 接收缓冲区 */
    ring_buffer_t tx_buf;   /* 发送缓冲区 */
    proto_parser_t parser;  /* 协议解析器 */
} device_buffer_t;

/* 初始化环形缓冲区 */
int ringbuf_init(ring_buffer_t *rb, int size);
void ringbuf_destroy(ring_buffer_t *rb);
int ringbuf_write(ring_buffer_t *rb, const uint8_t *data, int len);
int ringbuf_read(ring_buffer_t *rb, uint8_t *data, int len);
int ringbuf_available(const ring_buffer_t *rb);
int ringbuf_free_space(const ring_buffer_t *rb);
void ringbuf_reset(ring_buffer_t *rb);

/* 数据层操作 */
int data_layer_init_device_buffer(device_buffer_t *dbuf);
void data_layer_destroy_device_buffer(device_buffer_t *dbuf);

/* 从 socket 接收数据到缓冲区 */
int data_layer_recv(int fd, device_buffer_t *dbuf);

/* 从缓冲区发送数据到 socket */
int data_layer_send(int fd, device_buffer_t *dbuf);

/* 从接收缓冲区解析协议帧 */
int data_layer_parse_frames(device_buffer_t *dbuf,
                            proto_frame_t *frames, int max_frames);

#endif /* DATA_LAYER_H */
