/* Conquistas - teste de leitura dos trofeus PS4 na PS5 (PASSO 1, so leitura).
 *
 * OBJETIVO: perceber se, com as permissoes certas, se consegue ler a area de trofeus
 * que a PS5 monta (decifrada por ela) enquanto um jogo PS4 esta a correr. Esta pasta
 * aparece em /mnt/pfs/trophy/<id>/data/... mas por FTP ve-se vazia; aqui tentamos le-la
 * de dentro da consola, com o authid/caps emprestados (padrao do sample test_privileges
 * do ps5-payload-sdk, (C) John Tornblom, GPLv3).
 *
 * ESTE PASSO NAO CHAMA sceFsMountTrophyData NEM MEXE EM /dev/pfsmgr: so abre e le pastas
 * e ficheiros. Nao ha risco de deitar o servico de trofeus abaixo. Tudo so de leitura.
 *
 * Escreve o relatorio em /data/conquistas/ps4teste.txt (e no klog).
 */
#include <dirent.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>

#include <ps5/kernel.h>
#include <ps5/klog.h>

#define SAVEDATA_AUTHID 0x4800000000010003ULL

static FILE *REL;

static void reg(const char *fmt, ...) {
    char linha[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(linha, sizeof linha, fmt, ap);
    va_end(ap);
    klog_puts(linha);
    if (REL) { fputs(linha, REL); fputc('\n', REL); fflush(REL); }
}

/* --- permissoes emprestadas (guarda, troca, e no fim devolve) --- */
static uint64_t AUTH_ORIG;
static uint8_t CAPS_ORIG[16];
static int PRIV = 0;

static int subir(void) {
    static const uint8_t todas[16] = {0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,
                                      0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff};
    pid_t eu = getpid();
    if (!(AUTH_ORIG = kernel_get_ucred_authid(eu))) { reg("subir: sem authid"); return -1; }
    if (kernel_get_ucred_caps(eu, CAPS_ORIG))       { reg("subir: sem caps");   return -1; }
    if (kernel_set_ucred_authid(eu, SAVEDATA_AUTHID)){ reg("subir: set authid falhou"); return -1; }
    if (kernel_set_ucred_caps(eu, todas))            { reg("subir: set caps falhou");
        kernel_set_ucred_authid(eu, AUTH_ORIG); return -1; }
    PRIV = 1;
    reg("subir: authid 0x%llx -> savedata, caps todas", (unsigned long long)AUTH_ORIG);
    return 0;
}

static void descer(void) {
    pid_t eu = getpid();
    if (!PRIV) return;
    kernel_set_ucred_caps(eu, CAPS_ORIG);
    kernel_set_ucred_authid(eu, AUTH_ORIG);
    PRIV = 0;
    reg("descer: permissoes devolvidas");
}

/* le um ficheiro e regista tamanho + primeiros bytes em hex */
static void espreitar(const char *caminho) {
    struct stat st;
    if (stat(caminho, &st)) { reg("  stat FALHOU: %s", caminho); return; }
    int fd = open(caminho, O_RDONLY);
    if (fd < 0) { reg("  open FALHOU (%lld bytes): %s", (long long)st.st_size, caminho); return; }
    unsigned char b[32];
    ssize_t n = read(fd, b, sizeof b);
    close(fd);
    char hex[3*32+1]; hex[0] = 0;
    for (ssize_t i = 0; i < n && i < 32; i++) sprintf(hex + i*3, "%02x ", b[i]);
    reg("  OK %lld bytes, inicio: %s  <- %s", (long long)st.st_size, hex, caminho);
}

/* lista uma pasta (um nivel), regista cada entrada; devolve nr de entradas (-1 se nao abre) */
static int listar(const char *caminho) {
    DIR *d = opendir(caminho);
    if (!d) { reg("DIR FALHOU: %s", caminho); return -1; }
    reg("DIR %s:", caminho);
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        reg("   [%s]", e->d_name);
        n++;
    }
    closedir(d);
    if (!n) reg("   (vazia)");
    return n;
}

/* percorre /mnt/pfs/trophy ate 4 niveis, listando e espreitando ficheiros */
static void vasculhar(const char *base, int nivel) {
    if (nivel > 4) return;
    DIR *d = opendir(base);
    if (!d) { if (nivel == 0) reg("DIR FALHOU (raiz): %s", base); return; }
    struct dirent *e;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char sub[1024];
        snprintf(sub, sizeof sub, "%s/%s", base, e->d_name);
        struct stat st;
        if (stat(sub, &st) == 0 && S_ISDIR(st.st_mode)) {
            reg("%*sDIR [%s]", nivel*2, "", e->d_name);
            vasculhar(sub, nivel + 1);
        } else {
            reg("%*sFICH [%s]", nivel*2, "", e->d_name);
            espreitar(sub);
        }
    }
    closedir(d);
}

int main(void) {
    mkdir("/data/conquistas", 0777);
    REL = fopen("/data/conquistas/ps4teste.txt", "w");
    reg("=== teste trofeus PS4 (passo 1, so leitura) ===");

    /* 1) sanidade: ler um TRPTITLE.DAT PS5 que ja sabemos existir, SEM permissoes */
    reg("-- PS5 (sem permissoes extra), deve ler:");
    espreitar("/user/home/1452c8d0/trophy2/nobackup/data/NPWR20188_00/TRPTITLE.DAT");

    /* 2) a area montada do jogo PS4 a correr, primeiro SEM permissoes */
    reg("-- PS4 montado, SEM permissoes:");
    listar("/mnt/pfs/trophy");
    vasculhar("/mnt/pfs/trophy", 0);

    /* 3) o mesmo, agora COM permissoes emprestadas */
    reg("-- PS4 montado, COM permissoes de savedata:");
    if (subir() == 0) {
        listar("/mnt/pfs/trophy");
        vasculhar("/mnt/pfs/trophy", 0);
        /* tentar diretamente a pasta do primeiro jogo da trilogia Naruto */
        espreitar("/mnt/pfs/trophy/1452c8d0/data/sce_trop/NPWR11628_00/TRPTITLE.DAT");
        espreitar("/mnt/pfs/trophy/1452c8d0/data/NPWR11628_00/TRPTITLE.DAT");
        descer();
    }

    reg("=== fim ===");
    if (REL) fclose(REL);
    return 0;
}
