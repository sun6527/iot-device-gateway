/**
 * @file    logger.c
 * @brief   日志模块实现
 */

#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "logger.h"

static log_level_t g_log_level = LOG_INFO;
static FILE *g_log_file = NULL;

/* ========== 日志级别名称 ========== */
static const char* level_str(log_level_t level)
{
    switch (level) {
    case LOG_DEBUG: return "DEBUG";
    case LOG_INFO:  return "INFO ";
    case LOG_WARN:  return "WARN ";
    case LOG_ERROR: return "ERROR";
    }
    return "????";
}

/* ========== 设置日志级别 ========== */
void log_set_level(log_level_t level)
{
    g_log_level = level;
}

/* ========== 设置日志文件 ========== */
void log_set_file(const char *filename)
{
    if (g_log_file) fclose(g_log_file);
    g_log_file = fopen(filename, "a");
}

/* ========== 写日志 ========== */
void log_write(log_level_t level, const char *file, int line,
               const char *fmt, ...)
{
    if (level < g_log_level) return;

    time_t now = time(NULL);
    struct tm *tm_info = localtime(&now);
    char time_buf[32];
    strftime(time_buf, sizeof(time_buf), "%Y-%m-%d %H:%M:%S", tm_info);

    /* 打印到 stdout */
    fprintf(stdout, "[%s] [%s] %s:%d - ",
            time_buf, level_str(level), file, line);

    va_list args;
    va_start(args, fmt);
    vfprintf(stdout, fmt, args);
    va_end(args);
    fprintf(stdout, "\n");
    fflush(stdout);

    /* 同时写文件 */
    if (g_log_file) {
        fprintf(g_log_file, "[%s] [%s] %s:%d - ",
                time_buf, level_str(level), file, line);
        va_start(args, fmt);
        vfprintf(g_log_file, fmt, args);
        va_end(args);
        fprintf(g_log_file, "\n");
        fflush(g_log_file);
    }
}
