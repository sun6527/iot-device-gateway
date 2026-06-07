/**
 * @file    gateway.h
 * @brief   工业物联网设备接入网关 - 主控模块
 * @author  Sun Zhuang
 * @date    2025
 */

#ifndef GATEWAY_H
#define GATEWAY_H

#include <stdint.h>
#include <sys/select.h>
#include <netinet/in.h>

/* ========== 常量定义 ========== */
#define MAX_DEVICES          64        /* 最大接入设备数 */
#define MAX_BUFFER_SIZE      4096      /* 接收缓冲区大小 */
#define HEARTBEAT_INTERVAL   30        /* 心跳间隔（秒） */
#define HEARTBEAT_TIMEOUT    90        /* 心跳超时（秒），3个心跳周期 */
#define LISTEN_BACKLOG       128       /* listen backlog */
#define DEVICE_ID_LEN        32        /* 设备ID最大长度 */

/* ========== 设备状态 ========== */
typedef enum {
    DEV_STATE_INIT       = 0,   /* 初始化 */
    DEV_STATE_REGISTERED = 1,   /* 已注册 */
    DEV_STATE_ACTIVE     = 2,   /* 活跃（有心跳） */
    DEV_STATE_TIMEOUT    = 3,   /* 心跳超时 */
    DEV_STATE_DISCONNECT = 4,   /* 已断开 */
} device_state_t;

/* ========== 网关配置 ========== */
typedef struct {
    uint16_t    listen_port;         /* 监听端口 */
    int         max_connections;     /* 最大连接数 */
    int         heartbeat_interval;  /* 心跳检测间隔（秒） */
    int         heartbeat_timeout;   /* 心跳超时阈值（秒） */
    int         verbose;             /* 详细日志模式 */
} gateway_config_t;

/* ========== 设备信息 ========== */
typedef struct {
    int             fd;              /* socket 文件描述符 */
    char            device_id[DEVICE_ID_LEN]; /* 设备ID */
    device_state_t  state;           /* 当前状态 */
    time_t          last_heartbeat;  /* 最后心跳时间 */
    time_t          connect_time;    /* 连接建立时间 */
    struct sockaddr_in addr;         /* 设备地址 */
    uint32_t        rx_bytes;        /* 接收字节数 */
    uint32_t        tx_bytes;        /* 发送字节数 */
    uint32_t        msg_count;       /* 消息计数 */
} device_info_t;

/* ========== 统计信息 ========== */
typedef struct {
    uint32_t total_connections;      /* 总连接数 */
    uint32_t active_connections;     /* 当前活跃连接 */
    uint32_t total_messages;         /* 总消息数 */
    uint32_t total_rx_bytes;         /* 总接收字节 */
    uint32_t total_tx_bytes;         /* 总发送字节 */
    uint32_t dropped_connections;    /* 断开的连接数 */
} gateway_stats_t;

#endif /* GATEWAY_H */
