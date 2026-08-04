/**
 * @file sd_io.h
 * @brief SPI-locked SD VFS helpers (TFT + SD share one SPI bus).
 */
#pragma once

#include <dirent.h>
#include <stddef.h>
#include <stdio.h>
#include <sys/stat.h>

FILE *sd_io_fopen(const char *path, const char *mode);
size_t sd_io_fread(void *ptr, size_t size, size_t nmemb, FILE *f);
size_t sd_io_fwrite(const void *ptr, size_t size, size_t nmemb, FILE *f);
char *sd_io_fgets(char *s, int size, FILE *f);
int sd_io_fseek(FILE *f, long offset, int whence);
long sd_io_ftell(FILE *f);
void sd_io_fclose(FILE *f);

DIR *sd_io_opendir(const char *path);
struct dirent *sd_io_readdir(DIR *d);
int sd_io_closedir(DIR *d);
int sd_io_stat(const char *path, struct stat *st);
