#ifndef STUB_CAN_DCMD_H
#define STUB_CAN_DCMD_H
#include <stdint.h>
#define CAN_MSG_DATA_MAX 0x8
struct can_msg_ext { uint32_t timestamp; uint32_t is_extended_mid; uint32_t is_remote_frame; };
struct can_msg { uint8_t dat[CAN_MSG_DATA_MAX]; uint8_t len; uint32_t mid; struct can_msg_ext ext; };
#define CAN_DEVCTL_RX_FRAME_RAW_NOBLOCK 0x101
#define CAN_DEVCTL_RX_FRAME_RAW_BLOCK 0x102
#define CAN_DEVCTL_TX_FRAME_RAW 0x103
#endif
