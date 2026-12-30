#ifndef USER_HEAP_H
#define USER_HEAP_H
/* malloc for YouOS programs, on top of SYS_SBRK. Link lib/heap.o. Blocks are 16-byte aligned (so SSE code can
 * use them). One heap per process, at most 128 MB, and less when the machine is short of memory: always check
 * for 0. All four may be called from any thread; sys_sbrk() used directly is not covered by their lock. */
#include <stddef.h>

void* malloc(size_t n);
void* calloc(size_t count, size_t size);
void* aligned_alloc(size_t align, size_t n);             /* align: a power of two up to 1 MB */
int   posix_memalign(void** out, size_t align, size_t n);
void* realloc(void* p, size_t n);
void  free(void* p);
#endif
