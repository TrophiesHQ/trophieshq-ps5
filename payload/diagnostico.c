/* Teste inofensivo do instalador: so notifica e escreve uma linha em /data/conquistas/diagnostico.txt.
 * Com -DCOM_DADOS leva os mesmos ficheiros embutidos que o instalar-conquistas.elf (embutidos.S),
 * para separar "o carregador nao gosta do tamanho/dados" de "o codigo do instalador falha". */
#include <stdio.h>
#include <string.h>
#include <time.h>

int sceKernelSendNotificationRequest(int, void *, size_t, int);

#ifdef COM_DADOS
extern const unsigned char emb_vigia[], emb_vigia_fim[], emb_app[], emb_app_fim[];
#endif

int main(void) {
    struct { char inutil[45]; char m[3075]; } p;
    memset(&p, 0, sizeof p);
#ifdef COM_DADOS
    snprintf(p.m, sizeof p.m, "TrophiesHQ: diagnostico COM dados (vigia %ld, app %ld bytes)",
             (long)(emb_vigia_fim - emb_vigia), (long)(emb_app_fim - emb_app));
#else
    snprintf(p.m, sizeof p.m, "TrophiesHQ: diagnostico sem dados");
#endif
    FILE *f = fopen("/data/conquistas/diagnostico.txt", "a");
    if (f) { fprintf(f, "%ld  %s\n", (long)time(NULL), p.m); fclose(f); }
    sceKernelSendNotificationRequest(0, &p, sizeof p, 0);
    return 0;
}
