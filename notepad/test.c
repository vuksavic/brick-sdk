// Checks the note files in a new temporary folder: make test
#include "notes.h"
#include <assert.h>
#include <sys/time.h>

static void put(const char *file, const char *text, int size) {
    FILE *f = fopen(file, "w");
    assert(f && fwrite(text, 1, (size_t)size, f) == (size_t)size && !fclose(f));
}

static void age(const char *file, time_t when) {
    struct timeval t[2] = {{.tv_sec = when}, {.tv_sec = when}};
    assert(!utimes(file, t));
}

int main(void) {
    char dir[] = "/tmp/notes-XXXXXX", buf[17], name[NOTE_NAME];
    assert(mkdtemp(dir) && !chdir(dir));
    note *list = NULL;
    assert(notes_list(&list) == 0);

    // what was saved comes back, and saving again replaces it
    assert(note_save("a.txt", "one\ntwo") && note_load("a.txt", buf, 16) == 7 && !strcmp(buf, "one\ntwo"));
    assert(note_save("a.txt", "x") && note_load("a.txt", buf, 16) == 1 && !strcmp(buf, "x"));

    // an empty note is not kept, whether or not it was there
    assert(note_save("a.txt", "") && access("a.txt", F_OK) && note_save("a.txt", ""));

    // a save that fails leaves the old note alone and says why
    put("b.txt", "old", 3);
    assert(!mkdir(NOTE_TEMP, 0700) && !note_save("b.txt", "new") && errno == EISDIR);
    assert(note_load("b.txt", buf, 16) == 3 && !strcmp(buf, "old") && !rmdir(NOTE_TEMP));

    // only text that D9 can type may be edited, or saving would lose the rest
    put("b.txt", "0123456789abcdef", 16);
    assert(note_load("b.txt", buf, 16) == 16);
    put("b.txt", "0123456789abcdefg", 17);
    assert(note_load("b.txt", buf, 16) == -1);
    put("b.txt", "caf\xc3\xa9", 5);
    assert(note_load("b.txt", buf, 16) == -1);
    put("b.txt", "a\0b", 3);
    assert(note_load("b.txt", buf, 16) == -1);
    put("b.txt", "a\tb", 3);
    assert(note_load("b.txt", buf, 16) == -1);
    put("b.txt", "a\r\nb\r\n", 6); // from Windows
    assert(note_load("b.txt", buf, 16) == 4 && !strcmp(buf, "a\nb\n"));
    assert(note_load("missing.txt", buf, 16) == -1);

    // newest first, titled by the first line with something on it; other files are not notes
    put("b.txt", "\n  \n  second\nline", 17);
    age("b.txt", 1000);
    put("c.TXT", "first", 5);
    age("c.TXT", 2000);
    put("d.txt", " \n", 2);
    age("d.txt", 500);
    put("e.txt", "0123456789012345678901234567890123456789012345678\xc3\xa9z", 52);
    age("e.txt", 400);
    put("picture.png", "x", 1);
    put("._c.txt", "x", 1);
    assert(!mkdir("folder.txt", 0700));
    assert(notes_list(&list) == 4);
    assert(!strcmp(list[0].file, "c.TXT") && !strcmp(list[0].title, "first"));
    assert(!strcmp(list[1].file, "b.txt") && !strcmp(list[1].title, "second"));
    assert(!strcmp(list[2].file, "d.txt") && !strcmp(list[2].title, "(blank)"));
    assert(!strcmp(list[3].title, "0123456789012345678901234567890123456789012345")); // 46 characters fit

    put("e.txt", "012345678901234567890123456789012345678901234\xc3\xa9", 47); // the 46th would cut a letter in half
    assert(notes_list(&list) == 4);
    for (int i = 0; i < 4; i++)
        if (!strcmp(list[i].file, "e.txt")) assert(!strcmp(list[i].title, "012345678901234567890123456789012345678901234"));

    // two new notes in the same second get different names
    note_name(name, 0);
    assert(strlen(name) == strlen("1970-01-01 00.00.00.txt"));
    put(name, "x", 1);
    char other[NOTE_NAME];
    note_name(other, 0);
    assert(strcmp(name, other));

    free(list);
    char clean[64];
    snprintf(clean, sizeof clean, "rm -r %s", dir);
    assert(!system(clean));
    printf("notes ok\n");
    return 0;
}
