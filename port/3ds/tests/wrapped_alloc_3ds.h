#ifndef GTASA_3DS_WRAPPED_ALLOC_H
#define GTASA_3DS_WRAPPED_ALLOC_H

// Send a C unit's allocations to the port allocator, as the console link does.
#include <stdlib.h>

void *__wrap_malloc(size_t size);
void *__wrap_calloc(size_t count, size_t size);
void *__wrap_realloc(void *memory, size_t size);
void __wrap_free(void *memory);

#define malloc __wrap_malloc
#define calloc __wrap_calloc
#define realloc __wrap_realloc
#define free __wrap_free

#endif
