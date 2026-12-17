/*
 * Atualizacoes do vigia e da app, sempre assinadas.
 *
 *  1. GET /api/ps5/atualizacao  ->  linhas "componente\tversao\ttamanho\tassinatura_hex"
 *  2. so se a versao for MAIOR do que a instalada: GET /transferir/ps5-<componente>.elf
 *  3. confirma o tamanho e a assinatura Ed25519 de "conquistas\0<componente>\0<versao>\0" + ficheiro
 *     com a chave publica compilada (chave_publica.h); a versao vai dentro do que e assinado,
 *     por isso nao da para mandar uma versao antiga com um numero novo
 *  4. escreve <destino>.novo e troca com rename (nunca fica um ficheiro a meio)
 * Sem assinatura valida nao se toca em nada.
 */
#include "atualizar.h"
#include "assinatura.h"
#include "chave_publica.h"
#include "plataforma.h"
#include "rede.h"
#include "versoes.h"
#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define MAX_ELF (16 * 1024 * 1024)

static void caminho(char *out, size_t m, const char *c) { snprintf(out, m, "%s%s", plat_raiz(), c); }

int versao_instalada(const char *comp) {
    if (!strcmp(comp, "vigia")) return VIGIA_VERSAO; /* o vigia sabe a sua */
    char c[512], l[128];
    caminho(c, sizeof c, CAMINHO_VERSOES);
    FILE *f = fopen(c, "r");
    int v = 0;
    size_t n = strlen(comp);
    if (!f) return 0;
    while (fgets(l, sizeof l, f))
        if (!strncmp(l, comp, n) && l[n] == '=') v = atoi(l + n + 1);
    fclose(f);
    return v;
}

void guardar_versao(const char *comp, int versao) {
    int vig = !strcmp(comp, "vigia") ? versao : versao_instalada("vigia");
    int app = !strcmp(comp, "app") ? versao : versao_instalada("app");
    char c[512], t[520];
    caminho(c, sizeof c, CAMINHO_VERSOES);
    snprintf(t, sizeof t, "%s.novo", c);
    FILE *f = fopen(t, "w");
    if (!f) return;
    fprintf(f, "vigia=%d\napp=%d\n", vig, app);
    if (fclose(f) == 0) rename(t, c);
}

static int dehex(const char *s, unsigned char *o, size_t n) {
    if (strlen(s) != n * 2) return -1;
    for (size_t i = 0; i < n; i++) {
        unsigned v;
        if (sscanf(s + 2 * i, "%2x", &v) != 1) return -1;
        o[i] = (unsigned char)v;
    }
    return 0;
}

static int escrever_atomico(const char *destino, const unsigned char *d, size_t n) {
    char t[600];
    snprintf(t, sizeof t, "%s.novo", destino);
    FILE *f = fopen(t, "wb");
    if (!f) return -1;
    int ok = fwrite(d, 1, n, f) == n;
    if (fclose(f)) ok = 0;
    if (!ok || rename(t, destino)) { unlink(t); return -1; }
    return 0;
}

int enviar_payload(const char *cam) {
    size_t n;
    FILE *f = fopen(cam, "rb");
    if (!f) return -1;
    int s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(9021);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (s < 0 || connect(s, (struct sockaddr *)&a, sizeof a)) { if (s >= 0) close(s); fclose(f); return -2; }
    char buf[65536];
    int r = 0;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0)
        if (send(s, buf, n, 0) != (ssize_t)n) { r = -3; break; }
    fclose(f);
    close(s);
    return r;
}

int atualizar(const char *api, void (*registar)(const char *fmt, ...)) {
    size_t n;
    unsigned char *lista = http_get(api, "/api/ps5/atualizacao", 4096, &n);
    if (!lista) return 0; /* site em baixo ou sem atualizacoes publicadas: tenta-se mais tarde */
    int vigia_novo = 0;
    char *guardar = NULL;
    for (char *l = strtok_r((char *)lista, "\n", &guardar); l; l = strtok_r(NULL, "\n", &guardar)) {
        char comp[16], hex[160];
        int versao;
        long tamanho;
        if (sscanf(l, "%15[a-z]\t%d\t%ld\t%159s", comp, &versao, &tamanho, hex) != 4) continue;
        const char *destino = !strcmp(comp, "vigia") ? CAMINHO_VIGIA : !strcmp(comp, "app") ? CAMINHO_APP : NULL;
        unsigned char sig[64];
        if (!destino || tamanho <= 0 || tamanho > MAX_ELF || dehex(hex, sig, 64)) continue;
        int atual = versao_instalada(comp);
        if (versao <= atual) continue;

        char url[64], dest[512], cab[64];
        snprintf(url, sizeof url, "/transferir/ps5-%s.elf", comp);
        size_t m;
        unsigned char *elf = http_get(api, url, MAX_ELF, &m);
        if (!elf) { registar("atualizacao %s v%d: nao consegui descarregar", comp, versao); continue; }
        int ncab = snprintf(cab, sizeof cab, "conquistas%c%s%c%d%c", 0, comp, 0, versao, 0);
        if ((long)m != tamanho || !ed25519_verificar(sig, CHAVE_PUBLICA, cab, (size_t)ncab, elf, m)) {
            registar("atualizacao %s v%d RECUSADA: assinatura ou tamanho errados", comp, versao);
            plat_notificar("TrophiesHQ: atualizacao recusada (assinatura invalida)");
            free(elf);
            continue;
        }
        caminho(dest, sizeof dest, destino);
        if (escrever_atomico(dest, elf, m) == 0) {
            registar("atualizado %s: v%d -> v%d (%zu bytes, assinatura ok)", comp, atual, versao, m);
            if (!strcmp(comp, "vigia")) vigia_novo = 1;
            else {
                guardar_versao(comp, versao);
                plat_notificar("TrophiesHQ: app atualizada");
            }
        } else registar("atualizacao %s v%d: nao consegui escrever %s", comp, versao, dest);
        free(elf);
    }
    free(lista);
    return vigia_novo;
}
