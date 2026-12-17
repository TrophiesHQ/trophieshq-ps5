/* Ecra e comando da PS5. A sequencia VideoOut, o layout "tiled" do framebuffer e
 * as estruturas do comando vem do port SDL para PS5 (ps5-payload-dev/SDL,
 * SDL_ps5video.c, SDL_ps5tilemap.c, SDL_ps5joystick.h; licenca zlib,
 * Copyright (C) 1997-2024 Sam Lantinga, (C) 2026 John Tornblom).
 * Versao alterada: sem SDL, conversao para "tiles" sem AVX. */
#include "ps5ecra.h"
#include "paralelo.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/types.h>
#include <sys/event.h>

/* ---------- sistema (como em SDL_ps5video.h) ---------- */
typedef struct { void *data; uint64_t junk0[3]; } video_buf_t;
typedef struct { uint8_t junk0[80]; } video_attr_t;

int sceSystemServiceHideSplashScreen(void);
int sceKernelAllocateMainDirectMemory(size_t, size_t, int, intptr_t *);
int sceKernelMapDirectMemory(void **, size_t, int, int, intptr_t, size_t);
int sceKernelReleaseDirectMemory(intptr_t, size_t);
int sceKernelCreateEqueue(struct kevent **, const char *);
int sceKernelWaitEqueue(struct kevent *, struct kevent *, int, int *, unsigned *);
int sceKernelDeleteEqueue(struct kevent *);
int sceVideoOutOpen(int, int, int, const void *);
void sceVideoOutClose(int);
int sceVideoOutAddFlipEvent(struct kevent *, int, void *);
int sceVideoOutSetFlipRate(int, int);
int sceVideoOutSubmitFlip(int, int, uint32_t, int64_t);
int sceVideoOutDeleteFlipEvent(struct kevent *, int);
void sceVideoOutSetBufferAttribute2(video_attr_t *, uint64_t, uint32_t, uint32_t, uint32_t, uint64_t, uint32_t, uint64_t);
int sceVideoOutRegisterBuffers2(int, int, int, video_buf_t *, int, video_attr_t *, int, void *);

/* ---------- comando (como em SDL_ps5joystick.h) ---------- */
typedef struct {
    uint32_t buttons;
    uint8_t lx, ly, rx, ry, l2, r2;
    uint16_t padding;
    float quat[4], vel[3], acell[3];
    struct { uint8_t fingers, pad1[3]; uint32_t pad2; struct { uint16_t x, y; uint8_t finger, pad[3]; } t[2]; } touch;
    uint8_t connected;
    uint64_t timestamp;
    uint8_t ext[16];
    uint8_t count;
    uint8_t unknown[15];
} pad_data_t;
int scePadInit(void);
int scePadOpen(int user_id, int type, int index, void *param);
int scePadGetHandle(int user_id, int type, int index);
int scePadReadState(int handle, pad_data_t *data);
int scePadClose(int handle);
int sceUserServiceInitialize(void *);
int sceUserServiceGetLoginUserIdList(int userId[4]);

/* ---------- tiles (de SDL_ps5tilemap.c) ---------- */
#define TILE_L 512
#define TILE_A 128
#define TILE_T (TILE_L * TILE_A)

static uint32_t tile_off(uint32_t x, uint32_t y) {
    return ((x & 1u) << 0 | ((x >> 1) & 1u) << 1 | ((y >> 0) & 1u) << 2 | ((y >> 1) & 1u) << 3 |
            ((y >> 2) & 1u) << 4 | ((x >> 2) & 1u) << 5 | (((x >> 3) ^ (y >> 3)) & 1u) << 6 |
            (((x >> 4) ^ (y >> 4)) & 1u) << 7 | (((x >> 6) ^ (y >> 5)) & 1u) << 8 |
            (((x >> 5) ^ (y >> 6)) & 1u) << 9 | ((y >> 3) & 1u) << 10 | ((x >> 4) & 1u) << 11 |
            ((y >> 6) & 1u) << 12 | ((x >> 6) & 1u) << 13 | ((x >> 7) & 1u) << 14 | ((x >> 8) & 1u) << 15);
}

static int HANDLE = -1, PAD = -1;
static struct kevent *FILA;
static intptr_t PADDR;
static size_t MEM = 0x4000000;
static video_buf_t VB[2];
static uint32_t *LINEAR, COLX[ECRA_L], YOFF[TILE_A];
static uint64_t FRAME;

int ecra_abrir(char *erro, size_t max) {
    void *v = NULL;
    video_attr_t attr;
    sceSystemServiceHideSplashScreen(); /* so funciona como app; como payload falha sem problema */
    HANDLE = sceVideoOutOpen(0xff, 0, 0, NULL);
    if (HANDLE < 0) { snprintf(erro, max, "sceVideoOutOpen: %x", HANDLE); return -1; }
    int r = sceKernelAllocateMainDirectMemory(MEM, 0x20000, 3, &PADDR);
    if (r) { snprintf(erro, max, "AllocateMainDirectMemory: %x", r); return -1; }
    r = sceKernelMapDirectMemory(&v, MEM, 0x33, 0, PADDR, 0x20000);
    if (r) { snprintf(erro, max, "MapDirectMemory: %x", r); return -1; }
    memset(VB, 0, sizeof VB);
    VB[0].data = v;
    VB[1].data = (char *)v + MEM / 2;
    if ((r = sceKernelCreateEqueue(&FILA, "flip"))) { snprintf(erro, max, "CreateEqueue: %x", r); return -1; }
    sceVideoOutAddFlipEvent(FILA, HANDLE, 0);
    sceVideoOutSetFlipRate(HANDLE, 0);
    sceVideoOutSetBufferAttribute2(&attr, 0x8000000022000000UL, 0, ECRA_L, ECRA_A, 0, 0, 0);
    r = sceVideoOutRegisterBuffers2(HANDLE, 0, 0, VB, 2, &attr, 0, NULL);
    if (r) { snprintf(erro, max, "RegisterBuffers2: %x", r); return -1; }
    LINEAR = malloc((size_t)ECRA_L * ECRA_A * 4);
    if (!LINEAR) { snprintf(erro, max, "sem memoria"); return -1; }
    for (uint32_t x = 0; x < ECRA_L; x++) COLX[x] = (x / TILE_L) * TILE_T + tile_off(x % TILE_L, 0);
    for (uint32_t y = 0; y < TILE_A; y++) YOFF[y] = tile_off(0, y);
    return 0;
}

uint32_t *ecra_pixeis(void) { return LINEAR; }

/* passa as linhas [y0, y1) do buffer linear para o layout "tiled" do ecra */
static void troca_faixa(int y0, int y1, void *arg) {
    uint32_t *dst = arg;
    for (uint32_t y = (uint32_t)y0; y < (uint32_t)y1; y++) {
        uint32_t base = (y / TILE_A) * (TILE_A * ECRA_L), yo = YOFF[y % TILE_A];
        const uint32_t *s = LINEAR + (size_t)y * ECRA_L;
        uint32_t *d = dst + base;
        for (uint32_t x = 0; x < ECRA_L; x++) d[COLX[x] ^ yo] = s[x];
    }
}

/* medicao (para afinar): /data/conquistas/app_fps.txt de 10 em 10 s */
static double T_MED, T_FIM, SOMA_DESENHO;
static int N_MED;
static void medir(void) {
    double t = ecra_tempo();
    if (T_FIM > 0) SOMA_DESENHO += t - T_FIM;
    N_MED++;
    if (T_MED == 0) T_MED = t;
    if (t - T_MED >= 10) {
        FILE *f = fopen("/data/conquistas/app_fps.txt", "a");
        if (f) {
            fprintf(f, "%.0fs: %.1f fps, desenho %.1f ms por imagem, %d nucleos\n", t, N_MED / (t - T_MED),
                    1000 * SOMA_DESENHO / N_MED, paralelo_n());
            fclose(f);
        }
        T_MED = t;
        N_MED = 0;
        SOMA_DESENHO = 0;
    }
}

static int PENDENTE;

void ecra_mostrar(void) {
    medir();
    int i = (int)(FRAME % 2);
    /* o buffer i deixa de estar no ecra quando a troca anterior acontece: so ai se pode escrever nele.
       Assim a imagem seguinte e desenhada enquanto esta espera pela TV. */
    if (PENDENTE) {
        struct kevent ev;
        int n;
        sceKernelWaitEqueue(FILA, &ev, 1, &n, 0);
        PENDENTE = 0;
    }
    paralelo_faixas(ECRA_A, troca_faixa, VB[i].data);
    sceVideoOutSubmitFlip(HANDLE, i, 1, (int64_t)FRAME);
    PENDENTE = 1;
    FRAME++;
    T_FIM = ecra_tempo();
}

void ecra_fechar(void) {
    if (HANDLE >= 0) {
        sceVideoOutDeleteFlipEvent(FILA, HANDLE);
        sceVideoOutClose(HANDLE);
        sceKernelDeleteEqueue(FILA);
        sceKernelReleaseDirectMemory(PADDR, MEM);
        HANDLE = -1;
    }
    free(LINEAR);
    LINEAR = NULL;
}

double ecra_tempo(void) {
    static struct timespec t0;
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    if (!t0.tv_sec && !t0.tv_nsec) t0 = t;
    return (double)(t.tv_sec - t0.tv_sec) + (t.tv_nsec - t0.tv_nsec) / 1e9;
}

const char *ecra_raiz(void) { return ""; }

int sceSystemServiceParamGetInt(int param, int *valor);
int ecra_lingua_pt(void) {
    int l = -1;
    /* parametro 1 = lingua do sistema; 7 = portugues (Portugal), 17 = portugues (Brasil) */
    if (sceSystemServiceParamGetInt(1, &l)) return 0;
    return l == 7 || l == 17;
}

int comando_abrir(char *erro, size_t max) {
    int u[4] = {-1, -1, -1, -1};
    int r = sceUserServiceInitialize(0);
    if (r && r != (int)0x80960003) { snprintf(erro, max, "UserServiceInitialize: %x", r); return -1; }
    if ((r = scePadInit())) { snprintf(erro, max, "scePadInit: %x", r); return -1; }
    sceUserServiceGetLoginUserIdList(u);
    for (int i = 0; i < 4 && PAD < 0; i++) {
        if (u[i] == -1) continue;
        PAD = scePadOpen(u[i], 0, 0, NULL);
        if (PAD < 0) PAD = scePadGetHandle(u[i], 0, 0); /* ja aberto pelo sistema */
    }
    if (PAD < 0) { snprintf(erro, max, "scePadOpen: %x", PAD); return -1; }
    return 0;
}

uint32_t comando_botoes(void) {
    pad_data_t d;
    memset(&d, 0, sizeof d);
    if (PAD < 0 || scePadReadState(PAD, &d) != 0) return 0;
    uint32_t b = d.buttons;
    /* analogico esquerdo conta como as setas (zona morta larga para nao "andar sozinho") */
    if (d.lx < 50) b |= BOTAO_ESQUERDA;
    if (d.lx > 205) b |= BOTAO_DIREITA;
    if (d.ly < 50) b |= BOTAO_CIMA;
    if (d.ly > 205) b |= BOTAO_BAIXO;
    return b;
}

/* ---------- audio ----------
 * Como o port SDL para PS5 (SDL_ps5audio.c): libSceAudioOut ligada no .elf (-lSceAudioOut), utilizador
 * "sistema" 0xFF, saida principal, 48 kHz, 16 bits estereo. (Na v5 tentou-se carregar a biblioteca em tempo
 * de execucao com sceKernelLoadStartModule e nao abriu.) Se o Open falhar, a app segue sem som. */
#include "som.h"
#include <pthread.h>
int sceAudioOutInit(void);
int sceAudioOutOpen(int user_id, int tipo, int indice, unsigned frames, unsigned taxa, unsigned formato);
int sceAudioOutOutput(int handle, const void *amostras);
/* o SDL nao mexe no volume (confia no 0dB por omissao); como payload o porto pode abrir a zero,
 * por isso poe-se 0dB (0x8000) em todos os canais. flag = mascara de canais (0xFF = todos). */
int sceAudioOutSetVolume(int handle, int flag, const int *vol);

static void *audio_fio(void *x) {
    int h = (int)(intptr_t)x;
    static int16_t b[256 * 2];
    int primeira = 1;
    for (;;) {
        som_gerar(b, 256);
        int o = sceAudioOutOutput(h, b); /* bloqueia ate ser a vez dele: e isto que marca o ritmo */
        if (primeira) { /* regista uma vez o que o Output devolve, para diagnostico */
            primeira = 0;
            FILE *f = fopen("/data/conquistas/app.txt", "a");
            if (f) { fprintf(f, "audio: primeiro output h=0x%x devolveu %d\n", (unsigned)h, o); fclose(f); }
        }
    }
    return NULL;
}

int audio_abrir(char *diag, size_t m) {
    int r = sceAudioOutInit(); /* pode responder "ja iniciado": o que conta e o Open */
    int h = sceAudioOutOpen(0xFF, 0, 0, 256, 48000, 1);
    if (h < 1) { snprintf(diag, m, "init=0x%x open=0x%x", (unsigned)r, (unsigned)h); return -1; } /* como no SDL: handle valido e >= 1 */
    int vol[8] = {0x8000, 0x8000, 0x8000, 0x8000, 0x8000, 0x8000, 0x8000, 0x8000};
    int sv = sceAudioOutSetVolume(h, 0xFF, vol);
    snprintf(diag, m, "init=0x%x open=0x%x vol=0x%x", (unsigned)r, (unsigned)h, (unsigned)sv);
    pthread_t t;
    if (pthread_create(&t, NULL, audio_fio, (void *)(intptr_t)h)) { snprintf(diag, m, "init=0x%x open=%d thread falhou", (unsigned)r, h); return -1; }
    pthread_detach(t);
    return 0;
}

void comando_fechar(void) {
    if (PAD >= 0) scePadClose(PAD);
    PAD = -1;
}
