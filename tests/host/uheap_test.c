/* kernel/mm/uheap.c with a pretend page allocator and page tables. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <kernel/uheap.h>
#include <kernel/pmm.h>

int nx_supported = 1;
#define PAGES 40000
#define VPAGES (USER_HEAP_MAX / 4096)
static uint8_t used[PAGES], mem[PAGES][4096];
static uint64_t map[VPAGES];                       /* va page -> pa (0 = unmapped) */
static int allowed = PAGES, flags_ok = 1, in_kernel = 0, outside = 0;

uint64_t pmm_alloc_page(void) {
    if (!in_kernel) outside = 1;
    if (allowed <= 0) return 0;
    for (int i = 1; i < PAGES; i++) if (!used[i]) { used[i] = 1; allowed--; memset(mem[i], 0xEE, 4096); return (uint64_t)i * 4096; }
    return 0;
}
void pmm_free_page(uint64_t a) { used[a / 4096] = 0; }
pmm_stats_t pmm_get_stats(void) { pmm_stats_t s = {0}; for (int i = 1; i < PAGES; i++) s.free_pages += !used[i]; return s; }
int vmm_map(address_space_t* as, uint64_t va, uint64_t pa, uint64_t f) {
    (void)as; if (!(f & PTE_USER) || !(f & PTE_NO_EXEC)) flags_ok = 0;
    map[(va - USER_HEAP_BASE) / 4096] = pa; return 0;
}
void vmm_unmap(address_space_t* as, uint64_t va) { (void)as; map[(va - USER_HEAP_BASE) / 4096] = 0; }
uint64_t vmm_get_phys(address_space_t* as, uint64_t va) {
    (void)as; uint64_t pa = map[(va - USER_HEAP_BASE) / 4096]; return pa ? pa + (va & 4095) : 0;
}
typedef int kspace_t;
static kspace_t kspace_enter(void) { in_kernel = 1; return 0; }
static void kspace_leave(kspace_t k) { (void)k; in_kernel = 0; }
#define UHEAP_HOST
#define UHEAP_PTR(pa) (&mem[(pa) / 4096][(pa) % 4096])
#include "kernel/mm/uheap.c"

static int fails = 0;
static void check(const char* what, int ok) { printf("  %s  %s\n", ok ? "ok  " : "FAIL", what); if (!ok) fails++; }
static int in_use(void) { int n = 0; for (int i = 1; i < PAGES; i++) n += used[i]; return n; }
static uint8_t* at(uint64_t va) { return UHEAP_PTR(vmm_get_phys(0, va)); }

int main(void) {
    address_space_t as = {0}; uint64_t brk = 0;
    check("asking for 0 returns the base and maps nothing", uheap_sbrk(&as, &brk, 0) == USER_HEAP_BASE && in_use() == 0);
    check("100 bytes: one page, zeroed", uheap_sbrk(&as, &brk, 100) == USER_HEAP_BASE && in_use() == 1 && *at(USER_HEAP_BASE) == 0 && *at(USER_HEAP_BASE + 99) == 0);
    memset(at(USER_HEAP_BASE), 7, 100);
    uheap_sbrk(&as, &brk, -60); uheap_sbrk(&as, &brk, 60);
    check("bytes given back and taken again read as zero, the kept ones stay", *at(USER_HEAP_BASE + 39) == 7 && *at(USER_HEAP_BASE + 40) == 0 && *at(USER_HEAP_BASE + 99) == 0);
    uheap_sbrk(&as, &brk, 3 * 4096);
    check("growing maps only the new pages", in_use() == 4);
    uheap_sbrk(&as, &brk, -3 * 4096);
    check("shrinking frees them", in_use() == 1);
    uint64_t b = brk;
    check("below the base, above the limit and extreme values are refused, break unchanged",
          uheap_sbrk(&as, &brk, -101) == UHEAP_FAIL && uheap_sbrk(&as, &brk, (int64_t)USER_HEAP_MAX) == UHEAP_FAIL &&
          uheap_sbrk(&as, &brk, INT64_MIN) == UHEAP_FAIL && uheap_sbrk(&as, &brk, INT64_MAX) == UHEAP_FAIL && brk == b && in_use() == 1);
    allowed = 5;
    check("out of memory half way: everything mapped by that call is undone", uheap_sbrk(&as, &brk, 20 * 4096) == UHEAP_FAIL && brk == b && in_use() == 1);
    allowed = PAGES;
    check("the kernel's reserve is never taken", uheap_sbrk(&as, &brk, (PAGES - UHEAP_KEEP_FREE) * 4096LL) == UHEAP_FAIL || USER_HEAP_MAX < (PAGES - UHEAP_KEEP_FREE) * 4096ULL);
    uheap_sbrk(&as, &brk, 1 << 20);
    uheap_free(&as, &brk);
    check("a finished process gives every page back", in_use() == 0 && brk == 0);
    check("pages are user-only and no-execute, and all work ran on the kernel's tables", flags_ok && !outside);
    return fails ? 1 : 0;
}
