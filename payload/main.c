/*
 * Vigia de conquistas - payload para a PS5 (etaHEN, enviar para a porta 9021).
 *
 * E propositadamente "fino": quem decide e o servidor.
 *  - a cada volta: ve o jogo em primeiro plano e manda um sinal de vida (/api/vigia/estado)
 *  - quando um TRPTITLE.DAT muda: envia-o EM BRUTO (/api/vigia/progresso) com o jogo aberto nesse momento;
 *    o servidor compara com a fotografia dele e decide historico / verificado / rejeitado
 *  - na 1.a vez que ve um jogo: envia o catalogo (/api/vigia/catalogo)
 *  - mostra a notificacao com o nome que o servidor devolve (o que deste no editor)
 *
 * Configuracao: /data/conquistas/config.ini
 *     api=https://trophieshq.org
 *     chave=cq_...
 * Registo: /data/conquistas/registo.txt
 */
#include "ficheiros.h"
#include "plataforma.h"
#include "rede.h"
#include "atualizar.h"
#include "versoes.h"
#include "trp.h"
#include "notif.h"
#include "livre.h"
#include <fcntl.h>
#include <sys/types.h>
#include <arpa/inet.h>
#include <dirent.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define TEXTO_(x) #x
#define TEXTO(x) TEXTO_(x)
#define VERSAO "0." TEXTO(VIGIA_VERSAO)
#define ATUALIZAR_CADA (6 * 3600) /* segundos entre perguntas ao site por versoes novas */
#define INTERVALO 3   /* segundos entre voltas */
#define MAX_JOGOS 512

static char API[256], CHAVE[128];

/* ---------------- registo ---------------- */
static void registar(const char *fmt, ...) {
    char c[512], linha[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(linha, sizeof linha, fmt, ap);
    va_end(ap);
    time_t t = time(NULL);
    char hora[32];
    strftime(hora, sizeof hora, "%Y-%m-%d %H:%M:%S", gmtime(&t));
    printf("[conquistas] %s\n", linha);
    snprintf(c, sizeof c, "%s/data/conquistas/registo.txt", plat_raiz());
    FILE *f = fopen(c, "a");
    if (f) { fprintf(f, "%s UTC  %s\n", hora, linha); fclose(f); }
}

/* ---------------- configuracao ---------------- */
static int ler_config(void) {
    char c[512];
    snprintf(c, sizeof c, "%s/data/conquistas/config.ini", plat_raiz());
    API[0] = CHAVE[0] = 0;
    FILE *f = fopen(c, "r");
    if (!f) return 0;
    char l[512];
    while (fgets(l, sizeof l, f)) {
        l[strcspn(l, "\r\n")] = 0;
        if (!strncmp(l, "api=", 4)) snprintf(API, sizeof API, "%s", l + 4);
        if (!strncmp(l, "chave=", 6)) snprintf(CHAVE, sizeof CHAVE, "%s", l + 6);
    }
    fclose(f);
    size_t n = strlen(API);
    while (n && API[n - 1] == '/') API[--n] = 0; /* sem / no fim */
    return API[0] && CHAVE[0];
}

/* ---------------- jogos ja vistos ---------------- */
typedef struct {
    char npwr[13];
    char caminho[256];  /* TRPTITLE.DAT */
    time_t mtime;       /* 0 = ainda nao enviado */
    int catalogo;       /* 1 = catalogo ja enviado nesta execucao */
    int tentado;        /* 1 = a varredura ja o tentou enviar (nao insiste a cada volta se falhar) */
} jogo_t;
static jogo_t JOGOS[MAX_JOGOS];
static int NJOGOS;

static jogo_t *jogo(const char *npwr) {
    for (int i = 0; i < NJOGOS; i++)
        if (!strcmp(JOGOS[i].npwr, npwr)) return &JOGOS[i];
    if (NJOGOS == MAX_JOGOS) return NULL;
    jogo_t *j = &JOGOS[NJOGOS++];
    memset(j, 0, sizeof *j);
    snprintf(j->npwr, sizeof j->npwr, "%s", npwr);
    return j;
}

/* ---------------- envios ---------------- */
static char RESP[16 * 1024];

static void enviar_catalogo(jogo_t *j) {
    size_t n;
    unsigned char *p = pacote_catalogo(j->npwr, &n);
    if (!p) return; /* ainda nao existe (a PS5 cria-o ao abrir o jogo) */
    char cam[128];
    snprintf(cam, sizeof cam, "/api/vigia/catalogo?npwr=%s", j->npwr);
    int c = http_post(API, CHAVE, cam, "application/octet-stream", p, n, RESP, sizeof RESP);
    free(p);
    if (c == 200) j->catalogo = 1;
    registar("catalogo %s -> %d %.200s", j->npwr, c, RESP);
    if (c != 200) return;

    /* "faltam":["trop0000.png",...] -> envia essas imagens tiradas do TROPHY.UCP */
    static char faltam[8 * 1024];
    const char *f = strstr(RESP, "\"faltam\":[");
    if (!f) return;
    snprintf(faltam, sizeof faltam, "%s", f + 10);
    char *fim = strchr(faltam, ']');
    if (fim) *fim = 0;
    int enviadas = 0, falhas = 0;
    char r2[256];
    for (char *q = faltam; (q = strchr(q, '"'));) {
        char *e = strchr(++q, '"');
        if (!e) break;
        *e = 0;
        size_t tam;
        unsigned char *png = ucp_extrair(j->npwr, q, &tam);
        if (png) {
            snprintf(cam, sizeof cam, "/api/vigia/imagem?npwr=%s&nome=%.40s", j->npwr, q);
            if (http_post(API, CHAVE, cam, "image/png", png, tam, r2, sizeof r2) == 200) enviadas++;
            else falhas++;
            free(png);
        } else falhas++;
        q = e + 1;
    }
    if (enviadas || falhas) registar("imagens %s: %d enviadas, %d falharam", j->npwr, enviadas, falhas);
}

/* notifica cada {"nome":"...","pontos":N} dentro de "verificados" */
static void notificar_verificados(const char *r) {
    const char *p = strstr(r, "\"verificados\":[");
    if (!p) return;
    const char *fim = strchr(p, ']');
    while ((p = strstr(p, "\"nome\":\"")) && (!fim || p < fim)) {
        p += 8;
        char nome[256];
        size_t k = 0;
        while (*p && *p != '"' && k + 1 < sizeof nome) {
            if (*p == '\\' && p[1]) p++;
            nome[k++] = *p++;
        }
        nome[k] = 0;
        const char *pt = strstr(p, "\"pontos\":");
        int pontos = pt ? atoi(pt + 9) : 0;
        char msg[400];
        snprintf(msg, sizeof msg, "Conquista desbloqueada: %s (+%d pts)", nome, pontos);
        plat_notificar(msg);
    }
}

static int enviar_progresso(jogo_t *j, const primeiro_plano_t *pp, char npwr_pp[][13], int n_pp) {
    size_t n;
    unsigned char *dat = ler_ficheiro(j->caminho, 2 << 20, &n);
    if (!dat) return -1;
    char cam[1400], lista[MAX_NPWR_JOGO * 13 + 1] = "", livre[900];
    for (int i = 0; i < n_pp; i++) {
        if (i) strcat(lista, ",");
        strcat(lista, npwr_pp[i]);
    }
    /* modo livre: cheats/patches do etaHEN ligados para o jogo aberto (o site nao conta os troféus) */
    int ajudas = modo_livre(pp->titleid, livre, sizeof livre);
    /* hora=: relogio da PS5 agora; o site compara-o com a data de cada troféu novo no ficheiro (vigia 11) */
    snprintf(cam, sizeof cam, "/api/vigia/progresso?npwr=%s&jogo=%s&npwr_jogo=%s&hora=%lld%s%s", j->npwr, pp->titleid, lista,
             (long long)time(NULL), ajudas ? "&livre=" : "", ajudas ? livre : "");
    int c = http_post(API, CHAVE, cam, "application/octet-stream", dat, n, RESP, sizeof RESP);
    free(dat);
    registar("progresso %s (jogo aberto: %s) -> %d %.300s", j->npwr, pp->titleid[0] ? pp->titleid : "nenhum", c, RESP);
    if (c == 200) notificar_verificados(RESP);
    return c;
}

static void enviar_estado(const primeiro_plano_t *pp, char npwr_pp[][13], int n_pp, const char *titulo) {
    char corpo[1024], jogo_json[700] = "null", t_esc[300];
    if (pp->titleid[0]) {
        char lista[MAX_NPWR_JOGO * 16 + 1] = "";
        for (int i = 0; i < n_pp; i++) {
            char x[20];
            snprintf(x, sizeof x, "%s\"%s\"", i ? "," : "", npwr_pp[i]);
            strcat(lista, x);
        }
        json_escapar(titulo, t_esc, sizeof t_esc);
        snprintf(jogo_json, sizeof jogo_json, "{\"titleid\":\"%s\",\"nome\":\"%s\",\"npwr\":[%s]}", pp->titleid, t_esc, lista);
    }
    /* "ps5debug" = sabe qual o jogo aberto; "ftp" nao se aplica no payload (le o disco diretamente) */
    snprintf(corpo, sizeof corpo, "{\"ps5\":true,\"ps5debug\":%s,\"ftp\":true,\"origem\":\"payload\",\"versao\":\"%s\",\"jogo\":%s}",
             pp->ok ? "true" : "false", VERSAO, jogo_json);
    http_post(API, CHAVE, "/api/vigia/estado", "application/json", corpo, strlen(corpo), RESP, sizeof RESP);
}

/* ---------------- procura dos ficheiros de progresso ---------------- */
/* /user/home/<utilizador>/trophy2/nobackup/data/<NPWR>/TRPTITLE.DAT (todos os utilizadores da consola) */
static void procurar_progresso(void) {
    char base[512];
    snprintf(base, sizeof base, "%s/user/home", plat_raiz());
    DIR *h = opendir(base);
    if (!h) return;
    struct dirent *u;
    while ((u = readdir(h))) {
        if (u->d_name[0] == '.') continue;
        char d[768];
        snprintf(d, sizeof d, "%s/%s/trophy2/nobackup/data", base, u->d_name);
        DIR *t = opendir(d);
        if (!t) continue;
        struct dirent *e;
        while ((e = readdir(t))) {
            if (strncmp(e->d_name, "NPWR", 4) != 0 || strlen(e->d_name) != 12) continue;
            jogo_t *j = jogo(e->d_name);
            if (j && !j->caminho[0])
                snprintf(j->caminho, sizeof j->caminho, "%s/%s/TRPTITLE.DAT", d, e->d_name);
        }
        closedir(t);
    }
    closedir(h);
}

/* ---------------- varredura: as listas de trofeus de TODOS os jogos da consola ----------------
 * /user/trophy2/nobackup/conf/<NPWR>/TROPHY.UCP existe para cada jogo PS5 instalado ou ja jogado, mesmo sem
 * progresso. Enviar o catalogo poe o jogo no site (e no perfil; o dono pode tira-lo de la e o site lembra-se).
 * Um por volta, para nao atrasar o resto. Os jogos PS4 (/user/trophy/conf) so tem o TROPHY.TRP cifrado: ficam de fora. */
static int VARRER = 1;

static void varredura_listar(void) {
    char d[512];
    snprintf(d, sizeof d, "%s/user/trophy2/nobackup/conf", plat_raiz());
    DIR *h = opendir(d);
    if (!h) return;
    struct dirent *e;
    while ((e = readdir(h)))
        if (!strncmp(e->d_name, "NPWR", 4) && strlen(e->d_name) == 12) jogo(e->d_name);
    closedir(h);
}

/* envia o proximo catalogo por enviar; 0 quando ja nao ha nenhum */
static int varredura_passo(void) {
    for (int i = 0; i < NJOGOS; i++) {
        jogo_t *j = &JOGOS[i];
        if (j->catalogo || j->tentado) continue;
        j->tentado = 1;
        enviar_catalogo(j);
        return 1;
    }
    return 0;
}

/* ---------------- icone "Conquistas" no ecra inicial ----------------
 * O icone (CONQ00001, instalado por app-ps5/instalar_icone.c) e uma app "vazia". Quando aparece em primeiro
 * plano, o vigia pede ao websrv que a substitua pela app Conquistas (o websrv fecha a app aberta e
 * arranca o eboot.elf em primeiro plano). Assim nao e preciso abrir o browser. */
#define ICONE_APP "CONQ00001"
#ifdef PS5
/* o ps5debug nao ve esta app como "primeiro plano": pergunta-se ao sistema pelo title id */
int sceSystemServiceGetAppId(const char *titleid);
int sceSystemServiceKillApp(int appid, int, int, int);
static int icone_aberto(void) {
    int id = sceSystemServiceGetAppId(ICONE_APP);
    return id > 0 ? id : 0;
}
#else
static int icone_aberto(void) { return 0; }
static int sceSystemServiceKillApp(int a, int b, int c, int d) { return 0; }
#endif

#ifdef PS5
#include "hbldr/hbldr.h"
#include <signal.h>
#endif
#define APP_ELF "/data/homebrew/Conquistas/eboot.elf"

/* plano B: pedir ao websrv (corre dentro do "Homebrew Launcher", FAKE00000) */
static void abrir_app_websrv(int appid);

static void abrir_app(int appid) {
#ifdef PS5
    /* a app que o proprio vigia lancou dentro do icone: nao e para mexer */
    static pid_t nosso = -1;
    if (nosso > 0 && kill(nosso, 0) == 0) return;
    static time_t ultimo;
    time_t agora = time(NULL);
    if (agora - ultimo < 8) return;
    ultimo = agora;
    /* fecha o ecra vazio do icone e lanca-o outra vez, ja com a app Conquistas la dentro */
    nosso = hbldr_lancar(ICONE_APP, appid, "/data/conquistas", APP_ELF);
    registar("icone Conquistas aberto (appid %x) -> app %s (pid %d) [fechar %d ms, lancar %d ms, trocar %d ms]", appid,
             nosso > 0 ? "lancada no icone" : "FALHOU", nosso, hbldr_ms_fechar, hbldr_ms_lancar, hbldr_ms_trocar);
    if (nosso <= 0) abrir_app_websrv(0);
#else
    abrir_app_websrv(appid);
#endif
}

static void abrir_app_websrv(int appid) {
    if (appid > 0) {
        int k = sceSystemServiceKillApp(appid, -1, 0, 0);
        registar("icone Conquistas aberto (appid %x) -> fechado: %x", appid, k);
        sleep(1);
    }
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return;
    struct timeval to = {5, 0};
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &to, sizeof to);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(8080);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int ok = 0;
    if (connect(s, (struct sockaddr *)&a, sizeof a) == 0) {
        const char *p = "GET /hbldr?path=/data/homebrew/Conquistas/eboot.elf&cwd=/data/conquistas HTTP/1.0\r\n"
                        "Host: 127.0.0.1\r\n\r\n";
        if (send(s, p, strlen(p), 0) == (ssize_t)strlen(p)) {
            char r[64] = {0};
            ok = recv(s, r, sizeof r - 1, 0) > 0 && strstr(r, " 200") != NULL;
        }
    }
    close(s);
    registar("app Conquistas -> %s", ok ? "lancada" : "websrv nao respondeu");
    if (!ok) plat_notificar("TrophiesHQ: o websrv nao esta a correr");
}

/* ---------------- PS3 no PS5SX3 (port do RPCS3) ----------------
 * O PS5SX3 grava como o RPCS3 do PC:
 *   <base>/logs/RPCS3.log                          "SYS: Title:", "SYS: Serial:", "commId = { data='NPWR01199'... num=0"
 *   <base>/dev_hdd0/home/<u>/trophy/<NPWR>/          TROPUSR.DAT (progresso), TROPCONF.SFM (catalogo), ICON0.PNG, TROPnnn.PNG
 * O servidor ja conhece estes formatos (os mesmos do vigia do PC): aqui so se le e envia. */
#define PS5SX3_APP "PPSA99303"
#define PS3_MAX 256
#define PS3_FOLGA 15 /* s: um trofeu gravado mesmo ao fechar o jogo ainda conta */

typedef struct {
    char npwr[13];
    char pasta[400];
    time_t mtime;
    off_t tam;
    int catalogo;
} ps3_jogo_t;
static ps3_jogo_t PS3[PS3_MAX];
static int NPS3;

/* estado tirado do log */
static struct {
    off_t pos;
    ino_t ino;
    char resto[2048];
    char serial[16], titulo[200];
    char npwr[MAX_NPWR_JOGO][13];
    int n;
} PL;
/* ultimo jogo PS3 visto aberto (para a folga) */
static char PS3_SERIAL[16], PS3_NPWR[MAX_NPWR_JOGO][13];
static int PS3_N;
static time_t PS3_ATE;

static const char *ps3_base(void) {
    static char b[256];
    snprintf(b, sizeof b, "%s/data/homebrew/" PS5SX3_APP "/rpcs3", plat_raiz());
    return b;
}

static void ps3_limpar_jogo(void) { PL.serial[0] = PL.titulo[0] = 0; PL.n = 0; }

static void ps3_linha(const char *l) {
    const char *p;
    if (strstr(l, "SYS: Stopping emulator") || strstr(l, "SYS: Booting ")) { ps3_limpar_jogo(); return; }
    if ((p = strstr(l, "SYS: Title: "))) {
        snprintf(PL.titulo, sizeof PL.titulo, "%s", p + 12);
        PL.titulo[strcspn(PL.titulo, "\r\n")] = 0;
        return;
    }
    if ((p = strstr(l, "SYS: Serial: "))) {
        p += 13;
        int ok = strlen(p) >= 9;
        for (int i = 0; ok && i < 9; i++) ok = i < 4 ? (p[i] >= 'A' && p[i] <= 'Z') : (p[i] >= '0' && p[i] <= '9');
        if (ok) { memcpy(PL.serial, p, 9); PL.serial[9] = 0; }
        return;
    }
    if ((p = strstr(l, "commId = { data='NPWR"))) {
        p += 17; /* NPWRxxxxx */
        const char *num = strstr(p, "num=");
        int ok = strlen(p) >= 9;
        for (int i = 4; ok && i < 9; i++) ok = p[i] >= '0' && p[i] <= '9';
        if (!ok || !num) return;
        char n[13];
        snprintf(n, sizeof n, "%.9s_%02d", p, atoi(num + 4) % 100);
        for (int i = 0; i < PL.n; i++) if (!strcmp(PL.npwr[i], n)) return;
        if (PL.n < MAX_NPWR_JOGO) snprintf(PL.npwr[PL.n++], 13, "%s", n);
    }
}

/* le o que o PS5SX3 escreveu no log desde a ultima volta */
static void ps3_ler_log(void) {
    char c[400];
    snprintf(c, sizeof c, "%s/logs/RPCS3.log", ps3_base());
    struct stat st;
    if (stat(c, &st) != 0) { ps3_limpar_jogo(); return; }
    if (st.st_ino != PL.ino || st.st_size < PL.pos) { /* log novo (o emulador voltou a arrancar) */
        PL.ino = st.st_ino;
        PL.pos = 0;
        PL.resto[0] = 0;
        ps3_limpar_jogo();
    }
    if (st.st_size == PL.pos) return;
    FILE *f = fopen(c, "rb");
    if (!f) return;
    fseeko(f, PL.pos, SEEK_SET);
    static char buf[64 * 1024], linha[sizeof PL.resto + sizeof buf];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf - 1, f)) > 0) {
        buf[n] = 0;
        PL.pos += (off_t)n;
        char *ini = buf;
        for (char *nl; (nl = memchr(ini, '\n', (size_t)(buf + n - ini)));) {
            *nl = 0;
            if (PL.resto[0]) {
                snprintf(linha, sizeof linha, "%s%s", PL.resto, ini);
                PL.resto[0] = 0;
                ps3_linha(linha);
            } else ps3_linha(ini);
            ini = nl + 1;
        }
        /* bocado de linha sem \n: guarda para a proxima (linhas enormes sao cortadas, nao interessam) */
        size_t falta = (size_t)(buf + n - ini), ja = strlen(PL.resto);
        if (falta && ja + falta < sizeof PL.resto) { memcpy(PL.resto + ja, ini, falta); PL.resto[ja + falta] = 0; }
    }
    fclose(f);
}

static void ps3_procurar(void) {
    char home[400];
    snprintf(home, sizeof home, "%s/dev_hdd0/home", ps3_base());
    DIR *h = opendir(home);
    if (!h) return;
    struct dirent *u;
    while ((u = readdir(h))) {
        if (u->d_name[0] == '.') continue;
        char t[600];
        snprintf(t, sizeof t, "%s/%s/trophy", home, u->d_name);
        DIR *d = opendir(t);
        if (!d) continue;
        struct dirent *e;
        while ((e = readdir(d))) {
            if (strncmp(e->d_name, "NPWR", 4) || strlen(e->d_name) != 12) continue;
            int existe = 0;
            for (int i = 0; i < NPS3 && !existe; i++) existe = !strcmp(PS3[i].npwr, e->d_name);
            if (existe || NPS3 == PS3_MAX) continue;
            ps3_jogo_t *j = &PS3[NPS3++];
            memset(j, 0, sizeof *j);
            snprintf(j->npwr, sizeof j->npwr, "%s", e->d_name);
            snprintf(j->pasta, sizeof j->pasta, "%s/%s", t, e->d_name);
        }
        closedir(d);
    }
    closedir(h);
}

/* pacote (o mesmo formato do da PS5): TROPCONF.SFM + indice.txt com as imagens como o site as conhece */
static void pacote_add(unsigned char **p, size_t *n, size_t *cap, const char *nome, const void *d, size_t tam) {
    size_t precisa = *n + strlen(nome) + 1 + 4 + tam;
    if (precisa > *cap) {
        *cap = precisa * 2;
        *p = realloc(*p, *cap);
    }
    size_t k = strlen(nome) + 1;
    memcpy(*p + *n, nome, k);
    *n += k;
    (*p)[(*n)++] = (unsigned char)(tam >> 24);
    (*p)[(*n)++] = (unsigned char)(tam >> 16);
    (*p)[(*n)++] = (unsigned char)(tam >> 8);
    (*p)[(*n)++] = (unsigned char)tam;
    memcpy(*p + *n, d, tam);
    *n += tam;
}

/* nome no site (icon0.png / trop0011.png) -> ficheiro do RPCS3 (ICON0.PNG / TROP011.PNG) */
static int ps3_ficheiro_imagem(const ps3_jogo_t *j, const char *nome, char *out, size_t max) {
    int k;
    if (!strcmp(nome, "icon0.png")) { snprintf(out, max, "%s/ICON0.PNG", j->pasta); return 1; }
    if (sscanf(nome, "trop%4d.png", &k) == 1 && k >= 0 && k < 1000) { snprintf(out, max, "%s/TROP%03d.PNG", j->pasta, k); return 1; }
    return 0;
}

static void ps3_catalogo(ps3_jogo_t *j) {
    char c[600];
    size_t ns;
    snprintf(c, sizeof c, "%s/TROPCONF.SFM", j->pasta);
    unsigned char *sfm = ler_ficheiro(c, 1 << 20, &ns);
    if (!sfm) return;
    char indice[16 * 1024] = "";
    DIR *d = opendir(j->pasta);
    struct dirent *e;
    while (d && (e = readdir(d))) {
        int k;
        char l[24] = "";
        if (!strcasecmp(e->d_name, "ICON0.PNG")) snprintf(l, sizeof l, "icon0.png\n");
        else if (strlen(e->d_name) == 11 && sscanf(e->d_name, "TROP%3d.PNG", &k) == 1) snprintf(l, sizeof l, "trop%04d.png\n", k);
        if (l[0] && strlen(indice) + strlen(l) < sizeof indice) strcat(indice, l);
    }
    if (d) closedir(d);
    unsigned char *p = NULL;
    size_t n = 0, cap = 0;
    pacote_add(&p, &n, &cap, "TROPCONF.SFM", sfm, ns);
    pacote_add(&p, &n, &cap, "indice.txt", indice, strlen(indice));
    free(sfm);
    char cam[128];
    snprintf(cam, sizeof cam, "/api/vigia/catalogo?npwr=%s", j->npwr);
    int r = http_post(API, CHAVE, cam, "application/octet-stream", p, n, RESP, sizeof RESP);
    free(p);
    registar("PS3 catalogo %s -> %d %.200s", j->npwr, r, RESP);
    if (r != 200) return;
    j->catalogo = 1;

    static char faltam[8 * 1024];
    const char *f = strstr(RESP, "\"faltam\":[");
    if (!f) return;
    snprintf(faltam, sizeof faltam, "%s", f + 10);
    char *fim = strchr(faltam, ']');
    if (fim) *fim = 0;
    int enviadas = 0, falhas = 0;
    char r2[256];
    for (char *q = faltam; (q = strchr(q, '"'));) {
        char *x = strchr(++q, '"');
        if (!x) break;
        *x = 0;
        size_t tam;
        unsigned char *png = ps3_ficheiro_imagem(j, q, c, sizeof c) ? ler_ficheiro(c, 2 << 20, &tam) : NULL;
        if (png) {
            snprintf(cam, sizeof cam, "/api/vigia/imagem?npwr=%s&nome=%.40s", j->npwr, q);
            if (http_post(API, CHAVE, cam, "image/png", png, tam, r2, sizeof r2) == 200) enviadas++;
            else falhas++;
            free(png);
        } else falhas++;
        q = x + 1;
    }
    if (enviadas || falhas) registar("PS3 imagens %s: %d enviadas, %d falharam", j->npwr, enviadas, falhas);
}

static int ps3_progresso(ps3_jogo_t *j, const char *serial, char npwr[][13], int n) {
    char c[600];
    size_t tam;
    snprintf(c, sizeof c, "%s/TROPUSR.DAT", j->pasta);
    unsigned char *dat = ler_ficheiro(c, 1 << 20, &tam);
    if (!dat) return -1;
    char cam[512], lista[MAX_NPWR_JOGO * 13 + 1] = "";
    for (int i = 0; i < n; i++) {
        if (i) strcat(lista, ",");
        strcat(lista, npwr[i]);
    }
    snprintf(cam, sizeof cam, "/api/vigia/progresso?npwr=%s&jogo=%s&npwr_jogo=%s&hora=%lld", j->npwr, serial, lista, (long long)time(NULL));
    int r = http_post(API, CHAVE, cam, "application/octet-stream", dat, tam, RESP, sizeof RESP);
    free(dat);
    registar("PS3 progresso %s (jogo aberto: %s) -> %d %.300s", j->npwr, serial[0] ? serial : "nenhum", r, RESP);
    if (r == 200) notificar_verificados(RESP);
    return r;
}

/* Uma volta: devolve 1 (e o jogo PS3) se o PS5SX3 esta em primeiro plano com um jogo aberto.
 * aberto = o PS5SX3 esta em primeiro plano; sabe = o vigia sabe o que esta em primeiro plano (pp.ok). */
static int ps3_volta(int aberto, int sabe, char *serial, size_t ms, char *titulo, size_t mt, char npwr[][13], int *n) {
    ps3_ler_log();
    time_t agora = time(NULL);
    int jogo = aberto && PL.serial[0];
    if (jogo) {
        snprintf(PS3_SERIAL, sizeof PS3_SERIAL, "%s", PL.serial);
        memcpy(PS3_NPWR, PL.npwr, sizeof PS3_NPWR);
        PS3_N = PL.n;
        PS3_ATE = agora + PS3_FOLGA;
    }
    /* para os trofeus: o jogo aberto agora, ou o que acabou de fechar (folga) */
    int com_folga = jogo || agora < PS3_ATE;

    if (sabe) {
        ps3_procurar();
        for (int i = 0; i < NPS3; i++) {
            ps3_jogo_t *j = &PS3[i];
            char c[600];
            struct stat st;
            snprintf(c, sizeof c, "%s/TROPUSR.DAT", j->pasta);
            if (stat(c, &st) != 0 || (st.st_mtime == j->mtime && st.st_size == j->tam)) continue;
            if (agora - st.st_mtime < 1) continue; /* pode estar a meio de ser escrito */
            if (!j->catalogo) ps3_catalogo(j);
            if (!j->catalogo) continue;
            if (ps3_progresso(j, com_folga ? PS3_SERIAL : "", PS3_NPWR, com_folga ? PS3_N : 0) == 200) {
                j->mtime = st.st_mtime;
                j->tam = st.st_size;
            }
        }
        /* catalogo logo ao abrir o jogo, como nos jogos da PS5 */
        for (int k = 0; jogo && k < PL.n; k++)
            for (int i = 0; i < NPS3; i++)
                if (!strcmp(PS3[i].npwr, PL.npwr[k]) && !PS3[i].catalogo) ps3_catalogo(&PS3[i]);
    }
    if (!jogo) return 0;
    snprintf(serial, ms, "%s", PL.serial);
    snprintf(titulo, mt, "%s", PL.titulo[0] ? PL.titulo : PL.serial);
    memcpy(npwr, PL.npwr, sizeof PL.npwr);
    *n = PL.n;
    return 1;
}

/* Espera entre voltas: de meio em meio segundo ve se abriram o icone Conquistas e se alguem pediu
 * "sair" na porta 9030; de tempos a tempos procura atualizacoes. Devolve 1 se o vigia deve terminar. */
static int entre_voltas(int guarda, int configurado, time_t *proxima) {
    for (int k = 0; k < INTERVALO * 2; k++) {
        usleep(500000);
        int id = icone_aberto();
        if (id) abrir_app(id);
        int c = accept(guarda, NULL, NULL);
        if (c >= 0) {
            char p[16] = {0};
            struct timeval to = {1, 0};
            setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &to, sizeof to);
            recv(c, p, sizeof p - 1, 0);
            /* a app pergunta "estado" (responde a versao) e pode pedir "atualizar" ja (menu da app) */
            int ja = 0;
            if (!strncmp(p, "estado", 6) || !strncmp(p, "atualizar", 9)) {
                char r[32];
                int n = snprintf(r, sizeof r, "v%d %s\n", VIGIA_VERSAO, configurado ? "ok" : "sem-config");
                send(c, r, (size_t)n, 0);
                ja = p[0] == 'a' && configurado;
            }
            close(c);
            if (!strncmp(p, "sair", 4)) {
                registar("pediram para sair (instalador): a terminar");
                close(guarda);
                return 1;
            }
            if (ja) {
                registar("a app pediu para procurar atualizacoes agora");
                *proxima = 0;
                break;
            }
        }
    }
    if (configurado && time(NULL) >= *proxima) {
        *proxima = time(NULL) + ATUALIZAR_CADA;
        if (atualizar(API, registar)) {
            /* o vigia novo ja esta no disco (e verificado): liberta a PORTA_VIGIA e lanca-o pelo carregador */
            char c[512];
            snprintf(c, sizeof c, "%s%s", plat_raiz(), CAMINHO_VIGIA);
            close(guarda);
            int r = enviar_payload(c);
            registar("a relancar o vigia novo -> %d", r);
            plat_notificar("TrophiesHQ: vigia atualizado");
            return 1;
        }
    }
    return 0;
}

/* ---------------- jogos PS4 ----------------
 * A lista de trofeus (TROPHY.TRP) tem os NOMES cifrados, mas os ICONES e o TOTAL estao em claro.
 * Mandamos so isso como catalogo. Os nomes/descricoes/tipo de cada trofeu vem das NOTIFICACOES da consola
 * (/system_data/priv/mms/notification2.db), que o servidor nao pode verificar -> ficam "historico".
 * Um jogo PS4 so aparece quando o dono ganha la um trofeu (a notificacao traz o nome do jogo). */

/* nome do icone no TRP (ICON0.PNG / TROPnnn.PNG) -> nome no site (icon0.png / trop00nn.png) */
static const char *ps4_nome_site(const char *trpnome, char *out, size_t m) {
    if (!strcasecmp(trpnome, "ICON0.PNG")) { snprintf(out, m, "icon0.png"); return out; }
    int k = trp_num_icone(trpnome);
    if (k >= 0) { snprintf(out, m, "trop%04d.png", k); return out; }
    return NULL;
}

typedef struct {
    trp_t *t;
    char indice[20 * 1024];
    int total;
    unsigned char *conf; size_t conf_n; /* TROPCONF.ESFM: estrutura */
    unsigned char *trop; size_t trop_n; /* TROP.ESFM: nomes (lingua por omissao) */
} ps4_cat_ctx;
static int ps4_cb_indice(const trp_entrada_t *e, void *v) {
    ps4_cat_ctx *c = v;
    char nome[24];
    if (ps4_nome_site(e->nome, nome, sizeof nome)) {
        if (strlen(c->indice) + strlen(nome) + 2 < sizeof c->indice) { strcat(c->indice, nome); strcat(c->indice, "\n"); }
        int k = trp_num_icone(e->nome);
        if (k >= 0 && k + 1 > c->total) c->total = k + 1;
    }
    /* os .ESFM tem os nomes/descricoes (cifrados); o servidor decifra-os se tiver a chave */
    if (!c->conf && !strcasecmp(e->nome, "TROPCONF.ESFM")) c->conf = trp_ler(c->t, e, &c->conf_n);
    if (!c->trop && !strcasecmp(e->nome, "TROP.ESFM")) c->trop = trp_ler(c->t, e, &c->trop_n);
    return 0;
}

typedef struct { trp_t *t; const char *faltam; const char *npwr; int env, falh; } ps4_img_ctx;
static int ps4_cb_enviar_img(const trp_entrada_t *e, void *v) {
    ps4_img_ctx *c = v;
    char nome[24], q[32], caminho[160], r2[256];
    if (!ps4_nome_site(e->nome, nome, sizeof nome)) return 0;
    snprintf(q, sizeof q, "\"%s\"", nome);
    if (!strstr(c->faltam, q)) return 0;
    size_t tam;
    unsigned char *png = trp_ler(c->t, e, &tam);
    if (!png) { c->falh++; return 0; }
    snprintf(caminho, sizeof caminho, "/api/vigia/imagem?npwr=%s&nome=%s", c->npwr, nome);
    if (http_post(API, CHAVE, caminho, "image/png", png, tam, r2, sizeof r2) == 200) c->env++;
    else c->falh++;
    free(png);
    return 0;
}

/* envia o catalogo (icones + total) de um jogo PS4.
 *   0 = nao e PS4 (sem TROPHY.TRP ou sem trofeus) -> nao vale a pena tentar outra vez
 *  -1 = e PS4 mas o envio falhou (site em baixo) -> tentar na proxima volta
 *   1 = enviado */
static int ps4_catalogo(const char *npwr, const char *titulo) {
    char cam[600];
    snprintf(cam, sizeof cam, "%s/user/trophy/conf/%s/TROPHY.TRP", plat_raiz(), npwr);
    trp_t t;
    if (trp_abrir(cam, &t)) return 0;
    static ps4_cat_ctx cx;
    cx.t = &t;
    cx.indice[0] = 0;
    cx.total = 0;
    cx.conf = NULL; cx.conf_n = 0;
    cx.trop = NULL; cx.trop_n = 0;
    trp_percorrer(&t, ps4_cb_indice, &cx);
    if (cx.total < 1) { free(cx.conf); free(cx.trop); trp_fechar(&t); return 0; }
    char marca[300];
    int ml = snprintf(marca, sizeof marca, "%d\n%s\n", cx.total, titulo ? titulo : "");
    unsigned char *p = NULL;
    size_t n = 0, cap = 0;
    pacote_add(&p, &n, &cap, "PS4", marca, (size_t)ml);
    pacote_add(&p, &n, &cap, "indice.txt", cx.indice, strlen(cx.indice));
    if (cx.conf && cx.conf_n) pacote_add(&p, &n, &cap, "TROPCONF.ESFM", cx.conf, cx.conf_n);
    if (cx.trop && cx.trop_n) pacote_add(&p, &n, &cap, "TROP.ESFM", cx.trop, cx.trop_n);
    free(cx.conf); free(cx.trop);
    char caminho[128];
    snprintf(caminho, sizeof caminho, "/api/vigia/catalogo?npwr=%s", npwr);
    int c = http_post(API, CHAVE, caminho, "application/octet-stream", p, n, RESP, sizeof RESP);
    free(p);
    registar("PS4 catalogo %s (%d trofeus) -> %d %.150s", npwr, cx.total, c, RESP);
    if (c != 200) { trp_fechar(&t); return -1; }
    static char faltam[8 * 1024];
    const char *f = strstr(RESP, "\"faltam\":[");
    if (f) {
        snprintf(faltam, sizeof faltam, "%s", f + 10);
        char *fim = strchr(faltam, ']');
        if (fim) *fim = 0;
        ps4_img_ctx ic = { &t, faltam, npwr, 0, 0 };
        trp_percorrer(&t, ps4_cb_enviar_img, &ic);
        if (ic.env || ic.falh) registar("PS4 imagens %s: %d enviadas, %d falharam", npwr, ic.env, ic.falh);
    }
    trp_fechar(&t);
    return 1;
}

/* trofeus PS4 ja enviados nesta execucao (nao reenvia a cada volta) e catalogos ja mandados */
#define PS4_SEEN_MAX 1024
static char PS4_SEEN[PS4_SEEN_MAX][20];
static int PS4_NSEEN;
static char PS4_CATS[128][13];
static int PS4_NCATS;
static int ps4_cat_feito(const char *npwr) { for (int i = 0; i < PS4_NCATS; i++) if (!strcmp(PS4_CATS[i], npwr)) return 1; return 0; }
static int ps4_visto(const char *k) { for (int i = 0; i < PS4_NSEEN; i++) if (!strcmp(PS4_SEEN[i], k)) return 1; return 0; }
static void ps4_marca(const char *k) { if (PS4_NSEEN < PS4_SEEN_MAX) snprintf(PS4_SEEN[PS4_NSEEN++], 20, "%s", k); }

static void ps4_cb_notif(const notif_trofeu_t *t, void *v) {
    char k[24];
    snprintf(k, sizeof k, "%s:%d", t->npwr, t->trofeu);
    if (ps4_visto(k)) return;
    /* so PS4: tem de ter TROPHY.TRP em /user/trophy/conf. O catalogo confirma-o; se nao for PS4 (ex. ASTRO,
     * que e PS5 e e tratado pelos ficheiros), marca como visto e ignora. */
    if (!ps4_cat_feito(t->npwr)) {
        int r = ps4_catalogo(t->npwr, t->jogo);
        if (r == 0) { ps4_marca(k); return; }  /* nao e PS4 (ex. ASTRO, que e PS5): ignora e nao insiste */
        if (r < 0) return;                      /* e PS4 mas o site falhou: tenta na proxima volta */
        if (PS4_NCATS < 128) snprintf(PS4_CATS[PS4_NCATS++], 13, "%s", t->npwr);
    }
    char jg[256], nm[256], ds[520], corpo[1600];
    char g[2] = { t->grau, 0 };
    json_escapar(t->jogo, jg, sizeof jg);
    json_escapar(t->nome, nm, sizeof nm);
    json_escapar(t->descricao, ds, sizeof ds);
    int n = snprintf(corpo, sizeof corpo,
        "{\"npwr\":\"%s\",\"trofeu\":%d,\"nome\":\"%s\",\"descricao\":\"%s\",\"grau\":\"%s\",\"quando\":\"%s\",\"jogo\":\"%s\"}",
        t->npwr, t->trofeu, nm, ds, g, t->quando, jg);
    int c = http_post(API, CHAVE, "/api/vigia/ps4trofeu", "application/json", corpo, (size_t)n, RESP, sizeof RESP);
    registar("PS4 trofeu %s #%d (%s) -> %d", t->npwr, t->trofeu, t->nome, c);
    if (c == 200) ps4_marca(k);
}

static void ps4_notificacoes(void) {
    char cam[512];
    snprintf(cam, sizeof cam, "%s/system_data/priv/mms/notification2.db", plat_raiz());
    notif_ler(cam, ps4_cb_notif, NULL);
}

int main(void) {    setvbuf(stdout, NULL, _IOLBF, 0);
    char c[512];
    snprintf(c, sizeof c, "%s/data/conquistas", plat_raiz());
    mkdir(c, 0777);
    /* so um vigia de cada vez: fica com a porta local PORTA_VIGIA (o arranque-conquistas ve por ela se ja corre) */
    int guarda = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in ga;
    memset(&ga, 0, sizeof ga);
    ga.sin_family = AF_INET;
    ga.sin_port = htons(PORTA_VIGIA);
    ga.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    /* SO_REUSEADDR: depois de uma atualizacao pedida pela app, a ligacao dela a 9030 fica uns segundos em TIME_WAIT
     * e o bind falhava (o vigia novo saia a pensar que ja havia outro). Com um vigia a escutar, o bind continua a falhar.
     * Tenta durante uns segundos: o vigia antigo pode ainda estar a sair. */
    int um = 1, preso = 1;
    for (int t = 0; guarda >= 0 && t < 10; t++) {
        setsockopt(guarda, SOL_SOCKET, SO_REUSEADDR, &um, sizeof um);
        if (!bind(guarda, (struct sockaddr *)&ga, sizeof ga) && !listen(guarda, 4)) { preso = 0; break; }
        close(guarda);
        sleep(1);
        guarda = socket(AF_INET, SOCK_STREAM, 0);
    }
    if (preso) {
        printf("ja ha um vigia a correr - a sair\n");
        if (guarda >= 0) close(guarda);
        return 0;
    }
    /* o instalador pede "sair" por esta porta para trocar o vigia por uma versao nova */
    fcntl(guarda, F_SETFL, fcntl(guarda, F_GETFL) | O_NONBLOCK);
    guardar_versao("vigia", VIGIA_VERSAO);
    time_t proxima_atualizacao = time(NULL) + 60;
    /* sem configuracao o vigia continua: abre a app pelo icone (e la que se liga a conta) e espera pelo config.ini */
    int configurado = ler_config();
    time_t cfg_mtime = 0;
    char cfg[512];
    snprintf(cfg, sizeof cfg, "%s/data/conquistas/config.ini", plat_raiz());
    struct stat cst;
    int cfg_existe = stat(cfg, &cst) == 0;
    if (cfg_existe) cfg_mtime = cst.st_mtime;
    registar("vigia %s a arrancar -> %s", VERSAO, configurado ? API : "(sem conta: abre a app TrophiesHQ para ligar)");
    plat_notificar(configurado ? "TrophiesHQ: vigia ativo" : "TrophiesHQ: abre a app para ligar a tua conta");

    char ultimo_jogo[16] = "-", titulo[256] = "";
    char npwr_pp[MAX_NPWR_JOGO][13];
    int n_pp = 0;

    for (;;) {
        /* a app escreveu um config.ini novo (outra conta ou outro site), ou ele foi apagado: passa a usa-lo ja.
         * Apagado conta como mudanca (sem isto o vigia ficava com a conta e o site antigos em memoria). */
        int existe_agora = stat(cfg, &cst) == 0;
        if (existe_agora ? (!cfg_existe || cst.st_mtime != cfg_mtime) : cfg_existe) {
            cfg_existe = existe_agora;
            cfg_mtime = existe_agora ? cst.st_mtime : 0;
            configurado = ler_config(); /* sem ficheiro: 0, e API/CHAVE ficam vazias */
            for (int i = 0; i < NJOGOS; i++) /* a conta nova recebe o estado atual de tudo, e a lista de jogos */
                JOGOS[i].mtime = 0, JOGOS[i].catalogo = JOGOS[i].tentado = 0;
            VARRER = 1;
            PS4_NSEEN = PS4_NCATS = 0; /* a conta nova recebe outra vez os trofeus PS4 das notificacoes */
            ultimo_jogo[0] = '-';
            ultimo_jogo[1] = 0;
            if (!existe_agora) {
                registar("config.ini apagado: sem conta (abre a app TrophiesHQ para ligar)");
                plat_notificar("TrophiesHQ: abre a app para ligar a tua conta");
            } else {
                registar("config.ini mudou -> %s", configurado ? API : "incompleto");
                if (configurado) plat_notificar("TrophiesHQ: vigia ligado a conta");
            }
        }
        if (!configurado) {
            if (entre_voltas(guarda, 0, &proxima_atualizacao)) return 0;
            continue;
        }
        primeiro_plano_t pp = plat_primeiro_plano();
        if (strcmp(pp.titleid, ultimo_jogo) != 0) {
            snprintf(ultimo_jogo, sizeof ultimo_jogo, "%s", pp.titleid);
            n_pp = pp.titleid[0] ? npwr_do_jogo(pp.titleid, npwr_pp, MAX_NPWR_JOGO) : 0;
            titulo[0] = 0;
            if (pp.titleid[0]) titulo_do_jogo(pp.titleid, titulo, sizeof titulo);
            registar("primeiro plano: %s (%s) %d NPWR", pp.titleid[0] ? pp.titleid : "nenhum", titulo, n_pp);
            char livre[900];
            if (pp.titleid[0] && modo_livre(pp.titleid, livre, sizeof livre)) {
                registar("modo livre em %s: %s", pp.titleid, livre);
                plat_notificar("TrophiesHQ: modo livre (cheats ou patches do etaHEN ligados). Os troféus deste jogo não contam.");
            }
            /* catalogo logo ao abrir, para se poder dar nomes antes do 1.o trofeu */
            for (int i = 0; i < n_pp; i++) {
                jogo_t *j = jogo(npwr_pp[i]);
                if (j && !j->catalogo) enviar_catalogo(j);
            }
        }
        /* PS3 no PS5SX3: le o log e os TROPUSR.DAT; com um jogo aberto, o site ve esse jogo (e nao o emulador) */
        char s3[16] = "", t3[200] = "", n3[MAX_NPWR_JOGO][13];
        int c3 = 0;
        int ps3 = ps3_volta(!strcmp(pp.titleid, PS5SX3_APP), pp.ok, s3, sizeof s3, t3, sizeof t3, n3, &c3);
        static char ps3_ultimo[16] = "";
        if (strcmp(s3, ps3_ultimo)) {
            snprintf(ps3_ultimo, sizeof ps3_ultimo, "%s", s3);
            if (s3[0]) registar("PS5SX3: a jogar %s (%s) %d NPWR", s3, t3, c3);
        }
        if (ps3) {
            primeiro_plano_t p3 = pp;
            snprintf(p3.titleid, sizeof p3.titleid, "%s", s3);
            enviar_estado(&p3, n3, c3, t3);
        } else enviar_estado(&pp, npwr_pp, n_pp, titulo);

        /* sem saber o jogo aberto, um trofeu novo seria rejeitado sem culpa: fica para a volta seguinte */
        if (pp.ok) {
            procurar_progresso();
            for (int i = 0; i < NJOGOS; i++) {
                jogo_t *j = &JOGOS[i];
                struct stat st;
                if (!j->caminho[0] || stat(j->caminho, &st) != 0 || st.st_mtime == j->mtime) continue;
                if (!j->catalogo) enviar_catalogo(j);
                if (enviar_progresso(j, &pp, npwr_pp, n_pp) == 200) j->mtime = st.st_mtime;
                /* se falhar (site em baixo) tenta outra vez na proxima volta */
            }
        }
        /* trofeus PS4 das notificacoes da consola (os jogos PS4 tem a lista cifrada) */
        ps4_notificacoes();
        /* todos os jogos da consola, um por volta (no arranque e quando a conta muda) */
        if (VARRER == 1) {
            varredura_listar();
            registar("varredura: %d jogos com lista de trofeus nesta consola", NJOGOS);
            VARRER = 2;
        }
        if (VARRER == 2 && !varredura_passo()) {
            registar("varredura: terminada");
            VARRER = 0;
        }
        /* entre voltas: de meio em meio segundo ve se abriram o icone Conquistas */
        if (entre_voltas(guarda, 1, &proxima_atualizacao)) return 0;
    }
}
