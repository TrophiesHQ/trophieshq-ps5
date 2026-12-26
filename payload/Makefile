# Vigia de conquistas - payload PS5
#
#   make        -> vigia-conquistas.elf para a PS5 (precisa do ps5-payload-sdk: export PS5_PAYLOAD_SDK=/opt/ps5-payload-sdk)
#   make pc     -> vigia-pc, versao de testes para correr no PC contra copias dos ficheiros da PS5
#   make enviar -> envia o .elf para o ELF loader da PS5 (porta 9021)
#   make instalador -> instalar-conquistas.elf: vigia + arranque + app + icone num so payload
#                  (precisa de ../app-ps5/conquistas.elf compilado antes)
#
# Estrutura igual a do exemplo oficial do SDK (samples/hello_world).

PS5_HOST ?= 192.168.1.50
PS5_PORT ?= 9021
FONTES := main.c rede.c canal.c ficheiros.c plataforma.c atualizar.c assinatura.c trp.c notif.c livre.c

# TLS (https://): BearSSL (bearssl/, MIT) compilada uma vez como biblioteca estatica
BEAR_SRC := $(wildcard bearssl/src/*.c bearssl/src/*/*.c)
BEAR_PS5 := bearssl/libbearssl-ps5.a
BEAR_PC := bearssl/libbearssl-pc.a
CFLAGS_COMUNS := -O2 -Wall -Wextra -Wno-unused-parameter
ELF := vigia-conquistas.elf

ifneq ($(filter pc bearssl-pc,$(MAKECMDGOALS)),)
else ifeq ($(MAKECMDGOALS),clean)
else
ifeq ($(shell command -v llvm-config-18 llvm-config 2>/dev/null),)
export LLVM_CONFIG := $(CURDIR)/ferramentas/llvm-config
endif
ifdef PS5_PAYLOAD_SDK
include $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk
else
$(error PS5_PAYLOAD_SDK nao definido: export PS5_PAYLOAD_SDK=/opt/ps5-payload-sdk)
endif
endif

all: $(ELF)

# hbldr/: lancador adaptado do websrv (GPLv3) - poe a app Conquistas a correr dentro do icone CONQ00001
HBLDR := hbldr/hbldr.c hbldr/elfldr.c hbldr/pt.c

$(ELF): $(FONTES) $(HBLDR) *.h hbldr/*.h $(BEAR_PS5)
	$(CC) $(CFLAGS_COMUNS) -DPS5 -o $@ $(FONTES) $(HBLDR) $(BEAR_PS5) -lkernel_sys -lSceSystemService -lSceUserService

bearssl-ps5: $(BEAR_PS5)
$(BEAR_PS5): $(patsubst bearssl/src/%.c,bearssl/obj-ps5/%.o,$(BEAR_SRC))
	rm -f $@
	ar rcs $@ $^
bearssl/obj-ps5/%.o: bearssl/src/%.c
	@mkdir -p $(dir $@)
	$(CC) -O2 -Ibearssl/src -Ibearssl/inc -c -o $@ $<

# variante sem ps5debug (funcoes nativas do sistema; os nomes tem de ser confirmados)
nativo: $(FONTES) *.h $(BEAR_PS5)
	$(CC) $(CFLAGS_COMUNS) -DPS5 -DPRIMEIRO_PLANO_NATIVO -o $(ELF) $(FONTES) $(BEAR_PS5) -lSceSystemService

# lanca websrv + ps5debug-NG depois do arranque da PS5 (ver arranque.c)
arranque: arranque-conquistas.elf
arranque-conquistas.elf: arranque.c
	$(CC) $(CFLAGS_COMUNS) -o $@ $<

# instalador de um so passo (os ficheiros vao dentro dele, ver embutidos.S)
# bibliotecas IGUAIS as do instalar_icone.elf e por esta ordem: o AppInstUtil sem o SceIpmi antes (e com o
# kernel_sys) deitou a PS5 abaixo ao carregar (12/12/2026)
instalador: instalar-conquistas.elf
instalar-conquistas.elf: instalar.c embutidos.S atualizar.c assinatura.c rede.c canal.c $(BEAR_PS5) vigia-conquistas.elf arranque-conquistas.elf ../app-ps5/conquistas.elf ../app-ps5/icon0.png *.h
	$(CC) $(CFLAGS_COMUNS) -o $@ instalar.c embutidos.S atualizar.c assinatura.c rede.c canal.c $(BEAR_PS5) -lSceIpmi -lSceAppInstUtil -lSceUserService -lSceSystemService

# firmware 14.xx (PS5 Pro): sem o AppInstUtil (ja nao existe sceAppInstUtilAppInstallTitleDir); o icone e
# instalado pelo ShadowMount+ a partir de /data/homebrew/CONQ00001
instalador-14: instalar-conquistas-14.elf
instalar-conquistas-14.elf: instalar.c embutidos.S atualizar.c assinatura.c rede.c canal.c $(BEAR_PS5) vigia-conquistas.elf arranque-conquistas.elf ../app-ps5/conquistas.elf ../app-ps5/icon0.png *.h
	$(CC) $(CFLAGS_COMUNS) -DSEM_APPINSTUTIL -o $@ instalar.c embutidos.S atualizar.c assinatura.c rede.c canal.c $(BEAR_PS5) -lSceUserService -lSceSystemService

sonda_app.elf: sonda_app.c
	$(CC) $(CFLAGS_COMUNS) -o $@ $< -lSceSystemService

enviar: $(ELF)
	$(PS5_DEPLOY) -h $(PS5_HOST) -p $(PS5_PORT) $^

CC_PC ?= clang-18
pc: $(FONTES) *.h $(BEAR_PC)
	$(CC_PC) $(CFLAGS_COMUNS) -fsanitize=address,undefined -g -o vigia-pc $(FONTES) $(BEAR_PC)

bearssl-pc: $(BEAR_PC)
$(BEAR_PC): $(patsubst bearssl/src/%.c,bearssl/obj-pc/%.o,$(BEAR_SRC))
	rm -f $@
	ar rcs $@ $^
bearssl/obj-pc/%.o: bearssl/src/%.c
	@mkdir -p $(dir $@)
	$(CC_PC) -O2 -Ibearssl/src -Ibearssl/inc -c -o $@ $<

clean:
	rm -f $(ELF) vigia-pc
	rm -rf bearssl/obj-ps5 bearssl/obj-pc bearssl/*.a

.PHONY: all nativo enviar pc clean instalador instalador-14 arranque bearssl-ps5 bearssl-pc
