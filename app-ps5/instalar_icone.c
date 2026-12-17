/* Instala o icone "TrophiesHQ" (CONQ00001) no ecra inicial da PS5.
 * Faz tudo na propria consola (nao precisa de FTP):
 *   /system_ex/app/CONQ00001/eboot.bin           <- copia do eboot do PS Now (NPXS40106), como o websrv faz
 *   /system_ex/app/CONQ00001/sce_sys/param.json
 *   /user/app/CONQ00001/sce_sys/param.json        <- sem deeplinkUri (senao abria o browser); quem troca
 *                                                    esta app pela Conquistas e o vigia (payload/main.c)
 *   /user/app/CONQ00001/sce_sys/icon0.png         <- copiado de /data/homebrew/Conquistas/sce_sys/icon0.png
 * e depois sceAppInstUtilAppInstallTitleDir. Ideia baseada no websrv (ps5-payload-dev, GPLv3+). */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

int sceAppInstUtilInitialize(void);
int sceAppInstUtilAppInstallTitleDir(const char *, const char *, void *);
int sceKernelSendNotificationRequest(int, void *, size_t, int);

static void avisar(const char *t) {
    struct { char inutil[45]; char m[3075]; } p;
    memset(&p, 0, sizeof p);
    strncpy(p.m, t, sizeof p.m - 1);
    sceKernelSendNotificationRequest(0, &p, sizeof p, 0);
    printf("%s\n", t);
    FILE *f = fopen("/data/conquistas/icone.txt", "a");
    if (f) { fprintf(f, "%s (errno %d)\n", t, errno); fclose(f); }
}

static int copiar(const char *de, const char *para) {
    FILE *a = fopen(de, "rb");
    if (!a) return -1;
    FILE *b = fopen(para, "wb");
    if (!b) { fclose(a); return -2; }
    char buf[65536];
    size_t n;
    int r = 0;
    while ((n = fread(buf, 1, sizeof buf, a)) > 0)
        if (fwrite(buf, 1, n, b) != n) { r = -3; break; }
    fclose(a);
    if (fclose(b)) r = -3;
    return r;
}

static int escrever(const char *cam, const char *txt) {
    FILE *f = fopen(cam, "wb");
    if (!f) return -1;
    size_t n = strlen(txt);
    int r = fwrite(txt, 1, n, f) == n ? 0 : -1;
    if (fclose(f)) r = -1;
    return r;
}

static const char PARAM_SISTEMA[] =
    "{\n"
    "  \"applicationCategoryType\": 0,\n"
    "  \"attribute\": 1,\n"
    "  \"attribute2\": 0,\n"
    "  \"attribute3\": 4,\n"
    "  \"titleId\": \"CONQ00001\",\n"
    "  \"contentId\": \"IV9999-CONQ00001_00-CONQUISTAS000000\",\n"
    "  \"localizedParameters\": {\n"
    "    \"defaultLanguage\": \"en-US\",\n"
    "    \"en-US\": { \"titleName\": \"TrophiesHQ\" }\n"
    "  }\n"
    "}\n";

static const char PARAM_UTILIZADOR[] =
    "{\n"
    "  \"titleId\": \"CONQ00001\",\n"
    "  \"localizedParameters\": {\n"
    "    \"defaultLanguage\": \"en-US\",\n"
    "    \"en-US\": { \"titleName\": \"TrophiesHQ\" }\n"
    "  }\n"
    "}\n";

int main(void) {
    char m[200];
    int r;
    avisar("TrophiesHQ:a instalar o icone...");
    mkdir("/system_ex/app/CONQ00001", 0777);
    mkdir("/system_ex/app/CONQ00001/sce_sys", 0777);
    mkdir("/user/app/CONQ00001", 0777);
    mkdir("/user/app/CONQ00001/sce_sys", 0777);

    struct stat st;
    if (stat("/system_ex/app/CONQ00001/eboot.bin", &st) || st.st_size < 1000) {
        if ((r = copiar("/system_ex/app/NPXS40106/eboot.bin", "/system_ex/app/CONQ00001/eboot.bin"))) {
            snprintf(m, sizeof m, "TrophiesHQ:nao consegui copiar o eboot (%d)", r);
            avisar(m);
            return 1;
        }
    }
    if (escrever("/system_ex/app/CONQ00001/sce_sys/param.json", PARAM_SISTEMA) ||
        escrever("/user/app/CONQ00001/sce_sys/param.json", PARAM_UTILIZADOR)) {
        avisar("TrophiesHQ:nao consegui escrever param.json");
        return 1;
    }
    if (copiar("/data/homebrew/Conquistas/sce_sys/icon0.png", "/user/app/CONQ00001/sce_sys/icon0.png"))
        avisar("TrophiesHQ:sem icon0.png (o icone fica sem imagem)");

    if ((r = sceAppInstUtilInitialize())) {
        snprintf(m, sizeof m, "TrophiesHQ:AppInstUtilInitialize falhou (%x)", r);
        avisar(m);
        return 1;
    }
    r = sceAppInstUtilAppInstallTitleDir("CONQ00001", "/user/app/", 0);
    snprintf(m, sizeof m, r ? "TrophiesHQ:instalar icone falhou (%x)" : "TrophiesHQ:icone instalado no ecra inicial", r);
    avisar(m);
    return r ? 1 : 0;
}
