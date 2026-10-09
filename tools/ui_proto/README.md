# Прототип U0: RmlUi + QuickJS-ng без отрисовки

`doc/ui_plan.md`, шаг U0 (net746). Документ RML грузится в контекст RmlUi с пустым интерфейсом отрисовки;
JS получает подмножество DOM (`document.getElementById`, `textContent`, `classList`, `addEventListener`,
`setAttribute`, `querySelectorAll`) и модель данных из обычного JS-объекта (`{{…}}`, `data-for`,
`data-class-*`). Печатает замеры и число непрошедших проверок (код возврата 1, если есть).

В U1 переносится в xrTests, когда библиотеки войдут в сборку подмодулями.

## Сборка (Linux, g++ 13, CMake, FreeType)

```sh
git clone --depth 1 -b 6.3 https://github.com/mikke89/RmlUi.git rmlui
git clone --depth 1 -b v0.17.0 https://github.com/quickjs-ng/quickjs.git quickjs
cmake -S rmlui -B build-rml -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF -DRMLUI_SAMPLES=OFF \
      -DRMLUI_FONT_ENGINE=freetype -DRMLUI_LUA_BINDINGS=OFF
cmake --build build-rml -j8
cmake -S quickjs -B build-qjs -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF
cmake --build build-qjs -j8 --target qjs
g++ -std=c++20 -O2 -o proto proto.cpp -Irmlui/Include -Iquickjs -DRMLUI_STATIC_LIB \
    build-rml/librmlui.a build-qjs/libqjs.a $(pkg-config --libs freetype2) -lm -lpthread
./proto [шрифт.ttf]   # по умолчанию DejaVuSans
```
