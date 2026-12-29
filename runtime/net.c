/* Rede local: as funções do Winsock que o jogo usa (Quazal Net-Z), sobre os
   sockets do Android. Só UDP e só endereços da rede local: não há consulta de
   nomes na internet nem conexão para fora, mesmo que o jogo peça.

   O Net-Z recebe com E/S sobreposta (WSARecvFrom + evento). Aqui um pedido que
   não tem dados na hora fica numa lista e uma thread própria o completa quando
   o pacote chega; o envio é sempre feito na hora.

   O anúncio de partidas vai para 255.255.255.255. Com o roteador do próprio
   celular ou os dados móveis ligados, o Android pode mandar isso pela placa
   errada; por isso o envio é repetido no endereço de difusão de cada rede local. */
#define _GNU_SOURCE
#include <math.h>
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include "rt.h"
#include "diag.h"
#include "net.h"
#include "lan.h"

/* erros do Winsock */
enum { W_EINTR = 10004, W_EACCES = 10013, W_EINVAL = 10022, W_EMFILE = 10024, W_EWOULDBLOCK = 10035,
       W_ENOTSOCK = 10038, W_EMSGSIZE = 10040, W_EPROTONOSUPPORT = 10043, W_EADDRINUSE = 10048,
       W_EADDRNOTAVAIL = 10049, W_ENETDOWN = 10050, W_ENETUNREACH = 10051, W_ECONNRESET = 10054, W_ENOBUFS = 10055,
       W_ENOTCONN = 10057, W_ECONNREFUSED = 10061, W_EHOSTUNREACH = 10065, W_HOSTNOTFOUND = 11001,
       W_ABORTED = 995, W_IO_INCOMPLETE = 996, W_IO_PENDING = 997 };
#define SOCKET_ERROR 0xFFFFFFFFu
static __thread uint32_t net_err;

static uint32_t werr(int e) {
    switch (e) {
    case EINTR: return W_EINTR;
    case EBADF: return W_ENOTSOCK;
    case EACCES: case EPERM: return W_EACCES;
    case EMFILE: case ENFILE: return W_EMFILE;
    case EAGAIN: return W_EWOULDBLOCK;
    case EMSGSIZE: return W_EMSGSIZE;
    case EADDRINUSE: return W_EADDRINUSE;
    case EADDRNOTAVAIL: return W_EADDRNOTAVAIL;
    case ENETDOWN: return W_ENETDOWN;
    case ENETUNREACH: return W_ENETUNREACH;
    case ECONNRESET: return W_ECONNRESET;
    case ENOBUFS: case ENOMEM: return W_ENOBUFS;
    case ENOTCONN: case EDESTADDRREQ: return W_ENOTCONN;
    case ECONNREFUSED: return W_ECONNREFUSED;
    case EHOSTUNREACH: return W_EHOSTUNREACH;
    default: return W_EINVAL;
    }
}

/* ---------- sockets e pedidos de recepção pendentes ---------- */
#define SOCK_BASE 0x00070000u
#define MAX_SOCK 64
#define MAX_PEND 128
typedef struct { int used, fd, blocking; uint16_t port; } Sock;
typedef struct { int used, si; uint32_t buf, len, from, fromlen, ov; uint64_t seq; } Pend;
static Sock socks[MAX_SOCK];
static Pend pends[MAX_PEND];
static uint64_t pend_seq;
static pthread_mutex_t net_mu = PTHREAD_MUTEX_INITIALIZER;     /* sockets, pedidos e contadores */
static pthread_mutex_t done_mu = PTHREAD_MUTEX_INITIALIZER;    /* "algum pedido terminou" */
static pthread_cond_t done_cv = PTHREAD_COND_INITIALIZER;
static uint64_t done_gen;
static int wake_fd[2] = { -1, -1 };
static int nsock;

/* com net_mu */
static Sock *sock_get(uint32_t s) {
    uint32_t i = (s - SOCK_BASE) / 4;
    if (s < SOCK_BASE || (s & 3) || i >= MAX_SOCK || !socks[i].used) { net_err = W_ENOTSOCK; return NULL; }
    return &socks[i];
}
static int sock_fd(uint32_t s) {
    pthread_mutex_lock(&net_mu);
    Sock *k = sock_get(s); int fd = k ? k->fd : -1;
    pthread_mutex_unlock(&net_mu);
    return fd;
}

/* ---------- contadores para o log ---------- */
#define MAX_PEER 24
typedef struct {
    uint32_t ip; uint16_t port; uint32_t rx, tx; int si; double rx_t, quiet;   /* quiet = maior silêncio na janela */
    uint32_t pings, pongs; double rtt, rtt2, rtt_max;                           /* medição do atraso na janela */
} Peer;
static Peer peers[MAX_PEER];
static uint32_t st_tx, st_rx, st_txb, st_rxb, st_err, st_drop;
static double st_t;

static const char *ip_str(uint32_t ip, char b[INET_ADDRSTRLEN]) { inet_ntop(AF_INET, &ip, b, INET_ADDRSTRLEN); return b; }
static int is_private(uint32_t ip) {
    uint32_t h = ntohl(ip);
    return h >> 24 == 10 || h >> 20 == 0xAC1 || h >> 16 == 0xC0A8 || h >> 16 == 0xA9FE || h >> 24 == 127;
}
/* com net_mu. Os primeiros pacotes de cada aparelho vão para o log; depois só o resumo */
static void count_pkt(int rx, const struct sockaddr_in *a, const uint8_t *d, int n, uint16_t lport) {
    if (rx) { st_rx++; st_rxb += (uint32_t)n; } else { st_tx++; st_txb += (uint32_t)n; }
    Peer *p = NULL;
    for (int i = 0; i < MAX_PEER && !p; i++) {
        if (!peers[i].ip) { peers[i].ip = a->sin_addr.s_addr; peers[i].port = a->sin_port; }
        if (peers[i].ip == a->sin_addr.s_addr && peers[i].port == a->sin_port) p = &peers[i];
    }
    if (p && rx) {
        double now = diag_now();
        if (p->rx_t && now - p->rx_t > p->quiet) p->quiet = now - p->rx_t;
        p->rx_t = now;
        for (int i = 0; i < MAX_SOCK; i++) if (socks[i].used && socks[i].port == lport) { p->si = i; break; }
    }
    uint32_t k = p ? rx ? ++p->rx : ++p->tx : 99;
    if (k <= 8) {
        char ip[INET_ADDRSTRLEN], hx[40]; int m = n < 12 ? n : 12; hx[0] = 0;
        for (int i = 0; i < m; i++) snprintf(hx + 3 * i, 4, " %02x", d[i]);
        diag("rede", "%s %s:%u (porta daqui %u): %d bytes, nº %u:%s", rx ? "recebido de" : "enviado para",
             ip_str(a->sin_addr.s_addr, ip), ntohs(a->sin_port), lport, n, k, hx);
    }
    double t = diag_now();
    if (t - st_t >= 10) {
        if (st_t > 0) diag("rede", "em %.0f s: enviados %u (%u KB), recebidos %u (%u KB), erros %u, barrados %u, sockets %d",
                           t - st_t, st_tx, st_txb >> 10, st_rx, st_rxb >> 10, st_err, st_drop, nsock);
        st_t = t; st_tx = st_rx = st_txb = st_rxb = st_err = st_drop = 0;
    }
}

/* ---------- medição do atraso ----------
   O jogo não informa atraso nem perda. Duas vezes por segundo, dentro de uma sala,
   vai um pacote nosso para cada aparelho, pelo mesmo caminho dos pacotes do jogo;
   o outro devolve na hora. O pacote leva também o resumo da corrida (lan.c). Quem
   recebe o retira antes de o jogo ver. Formato: "ATVp", tipo, 3 zeros, hora em
   microssegundos (8 bytes), resumo. */
#define PING_HDR 16
#define GAME_PORT 9103
static double ping_at, rep_at;
static int is_ping(const uint8_t *d, int n) { return n >= PING_HDR && !memcmp(d, "ATVp", 4) && (d[4] == 1 || d[4] == 2); }
/* com net_mu */
static void ping_rx(Sock *k, const struct sockaddr_in *a, const uint8_t *d, int n) {
    if (n > PING_HDR + LAN_SHARE_MAX || !is_private(a->sin_addr.s_addr)) return;
    if (d[4] == 1) {
        uint8_t r[PING_HDR]; memcpy(r, d, PING_HDR); r[4] = 2;
        if (sendto(k->fd, r, sizeof r, MSG_DONTWAIT | MSG_NOSIGNAL, (const struct sockaddr *)a, sizeof *a) < 0) st_err++;
        lan_shared(a->sin_addr.s_addr, d + PING_HDR, n - PING_HDR);
        return;
    }
    uint64_t us; memcpy(&us, d + 8, 8);
    double v = diag_now() - (double)us * 1e-6;
    if (!(v >= 0 && v < 10)) return;
    for (int i = 0; i < MAX_PEER; i++) if (peers[i].ip == a->sin_addr.s_addr && peers[i].port == a->sin_port) {
        Peer *p = &peers[i]; p->pongs++; p->rtt += v; p->rtt2 += v * v; if (v > p->rtt_max) p->rtt_max = v;
    }
}
/* com net_mu: devolve quantos ms faltam para o próximo (-1 = fora de sala) */
static int ping_step(void) {
    uint8_t b[PING_HDR + LAN_SHARE_MAX]; double t = diag_now();
    if (!nsock) return -1;
    if (t < ping_at) return (int)((ping_at - t) * 1000) + 1;
    ping_at = t + 0.5;
    int n = lan_share(b + PING_HDR);
    if (n) {
        uint64_t us = (uint64_t)(t * 1e6);
        memset(b, 0, PING_HDR); memcpy(b, "ATVp", 4); b[4] = 1; memcpy(b + 8, &us, 8);
        for (int i = 0; i < MAX_PEER; i++) {
            Peer *p = &peers[i];
            if (!p->ip || ntohs(p->port) != GAME_PORT || !p->rx_t || t - p->rx_t > 10 || !socks[p->si].used) continue;
            struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = p->port }; a.sin_addr.s_addr = p->ip;
            if (sendto(socks[p->si].fd, b, (size_t)(PING_HDR + n), MSG_DONTWAIT | MSG_NOSIGNAL, (struct sockaddr *)&a, sizeof a) < 0) st_err++;
            p->pings++;
        }
    }
    if (t - rep_at >= 10) {
        for (int i = 0; i < MAX_PEER; i++) {
            Peer *p = &peers[i]; char ip[INET_ADDRSTRLEN], nm[20];
            if (p->pings) {
                lan_peer_name(p->ip, nm, sizeof nm);
                double m = p->pongs ? p->rtt / p->pongs : 0, sd = p->pongs ? p->rtt2 / p->pongs - m * m : 0;
                uint32_t lost = p->pings > p->pongs ? p->pings - p->pongs : 0;
                diag("atraso", "%s (%s): ida e volta média %.0f ms, maior %.0f ms, variação %.0f ms; perdidos %u de %u; maior silêncio %.2f s",
                     nm[0] ? nm : "aparelho", ip_str(p->ip, ip), m * 1000, p->rtt_max * 1000, sd > 0 ? sqrt(sd) * 1000 : 0, lost, p->pings, p->quiet);
            }
            p->pings = p->pongs = 0; p->rtt = p->rtt2 = p->rtt_max = p->quiet = 0;
        }
        if (n) lan_report(rep_at ? t - rep_at : 0);
        rep_at = t;
    }
    return 500;
}

/* ---------- redes locais do aparelho ---------- */
typedef struct { char name[IFNAMSIZ]; uint32_t ip, mask, brd; } LanIf;
#define MAX_IF 8
static LanIf ifs[MAX_IF];
static int nifs = -1;
static double ifs_t;

/* Wi-Fi, roteador do celular, cabo: rede com difusão e endereço privado. Dados
   móveis e VPN ficam de fora (não têm difusão, ou o nome é conhecido). */
static int lan_name_ok(const char *n) {
    static const char *const NO[] = { "rmnet", "r_rmnet", "ccmni", "pdp", "seth", "tun", "ppp", "dummy", "clat", "v4-" };
    for (size_t i = 0; i < sizeof NO / sizeof NO[0]; i++) if (!strncmp(n, NO[i], strlen(NO[i]))) return 0;
    return 1;
}
/* com net_mu */
static void ifs_refresh(int force) {
    double t = diag_now();
    if (!force && nifs >= 0 && t - ifs_t < 3) return;
    LanIf v[MAX_IF]; int n = 0;
    memset(v, 0, sizeof v);
    struct ifaddrs *ia = NULL;
    if (getifaddrs(&ia) != 0) diag("rede", "não consegui listar as redes: %s", strerror(errno));
    /* duas voltas: Wi-Fi primeiro, porque é o endereço que o jogo anuncia aos outros */
    for (int pass = 0; pass < 2; pass++) for (struct ifaddrs *p = ia; p && n < MAX_IF; p = p->ifa_next) {
        if (!p->ifa_addr || p->ifa_addr->sa_family != AF_INET || !p->ifa_netmask) continue;
        if (!(p->ifa_flags & IFF_UP) || !(p->ifa_flags & IFF_BROADCAST) || (p->ifa_flags & IFF_LOOPBACK)) continue;
        uint32_t ip = ((struct sockaddr_in *)p->ifa_addr)->sin_addr.s_addr, mk = ((struct sockaddr_in *)p->ifa_netmask)->sin_addr.s_addr;
        if (!is_private(ip) || !lan_name_ok(p->ifa_name) || (strncmp(p->ifa_name, "wlan", 4) != 0) != pass) continue;
        snprintf(v[n].name, sizeof v[n].name, "%s", p->ifa_name);
        v[n].ip = ip; v[n].mask = mk; v[n].brd = (ip & mk) | ~mk; n++;
    }
    if (ia) freeifaddrs(ia);
    ifs_t = t;
    if (n == nifs && !memcmp(v, ifs, sizeof v)) return;
    memcpy(ifs, v, sizeof v); nifs = n;
    if (!n) diag("rede", "nenhuma rede local (Wi-Fi ou roteador do celular) encontrada");
    for (int i = 0; i < n; i++) {
        char a[INET_ADDRSTRLEN], b[INET_ADDRSTRLEN];
        diag("rede", "rede local %d: %s, endereço %s, difusão %s", i + 1, v[i].name, ip_str(v[i].ip, a), ip_str(v[i].brd, b));
    }
}

/* ---------- ligação com o Android ---------- */
#if defined(__ANDROID__) && !defined(ATV_HEADLESS)
#include <SDL2/SDL_system.h>
#include <android/multinetwork.h>
#include <jni.h>
/* A rede Wi-Fi escolhida pela MainActivity. Sem isto, um Wi-Fi sem internet
   perde para os dados móveis e o pacote nem sai para a rede local. */
static volatile uint64_t wifi_net;
JNIEXPORT void JNICALL Java_com_atvsfreestyle_MainActivity_nativeSetWifi(JNIEnv *e, jclass c, jlong h) {
    (void)e; (void)c;
    if (wifi_net != (uint64_t)h) diag("rede", h ? "Wi-Fi conectado" : "sem conexão Wi-Fi (o roteador do celular também serve)");
    wifi_net = (uint64_t)h;
}
static void use_wifi(int fd) {
    if (wifi_net && android_setsocknetwork((net_handle_t)wifi_net, fd) != 0) diag("rede", "não consegui prender o socket ao Wi-Fi: %s", strerror(errno));
}
/* pede à MainActivity para receber difusão pelo Wi-Fi (o Android a filtra) enquanto houver socket aberto */
static void lan_active(int on) {
    JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
    jobject act = (jobject)SDL_AndroidGetActivity();
    if (!env || !act) return;
    jclass k = (*env)->GetObjectClass(env, act);
    jmethodID m = (*env)->GetMethodID(env, k, "lanActive", "(Z)V");
    if (m) (*env)->CallVoidMethod(env, act, m, (jboolean)(on != 0));
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    (*env)->DeleteLocalRef(env, k); (*env)->DeleteLocalRef(env, act);
}
#else
static void use_wifi(int fd) { (void)fd; }
static void lan_active(int on) { (void)on; }
#endif
/* o jogador entrou no modo de rede: o Wi-Fi já fica acordado antes da primeira
   procura (a MainActivity só o solta um tempo depois do "desligar") */
void net_prepare(void) { lan_active(1); if (!nsock) lan_active(0); }

/* ---------- E/S sobreposta ----------
   OVERLAPPED do jogo: +0 situação, +4 bytes, +16 evento */
#define ST_PENDING 0x103u
static void ov_done(uint32_t ov, uint32_t err, uint32_t bytes) {
    WR32(ov + 4, bytes);
    uint32_t ev = RD32(ov + 16);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    WR32(ov, err ? 0xC0000000u | err : 0);
    if (ev) rt_set_event(ev);
    pthread_mutex_lock(&done_mu); done_gen++; pthread_cond_broadcast(&done_cv); pthread_mutex_unlock(&done_mu);
}
static void put_addr(uint32_t dst, uint32_t dlen, const struct sockaddr_in *a) {
    if (!dst) return;
    memset(M + dst, 0, 16);
    WR16(dst, AF_INET); memcpy(M + dst + 2, &a->sin_port, 2); memcpy(M + dst + 4, &a->sin_addr, 4);
    if (dlen) WR32(dlen, 16);
}
static struct sockaddr_in get_addr(uint32_t src) {
    struct sockaddr_in a; memset(&a, 0, sizeof a);
    a.sin_family = AF_INET; memcpy(&a.sin_port, M + src + 2, 2); memcpy(&a.sin_addr, M + src + 4, 4);
    return a;
}
/* com net_mu. Bytes recebidos, ou -1 com o erro do Winsock em *err. Um pacote
   maior que o buffer chega cortado e com WSAEMSGSIZE, como no Windows. */
static int recv_now(Sock *k, uint32_t buf, uint32_t len, uint32_t from, uint32_t fromlen, int flags, uint32_t *err) {
    struct sockaddr_in a; ssize_t n;
    for (;;) {
        socklen_t al = sizeof a; memset(&a, 0, sizeof a);
        n = recvfrom(k->fd, M + buf, len, flags | MSG_DONTWAIT | MSG_TRUNC, (struct sockaddr *)&a, &al);
        if (n < 0) { *err = werr(errno); if (*err != W_EWOULDBLOCK) st_err++; return -1; }
        if ((size_t)n > len || !is_ping(M + buf, (int)n)) break;
        if (flags & MSG_PEEK) { uint8_t z; if (recv(k->fd, &z, 1, MSG_DONTWAIT | MSG_TRUNC) < 0) break; continue; }
        ping_rx(k, &a, M + buf, (int)n);
    }
    int cut = (size_t)n > len, got = cut ? (int)len : (int)n;
    put_addr(from, fromlen, &a);
    if (!(flags & MSG_PEEK)) count_pkt(1, &a, M + buf, got, k->port);
    *err = cut ? W_EMSGSIZE : 0;
    return got;
}
/* com net_mu: o pedido mais antigo do socket i */
static Pend *oldest(int i) {
    Pend *p = NULL;
    for (int j = 0; j < MAX_PEND; j++) if (pends[j].used && pends[j].si == i && (!p || pends[j].seq < p->seq)) p = &pends[j];
    return p;
}
/* Procura de partidas: o jogo pergunta uma vez só, por difusão, e no Wi-Fi do celular
   a pergunta ou a resposta pode se perder. Enquanto o socket estiver aberto, a
   mesma pergunta é repetida; as respostas repetidas não duplicam a partida. */
static const int PROBE_MS[] = { 250, 600, 1000, 1400 };
#define PROBE_N (int)(sizeof PROBE_MS / sizeof PROBE_MS[0])
static struct { int si, next, len; double t0; uint8_t d[64]; } probe = { .si = -1 };
static int is_probe(const uint8_t *d, uint32_t n) { return n > 11 && n <= sizeof probe.d && d[0] == 0x61 && d[1] == 0x61 && d[10] == 0xEA; }
static int broadcast(Sock *k, const uint8_t *d, uint32_t n, struct sockaddr_in a);
/* com net_mu: envia o que já venceu; devolve quantos ms faltam para o próximo (-1 = nenhum) */
static int probe_step(void) {
    while (probe.si >= 0 && probe.next < PROBE_N) {
        int left = PROBE_MS[probe.next] - (int)((diag_now() - probe.t0) * 1000);
        if (left > 0) return left;
        struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(9100) };
        broadcast(&socks[probe.si], probe.d, (uint32_t)probe.len, a);
        probe.next++;
    }
    probe.si = -1;
    return -1;
}
static void *net_thread(void *arg) {
    (void)arg;
    pthread_setname_np(pthread_self(), "atv-rede");
    for (;;) {
        struct pollfd pf[MAX_SOCK + 1]; int n = 1;
        pf[0] = (struct pollfd){ wake_fd[0], POLLIN, 0 };
        pthread_mutex_lock(&net_mu);
        for (int i = 0; i < MAX_SOCK; i++) if (socks[i].used && oldest(i)) pf[n++] = (struct pollfd){ socks[i].fd, POLLIN, 0 };
        int wait = probe_step(), pw = ping_step();
        if (pw >= 0 && (wait < 0 || pw < wait)) wait = pw;
        pthread_mutex_unlock(&net_mu);
        if (poll(pf, (nfds_t)n, wait) < 0) { usleep(1000); continue; }
        if (pf[0].revents) { char b[64]; while (read(wake_fd[0], b, sizeof b) > 0) { } }
        pthread_mutex_lock(&net_mu);
        for (int i = 0; i < MAX_SOCK; i++) {
            Pend *p;
            while (socks[i].used && (p = oldest(i)) != NULL) {
                uint32_t e; int r = recv_now(&socks[i], p->buf, p->len, p->from, p->fromlen, 0, &e);
                if (r < 0 && e == W_EWOULDBLOCK) break;
                p->used = 0;
                ov_done(p->ov, e, r < 0 ? 0 : (uint32_t)r);
            }
        }
        pthread_mutex_unlock(&net_mu);
    }
    return NULL;
}
static void net_wake(void) { char b = 1; if (wake_fd[1] >= 0 && write(wake_fd[1], &b, 1) < 0) { /* cano cheio: a thread já vai acordar */ } }

/* ---------- funções do Winsock ---------- */
void n_WSAStartup(CPU *c) {
    static int once;
    uint32_t d = ARG(1);
    if (d) {   /* WSADATA */
        memset(M + d, 0, 0x190);
        WR16(d, (uint16_t)ARG(0)); WR16(d + 2, 0x0202);
        strcpy((char *)M + d + 4, "WinSock 2.0"); strcpy((char *)M + d + 0x105, "Running");
        WR16(d + 0x186, MAX_SOCK); WR16(d + 0x188, 65467);
    }
    pthread_mutex_lock(&net_mu);
    if (!once) {
        once = 1;
        pthread_t t;
        if (pipe2(wake_fd, O_NONBLOCK | O_CLOEXEC) == 0 && pthread_create(&t, NULL, net_thread, NULL) == 0) pthread_detach(t);
        else diag("falha", "rede: a thread de recepção não abriu");
        diag("rede", "rede do jogo iniciada (chamada de 0x%08x)", RD32(c->esp));
    }
    pthread_mutex_unlock(&net_mu);
    RET_STD(2, 0);
}
void n_WSACleanup(CPU *c) { RET_STD(0, 0); }
void n_WSAGetLastError(CPU *c) { RET_STD(0, net_err); }

static uint32_t sock_new(int type, uint32_t ra) {
    if (type != 2) {   /* só UDP: o jogo em rede local não usa TCP */
        diag("rede", "socket do tipo %d recusado (chamada de 0x%08x)", type, ra);
        net_err = W_EPROTONOSUPPORT; return SOCKET_ERROR;
    }
    int fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (fd < 0) { net_err = werr(errno); diag("rede", "socket falhou: %s", strerror(errno)); return SOCKET_ERROR; }
    use_wifi(fd);
    pthread_mutex_lock(&net_mu);
    int i = 0; while (i < MAX_SOCK && socks[i].used) i++;
    if (i == MAX_SOCK) { pthread_mutex_unlock(&net_mu); close(fd); net_err = W_EMFILE; return SOCKET_ERROR; }
    socks[i] = (Sock){ 1, fd, 1, 0 };
    int first = nsock++ == 0;
    ifs_refresh(first);
    pthread_mutex_unlock(&net_mu);
    if (first) lan_active(1);
    diag("rede", "socket %d aberto (chamada de 0x%08x)", i, ra);
    return SOCK_BASE + 4u * (uint32_t)i;
}
void n_socket(CPU *c) { uint32_t r = sock_new((int)ARG(1), RD32(c->esp)); RET_STD(3, r); }
void n_WSASocketA(CPU *c) { uint32_t r = sock_new((int)ARG(1), RD32(c->esp)); RET_STD(6, r); }

void n_closesocket(CPU *c) {
    pthread_mutex_lock(&net_mu);
    Sock *k = sock_get(ARG(0));
    if (!k) { pthread_mutex_unlock(&net_mu); RET_STD(1, SOCKET_ERROR); return; }
    int si = (int)(k - socks);
    int left = 0; ioctl(k->fd, FIONREAD, &left);
    if (left > 0) diag("rede", "socket %d fechado com pacote sem ler (%d bytes)", si, left);
    if (probe.si == si) probe.si = -1;
    k->used = 0; close(k->fd);
    int last = --nsock == 0;
    /* pedidos que não chegaram a completar terminam cancelados; depois disto
       ninguém mais escreve na memória deles */
    for (int j = 0; j < MAX_PEND; j++) if (pends[j].used && pends[j].si == si) { pends[j].used = 0; ov_done(pends[j].ov, W_ABORTED, 0); }
    pthread_mutex_unlock(&net_mu);
    net_wake();
    if (last) lan_active(0);
    diag("rede", "socket %d fechado", si);
    RET_STD(1, 0);
}
void n_bind(CPU *c) {
    struct sockaddr_in a = get_addr(ARG(1));
    char ip[INET_ADDRSTRLEN];
    pthread_mutex_lock(&net_mu);
    Sock *k = sock_get(ARG(0)); uint32_t r = SOCKET_ERROR;
    if (k) {
        /* no Linux, um socket preso a um endereço não recebe difusão; no Windows, sim */
        uint32_t asked = a.sin_addr.s_addr;
        a.sin_addr.s_addr = htonl(INADDR_ANY);
        if (bind(k->fd, (struct sockaddr *)&a, sizeof a) == 0) {
            socklen_t l = sizeof a; getsockname(k->fd, (struct sockaddr *)&a, &l);
            k->port = ntohs(a.sin_port); r = 0;
            diag("rede", "socket %d na porta %u (pedido %s)", (int)(k - socks), k->port, ip_str(asked, ip));
        } else { net_err = werr(errno); diag("rede", "porta %u não abriu: %s", ntohs(a.sin_port), strerror(errno)); }
    }
    pthread_mutex_unlock(&net_mu);
    RET_STD(3, r);
}
void n_getsockname(CPU *c) {
    struct sockaddr_in a; socklen_t l = sizeof a; int fd = sock_fd(ARG(0));
    if (fd < 0) { RET_STD(3, SOCKET_ERROR); return; }
    if (getsockname(fd, (struct sockaddr *)&a, &l) != 0) { net_err = werr(errno); RET_STD(3, SOCKET_ERROR); return; }
    put_addr(ARG(1), ARG(2), &a);
    RET_STD(3, 0);
}
void n_connect(CPU *c) {
    struct sockaddr_in a = get_addr(ARG(1)); int fd = sock_fd(ARG(0));
    if (fd < 0) { RET_STD(3, SOCKET_ERROR); return; }
    if (!is_private(a.sin_addr.s_addr)) { net_err = W_ENETUNREACH; RET_STD(3, SOCKET_ERROR); return; }
    if (connect(fd, (struct sockaddr *)&a, sizeof a) != 0) { net_err = werr(errno); RET_STD(3, SOCKET_ERROR); return; }
    RET_STD(3, 0);
}
void n_setsockopt(CPU *c) {
    int fd = sock_fd(ARG(0)), o = -1, v = 0;
    if (fd < 0) { RET_STD(5, SOCKET_ERROR); return; }
    if (ARG(3)) v = ARG(4) >= 4 ? (int)RD32(ARG(3)) : ARG(4) ? RD8(ARG(3)) : 0;
    if (ARG(1) == 0xFFFFu) switch (ARG(2)) {   /* SOL_SOCKET */
        case 0x0004: o = SO_REUSEADDR; break;
        case 0x0020: o = SO_BROADCAST; break;
        case 0x1001: o = SO_SNDBUF; break;
        case 0x1002: o = SO_RCVBUF; break;
        default: break;
    }
    if (o < 0) { diag("rede", "opção de socket %x/%x ignorada", ARG(1), ARG(2)); RET_STD(5, 0); return; }
    if (setsockopt(fd, SOL_SOCKET, o, &v, sizeof v) != 0) { net_err = werr(errno); RET_STD(5, SOCKET_ERROR); return; }
    RET_STD(5, 0);
}
void n_ioctlsocket(CPU *c) {
    uint32_t cmd = ARG(1), r = 0;
    pthread_mutex_lock(&net_mu);
    Sock *k = sock_get(ARG(0));
    if (!k) r = SOCKET_ERROR;
    else if (cmd == 0x8004667Eu) k->blocking = RD32(ARG(2)) == 0;                                          /* FIONBIO */
    else if (cmd == 0x4004667Fu) { int n = 0; ioctl(k->fd, FIONREAD, &n); WR32(ARG(2), (uint32_t)n); }     /* FIONREAD */
    else { net_err = W_EINVAL; r = SOCKET_ERROR; }
    pthread_mutex_unlock(&net_mu);
    RET_STD(3, r);
}

/* com net_mu: uma difusão por rede local */
static int broadcast(Sock *k, const uint8_t *d, uint32_t n, struct sockaddr_in a) {
    ifs_refresh(0);
    for (int i = 0; i < nifs; i++) {
        a.sin_addr.s_addr = ifs[i].brd;
        if (sendto(k->fd, d, n, MSG_DONTWAIT | MSG_NOSIGNAL, (struct sockaddr *)&a, sizeof a) >= 0) count_pkt(0, &a, d, (int)n, k->port);
        else if (st_err++ == 0) diag("rede", "difusão por %s falhou: %s", ifs[i].name, strerror(errno));
    }
    return (int)n;   /* sem rede nenhuma também: para o jogo, é um pacote que se perdeu */
}
/* envia um pacote; a difusão geral vira uma por rede local. Devolve bytes ou -1 */
static int send_to(uint32_t s, const uint8_t *d, uint32_t n, struct sockaddr_in a) {
    char ip[INET_ADDRSTRLEN]; int r = -1;
    pthread_mutex_lock(&net_mu);
    Sock *k = sock_get(s);
    if (!k) { pthread_mutex_unlock(&net_mu); return -1; }
    if (a.sin_addr.s_addr == htonl(INADDR_BROADCAST)) {
        r = broadcast(k, d, n, a);
        if (is_probe(d, n) && ntohs(a.sin_port) == 9100) {
            probe.si = (int)(k - socks); probe.next = 0; probe.len = (int)n; probe.t0 = diag_now(); memcpy(probe.d, d, n);
            net_wake();
        }
    } else if (!is_private(a.sin_addr.s_addr)) {
        if (st_drop++ == 0) diag("rede", "envio para %s barrado: fora da rede local", ip_str(a.sin_addr.s_addr, ip));
        net_err = W_ENETUNREACH;
    } else if (sendto(k->fd, d, n, MSG_DONTWAIT | MSG_NOSIGNAL, (struct sockaddr *)&a, sizeof a) >= 0) {
        count_pkt(0, &a, d, (int)n, k->port); r = (int)n;
    } else {
        int e = errno;
        if (st_err++ == 0) diag("rede", "envio para %s falhou: %s", ip_str(a.sin_addr.s_addr, ip), strerror(e));
        net_err = werr(e);
        if (e == EAGAIN || e == ENOBUFS) r = (int)n;   /* fila cheia: perde este pacote, como o Wi-Fi perderia */
    }
    pthread_mutex_unlock(&net_mu);
    return r;
}
void n_sendto(CPU *c) { int r = send_to(ARG(0), M + ARG(1), ARG(2), get_addr(ARG(4))); RET_STD(6, r); }
void n_send(CPU *c) {
    int fd = sock_fd(ARG(0)); ssize_t r = -1;
    if (fd >= 0 && (r = send(fd, M + ARG(1), ARG(2), MSG_DONTWAIT | MSG_NOSIGNAL)) < 0) net_err = werr(errno);
    RET_STD(4, (int)r);
}
static int recv_sync(uint32_t s, uint32_t buf, uint32_t len, uint32_t wflags, uint32_t from, uint32_t fromlen) {
    for (;;) {
        pthread_mutex_lock(&net_mu);
        Sock *k = sock_get(s); int r = -1, fd = -1; uint32_t e = 0;
        if (k) {
            r = recv_now(k, buf, len, from, fromlen, wflags & 2 ? MSG_PEEK : 0, &e);
            if (e) net_err = e;
            if (r < 0 && e == W_EWOULDBLOCK && k->blocking) fd = k->fd;
        }
        pthread_mutex_unlock(&net_mu);
        if (fd < 0) return e ? -1 : r;
        struct pollfd p = { fd, POLLIN, 0 }; poll(&p, 1, 100);   /* de novo a cada 100 ms: outra thread pode ter fechado */
    }
}
void n_recvfrom(CPU *c) { int r = recv_sync(ARG(0), ARG(1), ARG(2), ARG(3), ARG(4), ARG(5)); RET_STD(6, r); }
void n_recv(CPU *c) { int r = recv_sync(ARG(0), ARG(1), ARG(2), ARG(3), 0, 0); RET_STD(4, r); }

/* WSASendTo(s, bufs, nbufs, *enviados, flags, to, tolen, overlapped, rotina) */
void n_WSASendTo(CPU *c) {
    uint8_t tmp[65536]; uint32_t n = 0;
    for (uint32_t i = 0; i < ARG(2); i++) {
        uint32_t l = RD32(ARG(1) + 8 * i), p = RD32(ARG(1) + 8 * i + 4);
        if (l > sizeof tmp - n) { net_err = W_EMSGSIZE; RET_STD(9, SOCKET_ERROR); return; }
        memcpy(tmp + n, M + p, l); n += l;
    }
    if (send_to(ARG(0), tmp, n, get_addr(ARG(5))) < 0) { RET_STD(9, SOCKET_ERROR); return; }
    if (ARG(3)) WR32(ARG(3), n);
    if (ARG(7)) ov_done(ARG(7), 0, n);
    RET_STD(9, 0);
}
/* WSARecvFrom(s, bufs, nbufs, *recebidos, *flags, from, *fromlen, overlapped, rotina) */
void n_WSARecvFrom(CPU *c) {
    uint32_t len = RD32(ARG(1)), buf = RD32(ARG(1) + 4), ov = ARG(7), e = 0, ret = 0; int r;
    if (!ov) {
        r = recv_sync(ARG(0), buf, len, 0, ARG(5), ARG(6));
        if (r >= 0 && ARG(3)) WR32(ARG(3), (uint32_t)r);
        RET_STD(9, r < 0 ? SOCKET_ERROR : 0); return;
    }
    pthread_mutex_lock(&net_mu);
    Sock *k = sock_get(ARG(0));
    if (!k) { pthread_mutex_unlock(&net_mu); RET_STD(9, SOCKET_ERROR); return; }
    int si = (int)(k - socks), slot = 0, busy = oldest(si) != NULL;   /* com outro pedido na fila, este espera a vez */
    while (slot < MAX_PEND && pends[slot].used) slot++;
    r = busy ? -1 : recv_now(k, buf, len, ARG(5), ARG(6), 0, &e);
    if (r >= 0) {
        if (ARG(3)) WR32(ARG(3), (uint32_t)r);
        ov_done(ov, e, (uint32_t)r);
        if (e) ret = SOCKET_ERROR;
    } else if (!busy && e != W_EWOULDBLOCK) ret = SOCKET_ERROR;
    else if (slot == MAX_PEND) { e = W_ENOBUFS; ret = SOCKET_ERROR; }
    else {
        WR32(ov, ST_PENDING); WR32(ov + 4, 0);
        pends[slot] = (Pend){ 1, si, buf, len, ARG(5), ARG(6), ov, ++pend_seq };
        e = W_IO_PENDING; ret = SOCKET_ERROR;
    }
    if (ret) net_err = e;
    pthread_mutex_unlock(&net_mu);
    if (e == W_IO_PENDING) net_wake();
    RET_STD(9, ret);
}
/* WSAGetOverlappedResult(s, overlapped, *bytes, espera, *flags) */
void n_WSAGetOverlappedResult(CPU *c) {
    uint32_t ov = ARG(1), st;
    while ((st = RD32(ov)) == ST_PENDING && ARG(3)) usleep(500);
    if (st == ST_PENDING) { net_err = W_IO_INCOMPLETE; RET_STD(5, 0); return; }
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    if (ARG(2)) WR32(ARG(2), RD32(ov + 4));
    if (ARG(4)) WR32(ARG(4), 0);
    if (st) net_err = st & 0xFFFFu;
    RET_STD(5, st == 0);
}
/* WSAWaitForMultipleEvents(n, eventos, todos, ms, alertável): dorme até um pedido terminar */
void n_WSAWaitForMultipleEvents(CPU *c) {
    uint32_t n = ARG(0), arr = ARG(1), all = ARG(2), ms = ARG(3);
    uint64_t end = rt_mono_ns() + (uint64_t)ms * 1000000ull;
    for (;;) {
        pthread_mutex_lock(&done_mu); uint64_t g = done_gen; pthread_mutex_unlock(&done_mu);
        uint32_t ready = 0, first = 0xFFFFFFFFu;
        for (uint32_t i = 0; i < n; i++) if (rt_event_ready(RD32(arr + 4 * i), c->thread_id)) { ready++; if (first == 0xFFFFFFFFu) first = i; if (!all) break; }
        if (all ? ready == n : ready) { RET_STD(5, all ? 0 : first); return; }
        uint64_t t = rt_mono_ns();
        if (ms != 0xFFFFFFFFu && t >= end) { RET_STD(5, 0x102); return; }
        uint64_t w = ms == 0xFFFFFFFFu || end - t > 10000000u ? 10000000u : end - t;   /* até 10 ms: o jogo também pode avisar por SetEvent */
        struct timespec dl; clock_gettime(CLOCK_REALTIME, &dl);
        dl.tv_nsec += (long)w; if (dl.tv_nsec >= 1000000000L) { dl.tv_nsec -= 1000000000L; dl.tv_sec++; }
        pthread_mutex_lock(&done_mu);
        if (done_gen == g) pthread_cond_timedwait(&done_cv, &done_mu, &dl);
        pthread_mutex_unlock(&done_mu);
    }
}
/* WSAIoctl: a lista de redes do aparelho (SIO_GET_INTERFACE_LIST) */
void n_WSAIoctl(CPU *c) {
    uint32_t cmd = ARG(1), out = ARG(4), cap = ARG(5), ret = ARG(6);
    if (sock_fd(ARG(0)) < 0) { RET_STD(9, SOCKET_ERROR); return; }
    if (cmd != 0x4004747Fu) { diag("rede", "WSAIoctl %08x ignorado", cmd); if (ret) WR32(ret, 0); RET_STD(9, 0); return; }
    pthread_mutex_lock(&net_mu);
    ifs_refresh(1);
    uint32_t n = 0;
    for (int i = 0; i <= nifs && (n + 1) * 0x4C <= cap; i++, n++) {   /* a última é a interna, como no Windows */
        const uint32_t p = out + n * 0x4C; const int lo = i == nifs;
        const uint32_t ip = lo ? htonl(INADDR_LOOPBACK) : ifs[i].ip, mk = lo ? htonl(0xFF000000u) : ifs[i].mask, brd = lo ? 0xFFFFFFFFu : ifs[i].brd;
        memset(M + p, 0, 0x4C);
        WR32(p, lo ? 0x15 : 0x13);   /* ligada, difusão ou interna, multidifusão */
        WR16(p + 4, AF_INET); memcpy(M + p + 8, &ip, 4);
        WR16(p + 0x1C, AF_INET); memcpy(M + p + 0x20, &brd, 4);
        WR16(p + 0x34, AF_INET); memcpy(M + p + 0x38, &mk, 4);
    }
    pthread_mutex_unlock(&net_mu);
    if (ret) WR32(ret, n * 0x4C);
    RET_STD(9, 0);
}

/* fd_set do Windows: quantidade e lista de sockets */
static int fds_in(uint32_t g, fd_set *h, int *max) {
    FD_ZERO(h);
    if (!g) return 1;
    for (uint32_t i = 0; i < RD32(g) && i < 64; i++) {
        int fd = sock_fd(RD32(g + 4 + 4 * i));
        if (fd < 0 || fd >= FD_SETSIZE) return 0;
        FD_SET(fd, h); if (fd > *max) *max = fd;
    }
    return 1;
}
static void fds_out(uint32_t g, const fd_set *h) {
    if (!g) return;
    uint32_t n = RD32(g), k = 0;
    for (uint32_t i = 0; i < n && i < 64; i++) {
        uint32_t s = RD32(g + 4 + 4 * i); int fd = sock_fd(s);
        if (fd >= 0 && FD_ISSET(fd, h)) { WR32(g + 4 + 4 * k, s); k++; }
    }
    WR32(g, k);
}
void n_select(CPU *c) {
    fd_set r, w, x; int mx = -1;
    if (!fds_in(ARG(1), &r, &mx) || !fds_in(ARG(2), &w, &mx) || !fds_in(ARG(3), &x, &mx)) { net_err = W_ENOTSOCK; RET_STD(5, SOCKET_ERROR); return; }
    struct timeval tv, *t = NULL;
    if (ARG(4)) { tv.tv_sec = (time_t)RD32(ARG(4)); tv.tv_usec = (suseconds_t)RD32(ARG(4) + 4); t = &tv; }
    int n = select(mx + 1, &r, &w, &x, t);
    if (n < 0) { net_err = werr(errno); RET_STD(5, SOCKET_ERROR); return; }
    if (n == 0) { FD_ZERO(&r); FD_ZERO(&w); FD_ZERO(&x); }
    fds_out(ARG(1), &r); fds_out(ARG(2), &w); fds_out(ARG(3), &x);
    RET_STD(5, n);
}
void n___WSAFDIsSet(CPU *c) {
    uint32_t g = ARG(1), r = 0;
    for (uint32_t i = 0; g && i < RD32(g) && i < 64; i++) if (RD32(g + 4 + 4 * i) == ARG(0)) r = 1;
    RET_STD(2, r);
}

void n_htons(CPU *c) { RET_STD(1, __builtin_bswap16((uint16_t)ARG(0))); }
void n_htonl(CPU *c) { RET_STD(1, __builtin_bswap32(ARG(0))); }
void n_inet_addr(CPU *c) {
    struct in_addr a;
    uint32_t r = ARG(0) && inet_aton((const char *)M + ARG(0), &a) ? a.s_addr : 0xFFFFFFFFu;
    RET_STD(1, r);
}
void n_inet_ntoa(CPU *c) {   /* um texto por thread do jogo, como no Windows */
    static __thread uint32_t b;
    if (!b) b = rt_malloc(16);
    char ip[INET_ADDRSTRLEN]; ip_str(ARG(0), ip);
    memcpy(M + b, ip, INET_ADDRSTRLEN);
    RET_STD(1, b);
}
/* nomes: só o próprio aparelho e endereços já em número. Nada é perguntado à internet. */
void n_gethostbyname(CPU *c) {
    static uint32_t h;
    const char *nm = ARG(0) ? (const char *)M + ARG(0) : "";
    struct in_addr a; uint32_t ip[MAX_IF]; int n = 0;
    pthread_mutex_lock(&net_mu);
    if (!h) h = rt_malloc(0x140);
    if (inet_aton(nm, &a)) ip[n++] = a.s_addr;
    else if (!strcasecmp(nm, "localhost")) ip[n++] = htonl(INADDR_LOOPBACK);
    else if (!*nm) { ifs_refresh(1); for (int i = 0; i < nifs; i++) ip[n++] = ifs[i].ip; }
    if (!n) {
        pthread_mutex_unlock(&net_mu);
        diag("rede", "nome \"%.60s\" não procurado (só rede local)", nm);
        net_err = W_HOSTNOTFOUND; RET_STD(1, 0); return;
    }
    /* HOSTENT: nome em +0x80, lista de endereços em +0x14 apontando para +0x50 */
    memset(M + h, 0, 0x140);
    WR32(h, h + 0x80); WR32(h + 4, h + 0x10); WR16(h + 8, AF_INET); WR16(h + 10, 4); WR32(h + 12, h + 0x14);
    for (int i = 0; i < n; i++) { WR32(h + 0x14 + 4 * i, h + 0x50 + 4 * i); memcpy(M + h + 0x50 + 4 * i, &ip[i], 4); }
    snprintf((char *)M + h + 0x80, 0x80, "%s", nm);
    pthread_mutex_unlock(&net_mu);
    RET_STD(1, h);
}
