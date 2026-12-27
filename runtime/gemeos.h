#pragma once
#include <stddef.h>
/* Arquivo do jogo que falta: acha o idêntico que está em outro caminho.
   rel: caminho a partir da pasta do jogo, com barras normais. 1 = achou (em out). */
int rt_twin(const char *game_dir, const char *rel, char *out, size_t n);
/* VehicleParticles.template que falta: um arquivo vazio, que o jogo recusa sem fechar. */
int rt_empty_template(const char *rel, const char *cache_dir, char *out, size_t n);
