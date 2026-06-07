/**
 * @file    heartbeat.c
 * @brief   心跳检测模块实现
 *
 * 心跳策略：
 *   - 设备端每 HEARTBEAT_INTERVAL 秒发送心跳包
 *   - 网关端检测超时：超过 HEARTBEAT_TIMEOUT 秒无心跳则判定掉线
 *   - 降低误判：给设备 3 个心跳周期的宽限期
 *   - 心跳检测由主循环中的定时器驱动（select timeout）
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "heartbeat.h"
#include "logger.h"

/* ========== 心跳管理结构 ========== */
static struct {
    device_info_t **devices;     /* 需要监控的设备列表（指针从 conn 模块获取） */
    int            capacity;
    int            count;
    int            check_interval;  /* 检查间隔（秒） */
    int            timeout;         /* 超时阈值（秒） */
} g_hb_ctx = {0};

/* ========== 初始化 ========== */
int heartbeat_init(int check_interval_sec, int timeout_sec)
{
    memset(&g_hb_ctx, 0, sizeof(g_hb_ctx));
    g_hb_ctx.check_interval = check_interval_sec;
    g_hb_ctx.timeout = timeout_sec;
    g_hb_ctx.capacity = MAX_DEVICES;
    g_hb_ctx.devices = calloc(MAX_DEVICES, sizeof(device_info_t*));

    if (!g_hb_ctx.devices) {
        LOG_ERROR("Failed to allocate heartbeat device list");
        return -1;
    }

    LOG_INFO("Heartbeat module init: interval=%ds, timeout=%ds",
             check_interval_sec, timeout_sec);
    return 0;
}

/* ========== 注册设备心跳监控 ========== */
static void heartbeat_register_device(device_info_t *dev)
{
    if (g_hb_ctx.count >= g_hb_ctx.capacity) return;

    /* 检查是否已在列表中 */
    for (int i = 0; i < g_hb_ctx.count; i++) {
        if (g_hb_ctx.devices[i] == dev) return;
    }

    g_hb_ctx.devices[g_hb_ctx.count++] = dev;
}

/* ========== 更新心跳时间 ========== */
void heartbeat_update(device_info_t *device)
{
    if (!device) return;

    device->last_heartbeat = time(NULL);

    if (device->state == DEV_STATE_REGISTERED) {
        device->state = DEV_STATE_ACTIVE;
        heartbeat_register_device(device);
    }
}

/* ========== 检查所有设备心跳 ========== */
int heartbeat_check_all(void)
{
    int timeout_count = 0;
    time_t now = time(NULL);

    for (int i = g_hb_ctx.count - 1; i >= 0; i--) {
        device_info_t *dev = g_hb_ctx.devices[i];
        if (!dev || dev->state == DEV_STATE_DISCONNECT) {
            /* 移除无效设备 */
            if (i < g_hb_ctx.count - 1) {
                g_hb_ctx.devices[i] = g_hb_ctx.devices[g_hb_ctx.count - 1];
            }
            g_hb_ctx.count--;
            continue;
        }

        if (dev->state != DEV_STATE_ACTIVE) continue;

        double elapsed = difftime(now, dev->last_heartbeat);
        if (elapsed > g_hb_ctx.timeout) {
            LOG_WARN("[%s] Heartbeat timeout: %.0fs since last heartbeat",
                     dev->device_id, elapsed);
            dev->state = DEV_STATE_TIMEOUT;
            timeout_count++;
        }
    }

    return timeout_count;
}

/* ========== 获取超时设备列表 ========== */
device_info_t** heartbeat_get_timeout_devices(int *count)
{
    static device_info_t* timeout_list[MAX_DEVICES];
    *count = 0;

    for (int i = 0; i < g_hb_ctx.count; i++) {
        device_info_t *dev = g_hb_ctx.devices[i];
        if (dev && dev->state == DEV_STATE_TIMEOUT) {
            timeout_list[(*count)++] = dev;
        }
    }

    return timeout_list;
}

/* ========== 清理 ========== */
void heartbeat_cleanup(void)
{
    free(g_hb_ctx.devices);
    g_hb_ctx.devices = NULL;
    g_hb_ctx.capacity = 0;
    g_hb_ctx.count = 0;
}
