/* Runs every test in tests/list.h; a test's name is given as an argument
 * to run only the tests whose name holds it. */
#include <stdio.h>
#include <string.h>

#include "t.h"

int t_failed_checks = 0;
const char *t_dir = "tests";

#define T(name) void name(void);
#include "list.h"
#undef T

typedef struct {
    const char *name;
    void (*fn)(void);
} entry;

static const entry all[] = {
#define T(name) {#name, name},
#include "list.h"
#undef T
};

int main(int argc, char **argv) {
    int run = 0, failed = 0;
    for (size_t i = 0; i < sizeof all / sizeof all[0]; i++) {
        if (argc > 1 && !strstr(all[i].name, argv[1])) continue;
        int before = t_failed_checks;
        all[i].fn();
        run++;
        if (t_failed_checks != before) {
            failed++;
            fprintf(stderr, "FAIL %s\n", all[i].name);
        }
    }
    printf("%d tests, %d failed\n", run, failed);
    return failed ? 1 : 0;
}
