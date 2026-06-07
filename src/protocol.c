/**
 * @file    protocol.c
 * @brief   自定义协议模块实现
 *
 * 协议帧格式：
 * ┌──────────┬──────────┬──────────┬──────────┐
 * │  Magic   │  Length  │  Type    │  Data    │
 * │  2 bytes │  2 bytes │  1 byte  │ N bytes  │
 * └──────────┴──────────┴──────────┴──────────┘
 *
 * Magic:  0xAA55 (固定帧头，网络字节序 = Big Endian)
 * Length: Data 字段的长度（uint16_t, Big Endian, 不含帧头/长度/类型字段）
 * Type:   消息类型
 * Data:   变长数据体
 *
 * 设计要点：
 *   - 帧头魔数检测防止误解析
 *   - "长度 + 数据体" 格式解决 TCP 粘包/拆包
 *   - 状态机解析，支持逐字节喂入
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <arpa/inet.h>

#include "protocol.h"
#include "logger.h"

/* ========== 初始化解析器 ========== */
void proto_parser_init(proto_parser_t *parser)
{
    memset(parser, 0, sizeof(*parser));
    parser->state = PARSE_STATE_IDLE;
}

/* ========== 逐字节解析（状态机） ========== */
int proto_parse_byte(proto_parser_t *parser, uint8_t byte,
                     proto_frame_t *out_frame)
{
    switch (parser->state) {

    case PARSE_STATE_IDLE:
        /* 查找帧头第一个字节 */
        if (byte == ((PROTO_MAGIC >> 8) & 0xFF)) {
            parser->header_buf[0] = byte;
            parser->header_pos = 1;
            parser->state = PARSE_STATE_HEADER;
        }
        /* 非帧头字节直接丢弃 */
        break;

    case PARSE_STATE_HEADER:
        parser->header_buf[parser->header_pos++] = byte;

        if (parser->header_pos >= PROTO_HEADER_SIZE) {
            /* 完整帧头接收完毕，校验 */
            uint16_t magic = ((uint16_t)parser->header_buf[0] << 8) |
                              parser->header_buf[1];
            if (magic != PROTO_MAGIC) {
                LOG_WARN("Bad magic: 0x%04X, resetting parser", magic);
                proto_parser_init(parser);
                return -1;
            }

            uint16_t length = ((uint16_t)parser->header_buf[2] << 8) |
                               parser->header_buf[3];
            if (length > PROTO_MAX_DATA_LEN) {
                LOG_WARN("Data length too large: %u, resetting", length);
                proto_parser_init(parser);
                return -1;
            }

            parser->data_length = length;
            parser->current_frame.magic  = magic;
            parser->current_frame.length = length;
            parser->current_frame.type   = parser->header_buf[4];
            parser->data_pos = 0;

            if (length == 0) {
                /* 无数据体，直接完成 */
                memset(parser->current_frame.data, 0, PROTO_MAX_DATA_LEN);
                parser->state = PARSE_STATE_COMPLETE;
                *out_frame = parser->current_frame;
                proto_parser_init(parser);
                return 1;
            } else {
                parser->state = PARSE_STATE_DATA;
            }
        }
        break;

    case PARSE_STATE_DATA:
        parser->current_frame.data[parser->data_pos++] = byte;

        if (parser->data_pos >= parser->data_length) {
            /* 数据体接收完整 */
            parser->state = PARSE_STATE_COMPLETE;
            *out_frame = parser->current_frame;
            proto_parser_init(parser);
            return 1;
        }
        break;

    default:
        proto_parser_init(parser);
        break;
    }

    return 0; /* 需要更多数据 */
}

/* ========== 批量解析 ========== */
int proto_parse_buffer(proto_parser_t *parser, const uint8_t *data,
                       int len, proto_frame_t *out_frames, int max_frames)
{
    int frame_count = 0;

    for (int i = 0; i < len && frame_count < max_frames; i++) {
        int ret = proto_parse_byte(parser, data[i], &out_frames[frame_count]);
        if (ret == 1) {
            frame_count++;
        } else if (ret < 0) {
            LOG_DEBUG("Parse error at byte %d", i);
        }
    }

    return frame_count;
}

/* ========== 构建协议帧 ========== */
int proto_build_frame(proto_frame_t *frame, uint8_t type,
                      const uint8_t *data, uint16_t len)
{
    if (len > PROTO_MAX_DATA_LEN) return -1;

    memset(frame, 0, sizeof(*frame));
    frame->magic  = PROTO_MAGIC;
    frame->length = len;
    frame->type   = type;
    if (data && len > 0) {
        memcpy(frame->data, data, len);
    }
    return PROTO_HEADER_SIZE + len;
}

/* ========== 序列化为网络字节流 ========== */
int proto_serialize(const proto_frame_t *frame, uint8_t *buf, int buf_size)
{
    int total = PROTO_HEADER_SIZE + frame->length;
    if (total > buf_size) return -1;

    /* Magic (Big Endian) */
    buf[0] = (frame->magic >> 8) & 0xFF;
    buf[1] = frame->magic & 0xFF;

    /* Length (Big Endian) */
    buf[2] = (frame->length >> 8) & 0xFF;
    buf[3] = frame->length & 0xFF;

    /* Type */
    buf[4] = frame->type;

    /* Data */
    if (frame->length > 0) {
        memcpy(buf + PROTO_HEADER_SIZE, frame->data, frame->length);
    }

    return total;
}

/* ========== 调试辅助 ========== */
const char* proto_msg_type_name(uint8_t type)
{
    switch (type) {
    case MSG_TYPE_REGISTER:    return "REGISTER";
    case MSG_TYPE_REG_ACK:     return "REG_ACK";
    case MSG_TYPE_HEARTBEAT:   return "HEARTBEAT";
    case MSG_TYPE_HB_ACK:      return "HB_ACK";
    case MSG_TYPE_DATA_REPORT: return "DATA_REPORT";
    case MSG_TYPE_DATA_ACK:    return "DATA_ACK";
    case MSG_TYPE_DISCONNECT:  return "DISCONNECT";
    default:                   return "UNKNOWN";
    }
}
