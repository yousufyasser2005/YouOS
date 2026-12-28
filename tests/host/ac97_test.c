/* The real kernel/drivers/ac97.c against a mock of QEMU's AC97 playback engine (hw/audio/ac97.c), including what
 * makes it awkward: restarting with the run bit skips to the next descriptor. Everything "heard" is logged and
 * compared with what was written: nothing lost, repeated or reordered. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#define AC97_HOST_TEST
#include "../../kernel/drivers/ac97.c"

address_space_t kernel_as;
void vga_puts(const char* s) { (void)s; }
void vga_puts_color(const char* s, vga_color_t f, vga_color_t b) { (void)s; (void)f; (void)b; }
int pci_find_by_id(uint16_t v, uint16_t d, pci_device_t* o) { (void)v; (void)d; memset(o, 0, sizeof(*o)); return 1; }
void pci_enable_device(const pci_device_t* d) { (void)d; }
uint32_t pci_bar_addr(const pci_device_t* d, int i) { (void)d; return i ? 0x2000 : 0x1000; }
uint64_t vmm_get_phys(address_space_t* as, uint64_t v) { (void)as; return v == (uint64_t)k_bdl ? 0x100000 : 0x200000; }

static struct { uint8_t cr, civ, piv, lvi; uint16_t sr, picb, master; const int16_t* at; } hw;
#define HEARD_MAX (1u << 23)
static int16_t heard[HEARD_MAX];
static uint32_t nheard;
static int underrun_before_lvi;            /* the controller runs dry just before the driver extends the ring */

static void fetch(void) {
    ac97_bdl_entry_t e = k_bdl[hw.civ];
    assert(e.ptr >= 0x200000 && !(e.ptr & 3) && e.samples > 0 && e.ptr - 0x200000 + e.samples * 2u <= sizeof(k_slot));
    hw.at = (const int16_t*)((const char*)k_slot + (e.ptr - 0x200000));
    hw.picb = e.samples;
}
static void advance(uint32_t n) {
    n &= ~1u;                            /* the codec consumes whole frames */
    while (n && !(hw.sr & SR_DCH)) {
        uint32_t c = hw.picb < n ? hw.picb : n;
        assert(nheard + c <= HEARD_MAX);
        memcpy(heard + nheard, hw.at, c * 2); nheard += c; hw.at += c; hw.picb -= c; n -= c;
        if (!hw.picb) {
            if (hw.civ == hw.lvi) hw.sr |= 4 | SR_DCH | SR_CELV;
            else { hw.civ = hw.piv; hw.piv = (hw.piv + 1) % 32; fetch(); }
        }
    }
}
void outb(uint16_t p, uint8_t v) {
    if (p == 0x2000 + NABM_PO_CR) {
        if (v & CR_RR) { uint16_t m = hw.master; memset(&hw, 0, sizeof(hw)); hw.sr = SR_DCH; hw.master = m; return; }
        hw.cr = v;
        if (!(v & CR_RPBM)) hw.sr |= SR_DCH;
        else { hw.civ = hw.piv; hw.piv = (hw.piv + 1) % 32; fetch(); hw.sr &= ~SR_DCH; }
    } else if (p == 0x2000 + NABM_PO_LVI) {
        if (underrun_before_lvi) { underrun_before_lvi = 0; advance(0xFFFFFFFFu); }
        if ((hw.cr & CR_RPBM) && (hw.sr & SR_DCH)) {
            hw.sr &= ~(SR_DCH | SR_CELV); hw.civ = hw.piv; hw.piv = (hw.piv + 1) % 32; fetch();
        }
        hw.lvi = v % 32;
    }
}
void outw(uint16_t p, uint16_t v) { if (p == 0x1000 + NAM_MASTER_VOL) hw.master = v; if (p == 0x2000 + NABM_PO_SR) hw.sr &= ~(v & 0x1C); }
void outl_(uint16_t p, uint32_t v) { (void)p; (void)v; }
uint8_t inb(uint16_t p) { return p == 0x2000 + NABM_PO_CIV ? hw.civ : p == 0x2000 + NABM_PO_LVI ? hw.lvi : hw.cr; }
uint16_t inw(uint16_t p) { return p == 0x2000 + NABM_PO_SR ? hw.sr : hw.picb; }

static int fails;
#define OK(c, what) do { if (c) printf("  ok %s\n", what); else { printf("  FAIL %s (line %d)\n", what, __LINE__); fails++; } } while (0)

static int16_t val(uint32_t i) { return (int16_t)(i * 7 + (i >> 16)); }
static int16_t src[1u << 22];
static int matches(uint32_t n) { for (uint32_t i = 0; i < n; i++) if (heard[i] != val(i)) return 0; return 1; }
static void fresh(void) { ac97_audio_stop(1); ac97_process_died(1); ac97_process_died(2); nheard = 0; }
static void drain(void) { for (int i = 0; i < 400; i++) { advance(960); ac97_stream_tick(); } }

int main(void) {
    for (uint32_t i = 0; i < (1u << 22); i++) src[i] = val(i);
    OK(ac97_init() == 1, "init");

    fresh();
    int took = ac97_audio_write(1, src, 1u << 20);
    OK(took >= 96000 && took <= 131072, "one write takes at least a second and returns how many");
    OK(ac97_audio_write(1, src + took, 1000) == 0, "full: 0, without blocking");
    drain();
    OK(nheard == (uint32_t)took && matches(nheard) && ac97_audio_played(1) == nheard && !running, "all of it is heard once, then the controller is stopped");

    fresh();
    OK(ac97_audio_write(1, src, 101) == 100, "half a stereo frame is not taken");
    drain();
    OK(nheard == 100 && matches(100), "a very short sound plays");
    ac97_audio_write(1, src + 100, 5000); drain();
    OK(nheard == 5100 && matches(5100) && ac97_audio_played(1) == 5100, "after running empty the next write carries on, and the count goes on");

    fresh();
    uint32_t w = 0; int gap = 0;
    for (int i = 0; i < 3000; i++) {                        /* a decoder's loop: small blocks, 10 ms ticks */
        while (w < 1500000) { int n = ac97_audio_write(1, src + w, 2304); if (n <= 0) break; w += n; }
        uint32_t before = nheard; advance(960); ac97_stream_tick();
        if (w < 1500000 && nheard - before != 960 && !gap++) printf("    gap at tick %d: %u heard of 960, written %u, queued %u, fill %u\n", i, nheard - before, w, queued, fill);
    }
    drain();
    OK(!gap && nheard == w && matches(nheard), "a steadily fed stream has no gap");

    srand(5);
    int bad_pos = 0, bad_pause = 0, bad_data = 0, rounds = 400;
    for (int r = 0; r < rounds; r++) {
        fresh(); w = 0; uint32_t total = (rand() % 200000u + 2) & ~1u, last = 0; int is_paused = 0;
        for (int step = 0; step < 4000 && (w < total || nheard < total); step++) {
            int what = rand() % 100;
            if (what < 40 && w < total) {
                uint32_t n = (rand() % 3 ? rand() % 3000u : rand() % 40000u) & ~1u;
                if (n > total - w) n = total - w;
                underrun_before_lvi = rand() % 10 == 0;
                int t = ac97_audio_write(1, src + w, n); if (t > 0) w += t;
                underrun_before_lvi = 0;
            } else if (what < 80) advance(rand() % 5000u);
            else if (what < 90) ac97_stream_tick();
            else if (what < 93 && w) { ac97_audio_pause(1, 1); is_paused = 1; }
            else if (what < 96 && w) { ac97_audio_pause(1, 0); is_paused = 0; }
            else if (what < 98 && is_paused) { uint32_t b = nheard; advance(3000); ac97_stream_tick(); if (nheard != b) bad_pause++; }
            uint32_t p = ac97_audio_played(1);
            if (p < last || p > nheard || (p & ~1u) + 2 < nheard) bad_pos++;
            last = p;
        }
        ac97_audio_pause(1, 0); drain();
        if (nheard != w || !matches(w) || ac97_audio_played(1) != w) { printf("    round %d: wrote %u heard %u\n", r, w, nheard); bad_data++; break; }
    }
    OK(!bad_pause, "nothing plays while paused");
    OK(!bad_pos, "audio_played matches what was heard and never goes back");
    OK(!bad_data, "400 random runs of writes, ticks, pauses and underruns: every sample once, in order");

    fresh();
    ac97_audio_write(1, src, 50000); advance(12346);
    OK(ac97_audio_write(2, src, 100) == -1 && ac97_audio_stop(2) == -1 && ac97_audio_pause(2, 1) == -1 && ac97_audio_played(2) == 0, "another program cannot write into, stop or pause a stream that is playing");
    OK(ac97_audio_stop(1) == 0 && ac97_audio_played(1) == 0 && !running, "stop drops the queue and resets the position");
    nheard = 0; advance(5000); OK(nheard == 0, "nothing is heard after stop");
    ac97_audio_write(1, src, 50000); ac97_process_died(2); OK(running, "another program ending changes nothing");
    ac97_process_died(1); advance(5000); OK(!running && nheard == 0 && !owner, "the stream stops when its program ends");
    ac97_audio_write(1, src, 4000); drain(); nheard = 0;
    OK(ac97_audio_write(2, src, 4000) == 4000 && ac97_audio_played(2) == 0, "a finished stream can be taken over");

    fresh();
    OK(ac97_stream_start(1, src, 122881) == -1 && ac97_stream_start(1, src, 0) == -1, "one-shot call: same limits");
    ac97_audio_write(2, src + 1000, 50000);
    OK(ac97_stream_start(1, src, 122880) == 0 && ac97_stream_is_playing(), "one-shot call takes a whole clip and replaces the stream");
    nheard = 0; drain();
    OK(nheard == 122880 && matches(nheard) && !ac97_stream_is_playing() && ac97_stream_played_samples() == 122880, "one-shot call: played to the end, position stays");

    OK(ac97_audio_volume(-1) == 74, "volume starts at the boot setting");
    ac97_audio_volume(74); OK(hw.master == 0x0808, "74 is 0x0808");
    ac97_audio_volume(100); OK(hw.master == 0, "100 is full");
    ac97_audio_volume(0); OK(hw.master & 0x8000, "0 mutes");
    OK(ac97_audio_volume(500) == 100, "clamped");

    printf(fails ? "FAILED\n" : "passed\n");
    return fails != 0;
}
