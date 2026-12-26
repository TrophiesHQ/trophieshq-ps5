/*
 * Ligacao a PS5.
 *
 * Jogo em primeiro plano:
 *   - por omissao pergunta ao ps5debug local (127.0.0.1:744, comando FOREGROUND_APP 0xBDDD0006),
 *     o mesmo protocolo que o vigia em Python ja usa e que esta testado.
 *   - no firmware 14.00 ou mais novo (onde o ps5debug nao corre) usa as funcoes do sistema
 *     (sceSystemServiceGetAppIdOfRunningBigApp + sceLncUtilGetAppTitleId), testadas na PS5 Pro 14.22.
 *   - com -DPRIMEIRO_PLANO_NATIVO usa sempre as funcoes do sistema, sem precisar do ps5debug.
 *     ATENCAO: os nomes destas funcoes tem de ser confirmados com o SDK instalado (se nao existirem,
 *     o erro aparece ao ligar/"linkar", nao na PS5).
 *
 * Notificacao: sceKernelSendNotificationRequest (libkernel), usada por muitos payloads da PS5.
 */
#include "plataforma.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#ifdef PS5
/* ---------------- PS5 ---------------- */
typedef struct {
    char inutil[45];
    char mensagem[3075];
} pedido_notificacao_t;
int sceKernelSendNotificationRequest(int, pedido_notificacao_t *, size_t, int);

void plat_notificar(const char *texto) {
    pedido_notificacao_t p;
    memset(&p, 0, sizeof p);
    strncpy(p.mensagem, texto, sizeof p.mensagem - 1);
    sceKernelSendNotificationRequest(0, &p, sizeof p, 0);
}

const char *plat_raiz(void) { return ""; }

#ifdef PRIMEIRO_PLANO_NATIVO
/* A CONFIRMAR com o SDK: app em primeiro plano e o seu title id */
int sceSystemServiceGetAppIdOfRunningBigApp(void);
int sceLncUtilGetAppTitleId(int app_id, char *title_id);

primeiro_plano_t plat_primeiro_plano(void) {
    primeiro_plano_t r = {{0}, 1};
    int id = sceSystemServiceGetAppIdOfRunningBigApp();
    if (id > 0 && sceLncUtilGetAppTitleId(id, r.titleid) != 0) r.titleid[0] = 0;
    return r;
}
#define TEM_PRIMEIRO_PLANO
#endif

#else
/* ---------------- PC (testes) ---------------- */
void plat_notificar(const char *texto) { printf("[notificacao] %s\n", texto); }

const char *plat_raiz(void) {
    const char *r = getenv("RAIZ");
    return r ? r : ".";
}

/* no PC: JOGO=PPSA01325 simula o jogo aberto (sem JOGO = nenhum) */
primeiro_plano_t plat_primeiro_plano(void) {
    primeiro_plano_t r = {{0}, 1};
    const char *j = getenv("JOGO");
    if (j) strncpy(r.titleid, j, sizeof r.titleid - 1);
    return r;
}
#define TEM_PRIMEIRO_PLANO
#endif

#ifndef TEM_PRIMEIRO_PLANO
/* ---------------- via ps5debug (127.0.0.1:744) ---------------- */
#define PS5DEBUG_MAGIC 0xFFAABBCCu
#define PS5DEBUG_OK 0x80000000u
#define CMD_FOREGROUND_APP 0xBDDD0006u

static int ler_tudo(int s, void *buf, size_t n) {
    size_t f = 0;
    while (f < n) {
        ssize_t r = recv(s, (char *)buf + f, n - f, 0);
        if (r <= 0) return -1;
        f += (size_t)r;
    }
    return 0;
}

int sceSystemServiceGetAppIdOfRunningBigApp(void);
int sceLncUtilGetAppTitleId(int app_id, char *title_id);
uint32_t kernel_get_fw_version(void);

/* 14.00+: sem ps5debug; a "big app" em primeiro plano (jogo ou app) e o seu title id */
static primeiro_plano_t primeiro_plano_nativo(void) {
    primeiro_plano_t r = {{0}, 1};
    char t[32] = {0};
    int id = sceSystemServiceGetAppIdOfRunningBigApp();
    if (id > 0 && sceLncUtilGetAppTitleId(id, t) == 0) strncpy(r.titleid, t, sizeof r.titleid - 1);
    return r;
}

primeiro_plano_t plat_primeiro_plano(void) {
    if ((unsigned)kernel_get_fw_version() >= 0x14000000u) return primeiro_plano_nativo();
    primeiro_plano_t r = {{0}, 0};
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return r;
    struct timeval to = {3, 0};
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &to, sizeof to);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &to, sizeof to);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(744);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(s, (struct sockaddr *)&a, sizeof a) == 0) {
        uint32_t cab[3] = {PS5DEBUG_MAGIC, CMD_FOREGROUND_APP, 0}; /* little endian, como a PS5 */
        uint32_t estado = 0;
        unsigned char d[140];
        if (send(s, cab, sizeof cab, 0) == (ssize_t)sizeof cab && ler_tudo(s, &estado, 4) == 0 &&
            estado == PS5DEBUG_OK && ler_tudo(s, d, sizeof d) == 0) {
            uint32_t pid;
            memcpy(&pid, d, 4);
            r.ok = 1;
            if (pid) {
                memcpy(r.titleid, d + 4, 15); /* titleid[16] a partir do byte 4 */
                r.titleid[15] = 0;
            }
        }
    }
    close(s);
    return r;
}
#endif
