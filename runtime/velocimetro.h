#pragma once
#include "rt.h"
void rt_speed_tick(uint32_t race);
void rt_speed_row(CPU *c, uint32_t mv, int i);
void rt_speed_save(CPU *c, uint32_t mv);
/* 1 = mostrar; o = velocidade na unidade da tela, marcha, rpm, 1 se for mph, o que aparece (1 velocidade, 2 rotação, 4 marcha) */
int rt_speed_read(float o[5]);
