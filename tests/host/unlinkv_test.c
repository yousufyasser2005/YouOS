/* Host test for include/kernel/unlinkv.h: the argument format of SYS_UNLINKV. */
#include <stdio.h>
#include <string.h>
#include <kernel/unlinkv.h>
static int checks, failures;
static void expect(int ok, const char* m) { checks++; printf("  %s%s\n", ok ? "ok    " : "FAIL  ", m); if (!ok) failures++; }
int main(void) {
    const char* out[40];
    char b[64]; memcpy(b, "/ycfs/a\0/ycfs/dir/b\0/c\0", 24);
    expect(unlinkv_split(b, 24, 3, out) == 3 && !strcmp(out[0], "/ycfs/a") && !strcmp(out[1], "/ycfs/dir/b") && !strcmp(out[2], "/c") && out[1] == b + 8, "three paths split in place (pointers into the buffer)");
    expect(unlinkv_split(b, 24, 1, out) == 1 && !strcmp(out[0], "/ycfs/a"), "count 1 takes the first path; the bytes after it are ignored");
    expect(unlinkv_split(b, 24, 4, out) == -1, "count 4 but only three paths: refused");
    expect(unlinkv_split(b, 23, 3, out) == 3 && unlinkv_split(b, 22, 3, out) == -1, "len 23 holds all three paths exactly; len 22 cuts off the last NUL: refused");
    expect(unlinkv_split(b, 24, 0, out) == -1 && unlinkv_split(0, 24, 3, out) == -1 && unlinkv_split(b, 0, 3, out) == -1, "count 0, NULL buffer, len 0: refused");
    memcpy(b, "/a\0\0/b\0", 8); expect(unlinkv_split(b, 8, 2, out) == -1, "an empty path in the list: refused");
    static char big[UNLINKV_MAX_BYTES + 64]; memset(big, 'x', sizeof big); for (int i = 0; i < 64; i++) big[i * 100 + 99] = 0;
    expect(unlinkv_split(big, UNLINKV_MAX_BYTES + 1, 2, out) == -1, "len above 8192: refused");
    char many[200]; int ml = 0; for (int i = 0; i < 33; i++) { many[ml++] = '/'; many[ml++] = 'a'; many[ml++] = 0; }
    expect(unlinkv_split(many, (uint64_t)ml, 32, out) == 32 && unlinkv_split(many, (uint64_t)ml, 33, out) == -1, "32 paths are the most per call");
    char pk[64]; uint64_t pl = 0;
    expect(unlinkv_add(pk, sizeof pk, &pl, "/ycfs/x") == 0 && pl == 8 && unlinkv_add(pk, sizeof pk, &pl, "/y") == 0 && pl == 11, "unlinkv_add appends path + NUL");
    expect(unlinkv_split(pk, pl, 2, out) == 2 && !strcmp(out[0], "/ycfs/x") && !strcmp(out[1], "/y"), "what unlinkv_add packs, unlinkv_split reads back");
    expect(unlinkv_add(pk, sizeof pk, &pl, "") == -1 && unlinkv_add(pk, sizeof pk, &pl, 0) == -1 && pl == 11, "an empty path is not added");
    char tiny[8]; uint64_t tl = 0;
    expect(unlinkv_add(tiny, sizeof tiny, &tl, "/abcdef") == 0 && tl == 8 && unlinkv_add(tiny, sizeof tiny, &tl, "/") == -1 && tl == 8, "a path that does not fit is refused and leaves the list alone");
    static char cap2[UNLINKV_MAX_BYTES + 100]; uint64_t cl = UNLINKV_MAX_BYTES - 3;
    expect(unlinkv_add(cap2, sizeof cap2, &cl, "/ab") == -1 && cl == UNLINKV_MAX_BYTES - 3 && unlinkv_add(cap2, sizeof cap2, &cl, "/a") == 0 && cl == UNLINKV_MAX_BYTES, "the list never grows past 8192 bytes even if the buffer is bigger");
    printf("\n%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
