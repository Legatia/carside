#include "json.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "util.h"

/* nodes and strings come from blocks chained together */
typedef struct block {
    struct block *next;
    size_t used, cap;
    _Alignas(16) unsigned char data[];
} block;

typedef struct {
    const char *s;
    size_t i, n;
    block *head;
    int depth;
    bool bad;
} P;

static void *alloc(P *p, size_t size) {
    size = (size + 15) & ~(size_t)15;
    if (!p->head || p->head->used + size > p->head->cap) {
        size_t cap = size > 16384 ? size : 16384;
        block *b = malloc(sizeof *b + cap);
        if (!b) {
            p->bad = true;
            return NULL;
        }
        b->next = p->head;
        b->used = 0;
        b->cap = cap;
        p->head = b;
    }
    void *r = p->head->data + p->head->used;
    p->head->used += size;
    return r;
}

static void ws(P *p) {
    while (p->i < p->n && (p->s[p->i] == ' ' || p->s[p->i] == '\t' || p->s[p->i] == '\n' || p->s[p->i] == '\r')) p->i++;
}

static int hex4(const char *s) {
    int v = 0;
    for (int k = 0; k < 4; k++) {
        char c = s[k];
        v <<= 4;
        if (c >= '0' && c <= '9') v |= c - '0';
        else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
        else return -1;
    }
    return v;
}

static size_t utf8(char *out, uint32_t cp) {
    if (cp < 0x80) {
        out[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800) {
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    out[0] = (char)(0xF0 | (cp >> 18));
    out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
    out[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

static char *string(P *p) {
    /* p->s[p->i] is the opening quote; the result is never longer than the text */
    size_t b = ++p->i, e = b;
    while (e < p->n && p->s[e] != '"') e += p->s[e] == '\\' ? 2 : 1;
    if (e >= p->n) {
        p->bad = true;
        return NULL;
    }
    char *out = alloc(p, e - b + 1);
    if (!out) return NULL;
    size_t o = 0;
    for (size_t i = b; i < e;) {
        char c = p->s[i];
        if ((unsigned char)c < 0x20) {
            p->bad = true;
            return NULL;
        }
        if (c != '\\') {
            out[o++] = c;
            i++;
            continue;
        }
        char x = p->s[i + 1];
        i += 2;
        switch (x) {
        case '"': out[o++] = '"'; break;
        case '\\': out[o++] = '\\'; break;
        case '/': out[o++] = '/'; break;
        case 'b': out[o++] = '\b'; break;
        case 'f': out[o++] = '\f'; break;
        case 'n': out[o++] = '\n'; break;
        case 'r': out[o++] = '\r'; break;
        case 't': out[o++] = '\t'; break;
        case 'u': {
            if (i + 4 > e) {
                p->bad = true;
                return NULL;
            }
            int v = hex4(p->s + i);
            if (v < 0) {
                p->bad = true;
                return NULL;
            }
            i += 4;
            uint32_t cp = (uint32_t)v;
            if (cp >= 0xD800 && cp < 0xDC00 && i + 6 <= e && p->s[i] == '\\' && p->s[i + 1] == 'u') {
                int lo = hex4(p->s + i + 2);
                if (lo >= 0xDC00 && lo < 0xE000) {
                    cp = 0x10000 + ((cp - 0xD800) << 10) + ((uint32_t)lo - 0xDC00);
                    i += 6;
                }
            }
            /* "\u0000" and a lone surrogate become U+FFFD: a C string can't hold a 0 */
            if (cp == 0 || (cp >= 0xD800 && cp < 0xE000)) cp = 0xFFFD;
            char tmp[4];
            size_t k = utf8(tmp, cp);
            /* six characters of text give at most four bytes: it fits */
            memcpy(out + o, tmp, k);
            o += k;
            break;
        }
        default:
            p->bad = true;
            return NULL;
        }
    }
    out[o] = 0;
    p->i = e + 1;
    return out;
}

static cs_jnode *value(P *p);

static cs_jnode *node(P *p, cs_jtype t) {
    cs_jnode *x = alloc(p, sizeof *x);
    if (x) {
        memset(x, 0, sizeof *x);
        x->type = t;
    }
    return x;
}

static cs_jnode *container(P *p, bool obj) {
    if (++p->depth > 64) {
        p->bad = true;
        return NULL;
    }
    cs_jnode *x = node(p, obj ? CS_J_OBJ : CS_J_ARR);
    if (!x) return NULL;
    p->i++;
    ws(p);
    char close = obj ? '}' : ']';
    if (p->i < p->n && p->s[p->i] == close) {
        p->i++;
        p->depth--;
        return x;
    }
    cs_jnode **tail = &x->kid;
    for (;;) {
        char *key = NULL;
        if (obj) {
            ws(p);
            if (p->i >= p->n || p->s[p->i] != '"' || !(key = string(p))) {
                p->bad = true;
                return NULL;
            }
            ws(p);
            if (p->i >= p->n || p->s[p->i] != ':') {
                p->bad = true;
                return NULL;
            }
            p->i++;
        }
        cs_jnode *v = value(p);
        if (!v) return NULL;
        v->key = key;
        *tail = v;
        tail = &v->next;
        ws(p);
        if (p->i < p->n && p->s[p->i] == ',') {
            p->i++;
            continue;
        }
        if (p->i < p->n && p->s[p->i] == close) {
            p->i++;
            p->depth--;
            return x;
        }
        p->bad = true;
        return NULL;
    }
}

static bool word(P *p, const char *w) {
    size_t k = strlen(w);
    if (p->i + k > p->n || memcmp(p->s + p->i, w, k) != 0) return false;
    p->i += k;
    return true;
}

static cs_jnode *value(P *p) {
    ws(p);
    if (p->i >= p->n) {
        p->bad = true;
        return NULL;
    }
    char c = p->s[p->i];
    if (c == '{') return container(p, true);
    if (c == '[') return container(p, false);
    if (c == '"') {
        cs_jnode *x = node(p, CS_J_STR);
        if (x) x->str = string(p);
        return x && x->str ? x : NULL;
    }
    if (word(p, "true")) {
        cs_jnode *x = node(p, CS_J_BOOL);
        if (x) x->num = 1;
        return x;
    }
    if (word(p, "false")) return node(p, CS_J_BOOL);
    if (word(p, "null")) return node(p, CS_J_NULL);
    size_t b = p->i;
    if (p->i < p->n && p->s[p->i] == '-') p->i++;
    while (p->i < p->n && ((p->s[p->i] >= '0' && p->s[p->i] <= '9') || p->s[p->i] == '.' || p->s[p->i] == 'e' ||
                           p->s[p->i] == 'E' || p->s[p->i] == '+' || p->s[p->i] == '-'))
        p->i++;
    cs_jnode *x = node(p, CS_J_NUM);
    if (!x || !cs_parse_double(p->s + b, p->i - b, &x->num)) {
        p->bad = true;
        return NULL;
    }
    return x;
}

int cs_json_parse(cs_json *j, const char *text, size_t len) {
    P p = {text, 0, len, NULL, 0, false};
    cs_jnode *root = value(&p);
    ws(&p);
    if (!root || p.bad || p.i != p.n) {
        j->root = NULL;
        j->block = p.head;
        cs_json_free(j);
        return -1;
    }
    j->root = root;
    j->block = p.head;
    return 0;
}

void cs_json_free(cs_json *j) {
    block *b = j->block;
    while (b) {
        block *n = b->next;
        free(b);
        b = n;
    }
    j->block = NULL;
    j->root = NULL;
}

const cs_jnode *cs_json_get(const cs_jnode *obj, const char *key) {
    if (!obj || obj->type != CS_J_OBJ) return NULL;
    for (const cs_jnode *k = obj->kid; k; k = k->next)
        if (k->key && strcmp(k->key, key) == 0) return k;
    return NULL;
}

bool cs_json_str_of(const cs_jnode *obj, const char *key, const char **out) {
    const cs_jnode *v = cs_json_get(obj, key);
    if (!v || v->type != CS_J_STR) return false;
    *out = v->str;
    return true;
}

bool cs_json_num_of(const cs_jnode *obj, const char *key, double *out) {
    const cs_jnode *v = cs_json_get(obj, key);
    if (!v || v->type != CS_J_NUM) return false;
    *out = v->num;
    return true;
}

bool cs_json_bool_of(const cs_jnode *obj, const char *key, bool *out) {
    const cs_jnode *v = cs_json_get(obj, key);
    if (!v || v->type != CS_J_BOOL) return false;
    *out = v->num != 0;
    return true;
}
