#pragma once
#include <stdint.h>
#include <stdio.h>
/* Dublagem do narrador: ver voz.c */
int voz_is_speech(const char *path);
int voz_open(const char *path, FILE *f);          /* 1 = este arquivo passa a ser lido por voz_read */
int64_t voz_size(void);
size_t voz_read(FILE *f, int64_t at, void *out, size_t n);
int32_t voz_map(int32_t i);
void rt_voz_set(int on);
