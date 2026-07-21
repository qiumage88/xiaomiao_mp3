#ifndef MUSECUBE_MALLOC_H

#define MUSECUBE_MALLOC_H



#include <stddef.h>

#include <stdint.h>

#include <stdlib.h>



static inline void *malloc_bsc(uint32_t bytes)

{

    return malloc((size_t)bytes);

}



static inline void free_bsc(void *ptr)

{

    free(ptr);

}



static inline void *realloc_bsc(void *ptr, uint32_t bytes)

{

    return realloc(ptr, (size_t)bytes);

}



#endif

