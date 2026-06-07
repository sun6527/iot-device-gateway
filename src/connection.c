/**
 * @file    connection.c
 * @brief   连接管理模块实现
 *
 * 管理设备 TCP 连接生命周期：
 *   - 建立：接收新连接，注册设备信息
 *   - 保活：配合心跳模块维持长连接
 *   - 断开：正确释放 fd 资源，防止 fd 泄漏
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <arpa/inet.h>
#include <sys/socket.h>

#include "connection.h"
#include "logger.h"

/* ========== 连接池 ========== */
static struct {
    device_info_t *devices;
    int           capacity;
    int           count;
} g_conn_pool = {0};

/* ========== 初始化 ========== */
int conn_manager_init(int max_connections)
{
    g_conn_pool.devices = calloc(max_connections, sizeof(device_info_t));
    if (!g_conn_pool.devices) {
        LOG_ERROR("Failed to allocate connection pool");
        return -1;
    }
    g_conn_pool.capacity = max_connections;
    g_conn_pool.count = 0;

    /* 初始化所有 fd 为 -1 */
    for (int i = 0; i < max_connections; i++) {
        g_conn_pool.devices[i].fd = -1;
    }
    return 0;
}

/* ========== 设置非阻塞 ========== */
static int set_nonblocking(int fd)
{
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) return -1;
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

/* ========== 创建监听 socket ========== */
int conn_create_listen_socket(uint16_t port, int backlog)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        LOG_ERROR("socket() failed: %s", strerror(errno));
        return -1;
    }

    /* SO_REUSEADDR 避免重启时端口占用 */
    int opt = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    /* SO_KEEPALIVE 启用 TCP 保活 */
    setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(port);

    if (bind(fd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        LOG_ERROR("bind() failed: %s", strerror(errno));
        close(fd);
        return -1;
    }

    if (listen(fd, backlog) < 0) {
        LOG_ERROR("listen() failed: %s", strerror(errno));
        close(fd);
        return -1;
    }

    set_nonblocking(fd);
    return fd;
}

/* ========== 接受新连接 ========== */
int conn_accept(int listen_fd, device_info_t *device)
{
    struct sockaddr_in addr;
    socklen_t addr_len = sizeof(addr);

    int fd = accept(listen_fd, (struct sockaddr*)&addr, &addr_len);
    if (fd < 0) {
        if (errno != EAGAIN && errno != EWOULDBLOCK) {
            LOG_ERROR("accept() failed: %s", strerror(errno));
        }
        return -1;
    }

    /* 检查连接数上限 */
    if (g_conn_pool.count >= g_conn_pool.capacity) {
        LOG_WARN("Connection pool full, rejecting fd=%d", fd);
        close(fd);
        return -1;
    }

    set_nonblocking(fd);

    /* 找到空闲槽位 */
    for (int i = 0; i < g_conn_pool.capacity; i++) {
        if (g_conn_pool.devices[i].fd == -1) {
            memset(device, 0, sizeof(*device));
            device->fd = fd;
            device->state = DEV_STATE_INIT;
            device->connect_time = time(NULL);
            device->addr = addr;
            snprintf(device->device_id, DEVICE_ID_LEN, "DEV-%d", fd);

            g_conn_pool.devices[i] = *device;
            g_conn_pool.count++;

            return fd;
        }
    }

    /* 不应该到这里（前面已检查） */
    close(fd);
    return -1;
}

/* ========== 关闭设备连接 ========== */
void conn_close_device(device_info_t *device)
{
    if (!device || device->fd < 0) return;

    LOG_INFO("[%s] Closing connection (fd=%d), state=%d, rx=%u bytes, tx=%u bytes",
             device->device_id, device->fd, device->state,
             device->rx_bytes, device->tx_bytes);

    /* 关键：必须关闭 fd，防止 fd 泄漏 */
    shutdown(device->fd, SHUT_RDWR);
    close(device->fd);

    device->state = DEV_STATE_DISCONNECT;
    device->fd = -1;  /* 标记槽位为空 */
    g_conn_pool.count--;
}

/* ========== 查询接口 ========== */
device_info_t* conn_get_device(int index)
{
    if (index < 0 || index >= g_conn_pool.capacity) return NULL;
    if (g_conn_pool.devices[index].fd == -1) return NULL;
    return &g_conn_pool.devices[index];
}

device_info_t* conn_find_by_fd(int fd)
{
    for (int i = 0; i < g_conn_pool.capacity; i++) {
        if (g_conn_pool.devices[i].fd == fd) {
            return &g_conn_pool.devices[i];
        }
    }
    return NULL;
}

int conn_get_active_count(void)
{
    return g_conn_pool.count;
}

void conn_manager_cleanup(void)
{
    for (int i = 0; i < g_conn_pool.capacity; i++) {
        if (g_conn_pool.devices[i].fd >= 0) {
            close(g_conn_pool.devices[i].fd);
        }
    }
    free(g_conn_pool.devices);
    g_conn_pool.devices = NULL;
    g_conn_pool.capacity = 0;
    g_conn_pool.count = 0;
}
