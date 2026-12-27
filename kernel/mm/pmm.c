#include <kernel/pmm.h>
#include <kernel/vga.h>

#ifndef PMM_PHYS                                   /* physical address -> pointer: the identity in the kernel (the host tests map it into an array) */
#define PMM_PHYS(a) ((uint8_t*)(uint64_t)(a))
#endif
#define MAX_PAGES    65536      /* 256MB / 4KB = 65536 pages max */
#define PMM_MIN_RESERVED 0x600000ULL   /* never reserve less than the first 6 MB (early boot structures live there) */

/* The bitmap lives in the kernel's own .bss. It used to sit at a fixed physical address (5 MB), which the kernel image
 * had quietly grown towards; a fixed address can collide with the image or with GRUB's information block, a .bss
 * array cannot. */
static uint8_t   bitmap_store[MAX_PAGES / 8];
static uint8_t*  bitmap      = bitmap_store;
static uint64_t  reserved_end = PMM_MIN_RESERVED;
static uint64_t  total_pages = 0;
static uint64_t  free_pages  = 0;
static uint64_t  search_from = 0;       /* no page below this one is free: allocation need not look there */

static inline void bitmap_set(uint64_t pfn)   { if(pfn<MAX_PAGES) bitmap[pfn/8] |=  (1<<(pfn%8)); }
static inline void bitmap_clear(uint64_t pfn) { if(pfn<MAX_PAGES) bitmap[pfn/8] &= ~(1<<(pfn%8)); }
static inline int  bitmap_test(uint64_t pfn)  { if(pfn>=MAX_PAGES) return 1; return (bitmap[pfn/8]>>(pfn%8))&1; }

uint64_t pmm_reserved_end(void) { return reserved_end; }

static uint64_t page_up(uint64_t a) { return (a + PAGE_SIZE - 1) & ~(uint64_t)(PAGE_SIZE - 1); }

void pmm_init_ex(uint64_t mb2_info_addr, uint64_t kernel_end)
{
    total_pages = 0; free_pages = 0; search_from = 0;               /* start from zero: initialising must not depend on earlier state */
    /* Mark everything used */
    for (uint64_t i = 0; i < MAX_PAGES/8; i++) bitmap[i] = 0xFF;

    uint8_t*   mb2        = PMM_PHYS(mb2_info_addr);
    uint32_t   total_size = *(uint32_t*)mb2;
    mb2_tag_t* tag        = (mb2_tag_t*)(mb2 + 8);

    /* What must never be handed out: the kernel image (all of it: code, data, .bss, the embedded initrd), GRUB's
     * information block (the framebuffer and the memory map are read from it long after this function returns) and any
     * boot module. At least the first 6 MB, more when they reach further. */
    reserved_end = PMM_MIN_RESERVED;
    if (page_up(kernel_end) > reserved_end) reserved_end = page_up(kernel_end);
    if (page_up(mb2_info_addr + total_size) > reserved_end) reserved_end = page_up(mb2_info_addr + total_size);

    while ((uint8_t*)tag < mb2 + total_size) {
        if (tag->type == MB2_TAG_END) break;

        if (tag->type == MB2_TAG_MEMMAP) {
            mb2_tag_memmap_t* mt  = (mb2_tag_memmap_t*)tag;
            uint8_t* ep  = (uint8_t*)mt + sizeof(mb2_tag_memmap_t);
            uint8_t* end = (uint8_t*)tag + tag->size;

            while (ep < end) {
                mb2_memmap_entry_t* e = (mb2_memmap_entry_t*)ep;

                /* Only count memory below 1GB */
                if (e->base_addr < 0x40000000ULL) {
                    uint64_t region_end = e->base_addr + e->length;
                    if (region_end > 0x40000000ULL)
                        region_end = 0x40000000ULL;

                    uint64_t pfn_end = ADDR_TO_PFN(region_end);
                    if (pfn_end > MAX_PAGES) pfn_end = MAX_PAGES;
                    if (pfn_end > total_pages) total_pages = pfn_end;

                    if (e->type == MB2_MEM_AVAILABLE) {
                        uint64_t pfn_start = ADDR_TO_PFN(e->base_addr);
                        for (uint64_t pfn = pfn_start; pfn < pfn_end; pfn++) {
                            bitmap_clear(pfn);
                            free_pages++;
                        }
                    }
                }
                ep += mt->entry_size;
            }
        }

        if (tag->type == MB2_TAG_MODULE) {
            uint64_t me = ((mb2_tag_module_t*)tag)->mod_end;
            if (page_up(me) > reserved_end) reserved_end = page_up(me);
        }

        uint32_t next = tag->size;
        if (next % 8) next += 8 - (next % 8);
        tag = (mb2_tag_t*)((uint8_t*)tag + next);
    }

    /* Reserve everything below reserved_end (kernel image + boot info + modules, at least 6 MB) */
    for (uint64_t pfn = 0; pfn < ADDR_TO_PFN(reserved_end); pfn++) {
        if (!bitmap_test(pfn)) { bitmap_set(pfn); free_pages--; }
    }

    /* Reserve VGA buffer */
    if (!bitmap_test(ADDR_TO_PFN(0xB8000))) {
        bitmap_set(ADDR_TO_PFN(0xB8000));
        free_pages--;
    }
}

uint64_t pmm_alloc_page(void)
{
    uint64_t pfn = ADDR_TO_PFN(reserved_end);
    if (search_from > pfn) pfn = search_from;
    for (; pfn < total_pages; pfn++) {
        if (!bitmap_test(pfn)) {
            bitmap_set(pfn);
            free_pages--;
            search_from = pfn + 1;
            return PFN_TO_ADDR(pfn);
        }
    }
    search_from = total_pages;
    return 0;
}

uint64_t pmm_alloc_pages(size_t n)
{
    uint64_t start = 0; size_t count = 0;
    for (uint64_t pfn = ADDR_TO_PFN(reserved_end); pfn < total_pages; pfn++) {
        if (!bitmap_test(pfn)) {
            if (count == 0) start = pfn;
            if (++count == n) {
                for (uint64_t i = start; i < start+n; i++) { bitmap_set(i); free_pages--; }
                return PFN_TO_ADDR(start);
            }
        } else { count = 0; }
    }
    return 0;
}

void pmm_free_page(uint64_t addr)
{
    uint64_t pfn = ADDR_TO_PFN(addr);
    if (pfn < ADDR_TO_PFN(reserved_end) || pfn >= total_pages) return;
    if (bitmap_test(pfn)) { bitmap_clear(pfn); free_pages++; if (pfn < search_from) search_from = pfn; }
}

pmm_stats_t pmm_get_stats(void)
{
    pmm_stats_t s;
    s.total_pages = total_pages;
    s.free_pages  = free_pages;
    s.used_pages  = total_pages - free_pages;
    s.total_bytes = total_pages * PAGE_SIZE;
    return s;
}

#ifndef PMM_NO_LINKER_SYMBOLS      /* (the host tests compile this file without the kernel's linker script) */
extern uint8_t _kernel_end[];     /* kernel/linker.ld: the end of the whole image, initrd included */
void pmm_init(uint64_t mb2_info_addr) { pmm_init_ex(mb2_info_addr, (uint64_t)_kernel_end); }
#endif
