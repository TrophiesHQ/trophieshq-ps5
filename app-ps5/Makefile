# App nativa de conquistas para a PS5
#   make        -> conquistas.elf (arrancar em primeiro plano pelo websrv: /hbldr)
#   make pc     -> conquistas-pc (testes no PC: guarda imagens dos ecras em PPM)
#   make teste  -> teste_ecra.elf (prototipo: desenha e le o comando)
# Precisa de stb_truetype.h (dominio publico, github.com/nothings/stb) nesta pasta.

PS5_HOST ?= 192.168.1.50
PS5_PORT ?= 9021

ifneq ($(filter-out pc clean,$(or $(MAKECMDGOALS),all)),)
ifeq ($(shell command -v llvm-config-18 llvm-config 2>/dev/null),)
export LLVM_CONFIG := $(CURDIR)/../payload/ferramentas/llvm-config
endif
ifdef PS5_PAYLOAD_SDK
include $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk
else
$(error PS5_PAYLOAD_SDK nao definido: export PS5_PAYLOAD_SDK=/opt/ps5-payload-sdk)
endif
endif

CFLAGS := -O3 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function
# libSceAudioOut ligada como no port SDL para PS5 (ver audio_abrir em ps5ecra.c)
LIBS := -lSceVideoOut -lScePad -lSceUserService -lSceSystemService -lSceAudioOut
# paralelo.c: o desenho e dividido em faixas pelos nucleos da PS5 (para 60 fps); som.c: sons gerados
APP := conquistas.c desenho.c dados.c paralelo.c som.c ../payload/canal.c
BEAR_PS5 := ../payload/bearssl/libbearssl-ps5.a
BEAR_PC := ../payload/bearssl/libbearssl-pc.a

all: conquistas.elf

conquistas.elf: $(APP) ps5ecra.c *.h $(BEAR_PS5)
	$(CC) $(CFLAGS) -o $@ $(APP) ps5ecra.c $(BEAR_PS5) $(LIBS)

$(BEAR_PS5):
	$(MAKE) -C ../payload bearssl-ps5
$(BEAR_PC):
	$(MAKE) -C ../payload bearssl-pc

pc: $(APP) pc_ecra.c *.h $(BEAR_PC)
	clang-18 $(CFLAGS) -g -fsanitize=address,undefined -o conquistas-pc $(APP) pc_ecra.c $(BEAR_PC) -lm -lpthread

icone: instalar_icone.elf
instalar_icone.elf: instalar_icone.c
	$(CC) $(CFLAGS) -lSceIpmi -lSceAppInstUtil -lSceUserService -lSceSystemService -o $@ $<

teste: teste_ecra.elf
teste_ecra.elf: teste_ecra.c ps5ecra.c ps5ecra.h paralelo.c som.c
	$(CC) $(CFLAGS) -o $@ teste_ecra.c ps5ecra.c paralelo.c som.c $(LIBS)

clean:
	rm -f *.elf conquistas-pc

.PHONY: all pc teste clean
