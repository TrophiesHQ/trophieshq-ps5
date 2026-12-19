/*
 * Modo livre na PS5: ajudas do etaHEN ligadas para o jogo aberto (ver livre.h).
 *
 *  - cheats: /data/etaHEN/config.ini com libhijacker_cheats=1 E cheats para este jogo nas listas do etaHEN
 *    (/data/etaHEN/cheats/{json,shn,mc4}.txt, linhas "CUSA12345_01.00.json=..."). Com os cheats ligados nao se
 *    sabe se foram usados: tal como no hardcore do RetroAchievements, para contar e preciso desliga-los.
 *  - patches: /data/etaHEN/patches/{xml,xml_prospero}/<TITLE>.xml; cada <Metadata> esta ligado se
 *    /data/etaHEN/patches/settings/0x<djb2(Title+Name+AppVer+caminho do xml+AppElf)>.txt comecar por '1'
 *    (game_patch_xml.cpp do etaHEN-Plugins). Patches so de graficos/desempenho (60 FPS, resolucao...) contam
 *    como jogo limpo, como no RPCS3.
 */
#include "livre.h"
#include "ficheiros.h"
#include "plataforma.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ETAHEN "/data/etaHEN"

unsigned long long livre_djb2(const char *s) {
    unsigned long long h = 5381;
    unsigned char c;
    while ((c = (unsigned char)*s++)) h = (h * 33) ^ c;
    return h;
}

static unsigned char *ler(const char *rel, size_t max, size_t *n) {
    char c[512];
    snprintf(c, sizeof c, "%s%s", plat_raiz(), rel);
    return ler_ficheiro(c, max, n);
}

/* acrescenta um codigo (percent-encoded; '|' separa codigos) */
static int juntar(char *out, size_t max, const char *codigo) {
    size_t k = strlen(out);
    if (k && k + 3 < max) { memcpy(out + k, "%7C", 3); k += 3; }
    for (const unsigned char *p = (const unsigned char *)codigo; *p && k + 4 < max; p++) {
        unsigned char c = *p == '|' ? '/' : *p;
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~' || c == ':') out[k++] = (char)c;
        else k += (size_t)snprintf(out + k, max - k, "%%%02X", c);
    }
    out[k] = 0;
    return 1;
}

/* ---------------- cheats ---------------- */
static int cheats_ligados(void) {
    size_t n;
    char *s = (char *)ler(ETAHEN "/config.ini", 64 << 10, &n);
    if (!s) return 0;
    s = realloc(s, n + 1);
    if (!s) return 0;
    s[n] = 0;
    int r = 0;
    for (char *l = s; l && *l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : NULL) {
        while (*l == ' ' || *l == '\t') l++;
        if (!strncmp(l, "libhijacker_cheats", 18)) {
            char *v = strchr(l, '=');
            r = v && atoi(v + 1) != 0;
        }
    }
    free(s);
    return r;
}

static int ha_cheats_para(const char *titleid) {
    static const char *listas[] = {ETAHEN "/cheats/json.txt", ETAHEN "/cheats/shn.txt", ETAHEN "/cheats/mc4.txt"};
    size_t t = strlen(titleid);
    for (unsigned i = 0; i < sizeof listas / sizeof listas[0]; i++) {
        size_t n;
        char *s = (char *)ler(listas[i], 4 << 20, &n);
        if (!s) continue;
        int achou = 0;
        for (size_t p = 0; p + t < n && !achou; ) {
            if ((p == 0 || s[p - 1] == '\n') && !strncmp(s + p, titleid, t) && s[p + t] == '_') achou = 1;
            char *nl = memchr(s + p, '\n', n - p);
            if (!nl) break;
            p = (size_t)(nl - s) + 1;
        }
        free(s);
        if (achou) return 1;
    }
    return 0;
}

/* ---------------- patches ---------------- */
/* valor de um atributo da tag (ja descodificado como o mxml faz: &amp; &lt; &gt; &quot; &apos; &#N; &#xN;) */
static void atributo(const char *tag, const char *fim, const char *nome, char *out, size_t max) {
    out[0] = 0;
    size_t ln = strlen(nome);
    for (const char *p = tag; p < fim; p++) {
        if (strncmp(p, nome, ln) || p[ln] != '=' || (p > tag && !isspace((unsigned char)p[-1]))) continue;
        char aspa = p[ln + 1];
        if (aspa != '"' && aspa != '\'') continue;
        const char *v = p + ln + 2;
        size_t k = 0;
        while (v < fim && *v != aspa && k + 1 < max) {
            if (*v == '&') {
                const char *pv = memchr(v, ';', (size_t)(fim - v));
                if (pv && pv - v < 10) {
                    char ent[12] = {0};
                    memcpy(ent, v + 1, (size_t)(pv - v - 1));
                    long c = -1;
                    if (!strcmp(ent, "amp")) c = '&';
                    else if (!strcmp(ent, "lt")) c = '<';
                    else if (!strcmp(ent, "gt")) c = '>';
                    else if (!strcmp(ent, "quot")) c = '"';
                    else if (!strcmp(ent, "apos")) c = '\'';
                    else if (ent[0] == '#') c = ent[1] == 'x' || ent[1] == 'X' ? strtol(ent + 2, NULL, 16) : strtol(ent + 1, NULL, 10);
                    if (c > 0) {
                        /* UTF-8 */
                        if (c < 0x80) out[k++] = (char)c;
                        else if (c < 0x800 && k + 2 < max) { out[k++] = (char)(0xC0 | (c >> 6)); out[k++] = (char)(0x80 | (c & 0x3F)); }
                        else if (c < 0x10000 && k + 3 < max) { out[k++] = (char)(0xE0 | (c >> 12)); out[k++] = (char)(0x80 | ((c >> 6) & 0x3F)); out[k++] = (char)(0x80 | (c & 0x3F)); }
                        v = pv + 1;
                        continue;
                    }
                }
            }
            out[k++] = *v++;
        }
        out[k] = 0;
        return;
    }
}

/* patch que nao ajuda a jogar (graficos, desempenho, correcoes): pode ficar ligado */
static int patch_grafico(const char *nome) {
    static const char *ok[] = {
        "fps", "frame", "resolution", "resolu", "widescreen", "16:9", "21:9", "ultrawide", "ultra wide", "aspect",
        "blur", "bloom", "depth of field", "dof", "vsync", "v-sync", "anti-alias", "antialias", "fxaa", "taa", "msaa",
        "shadow", "sombra", "fov", "field of view", "hud", "intro", "logo", "splash", "crash", "freeze", "stutter",
        "softlock", "lod", "draw distance", "texture", "lighting", "gamma", "brightness", "chromatic", "film grain",
        "vignette", "sharpen", "letterbox", "black bars", "performance", "pacing", "hz", "4k", "1080p", "1440p",
        "2160p", "720p", "quality", "graphic", "grafic", "gráfic", "ecrã", "ecra"};
    char m[256];
    size_t k = 0;
    for (; nome[k] && k + 1 < sizeof m; k++) m[k] = (char)tolower((unsigned char)nome[k]);
    m[k] = 0;
    for (unsigned i = 0; i < sizeof ok / sizeof ok[0]; i++)
        if (strstr(m, ok[i])) return 1;
    return 0;
}

static int patches(const char *titleid, char *out, size_t max) {
    static const char *pastas[] = {"xml", "xml_prospero"};
    int n_ajudas = 0;
    for (unsigned i = 0; i < 2; i++) {
        char rel[200];
        snprintf(rel, sizeof rel, ETAHEN "/patches/%s/%s.xml", pastas[i], titleid);
        size_t n;
        char *s = (char *)ler(rel, 4 << 20, &n);
        if (!s) continue;
        s = realloc(s, n + 1);
        if (!s) continue;
        s[n] = 0;
        for (char *p = strstr(s, "<Metadata"); p; p = strstr(p + 9, "<Metadata")) {
            char *fim = strchr(p, '>');
            if (!fim) break;
            char titulo[256], nome[256], ver[64], elf[128], chave[1024], def[256];
            atributo(p, fim, "Title", titulo, sizeof titulo);
            atributo(p, fim, "Name", nome, sizeof nome);
            atributo(p, fim, "AppVer", ver, sizeof ver);
            atributo(p, fim, "AppElf", elf, sizeof elf);
            /* o caminho entra no hash tal como o etaHEN o escreve (sempre /data/etaHEN/..., nunca a RAIZ de testes) */
            snprintf(chave, sizeof chave, "%s%s%s%s%s", titulo, nome, ver, rel, elf);
            snprintf(def, sizeof def, ETAHEN "/patches/settings/0x%016llx.txt", livre_djb2(chave));
            size_t dn;
            unsigned char *d = ler(def, 64, &dn);
            int ligado = d && dn > 0 && d[0] == '1';
            free(d);
            if (!ligado || patch_grafico(nome)) continue;
            char codigo[300];
            snprintf(codigo, sizeof codigo, "patch:%.80s", nome[0] ? nome : "?");
            n_ajudas += juntar(out, max, codigo);
        }
        free(s);
    }
    return n_ajudas;
}

int modo_livre(const char *titleid, char *out, size_t max) {
    if (!max) return 0;
    out[0] = 0;
    if (!titleid || !titleid[0]) return 0;
    int n = 0;
    if (cheats_ligados() && ha_cheats_para(titleid)) n += juntar(out, max, "cheats-etahen");
    n += patches(titleid, out, max);
    return n;
}
