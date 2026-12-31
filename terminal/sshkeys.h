// The SSH keys on the Brick, and new ones from the SD card. Keys are looked at with ssh-keygen, which is in PATH.
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

enum { KEY_FILE_MAX = 64 * 1024 };

typedef struct {
    char name[128];
    char info[96];  // "ED25519 SHA256:…"
    int passphrase; // it has one
} ssh_key;

// Runs a program without a shell, so file names can't do harm. Returns its exit code, and the start of its output.
static int key_run(char *const argv[], char *out, size_t size) {
    int fds[2], status = -1;
    size_t n = 0;
    ssize_t got;
    char rest[256];
    *out = 0;
    if (pipe(fds)) return -1;
    pid_t pid = fork();
    if (!pid) {
        int null = open("/dev/null", O_RDWR);
        dup2(null, 0), dup2(fds[1], 1), dup2(fds[1], 2);
        close(fds[0]), close(fds[1]);
        setsid(); // no terminal to ask for a passphrase on
        execvp(argv[0], argv);
        _exit(127);
    }
    close(fds[1]);
    while (pid > 0 && (got = n < size - 1 ? read(fds[0], out + n, size - 1 - n) : read(fds[0], rest, sizeof rest)) > 0)
        if (n < size - 1) n += (size_t)got;
    out[n] = 0;
    close(fds[0]);
    if (pid < 0 || waitpid(pid, &status, 0) != pid) return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

// 0 without a passphrase, 1 with one, -1 when ssh can't use the file. The file has to be private already.
static int key_state(const char *path) {
    char out[4096];
    if (!key_run((char *[]){"ssh-keygen", "-y", "-P", "", "-f", (char *)path, NULL}, out, sizeof out)) return 0;
    return strstr(out, "incorrect passphrase") ? 1 : -1;
}

// Reads a small file whole. Returns its length, or -1. Does not follow links.
static ssize_t key_read(const char *path, char *buf) {
    struct stat s;
    ssize_t n = -1, got = 1;
    int f = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (f < 0) return -1;
    if (!fstat(f, &s) && S_ISREG(s.st_mode) && s.st_size < KEY_FILE_MAX)
        for (n = 0; n < KEY_FILE_MAX && (got = read(f, buf + n, (size_t)(KEY_FILE_MAX - n))) > 0;) n += got;
    close(f);
    if (got < 0 || n >= KEY_FILE_MAX) return -1;
    if (n >= 0) buf[n] = 0;
    return n;
}

static int key_private(const char *text) {
    const char *end = strchr(text, '\n'), *mark = strstr(text, "PRIVATE KEY-----");
    return !strncmp(text, "-----BEGIN ", 11) && mark && end && mark < end;
}

// Moves a private key from one folder into another. Returns NULL, or why not. The original goes last, and nothing is
// ever overwritten.
static const char *key_move(const char *from, const char *name, const char *to) {
    static const char *const TAKEN[] = {"config", "known_hosts", "authorized_keys", "environment", "rc"};
    static char text[KEY_FILE_MAX + 1], back[KEY_FILE_MAX + 1], problem[160];
    char source[512], part[512], target[512];
    size_t length = strlen(name);
    int plain = length > 0 && length < 100 && *name != '.' && *name != '-';
    for (const char *c = name; *c; c++) plain = plain && (isalnum((unsigned char)*c) || strchr("._-", *c));
    if (!plain) return "Rename it first, with letters, digits, dots, _ or -";
    for (size_t i = 0; i < sizeof TAKEN / sizeof *TAKEN; i++)
        if (!strcasecmp(name, TAKEN[i])) return "Rename it first, ssh uses this name itself";
    snprintf(source, sizeof source, "%s/%s", from, name);
    snprintf(part, sizeof part, "%s/.%s.new", to, name);
    snprintf(target, sizeof target, "%s/%s", to, name);

    ssize_t n = key_read(source, text);
    if (n < 0) return "Can't read the file, or it is too large for a key";
    if (!strncmp(text, "PuTTY-User-Key-File", 19)) return "A PuTTY key. Convert it with puttygen on a computer";
    if (!strncmp(text, "ssh-", 4) || !strncmp(text, "ecdsa-", 6) || !strncmp(text, "sk-", 3))
        return "This is a public key, not a private one";
    if (!key_private(text)) return "Not an SSH key";

    if (mkdir(to, 0700) && errno != EEXIST) goto cant;
    unlink(part); // left by a move that was cut off
    int f = open(part, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (f < 0) goto cant;
    int good = write(f, text, (size_t)n) == n && !fsync(f);
    int why = errno;
    good = !close(f) && good;
    if (!good || key_read(part, back) != n || memcmp(text, back, (size_t)n)) {
        unlink(part);
        errno = good ? EIO : why;
        goto cant;
    }
    if (key_state(part) < 0) {
        unlink(part);
        return "This key is damaged";
    }
    int linked = !link(part, target); // unlike rename, this fails when the name is taken
    why = errno;
    unlink(part);
    if (!linked && why == EEXIST) return "The Brick has a key with this name already";
    errno = why;
    if (!linked) goto cant;
    int folder = open(to, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (folder >= 0) fsync(folder), close(folder);
    if (unlink(source)) return "Copied, but the file is still on the card. Delete it there";
    return NULL;
cant:
    snprintf(problem, sizeof problem, "Can't write to the key folder: %s", strerror(errno));
    return problem;
}

static int key_order(const void *a, const void *b) { return strcmp(((const ssh_key *)a)->name, ((const ssh_key *)b)->name); }

static int key_files(const char *dir, ssh_key *list, int max, int only_private) {
    static char text[KEY_FILE_MAX + 1];
    DIR *d = opendir(dir);
    int n = 0;
    for (struct dirent *e; d && n < max && (e = readdir(d));) {
        char path[512];
        struct stat s;
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        if (*e->d_name == '.' || strlen(e->d_name) >= sizeof list->name || lstat(path, &s) || !S_ISREG(s.st_mode)) continue;
        if (only_private && (key_read(path, text) < 0 || !key_private(text))) continue;
        list[n] = (ssh_key){0};
        strcpy(list[n++].name, e->d_name);
    }
    if (d) closedir(d);
    qsort(list, (size_t)n, sizeof *list, key_order);
    return n;
}

// The files in the card's folder.
static int key_waiting(const char *dir, ssh_key *list, int max) { return key_files(dir, list, max, 0); }

// The private keys in a folder, with what ssh-keygen says about them.
static int key_list(const char *dir, ssh_key *list, int max) {
    int n = key_files(dir, list, max, 1);
    for (int i = 0; i < n; i++) {
        char path[512], out[1024], print[96] = "";
        snprintf(path, sizeof path, "%s/%s", dir, list[i].name);
        list[i].passphrase = key_state(path) == 1;
        // "256 SHA256:… comment (ED25519)". Old PEM files with a passphrase don't tell.
        char *type = key_run((char *[]){"ssh-keygen", "-lf", path, NULL}, out, sizeof out) ? NULL : strrchr(out, '(');
        if (type && sscanf(out, "%*d %95s", print) == 1) {
            type[strcspn(type, ")")] = 0;
            snprintf(list[i].info, sizeof list[i].info, "%.20s %.70s", type + 1, print);
        }
    }
    return n;
}
