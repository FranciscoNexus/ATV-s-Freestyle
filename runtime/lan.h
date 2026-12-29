#pragma once
/* rede local: o que lan.c (dados da corrida) e net.c (pacotes) trocam entre si */
#include <stdint.h>
#define LAN_SHARE_MAX 96
int lan_share(uint8_t *out);                                  /* resumo deste aparelho para os outros; 0 = fora de sala */
void lan_shared(uint32_t ip, const uint8_t *d, int n);        /* resumo que chegou de outro aparelho */
void lan_peer_name(uint32_t ip, char *out, int n);            /* nome de quem está nesse endereço */
void lan_report(double dt);                                   /* a cada 10 s, da thread de rede */
int lan_overlay(char *out, int n, int names, int msg);        /* nomes e aviso que o app desenha por cima da corrida */
/* modo Sem Limites (semlimites.c) */
struct CPU;
int sl_open(struct CPU *c);                                   /* 1 = era a tela dele e já foi aberta */
int sl_close(struct CPU *c);
