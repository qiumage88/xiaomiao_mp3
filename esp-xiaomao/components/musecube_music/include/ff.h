#ifndef MUSECUBE_FF_SHIM_H
#define MUSECUBE_FF_SHIM_H

#include <stdint.h>
#include <stdio.h>

#include "sd_io.h"

typedef FILE FIL;
typedef uint32_t UINT;
typedef uint32_t DWORD;
typedef int FRESULT;

#define FR_OK       0
#define FA_READ     0

static inline FRESULT f_open(FIL *fp, const char *path, int mode)
{
    (void)mode;
    return fp ? FR_OK : -1;
}

static inline FRESULT f_read(FIL *fp, void *buf, UINT len, UINT *br)
{
    if (!fp || !br) {
        return -1;
    }
    *br = (UINT)sd_io_fread(buf, 1, len, fp);
    return FR_OK;
}

static inline FRESULT f_lseek(FIL *fp, long offset)
{
    return sd_io_fseek(fp, offset, SEEK_SET) == 0 ? FR_OK : -1;
}

static inline long f_tell(FIL *fp)
{
    return sd_io_ftell(fp);
}

static inline long f_size(FIL *fp)
{
    if (!fp) {
        return 0;
    }
    long cur = sd_io_ftell(fp);
    sd_io_fseek(fp, 0, SEEK_END);
    long sz = sd_io_ftell(fp);
    sd_io_fseek(fp, cur, SEEK_SET);
    return sz;
}

static inline FRESULT f_close(FIL *fp)
{
    sd_io_fclose(fp);
    return FR_OK;
}

#endif
