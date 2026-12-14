#include "cond.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "vss.h"

typedef struct {
    const char *s;
    size_t i, n;
    cs_cond *c;
    const cs_store *st;
    char *why;
    size_t why_cap;
    bool failed;
} P;

static void fail(P *p, const char *fmt, const char *arg) {
    if (p->failed) return;
    p->failed = true;
    snprintf(p->why, p->why_cap, fmt, arg);
}

static void ws(P *p) {
    while (p->i < p->n && isspace((unsigned char)p->s[p->i])) p->i++;
}

/* a word: letters, digits, `.`, `_`, `-`, `+` (a number's sign) */
static bool word_char(char c) { return isalnum((unsigned char)c) || c == '.' || c == '_' || c == '-' || c == '+'; }

static bool token(P *p, const char **t, size_t *tn) {
    ws(p);
    size_t b = p->i;
    if (p->i < p->n && p->s[p->i] == '"') {
        p->i++;
        while (p->i < p->n && p->s[p->i] != '"') p->i++;
        if (p->i >= p->n) return false;
        *t = p->s + b + 1;
        *tn = p->i - b - 1;
        p->i++;
        return true;
    }
    while (p->i < p->n && word_char(p->s[p->i])) p->i++;
    *t = p->s + b;
    *tn = p->i - b;
    return *tn > 0;
}

static bool keyword(P *p, const char *kw) {
    ws(p);
    size_t k = strlen(kw);
    if (p->i + k > p->n || strncmp(p->s + p->i, kw, k) != 0) return false;
    if (p->i + k < p->n && word_char(p->s[p->i + k])) return false;
    p->i += k;
    return true;
}

static int node(P *p) {
    if (p->c->count >= CS_COND_MAX) {
        fail(p, "a condition has at most %s parts", "32");
        return -1;
    }
    return p->c->count++;
}

static int expr(P *p);

static bool op_of(P *p, cs_op *op) {
    ws(p);
    const char *s = p->s + p->i;
    size_t left = p->n - p->i;
    struct { const char *t; cs_op op; } ops[] = {
        {"==", CS_OP_EQ}, {"!=", CS_OP_NE}, {"<=", CS_OP_LE}, {">=", CS_OP_GE}, {"<", CS_OP_LT}, {">", CS_OP_GT},
    };
    for (size_t k = 0; k < sizeof ops / sizeof ops[0]; k++) {
        size_t l = strlen(ops[k].t);
        if (left >= l && strncmp(s, ops[k].t, l) == 0) {
            p->i += l;
            *op = ops[k].op;
            return true;
        }
    }
    return false;
}

static int comparison(P *p) {
    const char *name;
    size_t nn;
    if (!token(p, &name, &nn)) {
        fail(p, "expected a signal's name%s", "");
        return -1;
    }
    char sname[160];
    if (nn >= sizeof sname) {
        fail(p, "a name too long%s", "");
        return -1;
    }
    memcpy(sname, name, nn);
    sname[nn] = 0;
    int sig = cs_store_find(p->st, sname);
    if (sig < 0) {
        fail(p, "no signal %s on this car", sname);
        return -1;
    }
    cs_op op;
    if (!op_of(p, &op)) {
        fail(p, "expected ==, !=, <, <=, > or >= after %s", sname);
        return -1;
    }
    const char *val;
    size_t vn;
    if (!token(p, &val, &vn)) {
        fail(p, "expected a value after the comparison of %s", sname);
        return -1;
    }
    cs_type type = p->st->sigs[sig].type;
    cs_value v;
    char word[CS_STR_MAX];
    snprintf(word, sizeof word, "%.*s", (int)(vn < sizeof word ? vn : sizeof word - 1), val);
    if (!cs_value_parse(val, vn, type, &v) && !cs_vss_alias(sname, word, &v)) {
        char msg[320];
        snprintf(msg, sizeof msg, "%s is a %s, and %s is not one", sname, cs_type_name(type), word);
        fail(p, "%s", msg);
        return -1;
    }
    if (type != CS_NUM && op != CS_OP_EQ && op != CS_OP_NE) {
        fail(p, "%s is compared only with == or !=", sname);
        return -1;
    }
    int k = node(p);
    if (k < 0) return -1;
    cs_node *x = &p->c->n[k];
    x->kind = CS_N_CMP;
    x->sig = sig;
    x->op = op;
    x->v = v;
    return k;
}

static int unary(P *p) {
    if (keyword(p, "not")) {
        int a = unary(p);
        if (a < 0) return -1;
        int k = node(p);
        if (k < 0) return -1;
        p->c->n[k].kind = CS_N_NOT;
        p->c->n[k].a = a;
        return k;
    }
    ws(p);
    if (p->i < p->n && p->s[p->i] == '(') {
        p->i++;
        int a = expr(p);
        if (a < 0) return -1;
        ws(p);
        if (p->i >= p->n || p->s[p->i] != ')') {
            fail(p, "a ( without its )%s", "");
            return -1;
        }
        p->i++;
        return a;
    }
    return comparison(p);
}

static int binary(P *p, const char *kw, cs_node_kind kind, int (*sub)(P *)) {
    int a = sub(p);
    if (a < 0) return -1;
    while (keyword(p, kw)) {
        int b = sub(p);
        if (b < 0) return -1;
        int k = node(p);
        if (k < 0) return -1;
        p->c->n[k].kind = kind;
        p->c->n[k].a = a;
        p->c->n[k].b = b;
        a = k;
    }
    return a;
}

static int conjunction(P *p) { return binary(p, "and", CS_N_AND, unary); }
static int expr(P *p) { return binary(p, "or", CS_N_OR, conjunction); }

bool cs_duration(const char *s, size_t n, double *out) {
    s = cs_trim(s, &n);
    if (n == 0) return false;
    /* a plain number is seconds */
    double v;
    if (cs_parse_double(s, n, &v)) {
        if (v < 0) return false;
        *out = v;
        return true;
    }
    /* parts of a number and a unit: 30s, 10m, 2h, 1d, 2h10m */
    double total = 0;
    size_t i = 0;
    while (i < n) {
        size_t b = i;
        while (i < n && ((s[i] >= '0' && s[i] <= '9') || s[i] == '.')) i++;
        if (i == b || i == n) return false;
        double part;
        if (!cs_parse_double(s + b, i - b, &part)) return false;
        switch (s[i]) {
        case 's': total += part; break;
        case 'm': total += part * 60; break;
        case 'h': total += part * 3600; break;
        case 'd': total += part * 86400; break;
        default: return false;
        }
        i++;
    }
    *out = total;
    return true;
}

int cs_cond_parse(cs_cond *c, const char *text, const cs_store *st, char *why, size_t why_cap) {
    memset(c, 0, sizeof *c);
    P p = {text, 0, strlen(text), c, st, why, why_cap, false};
    int root = expr(&p);
    if (root < 0) return -1;
    if (keyword(&p, "for")) {
        const char *d;
        size_t dn;
        if (!token(&p, &d, &dn) || !cs_duration(d, dn, &c->hold_s)) {
            fail(&p, "for DURATION: 30s, 10m, 2h%s", "");
            return -1;
        }
    }
    ws(&p);
    if (p.i != p.n) {
        fail(&p, "unexpected text: %s", text + p.i);
        return -1;
    }
    c->root = root;
    return 0;
}

static bool eval(const cs_cond *c, int k, const cs_store *st) {
    const cs_node *x = &c->n[k];
    switch (x->kind) {
    case CS_N_AND: return eval(c, x->a, st) && eval(c, x->b, st);
    case CS_N_OR: return eval(c, x->a, st) || eval(c, x->b, st);
    case CS_N_NOT: return !eval(c, x->a, st);
    case CS_N_CMP: break;
    }
    const cs_sig *s = &st->sigs[x->sig];
    if (!s->has) return false;
    if (s->type != CS_NUM) {
        bool eq = cs_value_eq(&s->v, &x->v);
        return x->op == CS_OP_EQ ? eq : !eq;
    }
    double a = s->v.num, b = x->v.num;
    switch (x->op) {
    case CS_OP_EQ: return a == b;
    case CS_OP_NE: return a != b;
    case CS_OP_LT: return a < b;
    case CS_OP_LE: return a <= b;
    case CS_OP_GT: return a > b;
    case CS_OP_GE: return a >= b;
    }
    return false;
}

bool cs_cond_eval(const cs_cond *c, const cs_store *st) { return c->count > 0 && eval(c, c->root, st); }

bool cs_cond_uses(const cs_cond *c, int sig) {
    for (int k = 0; k < c->count; k++)
        if (c->n[k].kind == CS_N_CMP && c->n[k].sig == sig) return true;
    return false;
}
