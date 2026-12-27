#include "dados.h"
#include "../payload/canal.h"
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

int dados_config(const char *raiz, char *api, size_t ma, char *chave, size_t mc) {
    char c[512], l[512];
    snprintf(c, sizeof c, "%s/data/conquistas/config.ini", raiz);
    FILE *f = fopen(c, "r");
    if (!f) return -1;
    api[0] = chave[0] = 0;
    while (fgets(l, sizeof l, f)) {
        l[strcspn(l, "\r\n")] = 0;
        if (!strncmp(l, "api=", 4)) snprintf(api, ma, "%s", l + 4);
        if (!strncmp(l, "chave=", 6)) snprintf(chave, mc, "%s", l + 6);
    }
    fclose(f);
    size_t n = strlen(api);
    while (n && api[n - 1] == '/') api[--n] = 0;
    return api[0] && chave[0] ? 0 : -1;
}

/* GET em HTTP/1.0 (sem "chunked"), por http:// ou https:// (canal.c); devolve o corpo (malloc) ou NULL */
static char *http_get(const char *api, const char *chave, const char *caminho, int *codigo, char *erro, size_t me, size_t *tam) {
    char host[160], pedido[1024];
    *codigo = -1;
    canal_t *s = canal_abrir(api, host, sizeof host, 8, erro, me);
    if (!s) return NULL;
    int k = snprintf(pedido, sizeof pedido, "GET %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: TrophiesHQ-PS5\r\nAuthorization: Bearer %s\r\n\r\n", caminho, host, chave);
    if (k <= 0 || (size_t)k >= sizeof pedido || canal_escrever(s, pedido, (size_t)k) != 0) { canal_fechar(s); snprintf(erro, me, "falha a enviar o pedido"); return NULL; }

    size_t cap = 1 << 16, usado = 0;
    char *b = malloc(cap);
    long r;
    while (b && (r = canal_ler(s, b + usado, cap - usado - 1)) > 0) {
        usado += (size_t)r;
        if (usado + 1 >= cap) {
            char *nb = realloc(b, cap *= 2);
            if (!nb) { free(b); b = NULL; }
            else b = nb;
        }
    }
    canal_fechar(s);
    if (!b) { snprintf(erro, me, "sem memória"); return NULL; }
    b[usado] = 0;
    sscanf(b, "HTTP/1.%*d %d", codigo);
    char *corpo = strstr(b, "\r\n\r\n");
    if (!corpo) { free(b); snprintf(erro, me, "resposta inválida do site"); return NULL; }
    corpo += 4;
    size_t nc = usado - (size_t)(corpo - b);
    memmove(b, corpo, nc + 1); /* corpo pode ser binario: usa o tamanho, nao strlen */
    if (tam) *tam = nc;
    return b;
}

int dados_guardar_config(const char *raiz, const char *api, const char *chave) {
    char c[512], tmp[520];
    snprintf(c, sizeof c, "%s/data", raiz);
    mkdir(c, 0777);
    snprintf(c, sizeof c, "%s/data/conquistas", raiz);
    mkdir(c, 0777);
    snprintf(c, sizeof c, "%s/data/conquistas/config.ini", raiz);
    snprintf(tmp, sizeof tmp, "%s.novo", c);
    FILE *f = fopen(tmp, "w");
    if (!f) return -1;
    int ok = fprintf(f, "api=%s\nchave=%s\n", api, chave) > 0;
    ok = fclose(f) == 0 && ok;
    /* troca de uma vez: o vigia nunca le um ficheiro a meio */
    return ok && rename(tmp, c) == 0 ? 0 : -1;
}

/* para por num URL: so letras, numeros e - _ . ~ */
static void url_codificar(const char *s, char *out, size_t m) {
    size_t k = 0;
    for (; *s && k + 4 < m; s++) {
        unsigned char ch = (unsigned char)*s;
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || strchr("-_.~", ch)) out[k++] = (char)ch;
        else k += (size_t)snprintf(out + k, m - k, "%%%02X", ch);
    }
    out[k] = 0;
}

int dados_emparelhar_novo(const char *api, const char *nome, char *codigo, size_t mc, char *segredo, size_t ms, int *minutos, char *erro, size_t me) {
    char cam[200], n[120];
    int st;
    url_codificar(nome, n, sizeof n);
    snprintf(cam, sizeof cam, "/api/app/emparelhar?novo=1&nome=%s", n);
    char *t = http_get(api, "", cam, &st, erro, me, NULL);
    if (!t) return -1;
    char *p = t, *c;
    int ok = st == 200 && t[0] == 'C' && t[1] == '\t';
    if (ok) {
        p = t + 2;
        p[strcspn(p, "\r\n")] = 0;
        snprintf(codigo, mc, "%s", (c = strsep(&p, "\t")) ? c : "");
        snprintf(segredo, ms, "%s", (c = strsep(&p, "\t")) ? c : "");
        *minutos = atoi((c = strsep(&p, "\t")) ? c : "10");
        ok = codigo[0] && segredo[0];
    }
    if (!ok) snprintf(erro, me, "o site respondeu %d (tem a versão com códigos?)", st);
    free(t);
    return ok ? 0 : -1;
}

int dados_emparelhar_estado(const char *api, const char *segredo, char *chave, size_t mc, char *utilizador, size_t mu) {
    char cam[200], erro[120];
    int st, r = -1;
    snprintf(cam, sizeof cam, "/api/app/emparelhar?segredo=%s", segredo);
    char *t = http_get(api, "", cam, &st, erro, sizeof erro, NULL);
    if (!t) return -1;
    if (st == 200) {
        t[strcspn(t, "\r\n")] = 0;
        if (t[0] == 'E') r = 0;
        else if (t[0] == 'X') r = 2;
        else if (t[0] == 'K' && t[1] == '\t') {
            char *p = t + 2, *c;
            snprintf(chave, mc, "%s", (c = strsep(&p, "\t")) ? c : "");
            snprintf(utilizador, mu, "%s", (c = strsep(&p, "\t")) ? c : "");
            r = chave[0] ? 1 : -1;
        }
    }
    free(t);
    return r;
}

int dados_imagem(const char *api, const char *chave, const char *npwr, const char *nome, int t, unsigned char **rgba) {
    char cam[160], erro[120];
    int codigo;
    size_t n = 0;
    *rgba = NULL;
    snprintf(cam, sizeof cam, "/api/app/imagem?npwr=%s&nome=%s&t=%d", npwr, nome, t);
    char *b = http_get(api, chave, cam, &codigo, erro, sizeof erro, &n);
    if (!b) return -1;
    if (codigo == 200 && n == (size_t)t * t * 4) { *rgba = (unsigned char *)b; return 0; }
    free(b);
    return codigo == 404 ? 1 : -1;
}

int dados_novidades(const char *api, const char *chave, int desde, int *ultimo, novidade_t *out, int max) {
    char cam[80], erro[120];
    int codigo, k = 0;
    snprintf(cam, sizeof cam, "/api/app/novidades?desde=%d", desde);
    char *t = http_get(api, chave, cam, &codigo, erro, sizeof erro, NULL);
    if (!t) return -1;
    if (codigo != 200) { free(t); return -1; }
    char *salvar = NULL;
    for (char *lin = strtok_r(t, "\n", &salvar); lin; lin = strtok_r(NULL, "\n", &salvar)) {
        if (lin[1] != '\t') continue;
        char *p = lin + 2;
        if (lin[0] == 'N') *ultimo = atoi(p);
        else if (lin[0] == 'D' && k < max) {
            novidade_t *v = &out[k++];
            memset(v, 0, sizeof *v);
            char *c;
            v->id = atoi(strsep(&p, "\t"));
            snprintf(v->npwr, sizeof v->npwr, "%s", (c = strsep(&p, "\t")) ? c : "");
            v->trofeu = atoi((c = strsep(&p, "\t")) ? c : "0");
            v->grau = (c = strsep(&p, "\t")) ? c[0] : 'B';
            v->pontos = atoi((c = strsep(&p, "\t")) ? c : "0");
            snprintf(v->jogo, sizeof v->jogo, "%s", (c = strsep(&p, "\t")) ? c : "");
            snprintf(v->nome, sizeof v->nome, "%s", (c = strsep(&p, "\t")) ? c : "");
        }
    }
    free(t);
    return k;
}

static char *campo(char **p) {
    char *ini = *p;
    if (!ini) return "";
    char *t = strchr(ini, '\t');
    if (t) { *t = 0; *p = t + 1; }
    else *p = NULL;
    return ini;
}

static char CACHE[512];
void dados_cache(const char *ficheiro) { snprintf(CACHE, sizeof CACHE, "%s", ficheiro); }

static int ler_texto(char *t, resumo_t *r, char *erro, size_t me);

int dados_obter(const char *api, const char *chave, resumo_t *r, char *erro, size_t me) {
    int codigo;
    size_t n = 0;
    char *t = http_get(api, chave, "/api/app/resumo", &codigo, erro, me, &n);
    if (!t) return -1;
    if (codigo != 200) {
        t[strcspn(t, "\n")] = 0;
        snprintf(erro, me, "o site respondeu %d: %.80s", codigo, t);
        free(t);
        return codigo == 401 ? -2 : -1; /* -2: a chave ja nao vale */
    }
    /* guarda uma copia (troca de uma vez, para nunca ficar meia) antes de a dividir em linhas */
    if (CACHE[0] && n) {
        char tmp[530];
        snprintf(tmp, sizeof tmp, "%s.novo", CACHE);
        FILE *f = fopen(tmp, "wb");
        if (f) {
            int ok = fwrite(t, 1, n, f) == n;
            ok = fclose(f) == 0 && ok;
            if (ok) rename(tmp, CACHE);
            else remove(tmp);
        }
    }
    return ler_texto(t, r, erro, me);
}

int dados_ler_cache(resumo_t *r, long *idade) {
    struct stat st;
    if (!CACHE[0] || stat(CACHE, &st) || st.st_size <= 0 || st.st_size > (32 << 20)) return -1;
    FILE *f = fopen(CACHE, "rb");
    if (!f) return -1;
    char *t = malloc((size_t)st.st_size + 1);
    size_t n = t ? fread(t, 1, (size_t)st.st_size, f) : 0;
    fclose(f);
    if (!t || n != (size_t)st.st_size) { free(t); return -1; }
    t[n] = 0;
    struct timeval agora;
    gettimeofday(&agora, NULL);
    *idade = (long)(agora.tv_sec - st.st_mtime);
    char erro[80];
    return ler_texto(t, r, erro, sizeof erro);
}

/* divide o texto do resumo (e liberta-o) */
static int ler_texto(char *t, resumo_t *r, char *erro, size_t me) {
    memset(r, 0, sizeof *r);
    /* conta linhas para reservar memoria */
    int nj = 0, nc = 0;
    for (char *q = t; *q; q++)
        if ((q == t || q[-1] == '\n') && q[1] == '\t') nj += *q == 'J', nc += *q == 'C';
    r->j = calloc((size_t)nj + 1, sizeof(jogo_t));
    conq_t *todas = calloc((size_t)nc + 1, sizeof(conq_t));
    int ic = 0;
    if (!r->j || !todas) { free(t); snprintf(erro, me, "sem memória"); return -1; }

    jogo_t *j = NULL;
    char *salvar = NULL; /* strtok_r: a outra thread tambem divide texto */
    for (char *lin = strtok_r(t, "\n", &salvar); lin; lin = strtok_r(NULL, "\n", &salvar)) {
        char *p = lin + 2;
        if (lin[1] != '\t') continue;
        if (lin[0] == 'U') {
            snprintf(r->nome, sizeof r->nome, "%s", campo(&p));
            r->pontos = atoi(campo(&p));
            r->ganhas = atoi(campo(&p));
            r->total = atoi(campo(&p));
        } else if (lin[0] == 'R') {
            r->tem_ra = 1;
            snprintf(r->ra_nome, sizeof r->ra_nome, "%s", campo(&p));
            r->ra_hc = atoi(campo(&p));
            r->ra_sc = atoi(campo(&p));
        } else if (lin[0] == 'P') {
            r->posicao = atoi(campo(&p));
            r->jogadores = atoi(campo(&p));
        } else if (lin[0] == 'E') {
            r->tem_estado = 1;
            r->e_vigia = atoi(campo(&p));
            r->e_ps5debug = atoi(campo(&p));
            r->e_desde = atoi(campo(&p));
        } else if (lin[0] == 'J') {
            j = &r->j[r->nj++];
            snprintf(j->npwr, sizeof j->npwr, "%s", campo(&p));
            snprintf(j->titulo, sizeof j->titulo, "%s", campo(&p));
            j->ganhas = atoi(campo(&p));
            j->total = atoi(campo(&p));
            j->pontos = atoi(campo(&p));
            j->pontos_total = atoi(campo(&p));
            snprintf(j->plataforma, sizeof j->plataforma, "%s", campo(&p));
            const char *origem = campo(&p);
            j->ra = strcmp(origem, "ra") == 0;
            j->psn = strcmp(origem, "psn") == 0;
            j->c = todas + ic; /* as conquistas deste jogo comecam aqui */
        } else if (lin[0] == 'C' && j && ic < nc) {
            conq_t *c = &todas[ic++];
            j->nc++;
            c->trofeu = atoi(campo(&p));
            c->grau = campo(&p)[0];
            c->pontos = atoi(campo(&p));
            c->estado = campo(&p)[0];
            snprintf(c->quando, sizeof c->quando, "%s", campo(&p));
            snprintf(c->nome, sizeof c->nome, "%s", campo(&p));
            snprintf(c->descricao, sizeof c->descricao, "%s", campo(&p));
            c->modo = campo(&p)[0];
            const char *rr = campo(&p);
            c->raridade = rr[0] ? (float)atof(rr) : -1;
            c->fonte = campo(&p)[0];
        }
    }
    free(t);
    if (!r->nj) free(todas);
    if (!r->nome[0]) { snprintf(erro, me, "resposta vazia do site"); return -1; }
    return 0;
}

void dados_libertar(resumo_t *r) {
    if (r->nj) free(r->j[0].c);
    free(r->j);
    memset(r, 0, sizeof *r);
}
