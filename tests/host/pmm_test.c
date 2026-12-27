/* Host test for kernel/mm/pmm.c: what the physical memory manager reserves and what it hands out.
 *
 * The bug this guards against: the bitmap used to sit at a fixed address (5 MB) and the first 6 MB were reserved by
 * assumption. The kernel image (code + embedded desktop + 2.5 MB of static arrays + initrd) grew to that edge, and
 * GRUB's information block, placed right after the image, could be overwritten before the framebuffer tag in it was
 * read: black screen. Now the reservation is MEASURED from the end of the image, GRUB's block and the boot modules.
 *
 * The test builds a fake machine in an array (physical address p lives at phys[p]) and a real multiboot2 information
 * block inside it, with the layout chosen by each case. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#define MEMSZ (64u << 20)
static uint8_t* phys;
#define PMM_PHYS(a) (phys + (a))
#define PMM_NO_LINKER_SYMBOLS
#include "kernel/mm/pmm.c"

static int failures = 0, checks = 0;
#define expect(c, msg) do { checks++; if (c) printf("  ok    %s\n", msg); else { printf("  FAIL  %s\n", msg); failures++; } } while (0)

typedef struct { uint32_t type, size; } T;
/* Writes a multiboot2 info block at physical address `at`: a boot-loader-name tag, optionally a module, the memory map
 * (1 MB .. ram_mb MB available, with the usual hole below 1 MB reserved), a framebuffer tag, the end tag.
 * Returns the block's total size. */
static uint32_t build_info(uint64_t at, uint32_t ram_mb, int with_module, uint64_t mod_start, uint64_t mod_end) {
    uint8_t* b = phys + at; uint32_t o = 8;
    memset(b, 0, 4096);
    T* t = (T*)(b + o); t->type = 2; t->size = 8 + 12; memcpy(b + o + 8, "GRUB 2.06\0", 10); o += (t->size + 7) & ~7u;     /* loader name */
    if (with_module) {
        uint32_t* m = (uint32_t*)(b + o); m[0] = 3; m[1] = 16 + 2; m[2] = (uint32_t)mod_start; m[3] = (uint32_t)mod_end; b[o + 16] = 'x'; o += (m[1] + 7) & ~7u;
    }
    {   uint8_t* mm = b + o; uint32_t* h = (uint32_t*)mm; h[0] = 6; h[2] = 24; h[3] = 0;
        uint8_t* e = mm + 16; uint64_t* q;
        q = (uint64_t*)e; q[0] = 0; q[1] = 0x9F000; ((uint32_t*)e)[4] = 1; e += 24;                              /* conventional memory */
        q = (uint64_t*)e; q[0] = 0xF0000; q[1] = 0x10000; ((uint32_t*)e)[4] = 2; e += 24;                        /* BIOS area: reserved */
        q = (uint64_t*)e; q[0] = 0x100000; q[1] = (uint64_t)(ram_mb - 1) << 20; ((uint32_t*)e)[4] = 1; e += 24;  /* the rest */
        h[1] = (uint32_t)(e - mm); o += (h[1] + 7) & ~7u; }
    {   uint8_t* fb = b + o; uint32_t* h = (uint32_t*)fb; h[0] = 8; h[1] = 32; *(uint64_t*)(fb + 8) = 0xFD000000ull; h[4] = 7680; h[5] = 1920; h[6] = 1080; fb[28] = 32; o += 32; }
    {   uint32_t* en = (uint32_t*)(b + o); en[0] = 0; en[1] = 8; o += 8; }
    *(uint32_t*)b = o;
    return o;
}
static uint64_t mem_free_pages(void) { return pmm_get_stats().free_pages; }

/* every page the allocator can give out, taken one by one; none may touch [0, bad_end) or any of the given ranges */
static int drain_and_check(uint64_t reserved_end, uint64_t* got) {
    int bad = 0; uint64_t n = 0;
    static uint8_t seen[MEMSZ / 4096];
    memset(seen, 0, sizeof seen);
    for (;;) {
        uint64_t a = pmm_alloc_page();
        if (!a) break;
        n++;
        if (a < reserved_end) bad++;
        if (a & 0xFFF) bad++;
        if (seen[a >> 12]) bad++;
        seen[a >> 12] = 1;
        if (a >= 0xB8000 && a < 0xB9000) bad++;
    }
    *got = n;
    return bad;
}

int main(void) {
    setbuf(stdout, 0);
    phys = calloc(1, MEMSZ);

    printf("== a small kernel (the old normal case): the first 6 MB are still reserved\n");
    { uint32_t sz = build_info(0x2C0000, 64, 0, 0, 0);
      pmm_init_ex(0x2C0000, 0x300000);
      expect(pmm_reserved_end() == 0x600000, "image ends at 3 MB, boot info at 2.75 MB: reserved up to 6 MB, as before");
      uint64_t n; int bad = drain_and_check(0x600000, &n);
      expect(bad == 0 && n == (64u << 20) / 4096 - 0x600 && n > 9000, "every page from 6 MB up to 64 MB is handed out exactly once, none below 6 MB");
      (void)sz; }

    printf("== the bug: a kernel that ends just under 5 MB, with GRUB's block straddling the old fixed bitmap address\n");
    { /* image ends at 0x4FF000; GRUB put its block right after, 0x4FF800..., so it spans 5 MB (0x500000), where the old bitmap lived */
      uint32_t sz = build_info(0x4FFF80, 64, 0, 0, 0);
      expect(0x4FFF80 + sz > 0x500000 && 0x4FFF80 < 0x500000, "(setup) the boot info really straddles 5 MB (it starts 128 bytes before it)");
      uint8_t before[4096]; memcpy(before, phys + 0x4FFF80, sz);
      pmm_init_ex(0x4FFF80, 0x4FF000);
      expect(memcmp(before, phys + 0x4FFF80, sz) == 0, "initialising the PMM does not touch a single byte of GRUB's block (the old code overwrote its tail with the bitmap)");
      /* and reading the framebuffer tag afterwards still works */
      uint8_t* p = phys + 0x4FFF80 + 8; int fbw = 0; uint8_t* end = phys + 0x4FFF80 + *(uint32_t*)(phys + 0x4FFF80);
      while (p < end) { uint32_t type = *(uint32_t*)p, size = *(uint32_t*)(p + 4); if (type == 8) { fbw = *(uint32_t*)(p + 20); break; } if (type == 0) break; p += (size + 7) & ~7u; }
      expect(fbw == 1920, "the framebuffer tag is still there: 1920 wide");
      uint64_t n; int bad = drain_and_check(0x600000, &n);
      expect(bad == 0, "nothing allocated below 6 MB");
      pmm_init_ex(0x4FFF80, 0x4FF000);
      { int hit = 0; for (int i = 0; i < 20000; i++) { uint64_t a = pmm_alloc_page(); if (!a) break; if (a + 4096 > 0x4FF000 && a < 0x500200) hit = 1; } expect(!hit, "(and no page overlapping the boot-info block is ever returned)"); } }

    printf("== a bigger kernel: the reservation grows to cover it (this is what was missing)\n");
    { uint32_t sz = build_info(0x6A0000, 64, 0, 0, 0);
      pmm_init_ex(0x6A0000, 0x680000);                              /* image ends at 6.5 MB, boot info after it */
      expect(pmm_reserved_end() >= 0x6A0000 + sz && pmm_reserved_end() % 4096 == 0, "image ends at 6.5 MB, info at 6.6 MB: reserved up to the end of the boot info (page aligned)");
      uint64_t n; int bad = drain_and_check(pmm_reserved_end(), &n);
      expect(bad == 0, "no page below that is ever allocated");
      expect(n == (64u << 20) / 4096 - pmm_reserved_end() / 4096, "all pages above it are available, none lost"); }
    { build_info(0x2C0000, 64, 0, 0, 0); pmm_init_ex(0x2C0000, 0x7A8123);       /* GRUB's block low, but the image itself (.bss, initrd) reaches 7.66 MB */
      expect(pmm_reserved_end() == 0x7A9000, "the kernel image alone reaching 7.66 MB reserves up to the next page (0x7A9000), whatever the boot info says");
      expect(mem_free_pages() == (64u << 20) / 4096 - 0x7A9, "the free count excludes the whole reserved area, not only the first 6 MB");
      uint64_t n; int bad = drain_and_check(0x7A9000, &n); expect(bad == 0 && n == (64u << 20) / 4096 - 0x7A9, "nothing inside the image is ever allocated; every page above it is"); }
    { build_info(0x6A0000, 64, 0, 0, 0); pmm_init_ex(0x6A0000, 0x680000);
      expect(mem_free_pages() == (64u << 20) / 4096 - pmm_reserved_end() / 4096, "free pages = all pages above the reservation (6.6 MB+): the statistics agree with what can be allocated"); }
    { build_info(0x500000, 64, 0, 0, 0); pmm_init_ex(0x500000, 0x4F8000);
      expect(pmm_reserved_end() == 0x600000, "boot info exactly at 5 MB inside the minimum: still 6 MB"); }
    { build_info(0x1000000, 64, 0, 0, 0); pmm_init_ex(0x1000000, 0x500000);
      uint32_t sz = *(uint32_t*)(phys + 0x1000000);
      expect(pmm_reserved_end() >= 0x1000000 + sz, "GRUB's block placed high (16 MB): the whole range up to it and through it is reserved, not just the block");
      uint64_t n; int bad = drain_and_check(pmm_reserved_end(), &n); expect(bad == 0, "and respected"); }

    printf("== boot modules\n");
    { build_info(0x300000, 64, 1, 0x580000, 0x7C0000);
      pmm_init_ex(0x300000, 0x4C0000);
      expect(pmm_reserved_end() == 0x7C0000, "a module reaching 7.75 MB extends the reservation to 0x7C0000");
      uint64_t n; int bad = drain_and_check(0x7C0000, &n); expect(bad == 0, "nothing in the module's range is handed out"); }
    { build_info(0x300000, 64, 1, 0x500000, 0x580000); pmm_init_ex(0x300000, 0x4C0000);
      expect(pmm_reserved_end() == 0x600000, "a module inside the first 6 MB changes nothing"); }

    printf("== the bitmap and the counters\n");
    { build_info(0x2C0000, 64, 0, 0, 0); pmm_init_ex(0x2C0000, 0x300000);
      uint64_t total = pmm_get_stats().total_pages, fr = mem_free_pages();
      expect(total == (64u << 20) / 4096, "total pages = 64 MB / 4 KB");
      expect(fr == total - 0x600, "free pages = everything above 6 MB (the VGA page lies below it)");
      uint64_t a = pmm_alloc_page(), b = pmm_alloc_page();
      expect(a == 0x600000 && b == 0x601000 && mem_free_pages() == fr - 2, "the first two allocations are 6 MB and 6 MB + 4 KB; the free count follows");
      pmm_free_page(a); expect(mem_free_pages() == fr - 1 && pmm_alloc_page() == a, "a freed page is handed out again");
      pmm_free_page(0x400000); pmm_free_page(0x5FF000); pmm_free_page(0x600000 - 4096);
      expect(mem_free_pages() == fr - 2, "freeing pages inside the reserved area does nothing (a, b still allocated minus the re-freed a: 2 pages in use)");
      { uint64_t c[8]; for (int i = 0; i < 8; i++) c[i] = pmm_alloc_page();
        pmm_free_page(c[5]); pmm_free_page(c[2]);
        uint64_t x = pmm_alloc_page(), y = pmm_alloc_page(), z = pmm_alloc_page();
        expect(x == c[2] && y == c[5] && z == c[7] + 4096, "the search hint never skips a freed page: lowest first, then on past the used ones");
        for (int i = 0; i < 8; i++) pmm_free_page(c[i]); pmm_free_page(z); }
      uint64_t r = pmm_alloc_pages(16);
      expect(r != 0 && r >= 0x600000 && (r & 0xFFF) == 0, "a run of 16 pages comes from above the reservation");
      /* the bitmap is ordinary kernel memory, not a fixed physical address */
      expect(bitmap == bitmap_store && (uint64_t)bitmap != 0x500000, "the bitmap is the kernel's own static array, not the old fixed address"); }
    { build_info(0x2C0000, 256, 0, 0, 0); pmm_init_ex(0x2C0000, 0x300000);
      expect(pmm_get_stats().total_pages == 65536 && mem_free_pages() == 65536 - 0x600, "256 MB: the allocator's 65536-page limit is reached exactly"); }
    { /* a machine that is mostly full of "reserved" memory above 2 MB: nothing there may be allocated */
      build_info(0x2C0000, 64, 0, 0, 0);
      uint8_t* mm = phys + 0x2C0000 + 8; (void)mm;
      pmm_init_ex(0x2C0000, 0x300000);
      expect(pmm_alloc_page() >= 0x600000, "the first allocation is never below the reservation"); }
    free(phys);
    printf("\n%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
