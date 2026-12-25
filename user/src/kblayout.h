/* kblayout.h -- YouOS's own keyboard layouts (pure logic; docs/utf8.md). The drivers report the physical key (PC
 * scancode, set 1) and a US character; what gets typed is decided here, so the host's layout never matters. */
#ifndef KBLAYOUT_H
#define KBLAYOUT_H
#include "kbmaps.h"

/* The character in the chosen English layout. `us` is the driver's code (US layout): a character, a special key
 * (1001..), or 0. Only the keys that differ are changed; Caps Lock does not affect them (none is a letter). */
static int kb_english(int scancode, int shift, int us, int gb) {
    if (gb) for (unsigned i = 0; i < sizeof kb_gb_map / sizeof kb_gb_map[0]; i++)
        if (kb_gb_map[i][0] == scancode) return kb_gb_map[i][shift ? 2 : 1];
    if (scancode == 0x56 && !us) return shift ? '>' : '<';          /* the extra key of ISO keyboards, US layout */
    return us;
}
/* What an Arabic key types: 0 (not a character key: use the English result), 1 or 2 code points (lam-alef). */
static int kb_arabic(int scancode, int shift, int out[2]) {
    for (unsigned i = 0; i < sizeof kb_ar_map / sizeof kb_ar_map[0]; i++) if (kb_ar_map[i][0] == scancode) {
        out[0] = kb_ar_map[i][shift ? 3 : 1]; out[1] = kb_ar_map[i][shift ? 4 : 2];
        return out[1] ? 2 : 1;
    }
    return 0;
}

/* What a text target receives for a key: out[0..n) are the code points, n is returned. `english` is kb_english's
 * result. In Arabic a character key gives its Arabic character(s); with Ctrl, or for any other key, it is `english`. */
static int kb_typed(int arabic, int ctrl, int scancode, int shift, int english, int out[2]) {
    if (arabic && !ctrl && english) { int n = kb_arabic(scancode, shift, out); if (n) return n; }
    out[0] = english; out[1] = 0;
    return 1;
}
/* Alt+Shift switches the input language: when the two have been held together and are let go with no key or mouse
 * button in between (so Alt+Shift+something is not a switch). Call once per frame; returns 1 to switch.
 * mods: 1 Shift, 2 Ctrl, 4 Alt. */
typedef struct { int armed, spoiled; } KbHot;
static int kb_hotkey(KbHot* h, int mods, int other_input) {
    int both = (mods & 5) == 5;
    if (both && !h->armed) { h->armed = 1; h->spoiled = 0; }
    if (!h->armed) return 0;
    if (other_input || (mods & 2)) h->spoiled = 1;
    if (both) return 0;
    h->armed = 0;
    return !h->spoiled;
}
#endif /* KBLAYOUT_H */
