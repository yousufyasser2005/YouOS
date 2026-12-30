/* First fit over an address-ordered list of all blocks; neighbours are joined when freed, and a large free
 * block at the very top is given back to the system. */
#include <stdint.h>
#include "heap.h"
#include "mutex.h"                       /* one lock around the block list: any thread may call */
#ifndef HEAP_SBRK                       /* the host test replaces it */
#include "syscall.h"
#define HEAP_SBRK(d) sys_sbrk(d)
#endif

#define HDR      32                     /* sizeof(Block), a multiple of 16 */
#define GROW     (64 * 1024)
#define TRIM     (1024 * 1024)

typedef struct Block { size_t size; size_t used; struct Block* prev; struct Block* next; } Block;
_Static_assert(sizeof(Block) == HDR, "block header");

static Block* first;
static Block* last;
static mutex_t lock = MUTEX_INIT;

static int adjacent(const Block* a, const Block* b) { return (const uint8_t*)a + HDR + a->size == (const uint8_t*)b; }

static void join_next(Block* b) {
    Block* n = b->next;
    if (!n || n->used || !adjacent(b, n)) return;
    b->size += HDR + n->size;
    b->next = n->next;
    if (b->next) b->next->prev = b; else last = b;
}

static void split(Block* b, size_t n) {
    if (b->size < n + HDR + 16) return;
    Block* r = (Block*)((uint8_t*)b + HDR + n);
    r->size = b->size - n - HDR; r->used = 0; r->prev = b; r->next = b->next;
    if (r->next) r->next->prev = r; else last = r;
    b->next = r; b->size = n;
    join_next(r);
}

static Block* grow(size_t n) {
    size_t want = (n + HDR + GROW - 1) & ~(size_t)(GROW - 1);
    void* m = HEAP_SBRK((int64_t)want);
    if (m == (void*)-1) {                              /* near the limit: ask for just what is needed */
        want = n + HDR;
        m = HEAP_SBRK((int64_t)want);
        if (m == (void*)-1) return 0;
    }
    Block* b = (Block*)m;
    b->size = want - HDR; b->used = 0; b->prev = last; b->next = 0;
    if (last) last->next = b; else first = b;
    last = b;
    if (b->prev && !b->prev->used && adjacent(b->prev, b)) { b = b->prev; join_next(b); }
    return b;
}

static void* take(size_t n) {
    if (n > ((size_t)1 << 30)) return 0;
    n = n ? (n + 15) & ~(size_t)15 : 16;
    Block* b = first;
    while (b && (b->used || b->size < n)) b = b->next;
    if (!b) b = grow(n);
    if (!b) return 0;
    split(b, n);
    b->used = 1;
    return (uint8_t*)b + HDR;
}

static void give_back(void* p) {
    Block* b = (Block*)((uint8_t*)p - HDR);
    b->used = 0;
    join_next(b);
    if (b->prev && !b->prev->used && adjacent(b->prev, b)) { b = b->prev; join_next(b); }
    if (!b->next && b->size >= TRIM && (uint8_t*)b + HDR + b->size == (uint8_t*)HEAP_SBRK(0)) {
        Block* prev = b->prev;
        if (HEAP_SBRK(-(int64_t)(HDR + b->size)) != (void*)-1) {
            last = prev;
            if (prev) prev->next = 0; else first = 0;
        }
    }
}

void* malloc(size_t n) {
    mutex_lock(&lock);
    void* p = take(n);
    mutex_unlock(&lock);
    return p;
}

void free(void* p) {
    if (!p) return;
    mutex_lock(&lock);
    give_back(p);
    mutex_unlock(&lock);
}

/* A block whose memory starts at a multiple of `align` (a power of two): taken with room to spare, then the part in
 * front becomes a free block of its own, so free() and realloc() need to know nothing about it. */
static void* take_aligned(size_t align, size_t n) {
    if (align <= 16) return take(n);
    if (align > ((size_t)1 << 20) || n > ((size_t)1 << 30)) return 0;
    uint8_t* p = take(n + align + HDR + 16);
    if (!p) return 0;
    Block* b = (Block*)(p - HDR);
    uint8_t* a = (uint8_t*)(((uintptr_t)p + HDR + 16 + align - 1) & ~(uintptr_t)(align - 1));
    Block* r = (Block*)(a - HDR);
    r->size = (size_t)(p + b->size - a); r->used = 1; r->prev = b; r->next = b->next;
    if (r->next) r->next->prev = r; else last = r;
    b->next = r;
    b->size = (size_t)((uint8_t*)r - p);
    b->used = 0;
    if (b->prev && !b->prev->used && adjacent(b->prev, b)) join_next(b->prev);
    split(r, n ? (n + 15) & ~(size_t)15 : 16);
    return a;
}

void* aligned_alloc(size_t align, size_t n) {
    if (!align || (align & (align - 1))) return 0;
    mutex_lock(&lock);
    void* p = take_aligned(align, n);
    mutex_unlock(&lock);
    return p;
}

int posix_memalign(void** out, size_t align, size_t n) {
    if (align < sizeof(void*) || (align & (align - 1))) return 22;   /* EINVAL */
    void* p = aligned_alloc(align, n);
    if (!p) return 12;                                               /* ENOMEM */
    *out = p;
    return 0;
}

void* calloc(size_t count, size_t size) {
    if (size && count > (size_t)-1 / size) return 0;
    size_t n = count * size;
    uint8_t* p = malloc(n);
    if (p) for (size_t i = 0; i < n; i++) p[i] = 0;
    return p;
}

void* realloc(void* p, size_t n) {
    if (!p) return malloc(n);
    if (!n) { free(p); return 0; }
    Block* b = (Block*)((uint8_t*)p - HDR);
    size_t want = (n + 15) & ~(size_t)15;
    if (want < n) return 0;
    mutex_lock(&lock);
    if (want > b->size) join_next(b);                  /* grow in place when the next block is free */
    int fits = want <= b->size;
    if (fits) split(b, want);
    mutex_unlock(&lock);
    if (fits) return p;
    uint8_t* q = malloc(n);
    if (!q) return 0;
    for (size_t i = 0; i < b->size; i++) q[i] = ((uint8_t*)p)[i];
    free(p);
    return q;
}
