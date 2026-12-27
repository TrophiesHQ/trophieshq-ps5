/*
 * TrophiesHQ - app nativa para a PS5.
 * Mostra as tuas conquistas (as do site, com os nomes que lhes deste) com o comando:
 *   setas = mover   X = abrir   O = voltar / sair   triangulo = atualizar
 * Le /data/conquistas/config.ini (api= e chave=, os mesmos do vigia) e pede /api/app/resumo.
 */
#include "dados.h"
#include "desenho.h"
#include "paralelo.h"
#include "ps5ecra.h"
#include "som.h"
#include <arpa/inet.h>
#include <math.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* ---------------- cores ---------------- */
/* fundo e cartoes neutros, como o site desde dez. 2026: a cor vem das capas, dos graus e do ambar do RA */
#define C_TOPO     COR(9, 8, 16)
#define C_BAIXO    COR(13, 11, 22)
#define C_VIOLETA  COR(139, 92, 246)
#define C_CIANO    COR(34, 211, 238)
#define C_ROSA     COR(232, 121, 249) /* #e879f9, rosa da marca (site) */
#define C_OURO     COR(255, 204, 77)  /* #ffcc4d, ouro dos trofeus (site) */
#define C_AMBAR    COR(252, 211, 77)  /* #fcd34d, RetroAchievements (site) */
#define C_BRANCO   COR(255, 255, 255)
#define C_TEXTO2   COR(190, 182, 220)
#define C_VIDRO    COR(24, 21, 36)
#define C_ESCURO   COR(14, 12, 22)
#define C_TEXTO3   COR(150, 142, 182) /* texto apagado: >= 4.5:1 sobre C_VIDRO (antes 130,122,160 = 4.4:1) */
#define C_ERRO     COR(251, 113, 133) /* #fb7185 */
#define C_VERDE    COR(80, 220, 170)
#define C_CEU      COR(125, 211, 252) /* #7dd3fc, PSN (site) */

/* lingua: portugues se a PS5 estiver em portugues, senao ingles (como o site) */
static int PT;
#define TR(pt, en) (PT ? (pt) : (en))

static uint32_t cor_grau(char g) {
    switch (g) {
    case 'P': return COR(217, 236, 255); /* cores dos graus iguais as do site (components/cores.ts) */
    case 'G': return COR(255, 204, 77);
    case 'S': return COR(215, 221, 232);
    default:  return COR(208, 136, 78);
    }
}

static float suave(float t) { /* ease-out cubico */
    if (t <= 0) return 0;
    if (t >= 1) return 1;
    float u = 1 - t;
    return 1 - u * u * u;
}
static float lim(float v, float a, float b) { return v < a ? a : v > b ? b : v; }

/* ---------------- estado ---------------- */
static resumo_t R;
static int TEM_DADOS;
static int OFFLINE;       /* 1 = os dados vem da copia guardada (o site nao respondeu) */
static double T_RECEBIDO; /* quando o site mandou estes dados (relogio de ecra_tempo; antes de abrir se for a copia) */
static int LINGUA;        /* 0 = a da PS5, 1 = portugues, 2 = ingles (menu; vista.ini) */
static int SONS = 1;      /* menu; vista.ini */
static int COMPACTA;      /* jogos em grelha compacta (menu "Jogos"; vista.ini compacta=) */
static float CAMYJ;       /* camara vertical da grelha compacta */
static int ULT_J = -1, ULT_C = -1; /* ultima conquista ganha (indices em R.j / j->c) */
static char ERRO[200], API[256], CHAVE[128];

/* tempos do arranque (ms) em /data/conquistas/app.txt, para ver o que demora */
#include <sys/time.h>
#include <time.h>
static char MARCA_FICH[320];
static void marca(const char *o_que) {
    if (!MARCA_FICH[0]) return;
    struct timeval tv;
    gettimeofday(&tv, NULL);
    struct tm tm;
    time_t s = tv.tv_sec;
    gmtime_r(&s, &tm);
    FILE *f = fopen(MARCA_FICH, "a");
    if (!f) return;
    fprintf(f, "%04d-%02d-%02d %02d:%02d:%02d.%03d UTC  app: %s\n", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
            tm.tm_hour, tm.tm_min, tm.tm_sec, (int)(tv.tv_usec / 1000), o_que);
    fclose(f);
}
static int ECRA;          /* 0 inicio, 1 jogo */
static int SJ, SC;        /* jogo e conquista selecionados */
static float CAMX, CAMY;
static double T_ECRA, T_DADOS, T_SEL, T_AVISO;
static char AVISO[120];
static uint32_t *FUNDO;

static void medalha(float cx, float cy, float r, char grau, int ganha, int alfa, double t, int semente);
static void texto_centro(int f, float tam, float cx, float y, const char *s, uint32_t cor, int alfa);

/* ---------------- rede em segundo plano: imagens + novidades ---------------- */
typedef struct {
    char npwr[16], nome[12];
    int t;
    int estado;              /* 0 na fila, 1 pronta, 2 nao existe, 3 erro */
    unsigned char *rgba;
} img_t;
#define MAX_IMG 1024
static img_t IMG[MAX_IMG];
static int NIMG;
static pthread_mutex_t MX = PTHREAD_MUTEX_INITIALIZER;
static int ULTIMO_ID = -1;   /* -1 = ainda sem ponto de partida */
static novidade_t NOVAS[8];
static int NNOVAS;

/* imagem pronta ou NULL (e pede-a a thread de rede se ainda nao foi pedida) */
static const unsigned char *imagem(const char *npwr, const char *nome, int t) {
    const unsigned char *r = NULL;
    pthread_mutex_lock(&MX);
    int i;
    for (i = 0; i < NIMG; i++)
        if (IMG[i].t == t && !strcmp(IMG[i].nome, nome) && !strcmp(IMG[i].npwr, npwr)) break;
    if (i < NIMG) r = IMG[i].estado == 1 ? IMG[i].rgba : NULL;
    else if (NIMG < MAX_IMG) {
        img_t *m = &IMG[NIMG++];
        snprintf(m->npwr, sizeof m->npwr, "%s", npwr);
        snprintf(m->nome, sizeof m->nome, "%s", nome);
        m->t = t;
        m->estado = 0;
        m->rgba = NULL;
    }
    pthread_mutex_unlock(&MX);
    return r;
}

static const unsigned char *imagem_trofeu(const char *npwr, int trofeu, int t) {
    char n[12];
    snprintf(n, sizeof n, "trop%04d", trofeu);
    return imagem(npwr, n, t);
}

static void *rede(void *x) {
    double ultima = -10;
    for (;;) {
        char npwr[16], nome[12];
        int t = 0, k = -1;
        pthread_mutex_lock(&MX);
        for (int i = 0; i < NIMG; i++)
            if (IMG[i].estado == 0) { k = i; snprintf(npwr, sizeof npwr, "%s", IMG[i].npwr); snprintf(nome, sizeof nome, "%s", IMG[i].nome); t = IMG[i].t; break; }
        pthread_mutex_unlock(&MX);
        if (k >= 0) {
            unsigned char *p = NULL;
            /* primeiro o disco (/data/conquistas/imagens): abre logo, e funciona sem ligacao ao site */
            char f[400];
            size_t tam = (size_t)t * t * 4;
            snprintf(f, sizeof f, "%s/data/conquistas/imagens/%s_%s_%d_v2.rgba", ecra_raiz(), npwr, nome, t);
            int rc = -1;
            FILE *fp = fopen(f, "rb");
            if (fp) {
                p = malloc(tam);
                if (p && fread(p, 1, tam, fp) == tam) rc = 0;
                else { free(p); p = NULL; }
                fclose(fp);
            }
            if (rc != 0) {
                rc = dados_imagem(API, CHAVE, npwr, nome, t, &p);
                if (rc == 0) { /* guarda (troca de uma vez, para nunca ficar meia) */
                    char tmp[410];
                    snprintf(tmp, sizeof tmp, "%s.novo", f);
                    if ((fp = fopen(tmp, "wb"))) {
                        int ok = fwrite(p, 1, tam, fp) == tam;
                        ok = fclose(fp) == 0 && ok;
                        if (ok) rename(tmp, f);
                        else remove(tmp);
                    }
                }
            }
            static int primeira = 1;
            if (primeira) { primeira = 0; marca(rc == 0 ? "primeira imagem recebida" : "primeira imagem FALHOU"); }
            pthread_mutex_lock(&MX);
            IMG[k].rgba = p;
            IMG[k].estado = rc == 0 ? 1 : rc == 1 ? 2 : 3;
            pthread_mutex_unlock(&MX);
            continue;
        }
        double agora = ecra_tempo();
        if (agora - ultima >= 3) {
            ultima = agora;
            novidade_t v[5];
            int desde, ult = -1;
            pthread_mutex_lock(&MX);
            desde = ULTIMO_ID < 0 ? 0 : ULTIMO_ID;
            pthread_mutex_unlock(&MX);
            int n = dados_novidades(API, CHAVE, desde, &ult, v, 5);
            pthread_mutex_lock(&MX);
            if (n >= 0 && ult >= 0) {
                if (ULTIMO_ID >= 0)
                    for (int i = 0; i < n && NNOVAS < 8; i++) NOVAS[NNOVAS++] = v[i];
                ULTIMO_ID = ult;
            }
            /* imagens que falharam por rede: tenta outra vez */
            for (int i = 0; i < NIMG; i++)
                if (IMG[i].estado == 3) IMG[i].estado = 0;
            pthread_mutex_unlock(&MX);
        }
        usleep(40000);
    }
    return x;
}

/* ---------------- ligar a uma conta com um codigo (thread) ---------------- */
#ifndef API_PADRAO
#define API_PADRAO "https://trophieshq.org"
#endif
static int LG_ATIVO, LG_GERACAO, LG_PRONTO, LG_FALHOU, LG_MINUTOS;
static char LG_CODIGO[16], LG_SEGREDO[80], LG_ERRO[160], LG_CHAVE[128], LG_UTIL[64];
static char LG_MOTIVO[160]; /* porque se esta a ligar outra vez (vazio = normal) */
static double LG_EXPIRA;

static void ligar_comecar(void) {
    pthread_mutex_lock(&MX);
    LG_ATIVO = 1;
    LG_GERACAO++;
    LG_PRONTO = LG_FALHOU = 0;
    LG_CODIGO[0] = LG_SEGREDO[0] = LG_ERRO[0] = 0;
    pthread_mutex_unlock(&MX);
}

static void ligar_parar(void) {
    pthread_mutex_lock(&MX);
    LG_ATIVO = 0;
    LG_GERACAO++;
    pthread_mutex_unlock(&MX);
}

static void *ligar_thread(void *x) {
    for (;;) {
        char api[256], seg[80];
        pthread_mutex_lock(&MX);
        int ativo = LG_ATIVO && !LG_PRONTO, ger = LG_GERACAO, tem = LG_SEGREDO[0] != 0;
        snprintf(api, sizeof api, "%s", API);
        snprintf(seg, sizeof seg, "%s", LG_SEGREDO);
        pthread_mutex_unlock(&MX);
        if (!ativo) { usleep(200000); continue; }

        if (!tem) {
            char cod[16], s[80], erro[160];
            int min = 10;
            int r = dados_emparelhar_novo(api, "PS5", cod, sizeof cod, s, sizeof s, &min, erro, sizeof erro);
            pthread_mutex_lock(&MX);
            if (ger == LG_GERACAO) {
                if (r == 0) {
                    snprintf(LG_CODIGO, sizeof LG_CODIGO, "%s", cod);
                    snprintf(LG_SEGREDO, sizeof LG_SEGREDO, "%s", s);
                    LG_MINUTOS = min;
                    LG_EXPIRA = ecra_tempo() + min * 60.0;
                    LG_FALHOU = 0;
                } else {
                    snprintf(LG_ERRO, sizeof LG_ERRO, "%s", erro);
                    LG_FALHOU = 1;
                }
            }
            pthread_mutex_unlock(&MX);
            if (r) sleep(3);
            continue;
        }

        char chave[128], util[64];
        int r = dados_emparelhar_estado(api, seg, chave, sizeof chave, util, sizeof util);
        pthread_mutex_lock(&MX);
        if (ger == LG_GERACAO) {
            if (r == 1) {
                snprintf(LG_CHAVE, sizeof LG_CHAVE, "%s", chave);
                snprintf(LG_UTIL, sizeof LG_UTIL, "%s", util);
                LG_PRONTO = 1;
            } else if (r == 2) {
                LG_CODIGO[0] = LG_SEGREDO[0] = 0; /* expirou: pede outro */
            }
            LG_FALHOU = r < 0;
            if (r < 0) snprintf(LG_ERRO, sizeof LG_ERRO, TR("o site (%s) não responde", "the site (%s) isn't responding"), api);
        }
        pthread_mutex_unlock(&MX);
        sleep(2);
    }
    return x;
}

/* ---------------- aviso ao vivo ---------------- */
static novidade_t OV;
static double T_OV = -100;
#define DURACAO_OV 6.0

static void aviso_vivo(double t) {
    float e = (float)(t - T_OV);
    if (e > DURACAO_OV) return;
    float entra = suave(e / 0.5f), sai = lim((float)(DURACAO_OV - e) / 0.6f, 0, 1);
    float f = entra * sai;
    uint32_t cg = cor_grau(OV.grau);
    float cx = ECRA_L / 2.0f, cy = 400;
    d_retangulo(0, 0, ECRA_L, ECRA_A, COR(4, 2, 12), (int)(185 * f));
    d_brilho(cx, cy, 520, cg, (int)((70 + 30 * sinf(e * 4)) * f));
    /* raios a rodar */
    for (int i = 0; i < 14; i++) {
        float a = e * 0.4f + i * 0.4487989f;
        d_linha_grossa(cx + cosf(a) * 150, cy + sinf(a) * 150, cx + cosf(a) * 420, cy + sinf(a) * 420, 10, cg, (int)(28 * f));
    }
    /* ondas de choque */
    for (int k = 0; k < 3; k++) {
        float o = e - k * 0.35f;
        if (o < 0 || o > 1.4f) continue;
        float r = 120 + o * 520;
        d_anel(cx, cy, r, r - 6, 1, cg, (int)(160 * (1 - o / 1.4f) * f));
    }
    /* faiscas */
    for (int i = 0; i < 70; i++) {
        uint32_t s = (uint32_t)i * 2654435761u;
        float ang = (s & 1023) / 1023.0f * 6.2831853f, vel = 260 + (s >> 10 & 255) * 2.2f;
        float o = e - 0.15f - (s >> 18 & 15) * 0.02f;
        if (o <= 0 || o > 2.2f) continue;
        float x = cx + cosf(ang) * vel * o, y = cy + sinf(ang) * vel * o + 220 * o * o;
        d_circulo(x, y, 3.5f - o, (i & 1) ? cg : C_BRANCO, (int)(230 * (1 - o / 2.2f) * f));
    }
    /* imagem (ou medalha) */
    const unsigned char *im = imagem_trofeu(OV.npwr, OV.trofeu, 256);
    float pulo = 1 + 0.06f * sinf(e * 3);
    d_circulo(cx, cy, 150 * pulo, C_ESCURO, (int)(200 * f));
    d_anel(cx, cy, 156 * pulo, 146 * pulo, lim(e / 0.9f, 0, 1), cg, (int)(255 * f));
    if (im) d_imagem(im, 256, cx - 128, cy - 128, (int)(255 * f), 0, 0);
    else medalha(cx, cy, 110, OV.grau, 1, (int)(255 * f), t, OV.trofeu);

    int a = (int)(255 * f);
    texto_centro(F_MEDIO, 34, cx, 610, TR("CONQUISTA DESBLOQUEADA", "ACHIEVEMENT UNLOCKED"), cg, a);
    d_texto_caixa(F_NEGRITO, 60, 260, 662, ECRA_L - 520, 2, 68, OV.nome, C_BRANCO, a, 1);
    texto_centro(F_NORMAL, 30, cx, 820, OV.jogo, C_TEXTO2, a);
    char l[40];
    snprintf(l, sizeof l, TR("+%d pontos", "+%d points"), (int)(OV.pontos * suave((e - 0.4f) / 1.0f) + 0.5f));
    texto_centro(F_NEGRITO, 52, cx, 880, l, C_OURO, a);
}

/* ---------------- comando com repeticao ---------------- */
static const uint32_t BOTOES[] = {BOTAO_CIMA, BOTAO_BAIXO, BOTAO_ESQUERDA, BOTAO_DIREITA, BOTAO_X, BOTAO_CIRCULO, BOTAO_TRIANGULO, BOTAO_OPTIONS, BOTAO_QUADRADO, BOTAO_L1, BOTAO_R1, BOTAO_L2, BOTAO_R2};
#define NBOTOES (int)(sizeof BOTOES / sizeof BOTOES[0])
static uint32_t ANT;
static double T_PRIM[NBOTOES], T_REP[NBOTOES];

static uint32_t premidos(double t) {
    uint32_t b = comando_botoes(), ev = 0;
    for (int i = 0; i < NBOTOES; i++) {
        uint32_t m = BOTOES[i];
        if (!(b & m)) continue;
        if (!(ANT & m)) { ev |= m; T_PRIM[i] = T_REP[i] = t; }
        else if (i < 4 && t - T_PRIM[i] > 0.4 && t - T_REP[i] > 0.11) { ev |= m; T_REP[i] = t; }
    }
    ANT = b;
    return ev;
}

/* ---------------- utilitarios ---------------- */
static void iniciais(const char *s, char *out) {
    int k = 0, nova = 1;
    for (; *s && k < 2; s++) {
        char c = *s;
        int letra = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
        if (letra && nova) { out[k++] = (c >= 'a' && c <= 'z') ? c - 32 : c; nova = 0; }
        else if (c == ' ' || c == ':' || c == '-') nova = 1;
    }
    out[k] = 0;
    if (!k) strcpy(out, "?");
}

static void data_pt(const char *q, char *out, size_t m) { /* "2026-12-11 12:47" -> "11/12/2026 12:47" */
    if (strlen(q) >= 16) snprintf(out, m, "%.2s/%.2s/%.4s %.5s", q + 8, q + 5, q, q + 11);
    else snprintf(out, m, "%s", q);
}

static void texto_centro(int f, float tam, float cx, float y, const char *s, uint32_t cor, int alfa) {
    d_texto(f, tam, cx - d_largura(f, tam, s) / 2.0f, y, s, cor, alfa);
}

static void texto_direita(int f, float tam, float xd, float y, const char *s, uint32_t cor, int alfa) {
    d_texto(f, tam, xd - d_largura(f, tam, s), y, s, cor, alfa);
}

/* estrela de 5 pontas cheia */
static void estrela(float cx, float cy, float r, uint32_t cor, int alfa) {
    float vx[10], vy[10];
    for (int i = 0; i < 10; i++) {
        float a = -1.5707963f + i * 0.6283185f, rr = (i & 1) ? r * 0.45f : r;
        vx[i] = cx + cosf(a) * rr;
        vy[i] = cy + sinf(a) * rr;
    }
    uint32_t *px = ecra_pixeis();
    int ya = (int)(cy - r), yb = (int)(cy + r);
    if (ya < d_faixa_y0()) ya = d_faixa_y0();
    if (yb >= d_faixa_y1()) yb = d_faixa_y1() - 1;
    for (int y = ya; y <= yb; y++)
        for (int x = (int)(cx - r); x <= (int)(cx + r); x++) {
            int dentro = 0;
            float px_ = x + 0.5f, py_ = y + 0.5f;
            for (int i = 0, j = 9; i < 10; j = i++)
                if (((vy[i] > py_) != (vy[j] > py_)) && (px_ < (vx[j] - vx[i]) * (py_ - vy[i]) / (vy[j] - vy[i]) + vx[i])) dentro = !dentro;
            if (dentro && (unsigned)x < ECRA_L && (unsigned)y < ECRA_A) {
                (void)px;
                d_retangulo(x, y, 1, 1, cor, alfa);
            }
        }
}

/* medalha de uma conquista */
static void medalha(float cx, float cy, float r, char grau, int ganha, int alfa, double t, int semente) {
    if (ganha) {
        uint32_t c = cor_grau(grau);
        d_brilho(cx, cy, r * 1.7f, c, alfa / 4);
        d_circulo(cx, cy, r, c, alfa);
        d_circulo(cx, cy, r * 0.82f, COR(40, 28, 70), alfa);
        d_anel(cx, cy, r * 0.82f, r * 0.74f, 1, c, alfa * 3 / 4);
        estrela(cx, cy + 1, r * 0.48f, c, alfa);
        /* reflexo que passa de vez em quando */
        float f = (float)fmod(t * 0.35 + semente * 0.137, 1.0);
        if (f < 0.25f) d_brilho(cx - r + f * 8 * r, cy - r * 0.3f, r * 0.55f, C_BRANCO, alfa * 70 / 255);
    } else {
        d_circulo(cx, cy, r, COR(58, 52, 86), alfa * 3 / 4);
        d_circulo(cx, cy, r * 0.84f, COR(34, 28, 58), alfa);
        /* cadeado */
        float s = r / 48.0f;
        d_anel(cx, cy - 8 * s, 12 * s, 7 * s, 1, COR(120, 112, 150), alfa);
        d_ret_arredondado(cx - 16 * s, cy - 6 * s, 32 * s, 24 * s, 5 * s, COR(120, 112, 150), alfa);
        d_circulo(cx, cy + 5 * s, 3.5f * s, COR(34, 28, 58), alfa);
    }
}

/* imagem real da conquista (96x96) com o grau no canto; sem imagem (ou secreta) usa a medalha desenhada */
static void imagem_ou_medalha(const char *npwr, const conq_t *c, float cx, float cy, int alfa, double t, int semente) {
    int ganha = c->estado == 'V'; /* como no site: so as verificadas contam */
    int secreta = !ganha && !strcmp(c->nome, "Conquista secreta");
    const unsigned char *im = secreta ? NULL : imagem_trofeu(npwr, c->trofeu, 96);
    if (!im) { medalha(cx, cy, 46, c->grau, ganha, alfa, t, semente); return; }
    if (ganha) d_brilho(cx, cy, 80, cor_grau(c->grau), alfa / 5);
    d_imagem(im, 96, cx - 48, cy - 48, ganha ? alfa : alfa * 200 / 255, !ganha, 0);
    /* grau no canto; cadeado pequeno se ainda nao for tua */
    d_circulo(cx + 36, cy + 36, 11, COR(16, 11, 36), alfa);
    if (ganha) d_circulo(cx + 36, cy + 36, 8, cor_grau(c->grau), alfa);
    else {
        d_anel(cx + 36, cy + 32, 4.5f, 2.5f, 1, COR(170, 162, 200), alfa);
        d_ret_arredondado(cx + 30, cy + 33, 12, 9, 2, COR(170, 162, 200), alfa);
    }
}

/* botao de ombro (L1, R1) desenhado como uma tecla pequena; devolve onde acaba */
static float ombro(float x, float y, const char *t, int al) {
    const float w = 50, h = 36;
    d_contorno_arredondado(x, y, w, h, 9, 1.5f, COR(200, 195, 225), al * 200 / 255);
    texto_centro(F_MEDIO, 21, x + w / 2, y + 5, t, COR(220, 215, 240), al);
    return x + w;
}

/* icones dos botoes ('S' = L1 e R1 juntos) */
static float dica(float x, float y, char b, const char *txt) {
    if (b == 'S') {
        float xe = ombro(ombro(x, y, "L1", 230) + 6, y, "R1", 230);
        int l = d_texto(F_NORMAL, 27, xe + 14, y + 2, txt, C_TEXTO2, 230);
        return xe + 14 + l + 50;
    }
    float cx = x + 20, cy = y + 18;
    d_anel(cx, cy, 19, 16, 1, COR(200, 195, 225), 200);
    if (b == 'X') {
        d_linha_grossa(cx - 7, cy - 7, cx + 7, cy + 7, 3.5f, COR(120, 170, 255), 255);
        d_linha_grossa(cx + 7, cy - 7, cx - 7, cy + 7, 3.5f, COR(120, 170, 255), 255);
    } else if (b == 'O') {
        d_anel(cx, cy, 9, 5.5f, 1, COR(255, 110, 130), 255);
    } else if (b == 'Q') { /* quadrado */
        d_contorno_arredondado(cx - 8, cy - 8, 16, 16, 2, 3, COR(240, 130, 220), 255);
    } else if (b == 'M') { /* OPTIONS: tres riscos */
        for (int i = -1; i <= 1; i++) d_linha_grossa(cx - 8, cy + i * 6, cx + 8, cy + i * 6, 2.5f, COR(220, 215, 240), 255);
    } else {
        d_linha_grossa(cx, cy - 8, cx + 8, cy + 6, 3, COR(80, 220, 170), 255);
        d_linha_grossa(cx + 8, cy + 6, cx - 8, cy + 6, 3, COR(80, 220, 170), 255);
        d_linha_grossa(cx - 8, cy + 6, cx, cy - 8, 3, COR(80, 220, 170), 255);
    }
    int l = d_texto(F_NORMAL, 27, x + 50, y + 2, txt, C_TEXTO2, 230);
    return x + 50 + l + 50;
}

/* ---------------- fundo ----------------
 * Calmo e parado (como o site): quase preto com uma luz violeta fraca no topo. E desenhado uma vez no
 * arranque (FUNDO) e so se copia, por isso tambem poupa trabalho a cada imagem. */
static void fundo(double t) {
    uint32_t *px = ecra_pixeis();
    int y0 = d_faixa_y0(), y1 = d_faixa_y1(); /* so as linhas deste nucleo */
    if (y1 > y0) memcpy(px + (size_t)y0 * ECRA_L, FUNDO + (size_t)y0 * ECRA_L, (size_t)ECRA_L * (y1 - y0) * 4);
}

/* mestria como no site: tudo ganho; no RetroAchievements tem de ser tudo em hardcore */
static int mestria_de(const jogo_t *j) {
    if (!j->total || j->ganhas != j->total) return 0;
    if (j->ra)
        for (int i = 0; i < j->nc; i++)
            if (j->c[i].modo != 'H') return 0;
    return 1;
}

/* etiquetas pequenas: consola (PS5, PS3, PS1...) e, se for o caso, RetroAchievements */
static float etiquetas_t(const jogo_t *j, float x, float y, int a, float alt, float fs, float pad);
static void etiquetas(const jogo_t *j, float x, float y, int a) { etiquetas_t(j, x, y, a, 38, 23, 15); }
/* devolve onde acaba (para centrar: chamar primeiro com a = 0) */
static float etiquetas_t(const jogo_t *j, float x, float y, int a, float alt, float fs, float pad) {
    if (j->plataforma[0]) {
        float w = d_largura(F_MEDIO, fs, j->plataforma) + 2 * pad;
        d_ret_arredondado(x, y, w, alt, alt / 2, C_ESCURO, a * 200 / 255);
        d_contorno_arredondado(x, y, w, alt, alt / 2, 1.2f, C_CIANO, a * 140 / 255);
        d_texto(F_MEDIO, fs, x + pad, y + (alt - fs) / 2 - 2, j->plataforma, C_CIANO, a);
        x += w + 8;
    }
    if (j->psn) {
        float w = d_largura(F_MEDIO, fs, "PSN") + 2 * pad;
        d_ret_arredondado(x, y, w, alt, alt / 2, C_ESCURO, a * 200 / 255);
        d_contorno_arredondado(x, y, w, alt, alt / 2, 1.2f, C_CEU, a * 160 / 255);
        d_texto(F_MEDIO, fs, x + pad, y + (alt - fs) / 2 - 2, "PSN", C_CEU, a);
        x += w + 8;
    }
    if (j->ra) {
        const char *t = alt < 34 ? "RA" : "RetroAchievements"; /* na grelha compacta nao cabe o nome todo */
        float w = d_largura(F_MEDIO, fs, t) + 2 * pad;
        d_ret_arredondado(x, y, w, alt, alt / 2, C_ESCURO, a * 200 / 255);
        d_contorno_arredondado(x, y, w, alt, alt / 2, 1.2f, C_AMBAR, a * 160 / 255);
        d_texto(F_MEDIO, fs, x + pad, y + (alt - fs) / 2 - 2, t, C_AMBAR, a);
        x += w + 8;
    }
    return x - 8;
}

/* ---------------- vista: consola, ordem e filtro (lembrados entre aberturas) ----------------
 * SJ e SC sao posicoes nestas listas, nao em R.j / j->c. */
#define MAX_VISTA 1024
static int VJ[MAX_VISTA], NVJ;          /* jogos visiveis (indices em R.j) pela ordem escolhida */
static int VC[MAX_VISTA], NVC;          /* conquistas visiveis do jogo aberto (indices em j->c) */
static const char *ULT[MAX_VISTA];      /* ultima conquista de cada jogo (para "recentes") */
static char CONSOLAS[12][12];           /* abas: 0 = todas, k = CONSOLAS[k-1] */
static int NCONS, ABA, ORDEM_J, FILTRO_C, ORDEM_C;
static char ABA_NOME[12];               /* lembrada pelo nome: a ordem das abas muda com os jogos */
static double T_VISTA = -100;           /* quando a vista mudou (para os cartoes voltarem a entrar) */
#define N_ORDEM_J 4
#define N_ORDEM_C 4
#define N_FILTRO_C 3

static const char *nome_ordem_j(int o) {
    switch (o) {
    case 1: return TR("Progresso", "Progress");
    case 2: return TR("Nome", "Name");
    case 3: return TR("Pontos", "Points");
    default: return TR("Recentes", "Recent");
    }
}
static const char *nome_ordem_c(int o) {
    switch (o) {
    case 1: return TR("Pontos", "Points");
    case 2: return TR("Recentes", "Recent");
    case 3: return TR("Mais raras", "Rarest");
    default: return TR("Ordem do jogo", "Game order");
    }
}

/* raridade como no site (PaginaJogo.tsx): ultra rara <= 5%, muito rara <= 15%, rara <= 50% */
static const char *nome_raridade(float p) {
    return p <= 5 ? TR("Ultra rara", "Ultra rare") : p <= 15 ? TR("Muito rara", "Very rare") : p <= 50 ? TR("Rara", "Rare") : TR("Comum", "Common");
}
static uint32_t cor_raridade(float p) {
    return p <= 5 ? COR(244, 114, 182) : p <= 15 ? COR(192, 132, 252) : p <= 50 ? COR(103, 232, 249) : C_TEXTO2;
}

/* PS5 primeiro, depois para tras; Vita e o que nao se conhece no fim */
static int rank_consola(const char *p) {
    static const char *o[] = {"PS5", "PS4", "PS3", "PS2", "PS1", "PSP", "Vita", "PS Vita", "PSVita", "PSV"};
    for (int i = 0; i < 10; i++)
        if (!strcmp(p, o[i])) return i < 6 ? i : 6;
    return 7;
}

static int nome_cmp(const char *a, const char *b) { /* sem distinguir maiusculas (ASCII) */
    for (;; a++, b++) {
        int x = (unsigned char)*a, y = (unsigned char)*b;
        if (x >= 'A' && x <= 'Z') x += 32;
        if (y >= 'A' && y <= 'Z') y += 32;
        if (x != y || !x) return x - y;
    }
}

static int cmp_jogo(int a, int b) {
    const jogo_t *x = &R.j[a], *y = &R.j[b];
    switch (ORDEM_J) {
    case 1: {
        float px = x->total ? (float)x->ganhas / x->total : 0, py = y->total ? (float)y->ganhas / y->total : 0;
        return px < py ? 1 : px > py ? -1 : nome_cmp(x->titulo, y->titulo);
    }
    case 2: return nome_cmp(x->titulo, y->titulo);
    case 3: return y->pontos - x->pontos;
    default: return strcmp(ULT[b], ULT[a]); /* empate: fica a ordem do site */
    }
}

static int cmp_conq(const conq_t *x, const conq_t *y) {
    if (ORDEM_C == 1) return y->pontos - x->pontos;
    if (ORDEM_C == 2) {
        int vx = x->estado == 'V', vy = y->estado == 'V';
        if (vx != vy) return vy - vx;
        return vx ? strcmp(y->quando, x->quando) : 0;
    }
    if (ORDEM_C == 3) { /* mais raras primeiro; sem dados (RA) no fim */
        float rx = x->raridade < 0 ? 1000 : x->raridade, ry = y->raridade < 0 ? 1000 : y->raridade;
        return rx < ry ? -1 : rx > ry ? 1 : 0;
    }
    return 0;
}

/* refaz as abas e a lista de jogos (ordenacao estavel: os empates ficam como o site os mandou) */
static void montar_jogos(void) {
    NCONS = 0;
    for (int i = 0; i < R.nj; i++) {
        const char *p = R.j[i].plataforma;
        if (!p[0]) continue;
        int k;
        for (k = 0; k < NCONS; k++)
            if (!strcmp(CONSOLAS[k], p)) break;
        if (k == NCONS && NCONS < 12) snprintf(CONSOLAS[NCONS++], sizeof CONSOLAS[0], "%s", p);
    }
    for (int i = 1; i < NCONS; i++) {
        char k[12];
        memcpy(k, CONSOLAS[i], sizeof k);
        int j = i - 1;
        for (; j >= 0 && rank_consola(CONSOLAS[j]) > rank_consola(k); j--) memcpy(CONSOLAS[j + 1], CONSOLAS[j], sizeof k);
        memcpy(CONSOLAS[j + 1], k, sizeof k);
    }
    ABA = 0;
    if (NCONS > 1)
        for (int k = 0; k < NCONS; k++)
            if (!strcmp(CONSOLAS[k], ABA_NOME)) ABA = k + 1;
    NVJ = 0;
    for (int i = 0; i < R.nj && i < MAX_VISTA; i++) {
        if (ABA && strcmp(R.j[i].plataforma, CONSOLAS[ABA - 1])) continue;
        const jogo_t *j = &R.j[i];
        ULT[i] = "";
        for (int c = 0; c < j->nc; c++)
            if (j->c[c].estado == 'V' && strcmp(j->c[c].quando, ULT[i]) > 0) ULT[i] = j->c[c].quando;
        VJ[NVJ++] = i;
    }
    for (int i = 1; i < NVJ; i++) {
        int k = VJ[i], j = i - 1;
        for (; j >= 0 && cmp_jogo(VJ[j], k) > 0; j--) VJ[j + 1] = VJ[j];
        VJ[j + 1] = k;
    }
}

/* refaz a lista de conquistas do jogo aberto (filtro e ordem) */
static void montar_conquistas(void) {
    NVC = 0;
    if (SJ >= NVJ) return;
    const jogo_t *j = &R.j[VJ[SJ]];
    for (int i = 0; i < j->nc && NVC < MAX_VISTA; i++) {
        int ok = j->c[i].estado == 'V';
        if ((FILTRO_C == 1 && !ok) || (FILTRO_C == 2 && ok)) continue;
        VC[NVC++] = i;
    }
    for (int i = 1; i < NVC; i++) {
        int k = VC[i], m = i - 1;
        for (; m >= 0 && cmp_conq(&j->c[VC[m]], &j->c[k]) > 0; m--) VC[m + 1] = VC[m];
        VC[m + 1] = k;
    }
}

static void ficheiro_vista(char *f, size_t m) { snprintf(f, m, "%s/data/conquistas/vista.ini", ecra_raiz()); }

static void ler_vista(void) {
    char f[300], l[80];
    ficheiro_vista(f, sizeof f);
    FILE *fp = fopen(f, "r");
    if (!fp) return;
    while (fgets(l, sizeof l, fp)) {
        l[strcspn(l, "\r\n")] = 0;
        if (!strncmp(l, "consola=", 8)) snprintf(ABA_NOME, sizeof ABA_NOME, "%.11s", l + 8);
        else sscanf(l, "ordem=%d", &ORDEM_J), sscanf(l, "filtro=%d", &FILTRO_C), sscanf(l, "ordem_conquistas=%d", &ORDEM_C),
             sscanf(l, "lingua=%d", &LINGUA), sscanf(l, "sons=%d", &SONS), sscanf(l, "compacta=%d", &COMPACTA);
    }
    fclose(fp);
    if (LINGUA < 0 || LINGUA > 2) LINGUA = 0;
    SONS = SONS != 0;
    if (ORDEM_J < 0 || ORDEM_J >= N_ORDEM_J) ORDEM_J = 0;
    if (FILTRO_C < 0 || FILTRO_C >= N_FILTRO_C) FILTRO_C = 0;
    if (ORDEM_C < 0 || ORDEM_C >= N_ORDEM_C) ORDEM_C = 0;
}

static void guardar_vista(void) {
    char f[300];
    ficheiro_vista(f, sizeof f);
    FILE *fp = fopen(f, "w");
    if (!fp) return;
    fprintf(fp, "consola=%s\nordem=%d\nfiltro=%d\nordem_conquistas=%d\nlingua=%d\nsons=%d\ncompacta=%d\n", ABA_NOME, ORDEM_J, FILTRO_C, ORDEM_C, LINGUA, SONS, COMPACTA);
    fclose(fp);
}

/* abas com L1 e R1 dos lados; devolve onde acaba */
static float abas(float x, float y, const char *const *nomes, int n, int sel, int al) {
    const float alt = 46, fs = 25, pad = 20;
    x = ombro(x, y + 5, "L1", al) + 12;
    for (int i = 0; i < n; i++) {
        float w = d_largura(F_MEDIO, fs, nomes[i]) + 2 * pad;
        if (i == sel) d_ret_arredondado(x, y, w, alt, alt / 2, C_BRANCO, al);
        d_texto(F_MEDIO, fs, x + pad, y + 8, nomes[i], i == sel ? C_ESCURO : C_TEXTO2, al);
        x += w + 6;
    }
    return ombro(x + 6, y + 5, "R1", al);
}

/* "[quadrado] Ordenar: Recentes", alinhado a direita em xd */
static void ordem_dica(float xd, float y, const char *nome, int al) {
    char l[80];
    snprintf(l, sizeof l, "%s %s", TR("Ordenar:", "Sort:"), nome);
    float w = d_largura(F_MEDIO, 25, l), x = xd - w;
    d_texto(F_MEDIO, 25, x, y + 4, l, C_TEXTO2, al);
    float cx = x - 30, cy = y + 18;
    d_anel(cx, cy, 19, 16, 1, COR(200, 195, 225), al * 200 / 255);
    d_contorno_arredondado(cx - 8, cy - 8, 16, 16, 2, 3, COR(240, 130, 220), al);
}

/* "ha 5 min", "ha 3 h", "ha 2 dias" */
static void ha_quanto(long s, char *out, size_t m) {
    if (s < 0) s = 0;
    if (s < 60) snprintf(out, m, "%s", TR("agora mesmo", "just now"));
    else if (s < 3600) snprintf(out, m, TR("há %ld min", "%ld min ago"), s / 60);
    else if (s < 48 * 3600) snprintf(out, m, TR("há %ld h", "%ld h ago"), s / 3600);
    else snprintf(out, m, TR("há %ld dias", "%ld days ago"), s / 86400);
}

/* a ultima conquista ganha (para o destaque do topo) */
static void calcular_ultima(void) {
    const char *m = "";
    ULT_J = ULT_C = -1;
    for (int i = 0; i < R.nj; i++)
        for (int k = 0; k < R.j[i].nc; k++) {
            const conq_t *c = &R.j[i].c[k];
            if (c->estado == 'V' && strcmp(c->quando, m) > 0) { m = c->quando; ULT_J = i; ULT_C = k; }
        }
}

/* um numero com o rotulo por cima; devolve onde acaba */
static float numero(float x, float y, const char *rot, const char *val, uint32_t cor, int al) {
    d_texto(F_NORMAL, 24, x, y, rot, C_TEXTO3, al);
    d_texto(F_MEDIO, 42, x, y + 28, val, cor, al);
    float w = fmaxf(d_largura(F_NORMAL, 24, rot), d_largura(F_MEDIO, 42, val));
    return x + w + 56;
}

/* topo do inicio (e do perfil): nome, numeros lado a lado (vigia, RetroAchievements, ranking) e a ultima conquista */
static void cabecalho(int al) {
    char l[160], v[64];
    /* inicial num quadrado, como no site */
    d_ret_arredondado(120, 62, 132, 132, 26, C_VIDRO, al);
    d_contorno_arredondado(120, 62, 132, 132, 26, 1.5f, C_BRANCO, al * 30 / 255);
    char ini[4] = {0};
    if (R.nome[0]) ini[0] = R.nome[0] >= 'a' && R.nome[0] <= 'z' ? R.nome[0] - 32 : R.nome[0];
    texto_centro(F_NEGRITO, 66, 186, 88, ini, C_BRANCO, al);
    d_texto(F_NEGRITO, 58, 286, 56, R.nome, C_BRANCO, al);

    float x = 288, y = 132;
    snprintf(v, sizeof v, "%d", R.pontos);
    x = numero(x, y, TR("Pontos", "Points"), v, R.pontos ? C_BRANCO : C_TEXTO3, al);
    snprintf(v, sizeof v, "%d/%d", R.ganhas, R.total);
    x = numero(x, y, TR("Conquistas", "Achievements"), v, R.ganhas ? C_BRANCO : C_TEXTO3, al);
    if (R.tem_ra) {
        snprintf(v, sizeof v, "%d \xC2\xB7 %d", R.ra_hc, R.ra_sc);
        x = numero(x, y, "RA hardcore \xC2\xB7 softcore", v, C_AMBAR, al);
    }
    if (R.posicao > 0) {
        snprintf(v, sizeof v, TR("#%d de %d", "#%d of %d"), R.posicao, R.jogadores);
        numero(x, y, "Ranking", v, C_BRANCO, al);
    }

    /* sem ligacao: dados da copia guardada */
    if (OFFLINE) {
        char h[40];
        ha_quanto((long)(ecra_tempo() - T_RECEBIDO), h, sizeof h);
        snprintf(l, sizeof l, TR("Sem ligação ao site \xC2\xB7 dados de %s", "Can't reach the site \xC2\xB7 data from %s"), h);
        float w = d_largura(F_MEDIO, 24, l) + 40;
        d_ret_arredondado(1800 - w, 24, w, 44, 22, COR(60, 40, 20), al);
        d_texto(F_MEDIO, 24, 1820 - w, 32, l, C_AMBAR, al);
    }

    /* ultima conquista, a direita */
    if (ULT_J >= 0 && ULT_J < R.nj) {
        const jogo_t *j = &R.j[ULT_J];
        const conq_t *c = &j->c[ULT_C];
        float bx = 1190, by = 84, bw = 610, bh = 128;
        d_ret_arredondado(bx, by, bw, bh, 20, C_VIDRO, al * 200 / 255);
        d_contorno_arredondado(bx, by, bw, bh, 20, 1.5f, C_BRANCO, al * 25 / 255);
        const unsigned char *im = imagem_trofeu(j->npwr, c->trofeu, 96);
        if (im) d_imagem(im, 96, bx + 16, by + 16, al, 0, 0);
        else medalha(bx + 64, by + 64, 42, c->grau, 1, al, 0, ULT_C);
        char d[40];
        data_pt(c->quando, d, sizeof d);
        d[10] = 0; /* so a data */
        snprintf(l, sizeof l, TR("Última conquista \xC2\xB7 %s", "Latest achievement \xC2\xB7 %s"), d);
        d_texto(F_NORMAL, 23, bx + 130, by + 14, l, C_TEXTO3, al);
        d_texto_caixa(F_MEDIO, 29, bx + 130, by + 44, bw - 150, 1, 34, c->nome, C_BRANCO, al, 0);
        snprintf(l, sizeof l, "%s \xC2\xB7 +%d", j->titulo, c->pontos);
        d_texto_caixa(F_NORMAL, 23, bx + 130, by + 86, bw - 150, 1, 28, l, C_TEXTO2, al, 0);
    }
}

/* ---------------- ecras ---------------- */
#define CARTAO_L 400
#define CARTAO_A 560
#define CARTAO_G 44
#define CAPA_T 232 /* capa do jogo no cartao (pixeis) */
#define CAPA_R 22
/* grelha compacta (menu: "Jogos"): 6 por linha, 2 linhas visiveis */
#define COLS_J 6
#define MINI_L 258
#define MINI_A 296
#define MINI_G 26
#define MINI_CAPA 150
#define GRELHA_J_Y 370
#define GRELHA_J_FIM 990

static void ecra_inicio(double t, float dt) {
    float e = (float)(t - T_DADOS);
    float a0 = suave(e / 0.6f);
    int al = (int)(255 * a0);
    char l[160];
    cabecalho(al);

    /* jogos */
    const char *tit = TR("Os teus jogos", "Your games");
    d_texto(F_MEDIO, 38, 120, 296, tit, C_BRANCO, al);
    float xt = 120 + d_largura(F_MEDIO, 38, tit);
    /* abas por consola (L1/R1): so aparecem se houver jogos de mais de uma */
    if (NCONS > 1) {
        const char *nomes[13];
        nomes[0] = TR("Todos", "All");
        for (int k = 0; k < NCONS; k++) nomes[k + 1] = CONSOLAS[k];
        abas(xt + 44, 292, nomes, NCONS + 1, ABA, al);
    } else {
        snprintf(l, sizeof l, "%d %s", NVJ, NVJ == 1 ? TR("jogo", "game") : TR("jogos", "games"));
        d_texto(F_NORMAL, 28, xt + 28, 304, l, C_TEXTO2, al * 200 / 255);
    }
    if (NVJ > 1) ordem_dica(1800, 296, nome_ordem_j(ORDEM_J), al);

    if (!NVJ) {
        texto_centro(F_NORMAL, 34, ECRA_L / 2, 560, TR("Ainda não há jogos. Abre um jogo com o vigia ativo.", "No games yet. Open a game with the watcher running."), C_TEXTO2, al);
        return;
    }
    float ev = fminf(e, (float)(t - T_VISTA) + 0.25f); /* mudar de aba ou de ordem volta a trazer os cartoes */
    for (int i = 0; i < NVJ; i++) {
        jogo_t *j = &R.j[VJ[i]];
        float cl, ca, ct, x, y, borda = 1;
        if (COMPACTA) { /* grelha: 6 por linha, desce na vertical */
            cl = MINI_L, ca = MINI_A, ct = MINI_CAPA;
            x = 120 + (i % COLS_J) * (MINI_L + MINI_G);
            y = GRELHA_J_Y + (i / COLS_J) * (MINI_A + MINI_G) - CAMYJ;
            if (y + ca < GRELHA_J_Y - 40 || y > GRELHA_J_FIM + 40) continue;
            borda = lim((y - (GRELHA_J_Y - 40)) / 40, 0, 1) * lim((GRELHA_J_FIM + 40 - (y + ca)) / 40, 0, 1);
        } else {
            cl = CARTAO_L, ca = CARTAO_A, ct = CAPA_T;
            x = 120 + i * (CARTAO_L + CARTAO_G) - CAMX, y = GRELHA_J_Y;
            if (x > ECRA_L || x + cl < 0) continue;
        }
        float ent = suave((ev - 0.25f - (i % 12) * (COMPACTA ? 0.03f : 0.08f)) / 0.6f);
        if (ent <= 0 || borda <= 0) continue;
        int sel = i == SJ;
        float ss = sel ? suave((float)(t - T_SEL) / 0.25f) : 0;
        y += 60 * (1 - ent) - (COMPACTA ? 8 : 18) * ss;
        int a = (int)(255 * ent * borda);
        d_ret_arredondado(x, y, cl, ca, COMPACTA ? 18 : 24, sel ? COR(32, 29, 46) : C_VIDRO, a * 225 / 255);
        d_contorno_arredondado(x, y, cl, ca, COMPACTA ? 18 : 24, sel ? 3 : 1.5f, C_BRANCO, sel ? a : a * 30 / 255);

        float f = j->total ? (float)j->ganhas / j->total : 0;
        int mestria = mestria_de(j);
        uint32_t cor_anel = mestria ? C_OURO : C_CIANO;
        /* capa inteira (quadrada, cantos arredondados), como no site; as etiquetas ficam por baixo, nunca por cima */
        float ex = x + cl / 2, cy0 = y + (COMPACTA ? 16 : 26), cx0 = ex - ct / 2, raio = COMPACTA ? 14 : CAPA_R;
        if (mestria) d_brilho(ex, cy0 + ct / 2, ct * 0.73f, C_OURO, (int)(50 * ent * borda));
        d_ret_arredondado(cx0, cy0, ct, ct, raio, C_ESCURO, a);
        const unsigned char *capa = imagem(j->npwr, "icon0", (int)ct);
        if (capa) d_imagem(capa, (int)ct, cx0, cy0, a, 0, -raio);
        else {
            char in[4];
            iniciais(j->titulo, in);
            texto_centro(F_NEGRITO, COMPACTA ? 44 : 64, ex, cy0 + ct / 2 - (COMPACTA ? 28 : 40), in, mestria ? C_OURO : C_BRANCO, a);
        }
        d_contorno_arredondado(cx0, cy0, ct, ct, raio, mestria ? 3 : 1.5f, mestria ? C_OURO : C_BRANCO, mestria ? a : a * 40 / 255);

        if (COMPACTA) {
            float yy = cy0 + ct + 12;
            float w = etiquetas_t(j, 0, 0, 0, 30, 19, 11); /* mede, para centrar */
            etiquetas_t(j, ex - w / 2, yy, a, 30, 19, 11);
            d_texto_caixa(F_MEDIO, 23, x + 14, yy + 40, cl - 28, 1, 28, j->titulo, C_BRANCO, a, 1);
            snprintf(l, sizeof l, "%d/%d", j->ganhas, j->total);
            d_texto(F_NORMAL, 21, x + 16, y + ca - 48, l, C_TEXTO2, a);
            snprintf(l, sizeof l, "%d pts", j->pontos);
            texto_direita(F_MEDIO, 21, x + cl - 16, y + ca - 48, l, C_OURO, a * 220 / 255);
            d_ret_arredondado(x + 16, y + ca - 20, cl - 32, 6, 3, C_BRANCO, a * 28 / 255);
            if (f > 0) d_ret_arredondado(x + 16, y + ca - 20, fmaxf(6, (cl - 32) * f), 6, 3, cor_anel, a);
        } else {
            float yy = cy0 + ct + 16;
            float w = etiquetas_t(j, 0, 0, 0, 34, 21, 13);
            etiquetas_t(j, ex - w / 2, yy, a, 34, 21, 13);
            d_texto_caixa(F_MEDIO, 33, x + 30, yy + 48, cl - 60, 2, 42, j->titulo, C_BRANCO, a, 1);
            snprintf(l, sizeof l, TR("%d de %d conquistas", "%d of %d achievements"), j->ganhas, j->total);
            texto_centro(F_NORMAL, 26, ex, y + ca - 112, l, C_TEXTO2, a);
            snprintf(l, sizeof l, TR("%d / %d pontos", "%d / %d points"), j->pontos, j->pontos_total);
            texto_centro(F_MEDIO, 26, ex, y + ca - 78, l, C_OURO, a * 220 / 255);
            d_ret_arredondado(x + 40, y + ca - 34, cl - 80, 8, 4, C_BRANCO, a * 28 / 255);
            if (f > 0) d_ret_arredondado(x + 40, y + ca - 34, fmaxf(8, (cl - 80) * f), 8, 4, cor_anel, a);
        }
    }
}

#define COLS 4
#define TILE_L 405
#define TILE_A 150
#define TILE_G 30
#define GRELHA_Y 280
#define GRELHA_FIM 820

static void ecra_jogo(double t, float dt) {
    jogo_t *j = &R.j[VJ[SJ]];
    float e = (float)(t - T_ECRA);
    float a0 = suave(e / 0.4f);
    int al = (int)(255 * a0);
    float dx = 80 * (1 - a0);
    char l[200];
    float ev = fminf(e, (float)(t - T_VISTA) + 0.1f); /* mudar o filtro volta a trazer a grelha */

    /* grelha (primeiro, para o cabecalho e o painel ficarem por cima) */
    for (int i = 0; i < NVC; i++) {
        conq_t *c = &j->c[VC[i]];
        float x = 120 + (i % COLS) * (TILE_L + TILE_G) + dx, y = GRELHA_Y + (i / COLS) * (TILE_A + TILE_G) - CAMY;
        if (y + TILE_A < GRELHA_Y - 40 || y > GRELHA_FIM + 40) continue;
        float ent = suave((ev - 0.1f - (i % 12) * 0.03f) / 0.4f);
        float borda = lim((y - (GRELHA_Y - 45)) / 45, 0, 1) * lim((GRELHA_FIM + 45 - (y + TILE_A)) / 45, 0, 1);
        int a = (int)(255 * ent * borda);
        if (a <= 0) continue;
        int sel = i == SC, ganha = c->estado == 'V'; /* como no site: so as verificadas contam */
        if (sel) {
            float p = suave((float)(t - T_SEL) / 0.2f);
            if (ganha) d_brilho(x + TILE_L / 2, y + TILE_A / 2, 300, cor_grau(c->grau), (int)(40 * p * a / 255));
            x -= 6 * p; y -= 6 * p;
            d_ret_arredondado(x, y, TILE_L + 12 * p, TILE_A + 12 * p, 20, COR(32, 29, 46), a * 240 / 255);
            d_contorno_arredondado(x, y, TILE_L + 12 * p, TILE_A + 12 * p, 20, 3, C_BRANCO, a);
            x += 6 * p; y += 6 * p;
        } else {
            d_ret_arredondado(x, y, TILE_L, TILE_A, 22, C_VIDRO, a * (ganha ? 200 : 150) / 255);
            d_contorno_arredondado(x, y, TILE_L, TILE_A, 22, 1.5f, C_BRANCO, a * 25 / 255);
        }
        imagem_ou_medalha(j->npwr, c, x + 78, y + TILE_A / 2, a, t, VC[i]);
        d_texto_caixa(F_MEDIO, 27, x + 145, y + 26, TILE_L - 165, 2, 34, c->nome, ganha ? C_BRANCO : C_TEXTO2, a, 0);
        snprintf(l, sizeof l, "+%d pts", c->pontos);
        d_texto(F_MEDIO, 25, x + 145, y + TILE_A - 47, l, ganha ? C_OURO : C_TEXTO3, a);
        if (c->raridade >= 0) {
            snprintf(l, sizeof l, "%.0f%%", c->raridade);
            texto_direita(F_MEDIO, 23, x + TILE_L - 20, y + TILE_A - 46, l, cor_raridade(c->raridade), a);
        }
    }

    /* cabecalho por cima da grelha */
    for (int y = 0; y < GRELHA_Y - 30; y++)
        d_retangulo(0, y, ECRA_L, 1, C_TOPO, 255 * (GRELHA_Y - 30 - y) / (GRELHA_Y - 30) > 200 ? 200 : 255 * (GRELHA_Y - 30 - y) / (GRELHA_Y - 30));
    d_texto_caixa(F_NEGRITO, 54, 120 + dx, 62, 1350, 1, 60, j->titulo, C_BRANCO, al, 0);
    snprintf(l, sizeof l, TR("%d de %d conquistas   \xC2\xB7   %d / %d pontos", "%d of %d achievements   \xC2\xB7   %d / %d points"), j->ganhas, j->total, j->pontos, j->pontos_total);
    d_texto(F_NORMAL, 30, 122 + dx, 140, l, C_TEXTO2, al);
    etiquetas(j, 124 + dx + d_largura(F_NORMAL, 30, l) + 24, 144, al);
    float f = j->total ? (float)j->ganhas / j->total : 0;
    int mestria = mestria_de(j);
    d_anel(1730, 125, 66, 56, 1, C_BRANCO, al * 25 / 255);
    d_anel(1730, 125, 66, 56, fmaxf(f > 0 ? 0.02f : 0, f * suave((e - 0.2f) / 0.9f)), mestria ? C_OURO : C_CIANO, al);
    snprintf(l, sizeof l, "%d%%", (int)(f * 100 + 0.5f));
    texto_centro(F_NEGRITO, 34, 1730, 104, l, C_BRANCO, al);

    /* filtro (L1/R1) com quantas ha em cada um, e a ordem (quadrado) */
    char f0[40], f1[40], f2[40];
    snprintf(f0, sizeof f0, "%s  %d", TR("Todas", "All"), j->nc);
    snprintf(f1, sizeof f1, "%s  %d", TR("Ganhas", "Earned"), j->ganhas);
    snprintf(f2, sizeof f2, "%s  %d", TR("Por ganhar", "Locked"), j->nc - j->ganhas);
    const char *filtros[] = {f0, f1, f2};
    abas(120 + dx, 200, filtros, N_FILTRO_C, FILTRO_C, al);
    ordem_dica(1800, 204, nome_ordem_c(ORDEM_C), al);
    if (!NVC && FILTRO_C)
        texto_centro(F_NORMAL, 32, ECRA_L / 2, 480,
                     FILTRO_C == 1 ? TR("Ainda não ganhaste nenhuma neste jogo.", "You haven't earned any in this game yet.")
                                   : TR("Já ganhaste todas. Mestria!", "You've earned them all. Mastery!"),
                     C_TEXTO2, al);

    /* painel da conquista escolhida */
    if (NVC) {
        conq_t *c = &j->c[VC[SC]];
        int ganha = c->estado == 'V'; /* como no site: so as verificadas contam */
        float py = 850;
        d_ret_arredondado(120, py, ECRA_L - 240, 128, 26, C_ESCURO, al * 230 / 255);
        d_contorno_arredondado(120, py, ECRA_L - 240, 128, 26, 1.5f, ganha ? cor_grau(c->grau) : C_BRANCO, ganha ? al * 120 / 255 : al * 30 / 255);
        imagem_ou_medalha(j->npwr, c, 195, py + 64, al, t, VC[SC]);
        d_texto_caixa(F_NEGRITO, 36, 265, py + 14, 900, 1, 40, c->nome, C_BRANCO, al, 0);
        d_texto_caixa(F_NORMAL, 26, 265, py + 60, 1000, 2, 30, c->descricao, C_TEXTO2, al, 0);
        snprintf(l, sizeof l, "+%d", c->pontos);
        texto_direita(F_NEGRITO, 48, 1770, py + 18, l, ganha ? C_OURO : C_TEXTO3, al);
        /* raridade (como no site): quantos dos jogadores deste jogo a tem */
        if (c->raridade >= 0) {
            snprintf(l, sizeof l, TR("%s \xC2\xB7 %.1f%% dos jogadores", "%s \xC2\xB7 %.1f%% of players"), nome_raridade(c->raridade), c->raridade);
            texto_direita(F_MEDIO, 25, 1770 - d_largura(F_NEGRITO, 48, "+000") - 30, py + 32, l, cor_raridade(c->raridade), al);
        }
        if (ganha) {
            char d[40];
            data_pt(c->quando, d, sizeof d);
            texto_direita(F_NORMAL, 24, 1770, py + 82, d, C_TEXTO2, al);
            /* no RA quem verifica e o RetroAchievements: mostra o modo em que foi ganha */
            /* quem a confirma: o vigia, a PSN (importada) ou o RetroAchievements (com o modo) */
            const char *selo = j->ra ? (c->modo == 'H' ? "RA hardcore" : "RA softcore")
                             : c->fonte == 'P' ? TR("PSN", "PSN") : TR("Verificada", "Verified");
            uint32_t cor = j->ra ? (c->modo == 'H' ? C_AMBAR : C_TEXTO2) : c->fonte == 'P' ? C_CEU : C_VERDE;
            texto_direita(F_MEDIO, 24, 1770 - d_largura(F_NORMAL, 24, d) - 20, py + 83, selo, cor, al);
        } else if (c->estado == 'X') {
            /* ganha, mas o vigia rejeitou-a ou a PSN falhou as verificacoes (o motivo esta no site) */
            texto_direita(F_NORMAL, 24, 1770, py + 82, TR("Ganha \xC2\xB7 n\xC3\xA3o conta (ver no site)", "Earned \xC2\xB7 doesn't count (see the site)"), C_ERRO, al);
        } else if (c->estado == 'H') {
            /* ganho na PS5 antes de o vigia estar ligado: aparece, mas nao conta (como no site) */
            texto_direita(F_NORMAL, 24, 1770, py + 82, TR("Obtida antes do vigia \xC2\xB7 n\xC3\xA3o conta", "Earned before the watcher \xC2\xB7 doesn't count"), C_TEXTO3, al);
        } else {
            texto_direita(F_NORMAL, 24, 1770, py + 82, TR("Por desbloquear", "Locked"), C_TEXTO3, al);
        }
    }
}

static void desenhar_dicas(void) {
    float x = 120;
    if (ECRA == 0) {
        x = dica(x, 1010, 'X', TR("Abrir", "Open"));
        x = dica(x, 1010, 'O', TR("Sair", "Quit"));
        if (NCONS > 1) x = dica(x, 1010, 'S', TR("Consola", "Console"));
        if (NVJ > 1) x = dica(x, 1010, 'Q', TR("Ordenar", "Sort"));
    } else if (ECRA == 3) {
        x = dica(x, 1010, 'O', TR("Voltar", "Back"));
    } else {
        x = dica(x, 1010, 'O', TR("Voltar", "Back"));
        x = dica(x, 1010, 'S', TR("Filtrar", "Filter"));
        x = dica(x, 1010, 'Q', TR("Ordenar", "Sort"));
    }
    x = dica(x, 1010, 'T', TR("Atualizar", "Refresh"));
    dica(x, 1010, 'M', "Menu");
}

/* ---------------- ecra TR("Ligar a tua conta", "Connect your account") ---------------- */
static double T_LIGAR;

static void ecra_ligar(double t, int pode_voltar) {
    fundo(t);
    float e = (float)(t - T_LIGAR), a0 = suave(e / 0.5f);
    int al = (int)(255 * a0);
    char cod[16], erro[160];
    int falhou;
    double expira;
    pthread_mutex_lock(&MX);
    snprintf(cod, sizeof cod, "%s", LG_CODIGO);
    snprintf(erro, sizeof erro, "%s", LG_ERRO);
    falhou = LG_FALHOU;
    expira = LG_EXPIRA;
    pthread_mutex_unlock(&MX);

    float cx = ECRA_L / 2.0f;
    texto_centro(F_NEGRITO, 66, cx, 70 + 30 * (1 - a0), TR("Ligar a tua conta", "Connect your account"), C_BRANCO, al);
    if (LG_MOTIVO[0]) texto_centro(F_MEDIO, 30, cx, 165, LG_MOTIVO, C_OURO, al);
    else texto_centro(F_NORMAL, 30, cx, 165, TR("Liga esta PS5 à tua conta do site, sem escrever chaves.", "Connect this PS5 to your account on the site, no keys to type."), C_TEXTO2, al);

    /* passo 1 */
    float x = 330, y = 260;
    char l[400];
    d_circulo(x, y + 22, 26, C_VIOLETA, al);
    texto_centro(F_NEGRITO, 32, x, y + 4, "1", C_BRANCO, al);
    d_texto(F_MEDIO, 34, x + 60, y, TR("No telemóvel ou no PC, abre o site e entra na tua conta:", "On your phone or PC, open the site and sign in:"), C_BRANCO, al);
    snprintf(l, sizeof l, "%s/conta", API);
    d_texto(F_NEGRITO, 38, x + 60, y + 52, l, C_CIANO, al);

    /* passo 2 */
    y = 420;
    d_circulo(x, y + 22, 26, C_VIOLETA, al);
    texto_centro(F_NEGRITO, 32, x, y + 4, "2", C_BRANCO, al);
    d_texto(F_MEDIO, 34, x + 60, y, TR("Em \"Consolas\", escreve este código e carrega em Ligar consola:", "Under \"Consoles\", type this code and press Connect console:"), C_BRANCO, al);

    /* o codigo, em caixas */
    float cy = 590, cl = 120, ca = 150, g = 22, traco = 60;
    float total = 6 * cl + 5 * g + traco - g, x0 = cx - total / 2;
    if (cod[0]) {
        for (int i = 0; i < 6 && cod[i]; i++) {
            float bx = x0 + i * (cl + g) + (i >= 3 ? traco - g : 0);
            float ent = suave((e - 0.2f - i * 0.07f) / 0.4f);
            float by = cy - ca / 2 + 30 * (1 - ent);
            int a = (int)(al * ent);
            d_ret_arredondado(bx, by, cl, ca, 22, C_VIDRO, a * 230 / 255);
            d_contorno_arredondado(bx, by, cl, ca, 22, 2, C_BRANCO, a * 90 / 255);
            char ch[2] = {cod[i], 0};
            texto_centro(F_NEGRITO, 100, bx + cl / 2, by + 14, ch, C_BRANCO, a);
        }
        float fim2 = x0 + 2 * (cl + g) + cl, ini3 = x0 + 3 * (cl + g) + traco - g;
        d_ret_arredondado((fim2 + ini3) / 2 - 14, cy - 4, 28, 8, 4, C_TEXTO2, al);
        int falta = (int)(expira - t);
        if (falta < 0) falta = 0;
        snprintf(l, sizeof l, TR("À espera da confirmação no site%.*s      (o código muda daqui a %d:%02d)", "Waiting for the site to confirm%.*s      (the code changes in %d:%02d)"),
                 (int)fmod(t * 2, 4), "...", falta / 60, falta % 60);
        texto_centro(F_NORMAL, 28, cx, cy + 110, l, C_TEXTO2, al);
    } else if (falhou) {
        texto_centro(F_MEDIO, 34, cx, cy - 50, TR("Não consegui falar com o site", "Couldn't reach the site"), C_ERRO, al);
        d_texto_caixa(F_NORMAL, 28, 460, cy + 4, ECRA_L - 920, 2, 36, erro, C_TEXTO2, al, 1);
        texto_centro(F_NORMAL, 26, cx, cy + 90, TR("Tento outra vez sozinho. Se o endereço estiver errado, muda-o com o triângulo.", "I'll keep trying. If the address is wrong, change it with triangle."), C_TEXTO2, al * 200 / 255);
    } else {
        d_anel(cx, cy, 46, 38, 1, C_BRANCO, 30);
        d_anel(cx, cy, 46, 38, 0.15f + 0.6f * fabsf(sinf((float)t * 2)), C_VIOLETA, al);
        texto_centro(F_NORMAL, 28, cx, cy + 70, TR("A pedir um código ao site…", "Getting a code from the site…"), C_TEXTO2, al);
    }

    texto_centro(F_NORMAL, 26, cx, 860, TR("Ainda não tens conta? Cria-a no mesmo site, é grátis.", "No account yet? Create one on the same site, it's free."), C_TEXTO2, al * 180 / 255);
    dica(cx - 80, 1010, 'O', pode_voltar ? TR("Voltar", "Back") : TR("Sair", "Quit"));
}

/* ---------------- menu (OPTIONS) ---------------- */
static int MENU, MSEL;
static double T_MENU;
enum { M_PERFIL, M_VISTA, M_LINGUA, M_SONS, M_ATUALIZAR, M_CONTA, M_FECHAR, M_VOLTAR, N_MENU };

/* estado do vigia, pedido quando o menu abre (porta 9037; 9030 nos vigias ate ao 9) */
static int VG_RESPONDEU, VG_VERSAO, VG_INST_VIGIA, VG_INST_APP;
static char VG_MSG[160];
static double T_VG_MSG = -100;

/* fala com o vigia; devolve 0 se ele estiver a correr (a resposta, se houver, fica em resp) */
static int vigia_pedir_porta(int porta, const char *o_que, char *resp, size_t m) {
    resp[0] = 0;
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return -1;
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons((unsigned short)porta);
    a.sin_addr.s_addr = htonl(0x7F000001);
    struct timeval to = {0, 600000};
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &to, sizeof to);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &to, sizeof to);
    if (connect(s, (struct sockaddr *)&a, sizeof a)) { close(s); return -1; }
    send(s, o_que, strlen(o_que), 0);
    ssize_t n = recv(s, resp, m - 1, 0); /* o vigia v2 nao responde: fecha logo, n = 0 */
    resp[n > 0 ? n : 0] = 0;
    close(s);
    return 0;
}

/* vigia 10+ na 9037; um vigia ate ao 9 estava na 9030, que no nexHEN e do proprio nexHEN (ai nao se tenta) */
static int vigia_pedir(const char *o_que, char *resp, size_t m) {
    if (vigia_pedir_porta(9037, o_que, resp, m) == 0) return 0;
    struct stat st;
    if (stat("/data/nexHEN", &st) == 0) return -1;
    return vigia_pedir_porta(9030, o_que, resp, m);
}

static void ler_versoes(void) {
    char f[320], l[64];
    snprintf(f, sizeof f, "%s/data/conquistas/versoes.ini", ecra_raiz());
    VG_INST_VIGIA = VG_INST_APP = 0;
    FILE *fp = fopen(f, "r");
    if (!fp) return;
    while (fgets(l, sizeof l, fp)) sscanf(l, "vigia=%d", &VG_INST_VIGIA), sscanf(l, "app=%d", &VG_INST_APP);
    fclose(fp);
}

static void menu_abrir(double t) {
    MENU = 1;
    MSEL = 0;
    T_MENU = t;
    char r[64];
    VG_RESPONDEU = vigia_pedir("estado", r, sizeof r) == 0;
    VG_VERSAO = r[0] == 'v' ? atoi(r + 1) : 0;
    ler_versoes();
}

static const char *menu_item(int i, char *b, size_t m) {
    switch (i) {
    case M_PERFIL: return TR("O teu perfil", "Your profile");
    case M_VISTA:
        snprintf(b, m, "%s:  %s", TR("Jogos", "Games"), COMPACTA ? TR("Grelha compacta", "Compact grid") : TR("Cartões grandes", "Large cards"));
        return b;
    case M_LINGUA:
        snprintf(b, m, "%s:  %s", TR("Língua", "Language"),
                 LINGUA == 1 ? "Português" : LINGUA == 2 ? "English" : TR("Automática (da PS5)", "Automatic (PS5)"));
        return b;
    case M_SONS:
        snprintf(b, m, "%s:  %s", TR("Sons", "Sounds"), SONS ? TR("Ligados", "On") : TR("Desligados", "Off"));
        return b;
    case M_ATUALIZAR: return TR("Procurar atualizações agora", "Check for updates now");
    case M_CONTA: return TR("Ligar a outra conta", "Connect another account");
    case M_FECHAR: return TR("Fechar a app", "Close the app");
    default: return TR("Voltar", "Back");
    }
}

/* uma linha "rotulo .... valor" do estado */
static void linha_estado(float x, float y, float w, const char *rot, const char *val, uint32_t cor, int al) {
    d_texto(F_NORMAL, 26, x, y, rot, C_TEXTO2, al);
    texto_direita(F_MEDIO, 26, x + w, y, val, cor, al);
}

static void desenhar_menu(double t) {
    float e = suave((float)(t - T_MENU) / 0.25f);
    d_retangulo(0, 0, ECRA_L, ECRA_A, COR(4, 3, 10), (int)(180 * e));
    float pw = 1340, ph = 210 + N_MENU * 72, px = ECRA_L / 2.0f - pw / 2, py = ECRA_A / 2.0f - ph / 2 + 40 * (1 - e);
    int al = (int)(255 * e);
    char b[120], v[80];
    d_ret_arredondado(px, py, pw, ph, 28, C_ESCURO, al * 248 / 255);
    d_contorno_arredondado(px, py, pw, ph, 28, 1.5f, C_BRANCO, al * 40 / 255);
    d_texto(F_NEGRITO, 40, px + 50, py + 34, "Menu", C_BRANCO, al);
    for (int i = 0; i < N_MENU; i++) {
        float iy = py + 110 + i * 72;
        int s = i == MSEL;
        if (s) d_ret_arredondado(px + 30, iy, 680, 60, 16, C_BRANCO, al);
        d_texto(F_MEDIO, 30, px + 56, iy + 13, menu_item(i, b, sizeof b), s ? C_ESCURO : C_BRANCO, al);
        if (s && (i == M_LINGUA || i == M_SONS || i == M_VISTA)) texto_direita(F_MEDIO, 26, px + 686, iy + 16, "<    >", C_ESCURO, al * 160 / 255);
    }

    /* estado, a direita */
    float x = px + 770, w = pw - 770 - 50, y = py + 40;
    d_retangulo((int)px + 740, (int)py + 40, 2, (int)ph - 80, C_BRANCO, al * 30 / 255);
    d_texto(F_MEDIO, 30, x, y, TR("Estado desta PS5", "This PS5"), C_BRANCO, al);
    y += 62;
    if (VG_RESPONDEU) {
        if (VG_VERSAO) snprintf(v, sizeof v, TR("A funcionar \xC2\xB7 v%d", "Running \xC2\xB7 v%d"), VG_VERSAO);
        else snprintf(v, sizeof v, "%s", TR("A funcionar", "Running"));
        linha_estado(x, y, w, TR("Vigia", "Watcher"), v, C_VERDE, al);
    } else
        linha_estado(x, y, w, TR("Vigia", "Watcher"), TR("Não está a correr", "Not running"), C_AMBAR, al);
    y += 48;
    if (R.tem_estado) {
        linha_estado(x, y, w, "ps5debug", R.e_ps5debug ? TR("Ligado", "On") : TR("Desligado", "Off"), R.e_ps5debug ? C_VERDE : C_AMBAR, al);
        y += 48;
        if (R.e_desde >= 0) ha_quanto(R.e_desde + (long)(t - T_RECEBIDO), v, sizeof v);
        else snprintf(v, sizeof v, "%s", TR("Nunca", "Never"));
        linha_estado(x, y, w, TR("Último sinal no site", "Last seen by the site"), v, C_BRANCO, al);
        y += 48;
    }
    if (VG_INST_VIGIA || VG_INST_APP) {
        snprintf(v, sizeof v, TR("vigia v%d \xC2\xB7 app v%d", "watcher v%d \xC2\xB7 app v%d"), VG_INST_VIGIA, VG_INST_APP);
        linha_estado(x, y, w, TR("Instalado", "Installed"), v, C_BRANCO, al);
        y += 48;
    }
    linha_estado(x, y, w, TR("Atualizações", "Updates"), TR("Automáticas, a cada 6 h", "Automatic, every 6 h"), C_TEXTO2, al);
    y += 64;
    if (t - T_VG_MSG < 8 && VG_MSG[0]) d_texto_caixa(F_NORMAL, 25, x, y, w, 3, 32, VG_MSG, C_TEXTO2, al, 0);
    dica(px + 50, py + ph - 64, 'X', TR("Escolher", "Select"));
    dica(px + 250, py + ph - 64, 'O', TR("Voltar", "Back"));
}

/* ---------------- perfil ---------------- */
static void ecra_perfil(double t) {
    float e = (float)(t - T_ECRA);
    int al = (int)(255 * suave(e / 0.4f));
    char l[200];
    cabecalho(al);

    /* esquerda: mestrias e progresso por consola */
    float x = 120, y = 290;
    int nm = 0, nc = 0;
    for (int i = 0; i < R.nj; i++) {
        if (mestria_de(&R.j[i])) nm++;
        if (R.j[i].total && R.j[i].ganhas == R.j[i].total) nc++;
    }
    snprintf(l, sizeof l, TR("Mestrias  %d", "Masteries  %d"), nm);
    d_texto(F_MEDIO, 36, x, y, l, C_BRANCO, al);
    float xl = x + d_largura(F_MEDIO, 36, l) + 36;
    snprintf(l, sizeof l, nc == 1 ? TR("%d jogo completo", "%d game completed") : TR("%d jogos completos", "%d games completed"), nc);
    d_texto(F_NORMAL, 25, xl, y + 10, l, C_TEXTO2, al);
    y += 70;
    if (!nm) d_texto_caixa(F_NORMAL, 27, x, y, 780, 2, 36, TR("Ainda sem mestrias. Ganha todas as conquistas de um jogo (no RetroAchievements, em hardcore).", "No masteries yet. Earn every achievement in a game (hardcore on RetroAchievements)."), C_TEXTO3, al, 0);
    for (int i = 0, k = 0; i < R.nj && k < 10; i++) {
        const jogo_t *j = &R.j[i];
        if (!mestria_de(j)) continue;
        float cx = x + (k % 5) * 170, cy = y + (k / 5) * 170;
        k++;
        d_ret_arredondado(cx, cy, 150, 150, 20, C_VIDRO, al);
        const unsigned char *capa = imagem(j->npwr, "icon0", 150);
        if (capa) d_imagem(capa, 150, cx, cy, al, 0, -20);
        else {
            char in[4];
            iniciais(j->titulo, in);
            texto_centro(F_NEGRITO, 48, cx + 75, cy + 45, in, C_OURO, al);
        }
        d_contorno_arredondado(cx, cy, 150, 150, 20, 3, C_OURO, al);
    }

    y = nm > 5 ? 720 : nm ? 560 : 500;
    d_texto(F_MEDIO, 32, x, y, TR("Por consola", "By console"), C_BRANCO, al);
    y += 60;
    for (int k = 0; k < NCONS && k < 6; k++) {
        int g = 0, tt = 0;
        for (int i = 0; i < R.nj; i++)
            if (!strcmp(R.j[i].plataforma, CONSOLAS[k])) g += R.j[i].ganhas, tt += R.j[i].total;
        float cx = x + (k % 3) * 270, cy = y + (k / 3) * 90;
        d_texto(F_MEDIO, 26, cx, cy, CONSOLAS[k], C_TEXTO2, al);
        snprintf(l, sizeof l, "%d/%d", g, tt);
        texto_direita(F_MEDIO, 26, cx + 230, cy, l, C_BRANCO, al);
        d_ret_arredondado(cx, cy + 42, 230, 6, 3, C_BRANCO, al * 28 / 255);
        if (tt && g) d_ret_arredondado(cx, cy + 42, fmaxf(6, 230.0f * g / tt), 6, 3, C_CIANO, al);
    }

    /* direita: conquistas recentes (as 6 mais novas, de todos os jogos) */
    x = 1010;
    y = 290;
    d_texto(F_MEDIO, 36, x, y, TR("Conquistas recentes", "Recent achievements"), C_BRANCO, al);
    y += 76;
#define N_REC 6
    int usados[N_REC][2], nu = 0;
    for (int i = 0; i < R.nj; i++)
        for (int k = 0; k < R.j[i].nc; k++) {
            const conq_t *c = &R.j[i].c[k];
            if (c->estado != 'V') continue;
            /* insere por ordem (mais nova primeiro), fica com as N_REC primeiras */
            int p = nu;
            while (p > 0 && strcmp(c->quando, R.j[usados[p - 1][0]].c[usados[p - 1][1]].quando) > 0) p--;
            if (p >= N_REC) continue;
            if (nu < N_REC) nu++;
            for (int q = nu - 1; q > p; q--) usados[q][0] = usados[q - 1][0], usados[q][1] = usados[q - 1][1];
            usados[p][0] = i, usados[p][1] = k;
        }
    if (!nu) d_texto(F_NORMAL, 27, x, y, TR("Ainda nenhuma. Joga com o vigia ativo.", "None yet. Play with the watcher running."), C_TEXTO3, al);
    for (int u = 0; u < nu; u++) {
        const jogo_t *j = &R.j[usados[u][0]];
        const conq_t *c = &j->c[usados[u][1]];
        float ly = y + u * 104 + 4;
        imagem_ou_medalha(j->npwr, c, x + 48, ly + 44, al, t, usados[u][1]);
        d_texto_caixa(F_MEDIO, 27, x + 116, ly + 12, 520, 1, 32, c->nome, C_BRANCO, al, 0);
        d_texto_caixa(F_NORMAL, 23, x + 116, ly + 50, 520, 1, 28, j->titulo, C_TEXTO2, al, 0);
        char d[40];
        data_pt(c->quando, d, sizeof d);
        d[10] = 0;
        texto_direita(F_NORMAL, 23, 1800, ly + 14, d, C_TEXTO3, al);
        snprintf(l, sizeof l, "+%d", c->pontos);
        texto_direita(F_MEDIO, 25, 1800, ly + 50, l, C_OURO, al);
        if (u < nu - 1) d_retangulo(x + 116, ly + 96, 1800 - x - 116, 1, C_BRANCO, al * 20 / 255);
    }
}

static void ecra_mensagem(double t, const char *titulo, const char *texto, int girar) {
    fundo(t);
    if (girar) {
        float a = (float)fmod(t * 0.8, 1.0);
        d_anel(ECRA_L / 2, 470, 46, 38, 1, C_BRANCO, 30);
        d_anel(ECRA_L / 2, 470, 46, 38, 0.15f + 0.6f * fabsf(sinf(t * 2)), C_VIOLETA, 255);
        (void)a;
    }
    texto_centro(F_NEGRITO, 46, ECRA_L / 2, 560, titulo, C_BRANCO, 255);
    d_texto_caixa(F_NORMAL, 30, 360, 630, ECRA_L - 720, 3, 40, texto, C_TEXTO2, 255, 1);
}

/* ---------------- desenho em paralelo (cada nucleo desenha uma faixa do ecra) ---------------- */
typedef struct { void (*fn)(void *); void *arg; } pintura_t;

static void pintar_faixa(int y0, int y1, void *a) {
    pintura_t *p = a;
    d_faixa(y0, y1);
    p->fn(p->arg);
    d_faixa(0, 1 << 30);
}

/* desenha o ecra com fn (em todos os nucleos) e mostra-o */
static void pintar(void (*fn)(void *), void *arg) {
    pintura_t p = {fn, arg};
    paralelo_faixas(ECRA_A, pintar_faixa, &p);
    ecra_mostrar();
}

/* camaras suaves: atualizadas uma vez por imagem, antes de desenhar */
static void camaras(float dt) {
    if (ECRA == 0 && NVJ && COMPACTA) {
        int linhas = (NVJ + COLS_J - 1) / COLS_J;
        float altura = linhas * (MINI_A + MINI_G) - MINI_G, vis = GRELHA_J_FIM - GRELHA_J_Y;
        float alvo = (SJ / COLS_J) * (MINI_A + MINI_G) - (vis - MINI_A) / 2;
        alvo = lim(alvo, 0, fmaxf(0, altura - vis));
        CAMYJ += (alvo - CAMYJ) * (1 - expf(-dt * 10));
    } else if (ECRA == 0 && NVJ) {
        float largura_total = NVJ * (CARTAO_L + CARTAO_G) - CARTAO_G, area = ECRA_L - 240;
        float alvo = SJ * (CARTAO_L + CARTAO_G) - (area - CARTAO_L) / 2;
        alvo = lim(alvo, 0, fmaxf(0, largura_total - area));
        CAMX += (alvo - CAMX) * (1 - expf(-dt * 10));
    } else if (ECRA == 1 && SJ < NVJ) {
        int linhas = (NVC + COLS - 1) / COLS;
        float altura = linhas * (TILE_A + TILE_G) - TILE_G, vis = GRELHA_FIM - GRELHA_Y;
        float alvo = (SC / COLS) * (TILE_A + TILE_G) - (vis - TILE_A) / 2;
        alvo = lim(alvo, 0, fmaxf(0, altura - vis));
        CAMY += (alvo - CAMY) * (1 - expf(-dt * 10));
    }
}

typedef struct { double t; const char *titulo, *texto; int girar, botoes; } msg_t;
static void desenhar_msg(void *a) {
    msg_t *m = a;
    ecra_mensagem(m->t, m->titulo, m->texto, m->girar);
    if (m->botoes) {
        float xd = ECRA_L / 2 - 560;
        xd = dica(xd, 1010, 'T', TR("Tentar outra vez", "Try again"));
        xd = dica(xd, 1010, 'Q', TR("Ligar a outra conta", "Connect another account"));
        dica(xd, 1010, 'O', TR("Sair", "Quit"));
    }
}

typedef struct { double t; int pode_voltar; } ligar_t;
static void desenhar_ligar(void *a) {
    ligar_t *l = a;
    ecra_ligar(l->t, l->pode_voltar);
}

typedef struct { double t; float dt; } quadro_t;
static void desenhar_quadro(void *a) {
    quadro_t *q = a;
    double t = q->t;
    fundo(t);
    if (ECRA == 0) ecra_inicio(t, q->dt);
    else if (ECRA == 3) ecra_perfil(t);
    else ecra_jogo(t, q->dt);
    desenhar_dicas();
    if (t - T_AVISO < 2.5 && AVISO[0]) {
        int al = (int)(255 * lim((float)(2.5 - (t - T_AVISO)) / 0.5f, 0, 1));
        float w = d_largura(F_MEDIO, 26, AVISO) + 60;
        d_ret_arredondado(1800 - w, 990, w, 56, 28, C_ESCURO, al * 230 / 255);
        d_texto(F_MEDIO, 26, 1830 - w, 1002, AVISO, C_BRANCO, al);
    }
    aviso_vivo(t);
    if (MENU) desenhar_menu(t);
}

static void carregar(double t, int manter) {
    char npwr[16] = "";
    if (manter && TEM_DADOS && SJ < NVJ) snprintf(npwr, sizeof npwr, "%s", R.j[VJ[SJ]].npwr);
    if (!manter || !TEM_DADOS) {
        msg_t m = {t, "TrophiesHQ", TR("A carregar as tuas conquistas\xE2\x80\xA6", "Loading your achievements\xE2\x80\xA6"), 1, 0};
        pintar(desenhar_msg, &m);
    }
    resumo_t novo;
    char erro[200];
    int rc = dados_obter(API, CHAVE, &novo, erro, sizeof erro);
    if (rc == -2) {
        /* a chave ja nao vale (consola desligada no site): vai logo para o ecra do codigo */
        if (TEM_DADOS) { dados_libertar(&R); TEM_DADOS = 0; }
        CHAVE[0] = 0;
        MENU = 0;
        ECRA = 2;
        T_LIGAR = ecra_tempo();
        snprintf(LG_MOTIVO, sizeof LG_MOTIVO, TR("Esta PS5 foi desligada da conta no site. Liga-a outra vez com o código.", "This PS5 was disconnected from your account on the site. Connect it again with the code."));
        ligar_comecar();
        return;
    }
    long idade = 0;
    int da_copia = 0;
    if (rc != 0 && !TEM_DADOS && dados_ler_cache(&novo, &idade) == 0) {
        /* sem site e sem nada no ecra: mostra a ultima copia (com o aviso no topo) e tenta outra vez mais tarde */
        rc = 0;
        da_copia = 1;
        manter = 0;
    }
    if (rc == 0) {
        if (TEM_DADOS) dados_libertar(&R);
        R = novo;
        TEM_DADOS = 1;
        OFFLINE = da_copia;
        T_RECEBIDO = ecra_tempo() - (double)idade;
        calcular_ultima();
        ERRO[0] = 0;
        montar_jogos();
        int achou = 0;
        for (int i = 0; npwr[0] && i < NVJ; i++)
            if (!strcmp(R.j[VJ[i]].npwr, npwr)) { SJ = i; achou = 1; }
        if (!achou) { SJ = 0; ECRA = 0; }
        montar_conquistas();
        if (SC >= NVC) SC = 0;
        if (!manter) T_DADOS = ecra_tempo();
        snprintf(AVISO, sizeof AVISO, "%s", manter ? TR("Atualizado", "Updated") : "");
    } else if (TEM_DADOS) {
        if (OFFLINE) { T_AVISO = ecra_tempo(); return; } /* ja diz no topo que esta sem ligacao */
        snprintf(AVISO, sizeof AVISO, TR("Sem ligação ao site: %.80s", "Can't reach the site: %.80s"), erro);
    } else {
        snprintf(ERRO, sizeof ERRO, "%s", erro);
    }
    T_AVISO = ecra_tempo();
}

int main(void) {
    char erro[160];
    snprintf(MARCA_FICH, sizeof MARCA_FICH, "%s/data/conquistas/app.txt", ecra_raiz());
    marca("------ inicio");
    ler_vista();
    PT = LINGUA == 0 ? ecra_lingua_pt() : LINGUA == 1;
    som_ligado(SONS);
    {
        char f[320];
        snprintf(f, sizeof f, "%s/data/conquistas/resumo.txt", ecra_raiz());
        dados_cache(f);
        snprintf(f, sizeof f, "%s/data/conquistas/imagens", ecra_raiz());
        mkdir(f, 0777); /* capas e icones guardados (ja existir nao faz mal) */
    }
    if (ecra_abrir(erro, sizeof erro)) { fprintf(stderr, "ecra: %s\n", erro); return 1; }
    marca("ecra aberto");
    comando_abrir(erro, sizeof erro);
    marca("comando aberto");
    {
        char d[80], l[120];
        int ok = audio_abrir(d, sizeof d) == 0;
        snprintf(l, sizeof l, "%s (%s)", ok ? "som pronto" : "sem som", d);
        marca(l);
    }

    char c[6][300];
    const char *raiz = ecra_raiz();
    snprintf(c[0], sizeof c[0], "%s/preinst/common/font/SST-Roman.otf", raiz);
    snprintf(c[1], sizeof c[1], "%s/preinst/common/font/SST-Medium.otf", raiz);
    snprintf(c[2], sizeof c[2], "%s/preinst/common/font/SST-Bold.otf", raiz);
    snprintf(c[3], sizeof c[3], "%s/preinst/common/font/DFHEI5-SONY.ttf", raiz);
    const char *fn[] = {c[0], c[3], NULL}, *fm[] = {c[1], NULL}, *fb[] = {c[2], NULL};
    d_fonte(F_NORMAL, fn);
    d_fonte(F_MEDIO, fm);
    d_fonte(F_NEGRITO, fb);

    d_alvo(ecra_pixeis(), ECRA_L, ECRA_A);
    FUNDO = malloc((size_t)ECRA_L * ECRA_A * 4);
    d_alvo(FUNDO, ECRA_L, ECRA_A);
    d_gradiente_vertical(C_TOPO, C_BAIXO);
    d_brilho(ECRA_L / 2.0f, -260, 1100, C_VIOLETA, 46);
    d_alvo(ecra_pixeis(), ECRA_L, ECRA_A);
    marca("fontes e fundo prontos");

    pthread_t th;
    pthread_create(&th, NULL, ligar_thread, NULL);
    pthread_detach(th);
    int rede_ligada = 0;

    /* o site e sempre o do codigo (API_PADRAO): muda-se aqui e compila-se de novo, nao na app.
       Sem chave: comeca no ecra TR("Ligar a tua conta", "Connect your account"). */
    int sem_chave = dados_config(raiz, API, sizeof API, CHAVE, sizeof CHAVE);
    int outro_site = strcmp(API, API_PADRAO) != 0;
    snprintf(API, sizeof API, "%s", API_PADRAO);
    /* chave de outro site nao serve aqui */
    if (sem_chave || outro_site) {
        CHAVE[0] = 0;
        ECRA = 2;
        T_LIGAR = ecra_tempo();
        ligar_comecar();
    } else {
        marca("a pedir o resumo");
        carregar(ecra_tempo(), 0);
        marca(TEM_DADOS ? "resumo recebido" : "resumo FALHOU");
        pthread_create(&th, NULL, rede, NULL);
        pthread_detach(th);
        rede_ligada = 1;
    }

    double ant = ecra_tempo();
    for (;;) {
        double t = ecra_tempo();
        float dt = (float)(t - ant);
        ant = t;
        uint32_t ev = premidos(t);

        /* ---- ligar a uma conta ---- */
        if (ECRA == 2) {
            pthread_mutex_lock(&MX);
            int pronto = LG_PRONTO;
            char chave[128], util[64];
            snprintf(chave, sizeof chave, "%s", LG_CHAVE);
            snprintf(util, sizeof util, "%s", LG_UTIL);
            pthread_mutex_unlock(&MX);
            if (pronto) {
                ligar_parar();
                LG_MOTIVO[0] = 0;
                snprintf(CHAVE, sizeof CHAVE, "%s", chave);
                if (dados_guardar_config(raiz, API, CHAVE))
                    snprintf(AVISO, sizeof AVISO, TR("Atenção: não consegui guardar o config.ini", "Warning: couldn't save config.ini"));
                pthread_mutex_lock(&MX);
                ULTIMO_ID = -1;
                NNOVAS = 0;
                pthread_mutex_unlock(&MX);
                if (TEM_DADOS) { dados_libertar(&R); TEM_DADOS = 0; }
                SJ = SC = 0;
                CAMX = CAMY = 0;
                ECRA = 0;
                carregar(t, 0);
                if (!rede_ligada) {
                    pthread_create(&th, NULL, rede, NULL);
                    pthread_detach(th);
                    rede_ligada = 1;
                }
                if (TEM_DADOS) snprintf(AVISO, sizeof AVISO, TR("Ligada à conta %s", "Connected to account %s"), util[0] ? util : R.nome);
                T_AVISO = t;
                continue;
            }
            ligar_t lg = {t, TEM_DADOS};
            pintar(desenhar_ligar, &lg);
            if (ev & BOTAO_CIRCULO) {
                if (!TEM_DADOS) break;
                ligar_parar();
                ECRA = 0;
                T_DADOS = t - 5;
            }
            continue;
        }

        if (!TEM_DADOS) {
            msg_t m = {t, TR("Não foi possível carregar", "Couldn't load"), ERRO, 0, 1};
            pintar(desenhar_msg, &m);
            if (ev & BOTAO_CIRCULO) break;
            if ((ev & BOTAO_TRIANGULO) && API[0]) carregar(t, 0);
            if (ev & BOTAO_QUADRADO) { ECRA = 2; T_LIGAR = t; LG_MOTIVO[0] = 0; ligar_comecar(); }
            continue;
        }

        /* ---- menu (OPTIONS) por cima do ecra ---- */
        if (MENU) {
            if ((ev & BOTAO_BAIXO) && MSEL < N_MENU - 1) { MSEL++; som_tocar(SOM_MOVER); }
            if ((ev & BOTAO_CIMA) && MSEL > 0) { MSEL--; som_tocar(SOM_MOVER); }
            if (ev & (BOTAO_CIRCULO | BOTAO_OPTIONS)) { MENU = 0; som_tocar(SOM_VOLTAR); }
            int lado = (ev & BOTAO_DIREITA) ? 1 : (ev & BOTAO_ESQUERDA) ? -1 : (ev & BOTAO_X) ? 1 : 0;
            if (lado && MSEL == M_LINGUA) {
                LINGUA = (LINGUA + 3 + lado) % 3;
                PT = LINGUA == 0 ? ecra_lingua_pt() : LINGUA == 1;
                montar_jogos(); /* os nomes das ordens mudam de lingua */
                guardar_vista();
                som_tocar(SOM_ABA);
            } else if (lado && MSEL == M_VISTA) {
                COMPACTA = !COMPACTA;
                CAMX = CAMYJ = 0;
                T_VISTA = t;
                guardar_vista();
                som_tocar(SOM_ABA);
            } else if (lado && MSEL == M_SONS) {
                SONS = !SONS;
                som_ligado(SONS);
                som_tocar(SOM_ABA);
                guardar_vista();
            } else if (ev & BOTAO_X) {
                som_tocar(SOM_ABRIR);
                if (MSEL == M_PERFIL) { MENU = 0; ECRA = 3; T_ECRA = t; }
                else if (MSEL == M_ATUALIZAR) {
                    char r[64];
                    if (vigia_pedir("atualizar", r, sizeof r)) snprintf(VG_MSG, sizeof VG_MSG, "%s", TR("O vigia não está a correr. Reinicia a PS5 ou volta a enviar o instalador.", "The watcher isn't running. Restart the PS5 or send the installer again."));
                    else if (r[0] != 'v') snprintf(VG_MSG, sizeof VG_MSG, "%s", TR("Este vigia é antigo e só procura sozinho (a cada 6 h). A próxima atualização já traz este botão.", "This watcher is old and only checks by itself (every 6 h). The next update adds this button."));
                    else if (strstr(r, "sem-config")) snprintf(VG_MSG, sizeof VG_MSG, "%s", TR("O vigia ainda não está ligado a uma conta.", "The watcher isn't connected to an account yet."));
                    else snprintf(VG_MSG, sizeof VG_MSG, "%s", TR("Pedido enviado: o vigia está a procurar. Se houver uma versão nova, instala-a sozinho.", "Request sent: the watcher is checking. If there's a new version it installs it by itself."));
                    T_VG_MSG = t;
                } else {
                    MENU = 0;
                    if (MSEL == M_CONTA) { ECRA = 2; T_LIGAR = t; LG_MOTIVO[0] = 0; ligar_comecar(); continue; }
                    if (MSEL == M_FECHAR) break;
                }
            }
            ev = 0;
        } else if (ev & BOTAO_OPTIONS) {
            menu_abrir(t);
            som_tocar(SOM_ABRIR);
            ev = 0;
        }

        /* aviso ao vivo: mostra a proxima conquista nova; enquanto aparece, os botoes so a fecham */
        if (t - T_OV > DURACAO_OV) {
            int tem = 0;
            pthread_mutex_lock(&MX);
            if (NNOVAS) {
                OV = NOVAS[0];
                memmove(NOVAS, NOVAS + 1, sizeof(novidade_t) * (size_t)--NNOVAS);
                tem = 1;
            }
            pthread_mutex_unlock(&MX);
            if (tem) { T_OV = t; som_tocar(SOM_CONQUISTA); carregar(t, 1); AVISO[0] = 0; }
        } else if (ev & (BOTAO_X | BOTAO_CIRCULO)) {
            T_OV = t - DURACAO_OV + 0.6; /* fecha (com a saida suave) */
            ev = 0;
        } else ev = 0;

        if (ev & BOTAO_TRIANGULO) { som_tocar(SOM_ABA); carregar(t, 1); }
        if (ECRA == 3) {
            if (ev & BOTAO_CIRCULO) { ECRA = 0; T_SEL = t; T_DADOS = t - 5; som_tocar(SOM_VOLTAR); }
        } else if (ECRA == 0) {
            int sj0 = SJ;
            if ((ev & BOTAO_DIREITA) && SJ < NVJ - 1) SJ++;
            if ((ev & BOTAO_ESQUERDA) && SJ > 0) SJ--;
            if (COMPACTA) { /* grelha: cima/baixo mudam de linha */
                if ((ev & BOTAO_BAIXO) && SJ + COLS_J < NVJ) SJ += COLS_J;
                else if ((ev & BOTAO_BAIXO) && SJ / COLS_J < (NVJ - 1) / COLS_J) SJ = NVJ - 1;
                if ((ev & BOTAO_CIMA) && SJ >= COLS_J) SJ -= COLS_J;
            }
            /* L2/R2: uma pagina de cada vez (4 cartoes, ou 2 linhas da grelha) */
            int pag = COMPACTA ? 2 * COLS_J : 4;
            if (ev & BOTAO_R2) SJ = SJ + pag < NVJ ? SJ + pag : (NVJ ? NVJ - 1 : 0);
            if (ev & BOTAO_L2) SJ = SJ > pag ? SJ - pag : 0;
            if (SJ != sj0) { T_SEL = t; som_tocar(SOM_MOVER); }
            if ((ev & BOTAO_X) && NVJ) { ECRA = 1; SC = 0; CAMY = 0; T_ECRA = T_SEL = t; montar_conquistas(); som_tocar(SOM_ABRIR); }
            /* L1/R1: consola; quadrado: ordem (o jogo escolhido continua escolhido se ainda la estiver) */
            if ((ev & (BOTAO_L1 | BOTAO_R1)) && NCONS > 1) {
                ABA = (ABA + ((ev & BOTAO_R1) ? 1 : NCONS)) % (NCONS + 1);
                snprintf(ABA_NOME, sizeof ABA_NOME, "%s", ABA ? CONSOLAS[ABA - 1] : "");
                montar_jogos();
                SJ = 0;
                CAMX = CAMYJ = 0;
                T_VISTA = T_SEL = t;
                guardar_vista();
                som_tocar(SOM_ABA);
            }
            if ((ev & BOTAO_QUADRADO) && NVJ > 1) {
                int antes = VJ[SJ];
                ORDEM_J = (ORDEM_J + 1) % N_ORDEM_J;
                montar_jogos();
                for (int i = 0; i < NVJ; i++)
                    if (VJ[i] == antes) SJ = i;
                T_VISTA = T_SEL = t;
                guardar_vista();
                som_tocar(SOM_ABA);
            }
            if (ev & BOTAO_CIRCULO) {
                /* sair so com O duas vezes (evita fechar sem querer) */
                if (t - T_AVISO < 2.5 && !strcmp(AVISO, TR("Carrega outra vez em O para sair", "Press O again to quit"))) break;
                snprintf(AVISO, sizeof AVISO, TR("Carrega outra vez em O para sair", "Press O again to quit"));
                T_AVISO = t;
            }
        } else {
            int n = NVC;
            if (ev & (BOTAO_L1 | BOTAO_R1 | BOTAO_QUADRADO)) {
                if (ev & BOTAO_R1) FILTRO_C = (FILTRO_C + 1) % N_FILTRO_C;
                if (ev & BOTAO_L1) FILTRO_C = (FILTRO_C + N_FILTRO_C - 1) % N_FILTRO_C;
                if (ev & BOTAO_QUADRADO) ORDEM_C = (ORDEM_C + 1) % N_ORDEM_C;
                montar_conquistas();
                n = NVC;
                SC = 0;
                CAMY = 0;
                T_VISTA = T_SEL = t;
                guardar_vista();
                som_tocar(SOM_ABA);
            }
            int antes = SC;
            if ((ev & BOTAO_DIREITA) && SC + 1 < n) SC++;
            if ((ev & BOTAO_ESQUERDA) && SC > 0) SC--;
            if ((ev & BOTAO_BAIXO) && SC + COLS < n) SC += COLS;
            else if ((ev & BOTAO_BAIXO) && SC / COLS < (n - 1) / COLS) SC = n - 1;
            if ((ev & BOTAO_CIMA) && SC >= COLS) SC -= COLS;
            /* L2/R2: tres linhas (12 conquistas) de cada vez */
            if ((ev & BOTAO_R2) && n) SC = SC + 3 * COLS < n ? SC + 3 * COLS : n - 1;
            if (ev & BOTAO_L2) SC = SC >= 3 * COLS ? SC - 3 * COLS : 0;
            if (SC != antes) { T_SEL = t; som_tocar(SOM_MOVER); }
            if (ev & BOTAO_CIRCULO) { ECRA = 0; T_SEL = t; T_DADOS = t - 5; som_tocar(SOM_VOLTAR); }
        }

        /* a conta mudou (chave deixou de valer): carregar() mandou para o ecra do codigo */
        if (ECRA == 2) continue;
        camaras(dt);
        quadro_t q = {t, dt};
        pintar(desenhar_quadro, &q);
        static int quadros;
        if (++quadros == 1) marca("primeiro ecra desenhado");
        else if (quadros == 120) marca("120 quadros");
    }
    comando_fechar();
    ecra_fechar();
    return 0;
}
