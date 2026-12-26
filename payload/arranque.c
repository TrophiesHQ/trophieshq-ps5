/* arranque-conquistas: lanca o ps5debug-NG, o websrv e o vigia depois de a PS5 arrancar.
 *
 * Pelo .auto_start do etaHEN estes dois nao chegam a ficar a correr (sao lancados cedo demais);
 * enviados a mao para a porta 9021 funcionam. Este payload (com .auto_start) espera que a consola
 * esteja pronta e envia-os ele proprio para 127.0.0.1:9021, so se a porta deles ainda estiver fechada.
 * Registo em /data/conquistas/arranque.txt. */
#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/socket.h>
#include <sys/sysctl.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

static void registar(const char *fmt, const char *a, int n) {
    FILE *f = fopen("/data/conquistas/arranque.txt", "a");
    if (!f) return;
    time_t t = time(NULL);
    char h[32];
    strftime(h, sizeof h, "%Y-%m-%d %H:%M:%S", gmtime(&t));
    fprintf(f, "%s UTC  ", h);
    fprintf(f, fmt, a, n);
    fputc('\n', f);
    fclose(f);
}

static int ligar(int porta) {
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return -1;
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons((unsigned short)porta);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(s, (struct sockaddr *)&a, sizeof a)) { close(s); return -1; }
    return s;
}

static int aberta(int porta) {
    int s = ligar(porta);
    if (s < 0) return 0;
    close(s);
    return 1;
}

static int enviar(const char *cam) {
    FILE *f = fopen(cam, "rb");
    if (!f) return -1;
    int s = ligar(9021);
    if (s < 0) { fclose(f); return -2; }
    char buf[65536];
    size_t n;
    int r = 0;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0)
        if (send(s, buf, n, 0) != (ssize_t)n) { r = -3; break; }
    fclose(f);
    close(s);
    return r;
}

/* pid de um processo pelo nome (como o find_pid do websrv); -1 se nao estiver a correr */
static pid_t pid_de(const char *nome) {
    int mib[4] = {1, 14, 8, 0}; /* CTL_KERN, KERN_PROC, KERN_PROC_PROC */
    size_t tam = 0;
    if (sysctl(mib, 4, 0, &tam, 0, 0)) return -1;
    tam += 64 * 1024;
    uint8_t *buf = malloc(tam);
    if (!buf) return -1;
    pid_t pid = -1;
    if (!sysctl(mib, 4, buf, &tam, 0, 0)) {
        for (uint8_t *p = buf; p < buf + tam;) {
            int t = *(int *)p;
            if (t <= 0) break;
            if (!strcmp((char *)&p[447], nome)) pid = *(pid_t *)&p[72];
            p += t;
        }
    }
    free(buf);
    return pid;
}

/* Payloads do utilizador sem porta (com .auto_start). Desde que este arranque existe, o etaHEN deixou de os
 * lancar (o ShadowMount+ ficou sem correr e os emuladores sem abrir): se nao estiverem a correr, lanca-os.
 * O nome do processo nem sempre e o do ficheiro (ps5-backpork.elf corre como backpork.elf). */
static const struct { const char *elf, *processo; } OUTROS[] = {
    {"/data/etaHEN/payloads/shadowmountplus.elf", "shadowmountplus.elf"},
    {"/data/etaHEN/payloads/ps5-backpork.elf", "backpork.elf"},
};

static int existe(const char *cam) { return access(cam, F_OK) == 0; }

static const struct { const char *elf; int porta; } LISTA[] = {
    {"/data/etaHEN/payloads/ps5debug-NG.elf", 744},
    {"/data/etaHEN/payloads/websrv-ps5.elf", 8080},
    {"/data/etaHEN/payloads/vigia-conquistas.elf", 9037}, /* o vigia guarda a 9037 enquanto corre (PORTA_VIGIA) */
};

int main(void) {
    registar("arranque-conquistas a comecar%s (%d)", "", 0);
    /* espera pelo carregador de payloads (ate 5 min) e depois mais um pouco, para o sistema assentar */
    for (int i = 0; i < 300 && !aberta(9021); i++) sleep(1);
    sleep(20);
    for (size_t k = 0; k < sizeof OUTROS / sizeof OUTROS[0]; k++) {
        char auto_start[160];
        snprintf(auto_start, sizeof auto_start, "%s.auto_start", OUTROS[k].elf);
        if (!existe(auto_start)) continue; /* o utilizador desligou-o: respeitar */
        if (pid_de(OUTROS[k].processo) > 0) { registar("ja corre: %s%.0d", OUTROS[k].processo, 0); continue; }
        int r = enviar(OUTROS[k].elf);
        registar("enviado %s -> %d", OUTROS[k].elf, r);
        for (int i = 0; i < 15 && pid_de(OUTROS[k].processo) <= 0; i++) sleep(1);
        registar(pid_de(OUTROS[k].processo) > 0 ? "a correr: %s%.0d" : "NAO arrancou: %s%.0d", OUTROS[k].processo, 0);
    }
    for (size_t k = 0; k < sizeof LISTA / sizeof LISTA[0]; k++) {
        if (!existe(LISTA[k].elf)) continue; /* ex.: sem ps5debug/websrv na PS5 Pro (14.xx): nao esperar por eles */
        for (int tent = 1; tent <= 3 && !aberta(LISTA[k].porta); tent++) {
            int r = enviar(LISTA[k].elf);
            registar("enviado %s -> %d", LISTA[k].elf, r);
            for (int i = 0; i < 20 && !aberta(LISTA[k].porta); i++) sleep(1);
        }
        registar(aberta(LISTA[k].porta) ? "a correr: %s (porta %d)" : "NAO arrancou: %s (porta %d)", LISTA[k].elf, LISTA[k].porta);
    }
    return 0;
}
