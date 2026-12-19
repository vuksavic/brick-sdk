// Notes: plain .txt files in the current folder. No drawing, no SDL.
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define NOTE_NAME 256
#define NOTE_TITLE 46              // characters that fit on a line
#define NOTE_TEMP ".saving.tmp"    // a leading dot, so it is never listed

typedef struct {
    char file[NOTE_NAME], title[NOTE_TITLE + 1];
    time_t when; // last change
} note;

// The first line with something on it, cut to fit.
static void note_title(const char *file, char title[NOTE_TITLE + 1]) {
    char line[256] = "";
    const char *at = line;
    FILE *f = fopen(file, "r");
    while (f && !*at && fgets(line, sizeof line, f)) at = line + strspn(line, " \t\r\n");
    if (f) fclose(f);
    size_t n = strcspn(at, "\r\n");
    if (n > NOTE_TITLE)
        for (n = NOTE_TITLE; n && (at[n] & 0xc0) == 0x80;) n--; // not in the middle of a UTF-8 character
    memcpy(title, at, n);
    title[n] = 0;
    if (!n) strcpy(title, "(blank)");
}

static int note_newer(const void *a, const void *b) {
    const note *x = a, *y = b;
    return x->when != y->when ? (x->when < y->when ? 1 : -1) : strcmp(y->file, x->file);
}

// Replaces *list with the folder's notes, newest first. Returns how many, or -1 (see errno).
static int notes_list(note **list) {
    DIR *d = opendir(".");
    if (!d) return -1;
    int n = 0;
    for (struct dirent *e; (e = readdir(d));) {
        const char *dot = strrchr(e->d_name, '.');
        struct stat st;
        if (*e->d_name == '.' || !dot || strcasecmp(dot, ".txt")) continue;
        if (stat(e->d_name, &st) || !S_ISREG(st.st_mode)) continue;
        note *more = realloc(*list, (size_t)(n + 1) * sizeof **list);
        if (!more) break;
        *list = more;
        note *at = more + n++;
        snprintf(at->file, sizeof at->file, "%s", e->d_name);
        note_title(at->file, at->title);
        at->when = st.st_mtime;
    }
    closedir(d);
    if (n) qsort(*list, (size_t)n, sizeof **list, note_newer);
    return n;
}

// Reads a note of up to `max` characters into buf[max + 1]. Returns its length, or -1 when it cannot be
// read, or when saving it from here would lose something: it is longer, or has characters D9 cannot type.
static int note_load(const char *file, char *buf, int max) {
    FILE *f = fopen(file, "r");
    if (!f) return -1;
    int n = 0, c;
    while ((c = fgetc(f)) != EOF) {
        if (c == '\r') continue; // Windows line ends
        if (n == max || (c != '\n' && (c < ' ' || c > '~'))) break;
        buf[n++] = (char)c;
    }
    int ok = c == EOF && !ferror(f);
    fclose(f);
    buf[n] = 0;
    return ok ? n : -1;
}

// Writes a note, or removes it when the text is empty. Returns 0 when that fails (see errno); the old
// note is then still there.
static int note_save(const char *file, const char *text) {
    if (!*text) return !remove(file) || errno == ENOENT;
    FILE *f = fopen(NOTE_TEMP, "w");
    if (!f) return 0;
    int ok = fputs(text, f) >= 0 && !fflush(f) && !fsync(fileno(f));
    ok = !fclose(f) && ok && !rename(NOTE_TEMP, file);
    if (!ok) {
        int why = errno;
        remove(NOTE_TEMP);
        errno = why;
        return 0;
    }
    int dir = open(".", O_RDONLY); // the rename must survive a power cut too
    if (dir >= 0) {
        fsync(dir);
        close(dir);
    }
    return 1;
}

// A file name for a note made at `when`, not in use yet.
static void note_name(char name[NOTE_NAME], time_t when) {
    do strftime(name, NOTE_NAME, "%Y-%m-%d %H.%M.%S.txt", localtime(&when)), when++;
    while (!access(name, F_OK));
}
