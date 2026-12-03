#ifndef STUB_IOFUNC_H
#define STUB_IOFUNC_H
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <errno.h>
#include "neutrino.h"
#ifndef S_IFNAM
#define S_IFNAM 0050000 /* QNX: a named special file */
#endif
typedef struct _resmgr_context { rcvid_t rcvid; size_t size; struct iovec iov[1]; } resmgr_context_t;
struct _iofunc_attr;
struct _iofunc_ocb;
#ifndef IOFUNC_OCB_T
#define IOFUNC_OCB_T struct _iofunc_ocb
#endif
#ifndef IOFUNC_ATTR_T
#define IOFUNC_ATTR_T struct _iofunc_attr
#endif
#define RESMGR_OCB_T IOFUNC_OCB_T
typedef struct _iofunc_funcs { unsigned nfuncs; IOFUNC_OCB_T *(*ocb_calloc)(resmgr_context_t *, IOFUNC_ATTR_T *); void (*ocb_free)(IOFUNC_OCB_T *); } iofunc_funcs_t;
#define _IOFUNC_NFUNCS 2
typedef struct _iofunc_mount { uint32_t flags; uint32_t conf; dev_t dev; int32_t blocksize; iofunc_funcs_t *funcs; } iofunc_mount_t;
typedef struct _iofunc_attr { iofunc_mount_t *mount; uint32_t flags; off_t nbytes; mode_t mode; } iofunc_attr_t;
typedef struct _iofunc_ocb { IOFUNC_ATTR_T *attr; int32_t ioflag; off_t offset; } iofunc_ocb_t;
typedef struct { struct { uint16_t type; uint16_t combine_len; uint32_t nbytes; uint32_t xtype; } i; } io_read_t;
typedef struct { struct { uint16_t type; uint16_t combine_len; uint32_t nbytes; uint32_t xtype; } i; } io_write_t;
typedef struct { uint32_t zero; int32_t ret_val; uint32_t nbytes; uint32_t zero2; } io_devctl_reply_t;
typedef union { struct { uint16_t type; uint16_t combine_len; int32_t dcmd; uint32_t nbytes; int32_t zero; } i; io_devctl_reply_t o; } io_devctl_t;
typedef struct _pulse io_pulse_t;
#define _IO_XTYPE_MASK 0xff
#define _IO_XTYPE_NONE 0
#define _RESMGR_DEFAULT (-1)
#define _RESMGR_NOREPLY (-2)
#define _RESMGR_NPARTS(n) (-(n) - 10)
#define _RESMGR_PTR(ctp, p, n) ((void)(ctp), (void)(p), (int)(n), -11)
#define _IO_SET_READ_NBYTES(ctp, n) ((void)(ctp), (void)(n))
#define _IO_SET_WRITE_NBYTES(ctp, n) ((void)(ctp), (void)(n))
#define _IO_WRITE_GET_NBYTES(msg) ((msg)->i.nbytes)
#define _DEVCTL_DATA(m) ((void *)((&(m)) + 1))
#define SETIOV(iov, b, n) ((iov)->iov_base = (void *)(b), (iov)->iov_len = (n))
typedef struct _resmgr_connect_funcs { unsigned nfuncs; void *open; } resmgr_connect_funcs_t;
typedef struct _resmgr_io_funcs {
    unsigned nfuncs;
    int (*read)(resmgr_context_t *, io_read_t *, RESMGR_OCB_T *);
    int (*write)(resmgr_context_t *, io_write_t *, RESMGR_OCB_T *);
    int (*devctl)(resmgr_context_t *, io_devctl_t *, RESMGR_OCB_T *);
    int (*unblock)(resmgr_context_t *, io_pulse_t *, RESMGR_OCB_T *);
} resmgr_io_funcs_t;
#define _RESMGR_CONNECT_NFUNCS 8
#define _RESMGR_IO_NFUNCS 24
void iofunc_func_init(unsigned nconnect, resmgr_connect_funcs_t *c, unsigned nio, resmgr_io_funcs_t *io);
void iofunc_attr_init(iofunc_attr_t *attr, mode_t mode, iofunc_attr_t *dattr, void *info);
int iofunc_read_verify(resmgr_context_t *ctp, io_read_t *msg, iofunc_ocb_t *ocb, int *nonblock);
int iofunc_write_verify(resmgr_context_t *ctp, io_write_t *msg, iofunc_ocb_t *ocb, int *nonblock);
int iofunc_devctl_default(resmgr_context_t *ctp, io_devctl_t *msg, RESMGR_OCB_T *ocb);
ssize_t resmgr_msgget(resmgr_context_t *ctp, void *msg, size_t size, size_t offset);
#endif
