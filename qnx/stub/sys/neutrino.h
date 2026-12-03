#ifndef STUB_NEUTRINO_H
#define STUB_NEUTRINO_H
#include <stddef.h>
#include <stdint.h>
#define EOK 0
typedef int64_t rcvid_t;
struct _pulse { uint16_t type; uint16_t subtype; int8_t code; uint8_t zero[3]; int value; int scoid; };
#define _PULSE_CODE_DISCONNECT (-33)
#define _IO_CONNECT 0x100
#define _IO_MAX 0x1FF
rcvid_t MsgReceive(int chid, void *msg, size_t bytes, void *info);
int MsgReply(rcvid_t rcvid, long status, const void *msg, size_t bytes);
int MsgError(rcvid_t rcvid, int err);
long MsgSend(int coid, const void *smsg, size_t sbytes, void *rmsg, size_t rbytes);
int ConnectDetach(int coid);
#endif
