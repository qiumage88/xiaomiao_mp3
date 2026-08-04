/**
 * @file sd_io.c
 * @brief SPI-locked SD VFS helpers (shared with music / ebook / file browser).
 */
#include "sd_io.h"

#include <stdint.h>

#include "board_spi.h"

FILE *sd_io_fopen(const char *path, const char *mode)
{
    board_spi_lock();
    board_spi_prepare_sd();
    FILE *f = fopen(path, mode);
    board_spi_unlock();
    return f;
}

size_t sd_io_fread(void *ptr, size_t size, size_t nmemb, FILE *f)
{
    board_spi_lock();
    board_spi_prepare_sd();
    size_t n = fread(ptr, size, nmemb, f);
    if (n < nmemb && ferror(f)) {
        /* Shared SPI with TFT: one CRC/timeout often recovers after CS idle. */
        clearerr(f);
        board_spi_prepare_sd();
        size_t n2 = fread((uint8_t *)ptr + n * size, size, nmemb - n, f);
        n += n2;
    }
    board_spi_unlock();
    return n;
}

size_t sd_io_fwrite(const void *ptr, size_t size, size_t nmemb, FILE *f)
{
    board_spi_lock();
    board_spi_prepare_sd();
    size_t n = fwrite(ptr, size, nmemb, f);
    board_spi_unlock();
    return n;
}

char *sd_io_fgets(char *s, int size, FILE *f)
{
    if (!s || size <= 0 || !f) {
        return NULL;
    }
    board_spi_lock();
    board_spi_prepare_sd();
    char *ret = fgets(s, size, f);
    if (!ret && ferror(f)) {
        clearerr(f);
        board_spi_prepare_sd();
        ret = fgets(s, size, f);
    }
    board_spi_unlock();
    return ret;
}

int sd_io_fseek(FILE *f, long offset, int whence)
{
    board_spi_lock();
    board_spi_prepare_sd();
    int ret = fseek(f, offset, whence);
    board_spi_unlock();
    return ret;
}

long sd_io_ftell(FILE *f)
{
    board_spi_lock();
    board_spi_prepare_sd();
    long pos = ftell(f);
    board_spi_unlock();
    return pos;
}

void sd_io_fclose(FILE *f)
{
    if (!f) {
        return;
    }
    board_spi_lock();
    board_spi_prepare_sd();
    fclose(f);
    board_spi_unlock();
}

DIR *sd_io_opendir(const char *path)
{
    board_spi_lock();
    board_spi_prepare_sd();
    DIR *d = opendir(path);
    board_spi_unlock();
    return d;
}

struct dirent *sd_io_readdir(DIR *d)
{
    board_spi_lock();
    board_spi_prepare_sd();
    struct dirent *ent = readdir(d);
    board_spi_unlock();
    return ent;
}

int sd_io_closedir(DIR *d)
{
    if (!d) {
        return -1;
    }
    board_spi_lock();
    board_spi_prepare_sd();
    int ret = closedir(d);
    board_spi_unlock();
    return ret;
}

int sd_io_stat(const char *path, struct stat *st)
{
    board_spi_lock();
    board_spi_prepare_sd();
    int ret = stat(path, st);
    board_spi_unlock();
    return ret;
}
