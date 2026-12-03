#ifndef STUB_DEVCTL_H
#define STUB_DEVCTL_H
#include <stddef.h>
#define EOK 0
int devctl(int fd, int dcmd, void *data, size_t n, int *info);
#endif
