#include "ini.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int add(cs_ini *ini, const char *kind, size_t kn, const char *name, size_t nn, const char *key, size_t keyn,
               const char *value, size_t vn, int line) {
    cs_ini_entry *e = cs_grow(&ini->e, &ini->n, &ini->cap, sizeof *e);
    if (!e) return -1;
    e->kind = cs_strndup(kind, kn);
    e->name = cs_strndup(name, nn);
    e->key = cs_strndup(key, keyn);
    e->value = cs_strndup(value, vn);
    e->line = line;
    return (e->kind && e->name && e->key && e->value) ? 0 : -1;
}

/* the text before a comment: `;` or `#` at the start or after a space */
static size_t uncomment(const char *s, size_t n) {
    for (size_t i = 0; i < n; i++)
        if ((s[i] == ';' || s[i] == '#') && (i == 0 || s[i - 1] == ' ' || s[i - 1] == '\t')) return i;
    return n;
}

int cs_ini_parse(cs_ini *ini, const char *text, size_t len, const char *path, cs_diag *d) {
    memset(ini, 0, sizeof *ini);
    ini->path = cs_strdup(path ? path : "(text)");
    const char *where = ini->path;
    const char *kind = "", *name = "";
    size_t kn = 0, nn = 0;
    size_t at = 0;
    const char *raw;
    size_t rn;
    int line = 0;
    while (cs_next_line(text, len, &at, &raw, &rn)) {
        line++;
        size_t n = uncomment(raw, rn);
        const char *l = cs_trim(raw, &n);
        if (n == 0) continue;
        if (l[0] == '[') {
            if (l[n - 1] != ']') goto bad_header;
            size_t hn = n - 2;
            const char *h = cs_trim(l + 1, &hn);
            if (hn == 0) goto bad_header;
            size_t sp = 0;
            while (sp < hn && h[sp] != ' ' && h[sp] != '\t') sp++;
            kind = h;
            kn = sp;
            name = h + sp;
            nn = hn - sp;
            name = cs_trim(name, &nn);
            if (add(ini, kind, kn, name, nn, "", 0, "", 0, line) != 0) goto oom;
            continue;
        }
        size_t eq = 0;
        while (eq < n && l[eq] != '=') eq++;
        if (eq == n) {
            cs_diag_set(d, where, line, "a line that is neither [section] nor key = value");
            cs_ini_free(ini);
            return -1;
        }
        if (kn == 0) {
            cs_diag_set(d, where, line, "key = value before any [section]");
            cs_ini_free(ini);
            return -1;
        }
        size_t keyn = eq, vn = n - eq - 1;
        const char *key = cs_trim(l, &keyn);
        const char *value = cs_trim(l + eq + 1, &vn);
        if (keyn == 0) {
            cs_diag_set(d, where, line, "a line with no key before =");
            cs_ini_free(ini);
            return -1;
        }
        if (add(ini, kind, kn, name, nn, key, keyn, value, vn, line) != 0) goto oom;
    }
    return 0;
bad_header:
    cs_diag_set(d, where, line, "a section header is [kind name]");
    cs_ini_free(ini);
    return -1;
oom:
    cs_diag_set(d, where, line, "out of memory");
    cs_ini_free(ini);
    return -1;
}

int cs_ini_load(cs_ini *ini, const char *path, cs_diag *d) {
    size_t len;
    char *text = cs_read_file(path, &len);
    if (!text) {
        memset(ini, 0, sizeof *ini);
        cs_diag_set(d, path, 0, "can't be read");
        return -1;
    }
    int r = cs_ini_parse(ini, text, len, path, d);
    free(text);
    return r;
}

void cs_ini_free(cs_ini *ini) {
    for (size_t i = 0; i < ini->n; i++) {
        free(ini->e[i].kind);
        free(ini->e[i].name);
        free(ini->e[i].key);
        free(ini->e[i].value);
    }
    free(ini->e);
    free(ini->path);
    memset(ini, 0, sizeof *ini);
}

void cs_path_near(const char *base, const char *rel, char *out, size_t cap) {
    bool absolute = rel[0] == '/' || rel[0] == '\\' || (rel[0] && rel[1] == ':');
    const char *slash = base ? strrchr(base, '/') : NULL;
    const char *bslash = base ? strrchr(base, '\\') : NULL;
    if (bslash && (!slash || bslash > slash)) slash = bslash;
    if (absolute || !slash) {
        snprintf(out, cap, "%s", rel);
        return;
    }
    snprintf(out, cap, "%.*s/%s", (int)(slash - base), base, rel);
}
