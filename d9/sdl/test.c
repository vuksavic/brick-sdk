// Runs the shared cases and the checks they cannot express: ./test ../cases.txt
#include "d9.h"
#include <assert.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>

static unsigned bit(const char *name) {
    static const char *const names[] = {"U", "D", "L", "R", "Y", "X", "A", "B", "L1", "R1", "L2", "R2", "SEL", "ST"};
    for (int i = 0; i < 14; i++)
        if (!strcmp(name, names[i])) return 1u << i;
    return 0;
}

// Plays one input column. Returns 0 on a word it does not know.
static int play(d9 *s, char *input) {
    unsigned held = 0, now = 0;
    d9_step(s, held, now);
    for (char *w = strtok(input, " "); w; w = strtok(NULL, " ")) {
        if (isdigit((unsigned char)*w)) {
            d9_step(s, held, now += (unsigned)atoi(w));
            continue;
        }
        unsigned b = bit(w + (*w == '+' || *w == '-'));
        if (!b) return 0;
        if (*w != '-') d9_step(s, held |= b, now += 16);
        if (*w != '+') d9_step(s, held &= ~b, now += 16);
    }
    return 1;
}

static int run_cases(const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) { perror(path); return 1; }
    char line[256];
    int n = 0, cases = 0, failed = 0;
    while (fgets(line, sizeof line, f)) {
        n++;
        if (*line == '#' || *line == '\n') continue;
        char mode[8], input[128], *want = strstr(line, "| \""), *end = strrchr(line, '"');
        d9 s;
        d9_init(&s);
        int ok = want && end >= want + 3 && sscanf(line, "%7s | %127[^|]", mode, input) == 2;
        s.multi = ok && !strcmp(mode, "multi");
        if (!ok || (!s.multi && strcmp(mode, "chord")) || !play(&s, input)) {
            printf("line %d: cannot parse: %s", n, line);
            fclose(f);
            return 1;
        }
        cases++;
        want += 3;
        *end = 0;
        for (char *nl; (nl = strstr(want, "\\n"));) { // \n is a new line
            *nl = '\n';
            memmove(nl + 1, nl + 2, strlen(nl + 2) + 1);
        }
        if (strcmp(s.text, want)) {
            printf("line %d: got \"%s\" want \"%s\"\n", n, s.text, want);
            failed++;
        }
    }
    fclose(f);
    printf("%d cases, %d failed\n", cases, failed);
    return failed || !cases;
}

int main(int argc, char **argv) {
    if (run_cases(argc > 1 ? argv[1] : "../cases.txt")) return 1;

    d9 s; // a button still held from launching the app must not type
    d9_init(&s);
    d9_step(&s, D9_A, 0);
    assert(s.len == 0);
    d9_step(&s, 0, 16);
    d9_step(&s, D9_A, 32);
    assert(!strcmp(s.text, "l"));
    d9_init(&s); // and must not start deleting
    strcpy(s.text, "jj");
    s.len = s.cursor = 2;
    d9_step(&s, D9_L1, 0);
    d9_step(&s, D9_L1, 1000);
    assert(s.len == 2);

    d9_init(&s); // D-pad and button in the same step: the letter comes from the new aim
    d9_step(&s, 0, 0);
    d9_step(&s, D9_U | D9_Y, 16);
    assert(!strcmp(s.text, "a"));

    d9_init(&s); // full text ignores more letters, and backspace still works
    d9_step(&s, 0, 0);
    for (unsigned i = 0; i < 600; i++) {
        d9_step(&s, D9_Y, 32 * i + 16);
        d9_step(&s, 0, 32 * i + 32);
    }
    assert(s.len == 512 && strlen(s.text) == 512);
    s.multi = 1; // a letter that did not fit must not become pending, or cycling would replace the last one
    d9_step(&s, D9_U, 29000);
    d9_step(&s, D9_U | D9_A, 29016);
    d9_step(&s, D9_U, 29032);
    d9_step(&s, D9_U | D9_A, 29048);
    assert(s.len == 512 && s.text[511] == 'j');
    d9_step(&s, D9_L1, 30000);
    assert(s.len == 511);

    char out[4][D9_COLS + 1]; // four lines with the cursor in them: 511 = 11 lines of 46, then 5
    int row, col;
    assert(d9_view(&s, 4, out, &row, &col) == 4 && row == 3 && col == 5 && !strcmp(out[3], "jjjjj"));
    s.cursor = 9 * 46;
    assert(d9_view(&s, 4, out, &row, &col) == 4 && row == 2 && col == 0);
    s.cursor = 7 * 46 + 10;
    assert(d9_view(&s, 4, out, &row, &col) == 4 && row == 2 && col == 10);
    s.cursor = 46;
    assert(d9_view(&s, 4, out, &row, &col) == 4 && row == 1 && col == 0);
    s.cursor = 0;
    assert(d9_view(&s, 4, out, &row, &col) == 4 && row == 0 && col == 0 && strlen(out[3]) == 46);
    d9_init(&s);
    assert(d9_view(&s, 4, out, &row, &col) == 1 && row == 0 && col == 0 && !*out[0]);
    memset(s.text, 'j', 46);
    s.len = s.cursor = 46;
    assert(d9_view(&s, 4, out, &row, &col) == 1 && row == 0 && col == 46);
    d9_init(&s);
    strcpy(s.text, "j\n");
    s.len = s.cursor = 2;
    assert(d9_view(&s, 4, out, &row, &col) == 2 && row == 1 && col == 0 && !strcmp(out[0], "j") && !*out[1]);

    d9_init(&s); // lines wrap after a space, and the cursor moves by those lines
    memset(s.text, 'a', 40);
    strcpy(s.text + 40, " bbbbbbbbbb");
    s.len = 51;
    s.cursor = 45;
    assert(d9_view(&s, 4, out, &row, &col) == 2 && row == 1 && col == 4 && strlen(out[0]) == 41 && strlen(out[1]) == 10);
    s.cursor = 51;
    d9_step(&s, 0, 0);
    d9_step(&s, D9_ST | D9_U, 16);
    assert(s.cursor == 10);
    d9_step(&s, 0, 32);
    s.cursor = 30;
    d9_step(&s, D9_ST | D9_D, 48);
    assert(s.cursor == 51);
    return 0;
}
