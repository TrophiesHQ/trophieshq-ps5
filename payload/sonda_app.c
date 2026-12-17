/* teste: o que devolve sceSystemServiceGetAppId para varias apps (escreve em /data/conquistas/sonda.txt) */
#include <stdio.h>
#include <unistd.h>

int sceSystemServiceGetAppId(const char *titleid);
int sceSystemServiceGetAppIdOfRunningBigApp(void);

int main(void) {
    FILE *f = fopen("/data/conquistas/sonda.txt", "a");
    if (!f) return 1;
    const char *ids[] = {"CONQ00001", "FAKE00000", "NPXS40106", "PPSA01325", "XXXX99999"};
    for (int volta = 0; volta < 15; volta++) {
        fprintf(f, "volta %d: bigapp=%x", volta, sceSystemServiceGetAppIdOfRunningBigApp());
        for (unsigned i = 0; i < sizeof ids / sizeof ids[0]; i++)
            fprintf(f, "  %s=%x", ids[i], sceSystemServiceGetAppId(ids[i]));
        fprintf(f, "\n");
        fflush(f);
        sleep(2);
    }
    fclose(f);
    return 0;
}
