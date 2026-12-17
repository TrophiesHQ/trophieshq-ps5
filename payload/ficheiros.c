#include "ficheiros.h"
#include "plataforma.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <ctype.h>

unsigned char *ler_ficheiro(const char *caminho, size_t max, size_t *n) {
    FILE *f = fopen(caminho, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long t = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (t <= 0 || (size_t)t > max) { fclose(f); return NULL; }
    unsigned char *b = malloc((size_t)t + 1);
    if (b && fread(b, 1, (size_t)t, f) != (size_t)t) { free(b); b = NULL; }
    fclose(f);
    if (b) { b[t] = 0; *n = (size_t)t; }
    return b;
}

/* procura "NPWR" + 5 digitos + "_00" */
static int procurar_npwr(const unsigned char *b, size_t n, char out[][13], int max) {
    int k = 0;
    for (size_t i = 0; i + 12 <= n && k < max; i++) {
        if (memcmp(b + i, "NPWR", 4) != 0) continue;
        int ok = 1;
        for (int d = 4; d < 9; d++) ok &= isdigit(b[i + d]) != 0;
        if (!ok || memcmp(b + i + 9, "_00", 3) != 0) continue;
        int repetido = 0;
        for (int j = 0; j < k; j++) repetido |= memcmp(out[j], b + i, 12) == 0;
        if (!repetido) { memcpy(out[k], b + i, 12); out[k][12] = 0; k++; }
        i += 11;
    }
    return k;
}

int npwr_do_jogo(const char *titleid, char npwr[][13], int max) {
    static const char *sub[] = {"trophy2/npbind.dat", "npbind.dat", "trophy/npbind.dat"};
    char c[512];
    for (int i = 0; i < 3; i++) {
        snprintf(c, sizeof c, "%s/system_data/priv/appmeta/%s/%s", plat_raiz(), titleid, sub[i]);
        size_t n;
        unsigned char *b = ler_ficheiro(c, 1 << 20, &n);
        if (!b) continue;
        int k = procurar_npwr(b, n, npwr, max);
        free(b);
        if (k) return k;
    }
    return 0;
}

static uint32_t be32(const unsigned char *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static uint64_t be64(const unsigned char *p) { return (uint64_t)be32(p) << 32 | be32(p + 4); }

#define UCP_MAGIC 0xB228C60Au

unsigned char *pacote_catalogo(const char *npwr, size_t *n) {
    static const char *preferidas[] = {"tropmeta_pt-PT.json", "tropmeta_pt-BR.json", "tropmeta_en-US.json", "tropmeta_en-GB.json"};
    char c[512];
    snprintf(c, sizeof c, "%s/user/trophy2/nobackup/conf/%s/TROPHY.UCP", plat_raiz(), npwr);
    FILE *f = fopen(c, "rb");
    if (!f) return NULL;

    unsigned char cab[0x60];
    unsigned char *idx = NULL, *pac = NULL;
    size_t usado = 0, cap = 0;
    if (fread(cab, 1, sizeof cab, f) != sizeof cab || be32(cab) != UCP_MAGIC) goto fim;
    uint32_t cont = be32(cab + 0x10);
    if (!cont || cont > 4096) goto fim;
    idx = malloc((size_t)cont * 64);
    if (!idx || fread(idx, 64, cont, f) != cont) goto fim;

    /* quais entram: tropconf.json + linguas preferidas; se nenhuma existir, a primeira tropmeta */
    static int quer[4096];
    memset(quer, 0, sizeof quer);
    int tem_meta = 0, primeira_meta = -1;
    for (uint32_t k = 0; k < cont; k++) {
        const char *nome = (const char *)idx + k * 64;
        if (strncmp(nome, "tropconf.json", 32) == 0) quer[k] = 1;
        if (strncmp(nome, "tropmeta_", 9) == 0 && primeira_meta < 0) primeira_meta = (int)k;
        for (int p = 0; p < 4; p++)
            if (strncmp(nome, preferidas[p], 32) == 0) { quer[k] = 1; tem_meta = 1; }
    }
    if (!tem_meta && primeira_meta >= 0) quer[primeira_meta] = 1;

    for (uint32_t k = 0; k < cont; k++) {
        if (!quer[k]) continue;
        const unsigned char *e = idx + k * 64;
        char nome[33];
        memcpy(nome, e, 32);
        nome[32] = 0;
        uint64_t off = be64(e + 32), tam = be64(e + 40);
        if (tam > (4u << 20)) continue;
        size_t ln = strlen(nome) + 1, preciso = usado + ln + 4 + (size_t)tam;
        if (preciso > cap) {
            cap = preciso * 2;
            unsigned char *nv = realloc(pac, cap);
            if (!nv) goto erro;
            pac = nv;
        }
        memcpy(pac + usado, nome, ln);
        usado += ln;
        pac[usado++] = (unsigned char)(tam >> 24);
        pac[usado++] = (unsigned char)(tam >> 16);
        pac[usado++] = (unsigned char)(tam >> 8);
        pac[usado++] = (unsigned char)tam;
        if (fseek(f, (long)off, SEEK_SET) != 0 || fread(pac + usado, 1, (size_t)tam, f) != (size_t)tam) goto erro;
        usado += (size_t)tam;
    }
    /* indice.txt: nomes de todas as entradas, para o site pedir as imagens que lhe faltam */
    {
        size_t ti = 0;
        for (uint32_t k = 0; k < cont; k++) ti += strnlen((const char *)idx + k * 64, 32) + 1;
        size_t preciso = usado + 11 + 4 + ti;
        if (preciso > cap) {
            unsigned char *nv = realloc(pac, cap = preciso);
            if (!nv) goto erro;
            pac = nv;
        }
        memcpy(pac + usado, "indice.txt", 11);
        usado += 11;
        pac[usado++] = (unsigned char)(ti >> 24);
        pac[usado++] = (unsigned char)(ti >> 16);
        pac[usado++] = (unsigned char)(ti >> 8);
        pac[usado++] = (unsigned char)ti;
        for (uint32_t k = 0; k < cont; k++) {
            size_t l = strnlen((const char *)idx + k * 64, 32);
            memcpy(pac + usado, idx + k * 64, l);
            usado += l;
            pac[usado++] = '\n';
        }
    }
    *n = usado;
    goto fim;
erro:
    free(pac);
    pac = NULL;
    usado = 0;
fim:
    free(idx);
    fclose(f);
    return usado ? pac : (free(pac), NULL);
}

unsigned char *ucp_extrair(const char *npwr, const char *nome, size_t *n) {
    char c[512];
    snprintf(c, sizeof c, "%s/user/trophy2/nobackup/conf/%s/TROPHY.UCP", plat_raiz(), npwr);
    FILE *f = fopen(c, "rb");
    if (!f) return NULL;
    unsigned char cab[0x60], e[64], *out = NULL;
    if (fread(cab, 1, sizeof cab, f) == sizeof cab && be32(cab) == UCP_MAGIC) {
        uint32_t cont = be32(cab + 0x10);
        for (uint32_t k = 0; k < cont && k < 4096; k++) {
            if (fseek(f, 0x60 + (long)k * 64, SEEK_SET) || fread(e, 1, 64, f) != 64) break;
            if (strncmp((const char *)e, nome, 32) != 0) continue;
            uint64_t off = be64(e + 32), tam = be64(e + 40);
            if (!tam || tam > (2u << 20)) break;
            out = malloc((size_t)tam);
            if (out && (fseek(f, (long)off, SEEK_SET) || fread(out, 1, (size_t)tam, f) != (size_t)tam)) { free(out); out = NULL; }
            if (out) *n = (size_t)tam;
            break;
        }
    }
    fclose(f);
    return out;
}

/* valor de "titleName" a seguir a `depois` (ou do inicio) no param.json */
static int titulo_apos(const char *j, const char *depois, char *out, size_t max) {
    const char *p = depois ? strstr(j, depois) : j;
    if (!p || !(p = strstr(p, "\"titleName\""))) return 0;
    if (!(p = strchr(p + 11, '"'))) return 0;
    p++;
    size_t k = 0;
    while (*p && *p != '"' && k + 1 < max) {
        if (*p == '\\' && p[1]) p++;
        out[k++] = *p++;
    }
    out[k] = 0;
    return k > 0;
}

void titulo_do_jogo(const char *titleid, char *out, size_t max) {
    char c[512];
    size_t n;
    out[0] = 0;
    snprintf(c, sizeof c, "%s/system_data/priv/appmeta/%s/param.json", plat_raiz(), titleid);
    char *j = (char *)ler_ficheiro(c, 1 << 20, &n);
    if (!j) return;
    if (!titulo_apos(j, "\"pt-PT\"", out, max) && !titulo_apos(j, "\"en-US\"", out, max)) titulo_apos(j, NULL, out, max);
    free(j);
}

void json_escapar(const char *s, char *out, size_t max) {
    size_t k = 0;
    for (; *s && k + 7 < max; s++) {
        unsigned char ch = (unsigned char)*s;
        if (ch == '"' || ch == '\\') { out[k++] = '\\'; out[k++] = (char)ch; }
        else if (ch < 0x20) k += (size_t)snprintf(out + k, max - k, "\\u%04x", ch);
        else out[k++] = (char)ch;
    }
    out[k] = 0;
}
