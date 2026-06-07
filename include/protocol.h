/**
 * @file    protocol.h
 * @brief   自定义协议模块 - "长度 + 数据体" 格式解析
 *
 * 协议格式：
 * ┌──────────┬──────────┬──────────┬──────────┐
 * │  Magic   │  Length  │  Type    │  Data    │
 * │  2 bytes │  2 bytes │  1 byte  │ N bytes  │
 * └──────────┴──────────┴──────────┴──────────┘
 * Magic:  0xAA55 (固定帧头)
 * Length: Data 字段的长度（不含帧头/长度/类型字段）
 * Type:   消息类型（注册/心跳/数据/响应）
 * Data:   变长数据
 */

#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <stdint.h>

/* 协议常量 */
#define PROTO_MAGIC         0xAA55
#define PROTO_HEADER_SIZE   5         /* Magic(2) + Length(2) + Type(1) */
#define PROTO_MAX_DATA_LEN  2048      /* 单帧数据最大长度 */

/* 消息类型 */
typedef enum {
    MSG_TYPE_REGISTER    = 0x01,  /* 设备注册 */
    MSG_TYPE_REG_ACK     = 0x02,  /* 注册确认 */
    MSG_TYPE_HEARTBEAT   = 0x03,  /* 心跳 */
    MSG_TYPE_HB_ACK      = 0x04,  /* 心跳确认 */
    MSG_TYPE_DATA_REPORT = 0x05,  /* 数据上报 */
    MSG_TYPE_DATA_ACK    = 0x06,  /* 数据确认 */
    MSG_TYPE_DISCONNECT  = 0x07,  /* 断开连接 */
} msg_type_t;

/* 协议帧 */
typedef struct {
    uint16_t    magic;      /* 帧头魔数 */
    uint16_t    length;     /* 数据体长度 */
    uint8_t     type;       /* 消息类型 */
    uint8_t     data[PROTO_MAX_DATA_LEN]; /* 数据体 */
} proto_frame_t;

/* 协议解析状态 */
typedef enum {
    PARSE_STATE_IDLE,           /* 空闲，等待帧头 */
    PARSE_STATE_HEADER,         /* 解析帧头 */
    PARSE_STATE_DATA,           /* 解析数据体 */
    PARSE_STATE_COMPLETE,       /* 一帧完整 */
} parse_state_t;

/* 协议解析器上下文 */
typedef struct {
    parse_state_t   state;
    uint8_t         header_buf[PROTO_HEADER_SIZE];
    int             header_pos;
    uint16_t        data_length;
    int             data_pos;
    proto_frame_t   current_frame;
} proto_parser_t;

/* 函数声明 */
void proto_parser_init(proto_parser_t *parser);

/**
 * 喂入数据流，返回：
 *  1 = 成功解析一帧
 *  0 = 需要更多数据
 * -1 = 数据错误
 */
int proto_parse_byte(proto_parser_t *parser, uint8_t byte, proto_frame_t *out_frame);

/* 从缓冲区批量解析 */
int proto_parse_buffer(proto_parser_t *parser, const uint8_t *data,
                       int len, proto_frame_t *out_frames, int max_frames);

/* 构建协议帧 */
int proto_build_frame(proto_frame_t *frame, uint8_t type,
                      const uint8_t *data, uint16_t len);

/* 序列化帧为字节流，返回写入字节数 */
int proto_serialize(const proto_frame_t *frame, uint8_t *buf, int buf_size);

/* 获取消息类型名称（调试用） */
const char* proto_msg_type_name(uint8_t type);

#endif /* PROTOCOL_H */
