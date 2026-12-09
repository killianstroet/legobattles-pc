# The one-click installer

`LegoBattles-Setup.nsi` builds `LegoBattles-Setup.exe` with NSIS (MSYS2:
`pacman -S mingw-w64-ucrt-x86_64-nsis`, then `makensis LegoBattles-Setup.nsi`).

It expects, beside it (never committed): `payload\` = the game folder to install
(the friend package's files: exe, DLLs, `rom\`, `data\`, README files, no saves,
logs, settings or identity) and `lb_app.ico` (from `port/runner/src`). The owner's
copy lives in `friend-package/installer/`. The output goes to
`friend-package/send/`; it contains the ROM and the lobby key, so it is never
uploaded anywhere public.

Per-user install (no administrator prompt) into
`%LOCALAPPDATA%\Programs\LEGO Battles Co-op`, Start menu and desktop shortcuts,
an Apps & features entry; uninstalling keeps saves, logs, settings and mods.
Later versions come through the game's own updater.
