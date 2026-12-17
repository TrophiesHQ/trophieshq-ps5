/* Leitor das notificacoes de trofeu da PS5 (/system_data/priv/mms/notification2.db).
 *
 * A base e SQLite, mas nao temos SQLite no vigia. O texto das notificacoes fica guardado
 * em claro dentro das paginas da base (a coluna raw_data e JSON em texto). Em vez de
 * interpretar o SQLite, varremos os bytes do ficheiro a procura dos registos de trofeu:
 * cada um tem   ...pstc:browse?comm=NPWRxxxxx_00&trophy=N...   e a toda a volta estao os
 * campos "trophySetName", "gradeIcon", "name", "secondaryText", "updatedDateTime".
 *
 * So leitura; nao escreve na base. Isto apanha os trofeus (de PS4 e tambem de PS5/PS3) que
 * a consola mostrou como notificacao. As notificacoes duram ~30 dias, por isso o vigia tem
 * de as ler enquanto la estao (o que faz, a cada volta).
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "notif.h"

/* procura 'ag' (tamanho m) dentro de [h, h+n); NULL se nao houver. (o libc da PS5 nao tem memmem) */
static const char *buscar(const char *h, size_t n, const char *ag, size_t m) {
    if (!m || m > n) return NULL;
    for (size_t i = 0; i + m <= n; i++)
        if (h[i] == ag[0] && !memcmp(h + i, ag, m)) return h + i;
    return NULL;
}

/* procura "chave":"valor" dentro de [ini,fim) a partir de 'de'; copia o valor (sem escapes
 * basicos \/ e \uXXXX nao tratados alem de \/) para out. Devolve 1 se encontrou. */
static int campo(const char *de, const char *fim, const char *chave, char *out, size_t max) {
    char alvo[64];
    int ln = snprintf(alvo, sizeof alvo, "\"%s\":\"", chave);
    const char *ach = buscar(de, (size_t)(fim - de), alvo, (size_t)ln);
    if (!ach) return 0;
    ach += ln;
    size_t k = 0;
    while (ach < fim && *ach != '"' && k + 1 < max) {
        if (*ach == '\\' && ach + 1 < fim) {
            ach++;
            if (*ach == '/') out[k++] = '/';
            else if (*ach == 'n') out[k++] = ' ';
            else if (*ach == '"') out[k++] = '"';
            else if (*ach == '\\') out[k++] = '\\';
            else if (*ach == 'u' && ach + 4 < fim) { ach += 4; } /* \uXXXX: ignora */
            else out[k++] = *ach;
            ach++;
        } else {
            out[k++] = *ach++;
        }
    }
    out[k] = 0;
    return 1;
}

/* "trophy_grade4_bronze" -> 'B'/'S'/'G'/'P'; 'B' por omissao */
static char grau_de(const char *gi) {
    if (strstr(gi, "platinum")) return 'P';
    if (strstr(gi, "gold")) return 'G';
    if (strstr(gi, "silver")) return 'S';
    return 'B';
}

/* varre o buffer da base; chama cb por cada notificacao de trofeu encontrada. */
int notif_varrer(const unsigned char *buf, size_t n,
                 void (*cb)(const notif_trofeu_t *, void *), void *ctx) {
    static const char marca[] = "pstc:browse?comm=NPWR";
    const char *b = (const char *)buf, *fim = b + n;
    const char *p = b;
    int achados = 0;
    while (p < fim) {
        const char *m = buscar(p, (size_t)(fim - p), marca, sizeof marca - 1);
        if (!m) break;
        /* NPWR a seguir a "comm=" */
        const char *np = m + (sizeof "pstc:browse?comm=" - 1);
        notif_trofeu_t t;
        memset(&t, 0, sizeof t);
        /* NPWRxxxxx_00 = 12 chars */
        if (np + 12 <= fim && !strncmp(np, "NPWR", 4)) {
            memcpy(t.npwr, np, 12);
            t.npwr[12] = 0;
        }
        /* &trophy=N */
        const char *tp = buscar(m, (size_t)(fim - m), "&trophy=", 8);
        t.trofeu = -1;
        if (tp && tp < fim) { tp += 8; t.trofeu = atoi(tp); }

        /* os campos (game, trophy, secondaryText) vem DEPOIS do marcador no mesmo registo; procura so para a
         * frente, para nao apanhar campos do registo anterior */
        const char *ini = m;
        const char *end = m + 2600 < fim ? m + 2600 : fim;
        campo(ini, end, "trophySetName", t.jogo, sizeof t.jogo);
        char gi[64] = ""; campo(ini, end, "gradeIcon", gi, sizeof gi);
        t.grau = grau_de(gi);
        campo(ini, end, "secondaryText", t.descricao, sizeof t.descricao);
        /* o nome do trofeu aparece em "trophy":{..."name":"..."}; usamos o 1o "name" depois do marcador */
        campo(m, end, "name", t.nome, sizeof t.nome);
        campo(ini, end, "updatedDateTime", t.quando, sizeof t.quando);

        if (t.npwr[0] && t.trofeu >= 0) { cb(&t, ctx); achados++; }
        p = m + sizeof marca - 1;
    }
    return achados;
}

/* le o ficheiro todo para memoria e varre */
int notif_ler(const char *caminho, void (*cb)(const notif_trofeu_t *, void *), void *ctx) {
    FILE *f = fopen(caminho, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0 || n > (32 << 20)) { fclose(f); return -1; }
    unsigned char *buf = malloc((size_t)n);
    if (!buf) { fclose(f); return -1; }
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) { free(buf); fclose(f); return -1; }
    fclose(f);
    int r = notif_varrer(buf, (size_t)n, cb, ctx);
    free(buf);
    return r;
}
