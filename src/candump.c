#include "candump.h"

#include <string.h>

#include "util.h"

static int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool cs_candump_line(const char *raw, size_t n, cs_candump *out) {
    const char *l = cs_trim(raw, &n);
    if (n < 4 || l[0] != '(') return false;
    size_t close = 1;
    while (close < n && l[close] != ')') close++;
    if (close == n) return false;
    double ts;
    if (!cs_parse_double(l + 1, close - 1, &ts)) return false;
    size_t i = close + 1;
    while (i < n && l[i] == ' ') i++;
    size_t b = i;
    while (i < n && l[i] != ' ') i++;
    size_t iface_n = i - b;
    if (iface_n == 0 || iface_n >= sizeof out->iface) return false;
    while (i < n && l[i] == ' ') i++;
    size_t id_b = i;
    while (i < n && l[i] != '#') i++;
    if (i == n) return false;
    size_t id_n = i - id_b;
    uint64_t id;
    if (id_n == 0 || id_n > 8 || !cs_parse_u64(l + id_b, id_n, 16, &id)) return false;
    i++; /* '#' */
    bool fd = false;
    if (i < n && l[i] == '#') {
        if (i + 1 >= n) return false;
        fd = true;
        i += 2; /* "#" and the flags nibble */
    }
    if (i < n && (l[i] == 'R' || l[i] == 'r')) return false;
    size_t data_n = n - i;
    if (data_n % 2 != 0 || data_n / 2 > CS_FRAME_MAX) return false;
    memset(out, 0, sizeof *out);
    for (size_t k = 0; k < data_n / 2; k++) {
        int hi = hexval(l[i + 2 * k]), lo = hexval(l[i + 2 * k + 1]);
        if (hi < 0 || lo < 0) return false;
        out->frame.data[k] = (uint8_t)(hi * 16 + lo);
    }
    memcpy(out->iface, l + b, iface_n);
    out->iface[iface_n] = 0;
    out->frame.id = id_n > 3 ? ((uint32_t)id & CS_ID_MASK) | CS_EXT_FLAG : (uint32_t)id;
    out->frame.len = (uint8_t)(data_n / 2);
    out->frame.fd = fd;
    out->frame.t = ts;
    return true;
}
