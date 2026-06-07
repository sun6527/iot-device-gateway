/**
 * @file    connection.h
 * @brief   连接管理模块 - 设备 TCP 连接生命周期管理
 */

#ifndef CONNECTION_H
#define CONNECTION_H

#include "gateway.h"

/* 初始化连接管理模块 */
int conn_manager_init(int max_connections);

/* 创建监听 socket */
int conn_create_listen_socket(uint16_t port, int backlog);

/* 接受新连接 */
int conn_accept(int listen_fd, device_info_t *device);

/* 关闭设备连接 */
void conn_close_device(device_info_t *device);

/* 获取设备信息 */
device_info_t* conn_get_device(int index);
device_info_t* conn_find_by_fd(int fd);

/* 获取活跃连接数 */
int conn_get_active_count(void);

/* 清理连接管理模块 */
void conn_manager_cleanup(void);

#endif /* CONNECTION_H */
