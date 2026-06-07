/**
 * @file    main.c
 * @brief   工业物联网设备接入网关 - 主入口
 *
 * 面向生产车间设备联网场景，构建设备统一接入与数据采集系统。
 * 基于 TCP + select I/O 多路复用，支持 10~30 台工业设备并发接入。
 *
 * 架构分层：
 *   连接层 - 管理设备 TCP 连接生命周期（建立/保活/断开）
 *   数据层 - 负责数据收发与缓冲处理（环形缓冲区）
 *   协议层 - 实现自定义协议解析（长度 + 数据体）
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <getopt.h>

#include "gateway.h"
#include "connection.h"
#include "protocol.h"
#include "heartbeat.h"
#include "data_layer.h"
#include "logger.h"

static volatile int g_running = 1;
static gateway_config_t g_config = {0};

/* ========== 信号处理 ========== */
static void signal_handler(int sig)
{
    if (sig == SIGINT || sig == SIGTERM) {
        LOG_INFO("Received signal %d, shutting down...", sig);
        g_running = 0;
    }
}

/* ========== 命令行解析 ========== */
static void parse_args(int argc, char **argv, gateway_config_t *cfg)
{
    int opt;
    while ((opt = getopt(argc, argv, "p:m:i:t:vh")) != -1) {
        switch (opt) {
        case 'p': cfg->listen_port = atoi(optarg); break;
        case 'm': cfg->max_connections = atoi(optarg); break;
        case 'i': cfg->heartbeat_interval = atoi(optarg); break;
        case 't': cfg->heartbeat_timeout = atoi(optarg); break;
        case 'v': cfg->verbose = 1; break;
        case 'h':
            printf("Usage: %s [options]\n", argv[0]);
            printf("  -p <port>    监听端口 (default: 8899)\n");
            printf("  -m <num>     最大连接数 (default: %d)\n", MAX_DEVICES);
            printf("  -i <sec>     心跳间隔 (default: %d)\n", HEARTBEAT_INTERVAL);
            printf("  -t <sec>     心跳超时 (default: %d)\n", HEARTBEAT_TIMEOUT);
            printf("  -v           详细日志\n");
            exit(0);
        }
    }
}

/* ========== 处理协议帧 ========== */
static void process_frame(int fd, const proto_frame_t *frame, device_info_t *dev)
{
    switch (frame->type) {
    case MSG_TYPE_REGISTER: {
        /* 设备注册 */
        snprintf(dev->device_id, DEVICE_ID_LEN, "DEV-%s",
                 frame->length > 0 ? (char*)frame->data : "unknown");
        dev->state = DEV_STATE_REGISTERED;
        LOG_INFO("[%s] Device registered", dev->device_id);

        /* 发送注册确认 */
        proto_frame_t ack;
        uint8_t ack_data[] = "REG_OK";
        int len = proto_build_frame(&ack, MSG_TYPE_REG_ACK, ack_data, 6);
        uint8_t wire[512];
        int n = proto_serialize(&ack, wire, sizeof(wire));
        send(fd, wire, n, 0);
        break;
    }
    case MSG_TYPE_HEARTBEAT: {
        heartbeat_update(dev);
        LOG_DEBUG("[%s] Heartbeat", dev->device_id);

        /* 发送心跳确认 */
        proto_frame_t ack;
        proto_build_frame(&ack, MSG_TYPE_HB_ACK, NULL, 0);
        uint8_t wire[64];
        int n = proto_serialize(&ack, wire, sizeof(wire));
        send(fd, wire, n, 0);
        break;
    }
    case MSG_TYPE_DATA_REPORT: {
        dev->msg_count++;
        LOG_INFO("[%s] Data report: %d bytes", dev->device_id, frame->length);

        /* 发送数据确认 */
        proto_frame_t ack;
        proto_build_frame(&ack, MSG_TYPE_DATA_ACK, NULL, 0);
        uint8_t wire[64];
        int n = proto_serialize(&ack, wire, sizeof(wire));
        send(fd, wire, n, 0);
        break;
    }
    case MSG_TYPE_DISCONNECT:
        LOG_INFO("[%s] Device requesting disconnect", dev->device_id);
        dev->state = DEV_STATE_DISCONNECT;
        break;
    default:
        LOG_WARN("[%s] Unknown message type: 0x%02X", dev->device_id, frame->type);
        break;
    }
}

/* ========== 设备数据缓冲区管理 ========== */
#define MAX_DEVICE_BUFFERS  MAX_DEVICES
static device_buffer_t g_device_buffers[MAX_DEVICE_BUFFERS];

static device_buffer_t* get_device_buffer(int fd)
{
    /* 简单按 fd 映射，实际项目中可用哈希表 */
    for (int i = 0; i < MAX_DEVICE_BUFFERS; i++) {
        if (g_device_buffers[i].rx_buf.buffer != NULL) {
            /* 这里通过 fd 查找，简化实现 */
            /* 实际在 conn_accept 时建立映射 */
        }
    }
    return NULL;
}

/* ========== 主循环 ========== */
static void event_loop(int listen_fd)
{
    fd_set read_fds, write_fds;
    struct timeval tv;
    time_t last_hb_check = time(NULL);

    LOG_INFO("Gateway event loop started, listening on port %d", g_config.listen_port);

    while (g_running) {
        FD_ZERO(&read_fds);
        FD_ZERO(&write_fds);

        int max_fd = listen_fd;
        FD_SET(listen_fd, &read_fds);

        /* 将活跃设备加入 select 集合 */
        for (int i = 0; i < MAX_DEVICES; i++) {
            device_info_t *dev = conn_get_device(i);
            if (dev && dev->state != DEV_STATE_DISCONNECT) {
                FD_SET(dev->fd, &read_fds);
                /* 有待发送数据时加入写集合 */
                device_buffer_t *db = &g_device_buffers[i];
                if (db && ringbuf_available(&db->tx_buf) > 0) {
                    FD_SET(dev->fd, &write_fds);
                }
                if (dev->fd > max_fd) max_fd = dev->fd;
            }
        }

        tv.tv_sec = 1;  /* 1 秒超时，用于心跳检查 */
        tv.tv_usec = 0;

        int ret = select(max_fd + 1, &read_fds, &write_fds, NULL, &tv);
        if (ret < 0) {
            if (errno == EINTR) continue;
            LOG_ERROR("select error: %s", strerror(errno));
            break;
        }

        /* 处理新连接 */
        if (FD_ISSET(listen_fd, &read_fds)) {
            device_info_t new_dev;
            memset(&new_dev, 0, sizeof(new_dev));
            int fd = conn_accept(listen_fd, &new_dev);
            if (fd >= 0) {
                LOG_INFO("New connection accepted: fd=%d, addr=%s:%d",
                         fd, inet_ntoa(new_dev.addr.sin_addr),
                         ntohs(new_dev.addr.sin_port));
                /* 初始化设备缓冲区 */
                int idx = fd; /* 简化：用 fd 索引 */
                if (idx < MAX_DEVICE_BUFFERS) {
                    data_layer_init_device_buffer(&g_device_buffers[idx]);
                }
            }
        }

        /* 处理设备 I/O */
        for (int i = 0; i < MAX_DEVICES; i++) {
            device_info_t *dev = conn_get_device(i);
            if (!dev || dev->state == DEV_STATE_DISCONNECT) continue;

            int fd = dev->fd;

            /* 可读 */
            if (FD_ISSET(fd, &read_fds)) {
                device_buffer_t *db = &g_device_buffers[i];
                if (db->rx_buf.buffer) {
                    int rc = data_layer_recv(fd, db);
                    if (rc <= 0) {
                        /* 连接断开 */
                        LOG_WARN("[%s] Connection closed (fd=%d)", dev->device_id, fd);
                        conn_close_device(dev);
                        continue;
                    }
                    /* 解析帧 */
                    proto_frame_t frames[8];
                    int n_frames = data_layer_parse_frames(db, frames, 8);
                    for (int f = 0; f < n_frames; f++) {
                        process_frame(fd, &frames[f], dev);
                    }
                }
            }

            /* 可写 - 发送缓冲区中的数据 */
            if (FD_ISSET(fd, &write_fds)) {
                device_buffer_t *db = &g_device_buffers[i];
                if (db && ringbuf_available(&db->tx_buf) > 0) {
                    data_layer_send(fd, db);
                }
            }
        }

        /* 定时心跳检查 */
        time_t now = time(NULL);
        if (now - last_hb_check >= g_config.heartbeat_interval) {
            int timeout_count;
            device_info_t **timeout_devs = heartbeat_get_timeout_devices(&timeout_count);
            for (int i = 0; i < timeout_count; i++) {
                LOG_WARN("[%s] Heartbeat timeout, closing connection",
                         timeout_devs[i]->device_id);
                conn_close_device(timeout_devs[i]);
            }
            last_hb_check = now;

            /* 定期打印统计 */
            int active = conn_get_active_count();
            LOG_INFO("Stats: %d active connections", active);
        }
    }
}

/* ========== 主函数 ========== */
int main(int argc, char **argv)
{
    /* 默认配置 */
    g_config.listen_port = 8899;
    g_config.max_connections = MAX_DEVICES;
    g_config.heartbeat_interval = HEARTBEAT_INTERVAL;
    g_config.heartbeat_timeout = HEARTBEAT_TIMEOUT;
    g_config.verbose = 0;

    parse_args(argc, argv, &g_config);

    if (g_config.verbose) {
        log_set_level(LOG_DEBUG);
    } else {
        log_set_level(LOG_INFO);
    }

    LOG_INFO("============================================");
    LOG_INFO("  Industrial IoT Device Gateway v1.0");
    LOG_INFO("  Max connections: %d", g_config.max_connections);
    LOG_INFO("  Heartbeat interval: %ds", g_config.heartbeat_interval);
    LOG_INFO("  Heartbeat timeout: %ds", g_config.heartbeat_timeout);
    LOG_INFO("============================================");

    /* 注册信号处理 */
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);
    signal(SIGPIPE, SIG_IGN);  /* 忽略 SIGPIPE */

    /* 初始化各模块 */
    if (conn_manager_init(g_config.max_connections) < 0) {
        LOG_ERROR("Failed to init connection manager");
        return 1;
    }
    if (heartbeat_init(g_config.heartbeat_interval, g_config.heartbeat_timeout) < 0) {
        LOG_ERROR("Failed to init heartbeat module");
        return 1;
    }

    /* 创建监听 socket */
    int listen_fd = conn_create_listen_socket(g_config.listen_port, LISTEN_BACKLOG);
    if (listen_fd < 0) {
        LOG_ERROR("Failed to create listen socket on port %d", g_config.listen_port);
        return 1;
    }

    LOG_INFO("Listening on port %d, fd=%d", g_config.listen_port, listen_fd);

    /* 初始化设备缓冲区 */
    memset(g_device_buffers, 0, sizeof(g_device_buffers));

    /* 进入事件循环 */
    event_loop(listen_fd);

    /* 清理 */
    close(listen_fd);
    conn_manager_cleanup();
    heartbeat_cleanup();
    for (int i = 0; i < MAX_DEVICE_BUFFERS; i++) {
        data_layer_destroy_device_buffer(&g_device_buffers[i]);
    }

    LOG_INFO("Gateway shutdown complete");
    return 0;
}
