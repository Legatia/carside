#include "store.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

cs_value cs_num(double v) {
    cs_value x = {CS_NUM, v, {0}};
    return x;
}

cs_value cs_bool(bool v) {
    cs_value x = {CS_BOOL, v ? 1 : 0, {0}};
    return x;
}

cs_value cs_str(const char *s) {
    cs_value x = {CS_STR, 0, {0}};
    snprintf(x.str, sizeof x.str, "%s", s);
    return x;
}

bool cs_value_eq(const cs_value *a, const cs_value *b) {
    if (a->type != b->type) return false;
    switch (a->type) {
    case CS_NONE: return true;
    case CS_NUM: return a->num == b->num;
    case CS_BOOL: return (a->num != 0) == (b->num != 0);
    case CS_STR: return strcmp(a->str, b->str) == 0;
    }
    return false;
}

static void number_text(double v, char *out, size_t cap) {
    cs_buf b = {0};
    cs_buf_number(&b, round(v * 100) / 100); /* two places are enough to read */
    snprintf(out, cap, "%s", cs_buf_str(&b));
    cs_buf_free(&b);
}

void cs_value_text(const cs_value *v, char *out, size_t cap) {
    switch (v->type) {
    case CS_NONE: snprintf(out, cap, "(none)"); break;
    case CS_NUM: number_text(v->num, out, cap); break;
    case CS_BOOL: snprintf(out, cap, "%s", v->num != 0 ? "true" : "false"); break;
    case CS_STR: snprintf(out, cap, "%s", v->str); break;
    }
}

static void json_string(cs_buf *b, const char *s) {
    cs_buf_puts(b, "\"");
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') cs_buf_printf(b, "\\%c", c);
        else if (c < 0x20) cs_buf_printf(b, "\\u%04x", c);
        else cs_buf_add(b, (const char *)&c, 1);
    }
    cs_buf_puts(b, "\"");
}

void cs_value_json(cs_buf *b, const cs_value *v) {
    switch (v->type) {
    case CS_NONE: cs_buf_puts(b, "null"); break;
    case CS_NUM: cs_buf_number(b, v->num); break;
    case CS_BOOL: cs_buf_puts(b, v->num != 0 ? "true" : "false"); break;
    case CS_STR: json_string(b, v->str); break;
    }
}

bool cs_value_parse(const char *s, size_t n, cs_type type, cs_value *out) {
    s = cs_trim(s, &n);
    double d;
    bool is_num = cs_parse_double(s, n, &d);
    bool is_true = cs_eq(s, n, "true"), is_false = cs_eq(s, n, "false");
    switch (type) {
    case CS_NUM:
        if (!is_num) return false;
        *out = cs_num(d);
        return true;
    case CS_BOOL:
        if (!is_true && !is_false) return false;
        *out = cs_bool(is_true);
        return true;
    case CS_STR:
        if (n == 0 || n >= CS_STR_MAX) return false;
        *out = cs_str("");
        memcpy(out->str, s, n);
        out->str[n] = 0;
        return true;
    case CS_NONE:
        if (is_num) *out = cs_num(d);
        else if (is_true || is_false) *out = cs_bool(is_true);
        else return cs_value_parse(s, n, CS_STR, out);
        return true;
    }
    return false;
}

const char *cs_type_name(cs_type t) {
    switch (t) {
    case CS_NUM: return "number";
    case CS_BOOL: return "boolean";
    case CS_STR: return "string";
    default: return "none";
    }
}

void cs_store_free(cs_store *st) {
    for (size_t i = 0; i < st->n; i++) {
        free(st->sigs[i].name);
        free(st->sigs[i].unit);
    }
    free(st->sigs);
    memset(st, 0, sizeof *st);
}

int cs_store_find(const cs_store *st, const char *name) {
    for (size_t i = 0; i < st->n; i++)
        if (strcmp(st->sigs[i].name, name) == 0) return (int)i;
    return -1;
}

int cs_store_add(cs_store *st, const char *name, cs_type type, const char *unit) {
    int i = cs_store_find(st, name);
    if (i >= 0) return i;
    cs_sig *s = cs_grow(&st->sigs, &st->n, &st->cap, sizeof *s);
    if (!s) return -1;
    s->name = cs_strdup(name);
    s->unit = cs_strdup(unit ? unit : "");
    s->type = type;
    if (!s->name || !s->unit) return -1;
    return (int)(st->n - 1);
}

bool cs_store_set(cs_store *st, int i, cs_value v, double now) {
    if (i < 0 || (size_t)i >= st->n) return false;
    cs_sig *s = &st->sigs[i];
    if (v.type != s->type) return false;
    s->seen_at = now;
    if (s->has && cs_value_eq(&s->v, &v)) return false;
    s->v = v;
    s->has = true;
    s->changed_at = now;
    s->changes++;
    st->version++;
    return true;
}

const cs_value *cs_store_get(const cs_store *st, const char *name) {
    int i = cs_store_find(st, name);
    if (i < 0 || !st->sigs[i].has) return NULL;
    return &st->sigs[i].v;
}
