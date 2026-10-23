# U3: стенд привязки JS (net966)

Проверка `src/xrUICore/html/js_bind.cpp` (net990: бывший `src/xrUI`) без движка: RmlUi 6.3 + QuickJS-ng 0.17.0, пустая отрисовка, файлы - из `ui/`.
Заголовки движка подменены (`shim/`: `Msg`, `xr_string`, `xr_vector`). QuickJS собирать **без NDEBUG** - тогда
`JS_FreeRuntime` проверяет, что не осталось объектов (утечки ссылок привязки).

```sh
gcc -c -O1 -g -D_GNU_SOURCE -I<quickjs-ng> <quickjs-ng>/{quickjs,libregexp,libunicode,dtoa}.c
g++ -std=c++20 -g -DXRAY_STATIC_BUILD -DRMLUI_STATIC_LIB -Ishim -I../../../src/xrUICore/html -I<RmlUi>/Include -I<quickjs-ng> \
    ../../../src/xrUICore/html/js_bind.cpp harness.cpp *.o librmlui.a -lfreetype -lpthread -lm -o harness
./harness      # ui/test.rml: DOM, события, модель, модули, таймеры, Promise, мёртвый элемент, сброс, предохранитель
./game_test    # то же каркасом для res/gamedata/ui/test/test.rml (скопировать в ui/test/)
```
Шрифт: `res/gamedata/ui/fonts/PT_Sans-Web-Regular.ttf` -> `ui/`.
