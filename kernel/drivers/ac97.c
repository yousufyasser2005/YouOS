/* ac97.c -- AC97 playback: one stream of signed 16-bit, 48000 Hz, stereo (the codec's fixed rate).
 *
 * The controller walks a ring of 32 descriptors (current = CIV, last valid = LVI) and halts after the last valid
 * one. Each descriptor has its own slot of memory, so what a program writes goes straight into the DMA ring and
 * keeps playing while the kernel is busy: nothing has to be copied later. The 100 Hz timer only retires finished
 * slots and hands over a part-filled one before the hardware runs out. No sound interrupt is used.
 *
 * Every caller (system calls, the timer, process death) runs with interrupts off, so there is no lock here.
 *
 * Pause does not use the controller's own run/stop bit to carry on: QEMU's AC97 skips the rest of the current
 * descriptor when it is restarted. So pause notes the exact position, and resume rebuilds the ring from there. */
#include <kernel/ac97.h>
#include <kernel/pci.h>
#include <kernel/pmm.h>
#include <kernel/irq.h>
#include <kernel/vga.h>
#include <kernel/vmm.h>

extern address_space_t kernel_as;

#ifdef AC97_HOST_TEST
/* the host test supplies the port functions: it is the mock controller */
void outb(uint16_t p, uint8_t v);   void outw(uint16_t p, uint16_t v);   void outl_(uint16_t p, uint32_t v);
uint8_t inb(uint16_t p);            uint16_t inw(uint16_t p);
#else
static inline void outb(uint16_t p, uint8_t v){ __asm__ volatile("outb %0,%1"::"a"(v),"Nd"(p)); }
static inline void outw(uint16_t p, uint16_t v){ __asm__ volatile("outw %0,%1"::"a"(v),"Nd"(p)); }
static inline void outl_(uint16_t p, uint32_t v){ __asm__ volatile("outl %0,%1"::"a"(v),"Nd"(p)); }
static inline uint8_t  inb(uint16_t p){ uint8_t  v; __asm__ volatile("inb %1,%0":"=a"(v):"Nd"(p)); return v; }
static inline uint16_t inw(uint16_t p){ uint16_t v; __asm__ volatile("inw %1,%0":"=a"(v):"Nd"(p)); return v; }
#endif

#define AC97_VENDOR 0x8086
#define AC97_DEVICE 0x2415

#define NAM_RESET       0x00
#define NAM_MASTER_VOL  0x02
#define NAM_PCM_VOL     0x18

#define NABM_PO_BDBAR   0x10
#define NABM_PO_CIV     0x14
#define NABM_PO_LVI     0x15
#define NABM_PO_SR      0x16
#define NABM_PO_PICB    0x18   /* samples left in the current descriptor, counting down */
#define NABM_PO_CR      0x1B
#define NABM_GLOB_CNT   0x2C

#define CR_RPBM  0x01
#define CR_RR    0x02
#define SR_DCH   0x01          /* halted */
#define SR_CELV  0x02          /* ... at the last valid descriptor */

#define SLOTS          32
#define SLOT_SAMPLES   4096                    /* int16 values: 2048 stereo frames, 43 ms */
#define MAX_QUEUED     (SLOTS - 1)             /* 1.32 s */
#define MAX_WAV_SAMPLES 122880                 /* limit of the one-shot call; user/src/mjpeg_container.h mirrors it */

typedef struct __attribute__((packed)) {
    uint32_t ptr;
    uint16_t samples;
    uint16_t ctrl;
} ac97_bdl_entry_t;

static uint16_t nam_base = 0, nabm_base = 0;

/* DMA memory in .bss (identity-mapped, physically contiguous). */
static ac97_bdl_entry_t k_bdl[SLOTS] __attribute__((aligned(4096)));
static int16_t k_slot[SLOTS][SLOT_SAMPLES] __attribute__((aligned(4096)));
static uint64_t bdl_phys = 0, slot_phys = 0;

static uint16_t slot_len[SLOTS], slot_off[SLOTS];   /* by memory slot; off: already heard before a pause */
static uint32_t head;          /* descriptor of the oldest unfinished slot */
static uint32_t queued;        /* slots handed to descriptors head .. head+queued-1 */
static uint32_t rot;           /* descriptor d uses memory slot (d + rot) % SLOTS */
static uint32_t fill;          /* samples in the slot being filled, not handed over yet */
static uint32_t done;          /* samples of retired slots, since the stream started */
static uint32_t reported;      /* last position given out: it never goes back */
static uint32_t written;       /* samples accepted since the stream started */
static int running, paused;
static uint32_t owner;         /* pid of the program the stream belongs to, 0 = nobody */
static int volume = 74;        /* percent; 74 = the boot setting of 0x0808 */

static uint32_t slot_of(uint32_t d) { return (d + rot) % SLOTS; }

static void hw_reset(void) {
    outb(nabm_base + NABM_PO_CR, 0);
    outb(nabm_base + NABM_PO_CR, CR_RR);
    for (volatile int i = 0; i < 10000; i++)
        if (!(inb(nabm_base + NABM_PO_CR) & CR_RR)) break;
    running = 0;
}

static void put_descriptor(uint32_t d) {
    uint32_t s = slot_of(d);
    k_bdl[d].ptr     = (uint32_t)(slot_phys + s * sizeof(k_slot[0]) + slot_off[s] * 2u);
    k_bdl[d].samples = (uint16_t)(slot_len[s] - slot_off[s]);
    k_bdl[d].ctrl    = 0;
}

static void drop_head(void) {
    done += slot_len[slot_of(head)];
    head = (head + 1) % SLOTS;
    queued--;
}

/* Forget the slots the hardware has finished. */
static void retire(void) {
    if (!running) return;
    uint32_t civ = inb(nabm_base + NABM_PO_CIV) % SLOTS;
    uint16_t sr = inw(nabm_base + NABM_PO_SR);
    uint32_t n = (civ + SLOTS - head) % SLOTS;
    if ((sr & (SR_DCH | SR_CELV)) == (SR_DCH | SR_CELV) && queued && civ == (head + queued - 1) % SLOTS) n = queued;
    else if (n >= queued) n = 0;
    while (n--) drop_head();
}

/* Hand the slot being filled to the hardware. */
static void submit(void) {
    uint32_t d = (head + queued) % SLOTS, s = slot_of(d);
    slot_len[s] = (uint16_t)fill; slot_off[s] = 0; fill = 0;
    put_descriptor(d);
    queued++;
    if (running) outb(nabm_base + NABM_PO_LVI, (uint8_t)d);    /* also wakes a controller that just ran out */
}

static void hw_start(void) {
    hw_reset();                                     /* CIV is 0 again: move the queue to descriptor 0 */
    rot = (rot + head) % SLOTS; head = 0;
    for (uint32_t d = 0; d < queued; d++) put_descriptor(d);
    outl_(nabm_base + NABM_PO_BDBAR, (uint32_t)bdl_phys);
    outb(nabm_base + NABM_PO_LVI, (uint8_t)(queued - 1));
    outw(nabm_base + NABM_PO_SR, 0x1C);
    outb(nabm_base + NABM_PO_CR, CR_RPBM);
    running = 1;
}

/* Keep the hardware fed; stop it when there is nothing left. */
static void pump(void) {
    retire();
    if (paused) return;
    if (fill && queued <= 1) submit();
    if (queued) { if (!running) hw_start(); }
    else if (running) hw_reset();
}

static uint32_t position(void) {
    retire();
    uint32_t pos = done;
    if (queued) {
        uint32_t s = slot_of(head), len = slot_len[s] - slot_off[s];
        pos += slot_off[s];
        if (running && inb(nabm_base + NABM_PO_CIV) % SLOTS == head) {
            uint32_t left = inw(nabm_base + NABM_PO_PICB);
            if (inb(nabm_base + NABM_PO_CIV) % SLOTS == head && left <= len) pos += len - left;
        }
    }
    if (pos > reported) reported = pos;
    return reported;
}

static void stream_reset(void) {
    if (nabm_base) hw_reset();
    head = queued = rot = fill = done = reported = written = 0;
    paused = 0; owner = 0;
}

static int busy(void) { retire(); return queued || fill || paused; }

int ac97_audio_write(uint32_t pid, const int16_t* samples, uint32_t count) {
    if (!nabm_base || !samples) return -1;
    if (owner != pid) {
        if (owner && busy()) return -1;             /* another program is playing */
        stream_reset();
        owner = pid;
    }
    retire();
    count &= ~1u;                                   /* whole stereo frames */
    uint32_t n = 0;
    while (n < count && queued < MAX_QUEUED) {
        int16_t* dst = k_slot[slot_of((head + queued) % SLOTS)];
        uint32_t c = count - n;
        if (c > SLOT_SAMPLES - fill) c = SLOT_SAMPLES - fill;
        for (uint32_t i = 0; i < c; i++) dst[fill + i] = samples[n + i];
        fill += c; n += c;
        if (fill == SLOT_SAMPLES) submit();
    }
    written += n;
    pump();
    return (int)n;
}

uint32_t ac97_audio_played(uint32_t pid) { return (nabm_base && pid == owner) ? position() : 0; }

int ac97_audio_stop(uint32_t pid) {
    if (!nabm_base || (owner && owner != pid && busy())) return -1;
    stream_reset();
    return 0;
}

int ac97_audio_pause(uint32_t pid, int on) {
    if (!nabm_base || !owner || pid != owner) return -1;
    if (!on) { paused = 0; pump(); return 0; }
    if (paused) return 0;
    if (running) {
        outb(nabm_base + NABM_PO_CR, 0);            /* stop first: the position now holds still */
        retire();
        if (queued && inb(nabm_base + NABM_PO_CIV) % SLOTS == head) {
            uint32_t s = slot_of(head), len = slot_len[s] - slot_off[s];
            uint32_t left = inw(nabm_base + NABM_PO_PICB);
            if (left <= len) slot_off[s] = (uint16_t)(slot_off[s] + ((len - left) & ~1u));
            if (slot_off[s] >= slot_len[s]) drop_head();
        }
        hw_reset();
    }
    paused = 1;
    return 0;
}

/* percent 0..100 sets the output volume; a negative value only asks. Returns the volume in force. */
int ac97_audio_volume(int percent) {
    if (!nam_base) return -1;
    if (percent >= 0) {
        volume = percent > 100 ? 100 : percent;
        uint16_t att = (uint16_t)(((100 - volume) * 31 + 50) / 100);
        outw(nam_base + NAM_MASTER_VOL, (uint16_t)((volume ? 0 : 0x8000) | (att << 8) | att));
    }
    return volume;
}

void ac97_process_died(uint32_t pid) { if (nabm_base && owner == pid) stream_reset(); }

/* The one-shot call (WAV files, the video player): replaces whatever is playing. The samples are taken as
 * 48000 Hz stereo whatever `rate` and `channels` say, as before. */
int ac97_stream_start(uint32_t pid, const int16_t* samples, uint32_t total_samples) {
    if (!nabm_base || !samples || total_samples == 0 || total_samples > MAX_WAV_SAMPLES) return -1;
    stream_reset();
    return ac97_audio_write(pid, samples, total_samples) < 0 ? -1 : 0;
}

int ac97_stream_is_playing(void) {
    if (!nabm_base) return 0;
    retire();
    return queued || fill;
}
void ac97_stream_tick(void) { if (running || (fill && !paused)) pump(); }
uint32_t ac97_stream_played_samples(void) { return nabm_base ? position() : 0; }

uint32_t ac97_debug_irq_fire_count(void) { return 0; }
uint32_t ac97_debug_irq_bcis_count(void) { return 0; }
uint32_t ac97_debug_last_sr(void) { return 0; }
uint32_t ac97_debug_last_civ(void) { return 0; }
uint32_t ac97_debug_current_civ_lvi(void) {
    if (!nabm_base) return 0;
    uint8_t civ = inb(nabm_base + NABM_PO_CIV);
    uint8_t lvi = inb(nabm_base + NABM_PO_LVI);
    uint16_t sr = inw(nabm_base + NABM_PO_SR);
    return ((uint32_t)civ << 24) | ((uint32_t)lvi << 16) | sr;
}
uint32_t ac97_debug_ring_counts(void) { return done; }
uint32_t ac97_debug_path_counts(void) { return written; }
uint32_t ac97_debug_cold_start_duration(void) { return 0; }
uint32_t ac97_debug_last_alloc_fail_pages(void) { return 0; }
void ac97_debug_restart_log_reset(void) { }
uint32_t ac97_debug_restart_log_get(uint32_t idx) { (void)idx; return 0; }
uint32_t ac97_debug_feed_counts_a(void) { return 0; }
uint32_t ac97_debug_feed_counts_b(void) { return 0; }

int ac97_init(void) {
    pci_device_t dev;
    if (!pci_find_by_id(AC97_VENDOR, AC97_DEVICE, &dev)) return 0;
    pci_enable_device(&dev);

    uint16_t nam = (uint16_t)pci_bar_addr(&dev, 0);
    uint16_t nabm = (uint16_t)pci_bar_addr(&dev, 1);
    if (!nam || !nabm) return 0;

    bdl_phys = vmm_get_phys(&kernel_as, (uint64_t)k_bdl);
    slot_phys = vmm_get_phys(&kernel_as, (uint64_t)k_slot);
    if (!bdl_phys || !slot_phys) {
        vga_puts("  [ERR] AC97: no physical address for the DMA ring\n");
        return 0;
    }
    nam_base = nam; nabm_base = nabm;

    outl_(nabm_base + NABM_GLOB_CNT, 0x00000002u);
    for (volatile int i = 0; i < 100000; i++) { }

    outw(nam_base + NAM_RESET, 0);
    outw(nam_base + NAM_MASTER_VOL, 0x0808);
    outw(nam_base + NAM_PCM_VOL, 0x0808);
    hw_reset();

    vga_puts_color("  [OK] AC97 audio initialized\n", VGA_LIGHT_GREEN, VGA_BLACK);
    return 1;
}

/* The old per-buffer calls: never implemented, kept so their syscall numbers answer. */
int ac97_play_pcm(const int16_t* samples, uint32_t sample_count,
                   uint32_t sample_rate, uint8_t channels) {
    (void)sample_rate;
    (void)samples;
    (void)sample_count;
    (void)channels;
    return -1;
}
int ac97_is_done(void) { return !ac97_stream_is_playing(); }
int ac97_can_submit(void) { return 1; }
