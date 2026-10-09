# DLSS SDK (NVIDIA) в xray-1.7

net443 (02.10.2026): копия нужного из https://github.com/NVIDIA/DLSS (main, SDK 310.9.1).

- `include/` — заголовки NGX (`nvsdk_ngx*.h`).
- `lib/x64/nvsdk_ngx_d.lib`, `nvsdk_ngx_d_dbg.lib` — статические под `/MD` (из `lib/Windows_x86_64/x64`).
- `redist/nvngx_dlss.dll` (не `bin/` - его прячет .gitignore) — DLSS (из `lib/Windows_x86_64/rel`); сборка кладёт её рядом с `xrRender_DG.dll`.
- `LICENSE.txt` — NVIDIA RTX SDKs License (распространение `nvngx_dlss.dll` с игрой — по её условиям).

Обновление: заменить файлы из нового выпуска того же репозитория; правок внутри нет.
