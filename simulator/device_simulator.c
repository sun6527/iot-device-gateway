/**
 * @file    device_simulator.c
 * @brief   设备模拟器 - 用于测试网关
 *
 * 模拟多个工业设备连接网关，发送注册、心跳、数据上报等消息。
 * 编译：gcc -o device_sim simulator/device_simulator.c src/protocol.c src/logger.c -I./include -lpthread
 * 运行：./device_sim -h 127.0.0.1 -p 8899 -n 20
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <signal.h>
#include <time.h>
#include <getopt.h>

#include "protocol.h"
#include "logger.h"

static volatile int g_running = 1;

typedef struct {
    int         id;
    const char *server_ip;
    uint16_t    server_port;
    int         duration;
    int         interval_ms;
} simulator_config_t;

/* ========== 发送协议帧 ========== */
static int send_frame(int fd, uint8_t type, const uint8_t *data, uint16_t len)
{
    proto_frame_t frame;
    proto_build_frame(&frame, type, data, len);

    uint8_t wire[512];
    int total = proto_serialize(&frame, wire, sizeof(wire));
    if (total < 0) return -1;

    return send(fd, wire, total, 0);
}

/* ========== 接收响应 ========== */
static int recv_response(int fd)
{
    uint8_t buf[512];
    proto_parser_t parser;
    proto_parser_init(&parser);
    proto_frame_t frame;

    ssize_t n = recv(fd, buf, sizeof(buf), 0);
    if (n <= 0) return n;

    for (int i = 0; i < n; i++) {
        if (proto_parse_byte(&parser, buf[i], &frame) == 1) {
            printf("  <- %s\n", proto_msg_type_name(frame.type));
        }
    }
    return n;
}

/* ========== 模拟设备线程 ========== */
static void* device_thread(void *arg)
{
    simulator_config_t *cfg = (simulator_config_t*)arg;
    char device_name[32];
    snprintf(device_name, sizeof(device_name), "SIM-%03d", cfg->id);

    /* 创建 TCP 连接 */
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket");
        return NULL;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(cfg->server_port);
    inet_pton(AF_INET, cfg->server_ip, &addr.sin_addr);

    if (connect(fd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        fprintf(stderr, "[%s] connect failed: ", device_name);
        perror("");
        close(fd);
        return NULL;
    }

    printf("[%s] Connected to %s:%d\n", device_name, cfg->server_ip, cfg->server_port);

    /* 1. 发送注册 */
    uint8_t reg_data[32];
    snprintf((char*)reg_data, sizeof(reg_data), "%s", device_name);
    send_frame(fd, MSG_TYPE_REGISTER, reg_data, strlen((char*)reg_data) + 1);
    usleep(100000); recv_response(fd);

    /* 2. 循环发送心跳和数据 */
    time_t start = time(NULL);
    int cycle = 0;

    while (g_running && (time(NULL) - start) < cfg->duration) {
        /* 心跳 */
        if (cycle % 3 == 0) {
            send_frame(fd, MSG_TYPE_HEARTBEAT, NULL, 0);
            usleep(50000); recv_response(fd);
        }

        /* 数据上报 */
        uint8_t data[64];
        int len = snprintf((char*)data, sizeof(data),
                          "{\"device\":\"%s\",\"temp\":%.1f,\"humidity\":%.1f,\"status\":%d}",
                          device_name, 20.0 + (rand() % 150) / 10.0,
                          50.0 + (rand() % 300) / 10.0,
                          rand() % 5);
        send_frame(fd, MSG_TYPE_DATA_REPORT, data, len + 1);
        usleep(50000); recv_response(fd);

        usleep(cfg->interval_ms * 1000);
        cycle++;
    }

    /* 3. 断开连接 */
    send_frame(fd, MSG_TYPE_DISCONNECT, NULL, 0);
    usleep(100000);
    close(fd);

    printf("[%s] Disconnected\n", device_name);
    return NULL;
}

/* ========== 主函数 ========== */
int main(int argc, char **argv)
{
    simulator_config_t cfg = {
        .id = 0,
        .server_ip = "127.0.0.1",
        .server_port = 8899,
        .duration = 60,
        .interval_ms = 2000,
    };
    int device_count = 5;

    int opt;
    while ((opt = getopt(argc, argv, "h:p:n:d:i:")) != -1) {
        switch (opt) {
        case 'h': cfg.server_ip = optarg; break;
        case 'p': cfg.server_port = atoi(optarg); break;
        case 'n': device_count = atoi(optarg); break;
        case 'd': cfg.duration = atoi(optarg); break;
        case 'i': cfg.interval_ms = atoi(optarg); break;
        default:
            printf("Usage: %s [-h host] [-p port] [-n devices] [-d duration_sec] [-i interval_ms]\n", argv[0]);
            return 1;
        }
    }

    printf("=== Device Simulator ===\n");
    printf("Server: %s:%d\n", cfg.server_ip, cfg.server_port);
    printf("Devices: %d\n", device_count);
    printf("Duration: %ds, Interval: %dms\n", cfg.duration, cfg.interval_ms);
    printf("========================\n\n");

    srand(time(NULL));

    pthread_t *threads = malloc(device_count * sizeof(pthread_t));
    simulator_config_t *configs = malloc(device_count * sizeof(simulator_config_t));

    /* 启动模拟设备线程 */
    for (int i = 0; i < device_count; i++) {
        configs[i] = cfg;
        configs[i].id = i + 1;
        pthread_create(&threads[i], NULL, device_thread, &configs[i]);
        usleep(50000); /* 错开连接 */
    }

    /* 等待完成 */
    for (int i = 0; i < device_count; i++) {
        pthread_join(threads[i], NULL);
    }

    free(threads);
    free(configs);

    printf("\n=== Simulation Complete ===\n");
    return 0;
}
