#include "../lib/syscall.h"

/* ticker -- prints a line every second, forever. A harmless long-running program for trying "run ticker" in a
 * terminal window: its output appears in the window, and Ctrl+C stops it. It never reads the keyboard, so a
 * Ctrl+C can only ever be handled by the system, not by the program. */
static uint64_t ustrlen(const char* s) { uint64_t n = 0; while (s[n]) n++; return n; }
static void print(const char* s) { sys_write(1, s, ustrlen(s)); }
static void print_dec(uint64_t n) {
    if (n == 0) { print("0"); return; }
    char buf[21]; int i = 20; buf[i] = 0;
    while (n > 0) { buf[--i] = (char)('0' + (n % 10)); n /= 10; }
    print(&buf[i]);
}

int main(void) {
    print("ticker: started; press Ctrl+C to stop me\n");
    for (uint64_t n = 1;; n++) {
        print("ticker: "); print_dec(n); print(" s\n");
        sys_sleep(100);                    /* 100 ticks = 1 second */
    }
    return 0;
}
