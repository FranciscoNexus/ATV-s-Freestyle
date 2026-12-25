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
/* narrador dos vídeos */
void voz_video_open(const char *nome, uint32_t bink);
void voz_video_close(uint32_t bink);
uint32_t voz_video_has(uint32_t bink);
void voz_video_pcm(uint32_t bink, uint32_t quadro, uint32_t taxa, int16_t *x, uint32_t n);
