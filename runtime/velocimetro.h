#pragma once
#include "rt.h"
void rt_speed_tick(uint32_t race);
void rt_speed_open(CPU *c, uint32_t tela);
/* 1 = mostrar; o = velocidade na unidade da tela, marcha, rpm, 1 se for mph */
int rt_speed_read(float o[4]);
