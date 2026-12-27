/*
 * instalar-conquistas.elf: instala (ou atualiza) tudo de uma vez. Envia-se UMA vez para a porta 9021.
 *
 *   /data/etaHEN/payloads/vigia-conquistas.elf        o vigia (trofeus -> site; atualiza-se sozinho, assinado)
 *   /data/etaHEN/payloads/arranque-conquistas.elf     lanca o vigia (e o ps5debug/websrv, se existirem) a cada arranque
 *        + arranque-conquistas.elf.auto_start         (o etaHEN arranca-o sozinho)
 *   /data/homebrew/Conquistas/eboot.elf + icon0.png   a app
 *   icone "TrophiesHQ" (CONQ00001) no ecra inicial      como o instalar_icone.c (ideia do websrv, GPLv3+)
 *   /data/conquistas/versoes.ini
 * Os ficheiros que ja existiam ficam com a extensao .anterior. Depois troca o vigia que estiver a correr pelo novo.
 * Registo em /data/conquistas/instalar.txt.
 */
#include "atualizar.h"
#include "versoes.h"
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

extern const unsigned char emb_vigia[], emb_vigia_fim[], emb_arranque[], emb_arranque_fim[];
extern const unsigned char emb_app[], emb_app_fim[], emb_icone[], emb_icone_fim[];

int sceAppInstUtilInitialize(void);
int sceAppInstUtilAppInstallTitleDir(const char *, const char *, void *);
int sceKernelSendNotificationRequest(int, void *, size_t, int);

static void registar(const char *fmt, ...) {
    char l[600];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(l, sizeof l, fmt, ap);
    va_end(ap);
    printf("[instalar] %s\n", l);
    FILE *f = fopen("/data/conquistas/instalar.txt", "a");
    if (!f) return;
    time_t t = time(NULL);
    char h[32];
    strftime(h, sizeof h, "%Y-%m-%d %H:%M:%S", gmtime(&t));
    fprintf(f, "%s UTC  %s\n", h, l);
    fclose(f);
}

/* usado pelo atualizar.c (enviar_payload nao precisa, mas o resto do vigia sim) */
void plat_notificar(const char *texto) {
    struct { char inutil[45]; char m[3075]; } p;
    memset(&p, 0, sizeof p);
    strncpy(p.m, texto, sizeof p.m - 1);
    sceKernelSendNotificationRequest(0, &p, sizeof p, 0);
}
const char *plat_raiz(void) { return ""; }

static int existe(const char *c) { struct stat st; return stat(c, &st) == 0; }

static int iguais(const char *c, const unsigned char *d, size_t n) {
    FILE *f = fopen(c, "rb");
    if (!f) return 0;
    static unsigned char b[65536];
    size_t pos = 0, k;
    int ok = 1;
    while (ok && (k = fread(b, 1, sizeof b, f)) > 0) {
        if (pos + k > n || memcmp(b, d + pos, k)) ok = 0;
        pos += k;
    }
    fclose(f);
    return ok && pos == n;
}

/* escreve com .novo + rename; guarda o antigo como .anterior. 0 = ok (ou ja estava igual) */
static int instalar_ficheiro(const char *destino, const unsigned char *d, const unsigned char *fim) {
    size_t n = (size_t)(fim - d);
    if (iguais(destino, d, n)) { registar("igual, mantido: %s", destino); return 0; }
    char novo[300], ant[300];
    snprintf(novo, sizeof novo, "%s.novo", destino);
    snprintf(ant, sizeof ant, "%s.anterior", destino);
    FILE *f = fopen(novo, "wb");
    if (!f) { registar("ERRO a criar %s (errno %d)", novo, errno); return -1; }
    int ok = fwrite(d, 1, n, f) == n;
    if (fclose(f)) ok = 0;
    if (!ok) { unlink(novo); registar("ERRO a escrever %s", novo); return -1; }
    if (existe(destino)) { unlink(ant); rename(destino, ant); }
    if (rename(novo, destino)) { registar("ERRO a trocar %s (errno %d)", destino, errno); return -1; }
    registar("instalado %s (%zu bytes)", destino, n);
    return 0;
}

static int tocar(const char *c) {
    if (existe(c)) return 0;
    FILE *f = fopen(c, "wb");
    if (!f) return -1;
    return fclose(f);
}

static int escrever_texto(const char *cam, const char *txt) {
    FILE *f = fopen(cam, "wb");
    if (!f) return -1;
    size_t n = strlen(txt);
    int r = fwrite(txt, 1, n, f) == n ? 0 : -1;
    if (fclose(f)) r = -1;
    return r;
}

static int copiar(const char *de, const char *para) {
    FILE *a = fopen(de, "rb");
    if (!a) return -1;
    FILE *b = fopen(para, "wb");
    if (!b) { fclose(a); return -2; }
    static char buf[65536];
    size_t n;
    int r = 0;
    while ((n = fread(buf, 1, sizeof buf, a)) > 0)
        if (fwrite(buf, 1, n, b) != n) { r = -3; break; }
    fclose(a);
    if (fclose(b)) r = -3;
    return r;
}

static const char PARAM_SISTEMA[] =
    "{\n  \"applicationCategoryType\": 0,\n  \"attribute\": 1,\n  \"attribute2\": 0,\n  \"attribute3\": 4,\n"
    "  \"titleId\": \"CONQ00001\",\n  \"contentId\": \"IV9999-CONQ00001_00-CONQUISTAS000000\",\n"
    "  \"localizedParameters\": {\n    \"defaultLanguage\": \"en-US\",\n    \"en-US\": { \"titleName\": \"TrophiesHQ\" }\n  }\n}\n";
static const char PARAM_UTILIZADOR[] =
    "{\n  \"titleId\": \"CONQ00001\",\n  \"localizedParameters\": {\n    \"defaultLanguage\": \"en-US\",\n"
    "    \"en-US\": { \"titleName\": \"TrophiesHQ\" }\n  }\n}\n";

/* 1 se o param.json ja tem o nome atual da app */
static int nome_atual(const char *param) {
    char t[2048];
    FILE *f = fopen(param, "rb");
    if (!f) return 0;
    size_t n = fread(t, 1, sizeof t - 1, f);
    fclose(f);
    t[n] = 0;
    return strstr(t, "\"titleName\": \"TrophiesHQ\"") != NULL;
}

#ifdef SEM_APPINSTUTIL
/* como as apps da RecompStore: "applicationDrmType": "free" (sem ele o icone aparece com cadeado) */
static const char PARAM_HOMEBREW[] =
    "{\n  \"ageLevel\": { \"default\": 0 },\n  \"applicationCategoryType\": 0,\n  \"applicationDrmType\": \"free\",\n"
    "  \"attribute\": 0,\n  \"attribute2\": 0,\n  \"attribute3\": 4,\n  \"conceptId\": \"99001\",\n"
    "  \"contentBadgeType\": 1,\n  \"contentId\": \"IV9999-CONQ00001_00-CONQUISTAS000000\",\n"
    "  \"contentVersion\": \"01.000.000\",\n  \"downloadDataSize\": 256,\n"
    "  \"localizedParameters\": {\n    \"defaultLanguage\": \"en-US\",\n    \"en-US\": { \"titleName\": \"TrophiesHQ\" }\n  },\n"
    "  \"masterVersion\": \"01.00\",\n  \"requiredSystemSoftwareVersion\": \"0x0000000000000000\",\n"
    "  \"sdkVersion\": \"0x0000000000000000\",\n  \"titleId\": \"CONQ00001\",\n  \"versionFileUri\": \"\"\n}\n";

/* 14.xx: o sistema ja nao tem sceAppInstUtilAppInstallTitleDir (o payload nem carrega se o importar).
 * O icone vai para /data/homebrew/CONQ00001 e o ShadowMount+ instala-o como as outras apps de la. */
static int instalar_icone(void) {
    const char *d = "/data/homebrew/CONQ00001";
    mkdir(d, 0777);
    mkdir("/data/homebrew/CONQ00001/sce_sys", 0777);
    struct stat st;
    if ((stat("/data/homebrew/CONQ00001/eboot.bin", &st) || st.st_size < 1000) &&
        copiar("/system_ex/app/NPXS40106/eboot.bin", "/data/homebrew/CONQ00001/eboot.bin")) {
        registar("ERRO: nao consegui copiar o eboot base do icone");
        return -1;
    }
    if (escrever_texto("/data/homebrew/CONQ00001/sce_sys/param.json", PARAM_HOMEBREW)) {
        registar("ERRO: nao consegui escrever o param.json do icone");
        return -1;
    }
    copiar("/data/homebrew/Conquistas/sce_sys/icon0.png", "/data/homebrew/CONQ00001/sce_sys/icon0.png");
    /* o ShadowMount+ so copia o param.json para /user/app na primeira instalacao:
     * se o icone ja estiver instalado, atualiza-se aqui (senao fica a ficha antiga e o cadeado) */
    if (existe("/user/app/CONQ00001/sce_sys")) {
        if (escrever_texto("/user/app/CONQ00001/sce_sys/param.json", PARAM_HOMEBREW))
            registar("aviso: nao consegui atualizar o param.json em /user/app");
        copiar("/data/homebrew/Conquistas/sce_sys/icon0.png", "/user/app/CONQ00001/sce_sys/icon0.png");
    }
    if (!existe("/data/shadowmount")) registar("aviso: sem ShadowMount+ - o icone so aparece com ele a correr");
    registar("icone em %s (o ShadowMount+ instala-o no ecra inicial)", d);
    return 0;
}
#else
/* icone no ecra inicial; se ja estiver instalado so atualiza a imagem (e o nome, se mudou) */
static int instalar_icone(void) {
    if (existe("/user/app/CONQ00001/sce_sys/param.json") && existe("/system_ex/app/CONQ00001/eboot.bin")) {
        copiar("/data/homebrew/Conquistas/sce_sys/icon0.png", "/user/app/CONQ00001/sce_sys/icon0.png");
        if (nome_atual("/user/app/CONQ00001/sce_sys/param.json") && nome_atual("/system_ex/app/CONQ00001/sce_sys/param.json")) {
            registar("icone ja instalado (imagem atualizada)");
            return 0;
        }
        registar("icone com o nome antigo: a reinstalar com o nome novo");
    }
    mkdir("/system_ex/app/CONQ00001", 0777);
    mkdir("/system_ex/app/CONQ00001/sce_sys", 0777);
    mkdir("/user/app/CONQ00001", 0777);
    mkdir("/user/app/CONQ00001/sce_sys", 0777);
    struct stat st;
    if ((stat("/system_ex/app/CONQ00001/eboot.bin", &st) || st.st_size < 1000) &&
        copiar("/system_ex/app/NPXS40106/eboot.bin", "/system_ex/app/CONQ00001/eboot.bin")) {
        registar("ERRO: nao consegui copiar o eboot base do icone");
        return -1;
    }
    if (escrever_texto("/system_ex/app/CONQ00001/sce_sys/param.json", PARAM_SISTEMA) ||
        escrever_texto("/user/app/CONQ00001/sce_sys/param.json", PARAM_UTILIZADOR)) {
        registar("ERRO: nao consegui escrever o param.json do icone");
        return -1;
    }
    copiar("/data/homebrew/Conquistas/sce_sys/icon0.png", "/user/app/CONQ00001/sce_sys/icon0.png");
    int r = sceAppInstUtilInitialize();
    if (!r) r = sceAppInstUtilAppInstallTitleDir("CONQ00001", "/user/app/", 0);
    registar(r ? "ERRO a instalar o icone (%x)" : "icone instalado no ecra inicial%.0x", r);
    return r ? -1 : 0;
}
#endif

static int porta_aberta(int porta) {
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return 0;
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons((unsigned short)porta);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int r = connect(s, (struct sockaddr *)&a, sizeof a) == 0;
    if (r) send(s, "sair\n", 5, 0); /* so a porta do vigia e perguntada aqui */
    close(s);
    return r;
}

/* 1 se a porta do vigia esta livre (nenhum vigia a correr). Tenta ocupa-la: ligar-se a ela nao serve,
 * porque com a fila de espera cheia o connect falha mesmo com o vigia vivo (visto a 12/12/2026). */
static int porta_livre_vigia(void) {
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return 0;
    int um = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &um, sizeof um);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(PORTA_VIGIA);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int livre = bind(s, (struct sockaddr *)&a, sizeof a) == 0;
    close(s);
    return livre;
}

/* para o vigia que estiver a correr e lanca o novo. 1 = vigia novo a correr */
static int trocar_vigia(void) {
    /* vigia 9 ou mais antigo: estava na 9030 (que no nexHEN e do proprio nexHEN: ai nao se pergunta) */
    if (!existe("/data/nexHEN") && porta_aberta(9030)) {
        registar("pedi a um vigia antigo (porta 9030) para sair");
        sleep(3);
    }
    if (!porta_livre_vigia()) {
        porta_aberta(PORTA_VIGIA); /* pede "sair" uma vez */
        registar("ha um vigia a correr: pedi para sair");
        for (int i = 0; i < 12 && !porta_livre_vigia(); i++) sleep(1);
        if (!porta_livre_vigia()) {
            registar("o vigia antigo nao saiu (versao sem esta opcao): fica o novo para o proximo arranque");
            return 0;
        }
    }
    int r = enviar_payload(CAMINHO_VIGIA);
    registar("vigia novo enviado para a 9021 -> %d", r);
    if (r) return 0;
    /* so conta como a correr quando o vigia novo ocupar a PORTA_VIGIA */
    for (int i = 0; i < 15; i++) {
        sleep(1);
        if (!porta_livre_vigia()) return 1;
    }
    registar("o vigia novo nao arrancou");
    return 0;
}

uint32_t kernel_get_fw_version(void);

/* nexHEN (PS5 com 14.xx): nao usa os .auto_start do etaHEN; arranca o que estiver em payloads.ini com
 * "?autoload". Poe la o arranque-conquistas (uma vez; o resto do ficheiro fica como estava). */
static void arranque_nexhen(void) {
    if (!existe("/data/nexHEN")) return;
    mkdir("/data/nexHEN/payloads", 0777);
    if (instalar_ficheiro("/data/nexHEN/payloads/arranque-conquistas.elf", emb_arranque, emb_arranque_fim)) {
        registar("ERRO a copiar o arranque para o nexHEN");
        return;
    }
    const char *ini = "/data/nexHEN/payloads.ini";
    char buf[8192] = {0};
    FILE *f = fopen(ini, "r");
    size_t n = f ? fread(buf, 1, sizeof buf - 1, f) : 0;
    if (f) fclose(f);
    buf[n] = 0;
    if (strstr(buf, "arranque-conquistas.elf")) { registar("nexHEN: o arranque ja esta no payloads.ini"); return; }
    f = fopen(ini, "a");
    if (!f) { registar("ERRO a abrir o payloads.ini do nexHEN"); return; }
    if (n && buf[n - 1] != '\n') fputc('\n', f);
    fputs("arranque-conquistas.elf?autoload\n", f);
    fclose(f);
    registar("nexHEN: arranque-conquistas.elf?autoload acrescentado ao payloads.ini");
}

int main(void) {
    plat_notificar("TrophiesHQ: a instalar...");
    mkdir("/data/conquistas", 0777);
    registar("instalador: vigia v%d, app v%d", VIGIA_VERSAO, APP_VERSAO);
    mkdir("/data/etaHEN", 0777);
    mkdir("/data/etaHEN/payloads", 0777);
    mkdir("/data/homebrew", 0777);
    mkdir("/data/homebrew/Conquistas", 0777);
    mkdir("/data/homebrew/Conquistas/sce_sys", 0777);

    int erros = 0;
    erros += instalar_ficheiro(CAMINHO_VIGIA, emb_vigia, emb_vigia_fim) != 0;
    erros += instalar_ficheiro("/data/etaHEN/payloads/arranque-conquistas.elf", emb_arranque, emb_arranque_fim) != 0;
    erros += instalar_ficheiro(CAMINHO_APP, emb_app, emb_app_fim) != 0;
    erros += instalar_ficheiro("/data/homebrew/Conquistas/sce_sys/icon0.png", emb_icone, emb_icone_fim) != 0;
    if (erros) {
        plat_notificar("TrophiesHQ: a instalacao falhou (ver /data/conquistas/instalar.txt)");
        return 1;
    }
    /* so o arranque-conquistas tem .auto_start; ele lanca o vigia (o .auto_start direto falhava as vezes) */
    if (tocar("/data/etaHEN/payloads/arranque-conquistas.elf.auto_start")) registar("ERRO a criar o .auto_start do arranque");
    if (existe("/data/etaHEN/payloads/vigia-conquistas.elf.auto_start"))
        rename("/data/etaHEN/payloads/vigia-conquistas.elf.auto_start", "/data/etaHEN/payloads/vigia-conquistas.elf.auto_start.desligado");
    arranque_nexhen();
    guardar_versao("app", APP_VERSAO);

    int icone = instalar_icone();
    int novo = trocar_vigia();
    /* no 14.xx o vigia sabe o jogo aberto pelas funcoes do sistema (plataforma.c) */
    if ((unsigned)kernel_get_fw_version() < 0x14000000u && !existe("/data/etaHEN/payloads/ps5debug-NG.elf"))
        registar("aviso: sem ps5debug-NG.elf em /data/etaHEN/payloads (o vigia precisa dele para saber o jogo aberto)");

    const char *fim = !novo ? "TrophiesHQ instalado. Reinicia a PS5 para acabar."
                    : existe("/data/conquistas/config.ini") ? "TrophiesHQ instalado e a funcionar."
                    : "TrophiesHQ instalado. Abre o icone TrophiesHQ para ligar a tua conta.";
    if (icone) fim = "TrophiesHQ instalado, mas o icone falhou (ver /data/conquistas/instalar.txt).";
    registar("%s", fim);
    plat_notificar(fim);
    return 0;
}
