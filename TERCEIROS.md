# Créditos e licenças de terceiros

Os textos completos das licenças estão em [`LICENSE`](LICENSE) (GPL-3.0) e na pasta [`LICENCAS/`](LICENCAS/).
Este ficheiro acompanha todas as versões publicadas.

## Componentes incluídos nos programas

| Componente | Autor(es) | Licença | Texto | Uso no projeto |
|---|---|---|---|---|
| **SDL — port para a PS5** (`ps5-payload-dev/SDL`) | Sam Lantinga; port PS5 por John Tornblom | zlib | [`LICENCAS/SDL-zlib.txt`](LICENCAS/SDL-zlib.txt) | Método de desenho por `sceVideoOut`, layout "tiled" e leitura do comando (`app-ps5/ps5ecra.c`, `ps5ecra.h`), incluindo a forma de abrir a saída de áudio. Versão alterada (sem SDL em si). |
| **stb_truetype** (`nothings/stb`) | Sean Barrett | MIT **ou** domínio público (Unlicense) | no cabeçalho do próprio ficheiro `app-ps5/stb_truetype.h` (secção LICENSE no fim) | Desenho das letras. |
| **websrv** (`ps5-payload-dev/websrv`) | ps5-payload-dev | **GPLv3+** | [`LICENSE`](LICENSE) | Base do lançador `hbldr` (`payload/hbldr/`) e da ideia de instalação do ícone (`app-ps5/instalar_icone.c`). |
| **Trophy Manager** (`kauansilvalopes/trophy`) | Kauan Silva Lopes | **GPL-3.0** | [`LICENSE`](LICENSE) | Base para interpretar o formato dos troféus da PS5. |
| **BearSSL** (`bearssl.org`) | Thomas Pornin | MIT | [`payload/bearssl/LICENSE.txt`](payload/bearssl/LICENSE.txt) | TLS (`https://`) do vigia, do instalador e da app da PS5 (`payload/canal.c`). Código sem alterações em `payload/bearssl/`. As raízes de confiança em `payload/ancoras.h` são certificados públicos (ISRG, Google Trust Services, SSL.com). |

## Serviços e dependências de runtime (não incluídos, mas necessários)

Estes não são redistribuídos por este projeto — correm na consola ou são serviços
externos — mas merecem crédito e as suas condições devem ser respeitadas:

- **etaHEN** — ambiente de homebrew da PS5 onde os payloads correm (FTP, ELF loader na porta 9021).
- **ps5debug-NG** (`Pharaoh2k/ps5debug-NG`, derivado do PS5Debug original) — o vigia comunica com ele para ler a memória/processos; corre como payload próprio na consola.
- **PS5 Payload SDK** (`ps5-payload-dev/ps5-payload-sdk`) — toolchain de compilação (`prospero-clang`).
- **RetroAchievements** — a integração usa a **API web** de `retroachievements.org` com uma chave fornecida pelo utilizador. O uso deve respeitar os [termos da API do RetroAchievements](https://retroachievements.org). Nenhum código do RetroAchievements (p.ex. rcheevos) é incluído.

## Ficheiros da Sony / da consola

O projeto **não** redistribui ficheiros da Sony. As fontes do sistema
(`/preinst/common/font/SST-*.otf`) são lidas em tempo de execução **na própria consola**,
e o ícone usa uma cópia do `eboot` já presente na consola, feita **durante a instalação na
consola** — nada disto é enviado com os binários deste projeto.

## Código-fonte (GPL)

O código-fonte completo de cada versão publicada está neste repositório, na etiqueta (*tag*) dessa versão.
Contacto: admin@trophieshq.org
