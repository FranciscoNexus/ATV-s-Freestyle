#pragma once
/* Winsock do jogo sobre a rede local do aparelho (net.c) */
#include "cpu.h"
#define NET_FUNCS(X) \
    X(WSAStartup) X(WSACleanup) X(WSAGetLastError) X(socket) X(WSASocketA) X(closesocket) X(bind) X(getsockname) X(connect) \
    X(setsockopt) X(ioctlsocket) X(sendto) X(send) X(recvfrom) X(recv) X(WSASendTo) X(WSARecvFrom) X(WSAGetOverlappedResult) \
    X(WSAWaitForMultipleEvents) X(WSAIoctl) X(select) X(__WSAFDIsSet) X(htons) X(htonl) X(inet_addr) X(inet_ntoa) X(gethostbyname)
#define NET_DECL(n) void n_##n(CPU *c);
NET_FUNCS(NET_DECL)
/* imports.c: eventos do jogo usados pela rede */
void rt_set_event(uint32_t h);
int rt_event_ready(uint32_t h, int tid);
void net_prepare(void);
