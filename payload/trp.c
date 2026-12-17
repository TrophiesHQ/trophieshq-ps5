/* Leitor do formato TROPHY.TRP dos jogos PS4 (arquivo aberto; so os .ESFM lá dentro e que estao
 * cifrados). Formato confirmado a partir do trp.cpp do shadPS4 (GPLv3):
 *   - cabecalho 0x60, big-endian; magic 0xDCA24D00 nos bytes DC A2 4D 00
 *   - entry_num em 0x10, entry_size em 0x14; tabela de entradas comeca em 0x60
 *   - cada entrada: nome[32], pos(u64 be) em 0x20, len(u64 be) em 0x28, flag(u32 be) em 0x30
 *     flag 0 = PNG (ICON0.PNG, TROP000.PNG...), flag 3 = XML cifrado (.ESFM)
 *
 * Sem chave, usamos so os PNG ( icones) e a contagem/numeros dos trofeus. Os nomes vêm
 * das notificacoes (ver notif.c). A decifra dos .ESFM fica para quando houver chave.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "trp.h"

static uint32_t be32(const unsigned char *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static uint64_t be64(const unsigned char *p) {
    return (uint64_t)be32(p) << 32 | be32(p + 4);
}

#define TRP_MAGIC 0xDCA24D00u

int trp_abrir(const char *caminho, trp_t *t) {
    memset(t, 0, sizeof *t);
    t->f = fopen(caminho, "rb");
    if (!t->f) return -1;
    unsigned char cab[0x60];
    if (fread(cab, 1, sizeof cab, t->f) != sizeof cab || be32(cab) != TRP_MAGIC) {
        fclose(t->f); t->f = NULL; return -1;
    }
    t->n = be32(cab + 0x10);
    t->tam_entrada = be32(cab + 0x14);
    if (!t->n || t->n > 4096 || t->tam_entrada < 0x40 || t->tam_entrada > 4096) {
        fclose(t->f); t->f = NULL; return -1;
    }
    return 0;
}

void trp_fechar(trp_t *t) {
    if (t->f) fclose(t->f);
    t->f = NULL;
}

/* chama cb por cada entrada; cb pode ler via trp_ler(). Para a iteracao se cb devolver !=0. */
int trp_percorrer(trp_t *t, int (*cb)(const trp_entrada_t *, void *), void *ctx) {
    for (uint32_t i = 0; i < t->n; i++) {
        unsigned char e[0x40];
        if (fseek(t->f, 0x60 + (long)i * t->tam_entrada, SEEK_SET)) return -1;
        if (fread(e, 1, 0x40, t->f) != 0x40) return -1;
        trp_entrada_t ent;
        memcpy(ent.nome, e, 32);
        ent.nome[32] = 0;
        ent.pos = be64(e + 0x20);
        ent.len = be64(e + 0x28);
        ent.flag = be32(e + 0x30);
        int r = cb(&ent, ctx);
        if (r) return r;
    }
    return 0;
}

/* le os bytes de uma entrada (aloca; chamador liberta). NULL se falhar. */
unsigned char *trp_ler(trp_t *t, const trp_entrada_t *e, size_t *n) {
    if (!e->len || e->len > (8u << 20)) return NULL;
    unsigned char *b = malloc((size_t)e->len);
    if (!b) return NULL;
    if (fseek(t->f, (long)e->pos, SEEK_SET) || fread(b, 1, (size_t)e->len, t->f) != (size_t)e->len) {
        free(b); return NULL;
    }
    *n = (size_t)e->len;
    return b;
}

/* numero do trofeu a partir do nome do icone TROPnnn.PNG; -1 se nao for um desses */
int trp_num_icone(const char *nome) {
    if (strncmp(nome, "TROP", 4) != 0) return -1;
    const char *p = nome + 4;
    if (p[0] < '0' || p[0] > '9') return -1; /* exclui "TROP.ESFM", "TROPCONF.ESFM" */
    int v = 0;
    while (*p >= '0' && *p <= '9') v = v * 10 + (*p++ - '0');
    if (strcmp(p, ".PNG") != 0) return -1;
    return v;
}
