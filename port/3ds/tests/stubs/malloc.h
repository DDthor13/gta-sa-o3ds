#ifndef GTASA_3DS_HOST_STUB_MALLOC_H
#define GTASA_3DS_HOST_STUB_MALLOC_H

#include <stdlib.h>

struct mallinfo {
    size_t arena;
    size_t ordblks;
    size_t smblks;
    size_t hblks;
    size_t hblkhd;
    size_t usmblks;
    size_t fsmblks;
    size_t uordblks;
    size_t fordblks;
    size_t keepcost;
};

extern "C" struct mallinfo mallinfo();

#endif
