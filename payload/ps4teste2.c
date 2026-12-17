/* Conquistas - teste trofeus PS4 (PASSO 2, SEGURO: so descobrir o formato das structs).
 *
 * Chama apenas as funcoes "InitOpt" da libSceFsInternalForVsh, que SO preenchem uma
 * estrutura em memoria do nosso processo. NAO montam nada, NAO chamam /dev/pfsmgr,
 * NAO tocam no nucleo nem no servico de trofeus. O pior caso e este processo fechar-se;
 * a consola nao reinicia.
 *
 * Enche um buffer com o padrao 0xAA, chama a Init, e despeja que bytes mudaram -> assim
 * fica-se a saber o tamanho e os campos por omissao da struct de opcoes da montagem.
 */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include <ps5/klog.h>

static FILE *REL;
static void reg(const char *fmt, ...) {
    char linha[1024];
    va_list ap; va_start(ap, fmt);
    vsnprintf(linha, sizeof linha, fmt, ap); va_end(ap);
    klog_puts(linha);
    if (REL) { fputs(linha, REL); fputc('\n', REL); fflush(REL); }
}

/* assinaturas por confirmar: chamamos com o buffer como 1o argumento */
int sceFsInitMountTrophyDataOpt(void *opt);
int sceFsInitUmountTrophyDataOpt(void *opt);
int sceFsInitCreatePfsTrophyDataOpt(void *opt);

/* despeja os bytes que deixaram de ser 0xAA (ou seja, os que a funcao escreveu) */
static void despejar(const char *nome, int ret, const unsigned char *b, int n) {
    reg("-- %s devolveu %d (0x%x) --", nome, ret, (unsigned)ret);
    int ultimo = -1;
    for (int i = 0; i < n; i++) if (b[i] != 0xAA) ultimo = i;
    if (ultimo < 0) { reg("   (nao escreveu nada nos primeiros %d bytes)", n); return; }
    reg("   escreveu ate ao offset %d:", ultimo);
    for (int i = 0; i <= ultimo; i += 16) {
        char linha[128]; int p = 0;
        p += sprintf(linha + p, "   %04x:", i);
        for (int j = i; j < i + 16 && j <= ultimo; j++)
            p += sprintf(linha + p, " %02x", b[j]);
        reg("%s", linha);
    }
}

static void testar(const char *nome, int (*fn)(void *)) {
    static unsigned char buf[1024];
    memset(buf, 0xAA, sizeof buf);
    int ret = fn(buf);
    despejar(nome, ret, buf, (int)sizeof buf);
}

int main(void) {
    mkdir("/data/conquistas", 0777);
    REL = fopen("/data/conquistas/ps4teste2.txt", "w");
    reg("=== teste trofeus PS4 (passo 2: formato das structs Init) ===");
    testar("sceFsInitMountTrophyDataOpt", sceFsInitMountTrophyDataOpt);
    testar("sceFsInitUmountTrophyDataOpt", sceFsInitUmountTrophyDataOpt);
    testar("sceFsInitCreatePfsTrophyDataOpt", sceFsInitCreatePfsTrophyDataOpt);
    reg("=== fim ===");
    if (REL) fclose(REL);
    return 0;
}
