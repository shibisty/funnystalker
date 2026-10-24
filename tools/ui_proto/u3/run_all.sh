#!/bin/sh
# net983: стенды нового интерфейса (RmlUi + QuickJS без движка). Сборка - в среде с RmlUi/QuickJS (см. doc/modding_ui.md):
#   R=<папка с rmlui, quickjs, build-rml>; s2 - копия src/xrUICore/html (js_bind.*, html_ui.h); shim - заглушки xrCore; ui - копия gamedata/ui.
set -e
R=${R:-/home/claude/ui0}
for t in opt_test mb_test hud_test pda_test talk_test inv2_test trade_test saves_test upgrade_test loading_test sleep_test numpad_test statics_test adv_test menu_test search_test; do
  g++ -std=c++20 -O0 -g -w -DXRAY_STATIC_BUILD -Is2 -Ishim -I$R/rmlui/Include -I$R/quickjs -DRMLUI_STATIC_LIB \
      $t.cpp s2/js_bind.cpp qjs/*.o $R/build-rml/librmlui.a -lfreetype -lpthread -o $t
  printf '%s: ' $t; ./$t 2>&1 | tail -1
done
