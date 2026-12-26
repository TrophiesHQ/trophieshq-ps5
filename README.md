# TrophiesHQ PS5

**English** · [Português](README.pt.md)

[TrophiesHQ](https://trophieshq.org) programs for a PS5 that runs homebrew (etaHEN):

- **`payload/`**: the **watcher** (vigia), which runs in the background, sees the game you have open and sends
  your trophies to the site, where they are verified; the **installer** (a single payload that installs
  everything); the `hbldr` launcher.
- **`app-ps5/`**: the **TrophiesHQ app**, with a home-screen icon, to see your trophies and connect your
  account with the controller.

## Install

1. Download `instalar-conquistas.elf` from the [latest release](../../releases/latest). On firmware 14.xx with nexHEN (e.g. PS5 Pro), use `instalar-conquistas-14.elf` instead: the icon is installed by ShadowMountPlus, so it must be running.
2. Send it to the PS5's ELF loader (port 9021), for example with `payload/enviar.ps1`.
3. Open the **TrophiesHQ** icon on the home screen and follow the steps to connect your account.

The watcher and the app update themselves: they only accept versions signed with the TrophiesHQ key
(Ed25519; the public key is in `payload/chave_publica.h`).

## Fair play

Like RetroAchievements hardcore mode, trophies only count when they are earned without help. If etaHEN
cheats are on (and there are cheats for the game you have open) or an etaHEN game patch that is not only
about graphics or performance is on (60 FPS, resolution and similar are fine), the watcher tells the site
and those trophies don't count. See `payload/livre.c`.

## Build

On Linux or WSL, with the [PS5 Payload SDK](https://github.com/ps5-payload-dev) in `/opt/ps5-payload-sdk`
and clang-18/lld-18:

```sh
export PS5_PAYLOAD_SDK=/opt/ps5-payload-sdk
make -C app-ps5            # app-ps5/conquistas.elf
make -C payload            # vigia-conquistas.elf and arranque-conquistas.elf
make -C payload instalador # instalar-conquistas.elf (needs the app built first)
make -C payload instalador-14 # instalar-conquistas-14.elf (firmware 14.xx)
```

Without `llvm-config-18` installed: `export LLVM_CONFIG=$PWD/payload/ferramentas/llvm-config`.
The builds are reproducible: building a release tag gives files identical to that release.
More details (in Portuguese) in [payload/LEIA-ME.md](payload/LEIA-ME.md) and [app-ps5/LEIA-ME.md](app-ps5/LEIA-ME.md).

Builds you make yourself are not signed with the TrophiesHQ key, so the official watcher won't accept them
as an update. To use them, send them to the PS5 yourself.

The app is in English, or in Portuguese if the PS5 is in Portuguese. Code comments are in Portuguese.

## Licence

[GPL-3.0](LICENSE): parts derive from websrv and Trophy Manager (GPLv3). Third-party credits in
[TERCEIROS.md](TERCEIROS.md) (Portuguese). Contact: admin@trophieshq.org
