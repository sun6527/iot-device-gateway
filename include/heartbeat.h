/**
 * @file    heartbeat.h
 * @brief   心跳检测模块 - 设备保活与超时检测
 */

#ifndef HEARTBEAT_H
#define HEARTBEAT_H

#include "gateway.h"

/* 初始化心跳模块 */
int heartbeat_init(int check_interval_sec, int timeout_sec);

/* 更新设备心跳时间 */
void heartbeat_update(device_info_t *device);

/* 检查所有设备心跳（由定时任务调用） */
int heartbeat_check_all(void);

/* 获取超时设备列表 */
device_info_t** heartbeat_get_timeout_devices(int *count);

/* 清理心跳模块 */
void heartbeat_cleanup(void);

#endif /* HEARTBEAT_H */
