#include <kernel/uheap.h>
#include <kernel/pmm.h>
#ifndef UHEAP_HOST                      /* tests/host/uheap_test.c supplies its own */
#include <kernel/kspace.h>
#define UHEAP_PTR(pa) ((uint8_t*)(pa))
#endif

static uint64_t page_up(uint64_t a) { return (a + PAGE_SIZE - 1) & ~(uint64_t)(PAGE_SIZE - 1); }

static void unmap_range(address_space_t* as, uint64_t from, uint64_t to) {
    for (uint64_t va = from; va < to; va += PAGE_SIZE) {
        uint64_t pa = vmm_get_phys(as, va);
        if (!pa) continue;
        vmm_unmap(as, va);
        pmm_free_page(pa);
    }
}

static int map_range(address_space_t* as, uint64_t from, uint64_t to) {
    uint64_t flags = PTE_PRESENT | PTE_WRITABLE | PTE_USER | (nx_supported ? PTE_NO_EXEC : 0);
    for (uint64_t va = from; va < to; va += PAGE_SIZE) {
        uint64_t pa = pmm_alloc_page();
        if (pa) {
            uint8_t* p = UHEAP_PTR(pa);
            for (int i = 0; i < PAGE_SIZE; i++) p[i] = 0;
            if (vmm_map(as, va, pa, flags) == 0) continue;
            pmm_free_page(pa);
        }
        unmap_range(as, from, va);
        return -1;
    }
    return 0;
}

int uheap_map(address_space_t* as, uint64_t from, uint64_t to) {
    kspace_t k = kspace_enter();
    int r = -1;
    if (pmm_get_stats().free_pages >= (to - from) / PAGE_SIZE + UHEAP_KEEP_FREE) r = map_range(as, from, to);
    kspace_leave(k);
    return r;
}

void uheap_unmap(address_space_t* as, uint64_t from, uint64_t to) {
    kspace_t k = kspace_enter();
    unmap_range(as, from, to);
    kspace_leave(k);
}

void uheap_poke(address_space_t* as, uint64_t va, uint64_t value) {
    kspace_t k = kspace_enter();
    uint64_t pa = vmm_get_phys(as, va);
    if (pa) *(uint64_t*)UHEAP_PTR(pa) = value;
    kspace_leave(k);
}

uint64_t uheap_sbrk(address_space_t* as, uint64_t* brk, int64_t delta) {
    uint64_t old = *brk ? *brk : USER_HEAP_BASE;
    uint64_t used = old - USER_HEAP_BASE;
    if (delta == 0) return old;
    if (delta > 0 && (uint64_t)delta > USER_HEAP_MAX - used) return UHEAP_FAIL;
    if (delta < 0 && 0 - (uint64_t)delta > used) return UHEAP_FAIL;

    uint64_t next = old + (uint64_t)delta;
    uint64_t old_top = page_up(old), new_top = page_up(next);
    uint64_t result = old;

    kspace_t k = kspace_enter();
    if (delta > 0) {
        uint64_t need = (new_top - old_top) / PAGE_SIZE;
        if (need && pmm_get_stats().free_pages < need + UHEAP_KEEP_FREE) result = UHEAP_FAIL;
        else if (map_range(as, old_top, new_top) != 0) result = UHEAP_FAIL;
        else if (old < old_top) {
            /* the rest of the page the old break was in: it may hold what was there before a shrink */
            uint8_t* p = UHEAP_PTR(vmm_get_phys(as, old));
            uint64_t n = (next < old_top ? next : old_top) - old;
            for (uint64_t i = 0; i < n; i++) p[i] = 0;
        }
    } else {
        unmap_range(as, new_top, old_top);
    }
    kspace_leave(k);

    if (result != UHEAP_FAIL) *brk = next;
    return result;
}

void uheap_free(address_space_t* as, uint64_t* brk) {
    if (!*brk) return;
    kspace_t k = kspace_enter();
    unmap_range(as, USER_HEAP_BASE, page_up(*brk));
    kspace_leave(k);
    *brk = 0;
}
