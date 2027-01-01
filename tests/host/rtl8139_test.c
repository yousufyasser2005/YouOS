/* The real kernel/drivers/rtl8139.c against a mock of QEMU's card. The DMA buffers are only readable between
 * kspace_enter() and kspace_leave() here (mprotect), as on the real system, where programs are mapped over them. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#define KERNEL_KSPACE_H                         /* stand-ins for kernel/kspace.h */
typedef struct { int was; } kspace_t;
static kspace_t kspace_enter(void);
static void kspace_leave(kspace_t k);
#define RTL_HOST_TEST
#include "../../kernel/drivers/rtl8139.c"

#define AREA (13 * 4096)                        /* 9 receive pages and 4 transmit pages */
static uint8_t* area; static size_t used;
static kspace_t kspace_enter(void) { mprotect(area, AREA, PROT_READ | PROT_WRITE); kspace_t k = {0}; return k; }
static void kspace_leave(kspace_t k) { (void)k; mprotect(area, AREA, PROT_NONE); }
uint64_t pmm_alloc_pages(size_t n) { uint8_t* p = area + used; used += n * 4096; return (uint64_t)p; }
int pci_find_by_id(uint16_t v, uint16_t d, pci_device_t* o) { (void)v; (void)d; memset(o, 0, sizeof(*o)); return 1; }
void pci_enable_device(const pci_device_t* d) { (void)d; }
uint32_t pci_bar_addr(const pci_device_t* d, int i) { (void)d; (void)i; return 0xC000; }
uint32_t pci_config_read32(uint8_t b, uint8_t d, uint8_t f, uint8_t o) { (void)b; (void)d; (void)f; (void)o; return 11; }
void irq_set_handler(uint8_t i, void (*h)(registers_t*)) { (void)i; (void)h; }
void pic_unmask(uint8_t i) { (void)i; }
void vga_puts_color(const char* s, vga_color_t f, vga_color_t b) { (void)s; (void)f; (void)b; }

#define RING 32768
static uint32_t wr, rd;                          /* the card's write offset and the driver's read offset */
static int resets, sent_len; static uint32_t tsd[4] = {0x2000, 0x2000, 0x2000, 0x2000};
static uint8_t sent[2048];
static int empty(void) { return wr == rd; }
void outb(uint16_t p, uint8_t v) { if (p == 0xC000 + R_CR && (v & CR_RST)) { resets++; wr = rd = 0; } }
void outw(uint16_t p, uint16_t v) { if (p == 0xC000 + R_CAPR) rd = (uint16_t)(v + 16) % RING; }
void outl_(uint16_t p, uint32_t v) {
    int n = (p - 0xC000 - R_TSD0) / 4;
    if (p >= 0xC000 + R_TSD0 && p < 0xC000 + R_TSAD0) { sent_len = (int)v; mprotect(area, AREA, PROT_READ); memcpy(sent, (uint8_t*)tx_buf_phys[n], v); mprotect(area, AREA, PROT_NONE); tsd[n] = 0x2000; }
}
uint8_t inb(uint16_t p) { return p == 0xC000 + R_CR ? (empty() ? CR_BUFE : 0) : 0x52; }
uint16_t inw(uint16_t p) { (void)p; return 0; }
uint32_t inl_(uint16_t p) { return tsd[(p - 0xC000 - R_TSD0) / 4]; }

/* a frame arrives: status, length including the checksum, data, checksum; contiguous past the ring's end */
static int deliver(const uint8_t* f, int len, uint16_t status) {
    uint32_t total = ((4 + len + 4) + 3) & ~3u;
    if ((rd + RING - wr - 1) % RING < total) return 0;             /* full */
    mprotect(area, AREA, PROT_READ | PROT_WRITE);
    uint8_t* p = (uint8_t*)rx_buf_phys + wr;
    uint16_t l = (uint16_t)(len + 4);
    memcpy(p, &status, 2); memcpy(p + 2, &l, 2); memcpy(p + 4, f, len); memset(p + 4 + len, 0xCC, 4);
    mprotect(area, AREA, PROT_NONE);
    wr = (wr + total) % RING;
    return 1;
}

static int fails;
#define OK(c, what) do { if (c) printf("  ok %s\n", what); else { printf("  FAIL %s (line %d)\n", what, __LINE__); fails++; } } while (0)

int main(void) {
    area = mmap(0, AREA, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    OK(rtl8139_init() == 1, "init");
    static uint8_t f[1600], g[1600];
    srand(3);
    int wrong = 0, total = 0, got = 0;
    for (int round = 0; round < 3000; round++) {                 /* about 2 MB: hundreds of times round the ring */
        int len = 60 + rand() % (1514 - 60 + 1);
        for (int i = 0; i < len; i++) f[i] = (uint8_t)(round + i);
        if (!deliver(f, len, 1)) { wrong++; break; }
        total++;
        uint16_t n = rtl8139_recv(g, sizeof(g));
        if (n != len || memcmp(f, g, len)) { wrong++; break; }
        got++;
    }
    OK(!wrong && got == 3000 && total == 3000, "3000 frames of every size, round the 32 KB ring again and again, arrive intact");
    int burst = 0; for (int i = 0; i < 20; i++) { memset(f, i, 500); if (deliver(f, 500, 1)) burst++; }
    int seen = 0; while (rtl8139_recv(g, sizeof(g)) == 500 && g[0] == seen && g[499] == seen) seen++;
    OK(burst > 10 && seen == burst, "a burst that queued up is read in order");
    deliver(f, 500, 1);
    OK(rtl8139_recv(g, 100) == 100, "a small buffer gets no more than it holds");
    int before = resets; deliver(f, 500, 0);                     /* not marked as received */
    OK(rtl8139_recv(g, sizeof(g)) == 0 && resets == before + 1, "a damaged ring restarts the card");
    deliver(f, 200, 1);
    OK(rtl8139_recv(g, sizeof(g)) == 200, "and it receives again");
    OK(rtl8139_send("hi", 2) == 0 && sent_len == 60 && sent[0] == 'h' && sent[2] == 0 && sent[59] == 0, "a short frame is padded to 60 bytes");
    printf(fails ? "FAILED\n" : "passed\n");
    return fails != 0;
}
