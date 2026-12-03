#ifndef STUB_DISPATCH_H
#define STUB_DISPATCH_H
#include "iofunc.h"
typedef struct _dispatch dispatch_t;
typedef struct _dispatch_context dispatch_context_t;
typedef struct _resmgr_attr { unsigned flags; unsigned nparts_max; unsigned msg_max_size; } resmgr_attr_t;
#define _FTYPE_ANY 0
dispatch_t *dispatch_create_channel(int chid, unsigned flags);
dispatch_context_t *dispatch_context_alloc(dispatch_t *dpp);
dispatch_context_t *dispatch_block(dispatch_context_t *ctp);
int dispatch_handler(dispatch_context_t *ctp);
int resmgr_attach(dispatch_t *dpp, resmgr_attr_t *attr, const char *path, int file_type, unsigned flags,
                  const resmgr_connect_funcs_t *c, const resmgr_io_funcs_t *io, iofunc_attr_t *handle);
typedef struct _name_attach { dispatch_t *dpp; int chid; int mntid; } name_attach_t;
name_attach_t *name_attach(dispatch_t *dpp, const char *path, unsigned flags);
int name_open(const char *name, int flags);
int name_close(int coid);
#endif
