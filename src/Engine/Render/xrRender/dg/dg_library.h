#pragma once

// mm5 (doc/library_plan.md LW3c): мир библиотеки мувимейкера в рендере.
//
// Мир библиотеки (worlds/<мир> в moviedata_<id>, см. doc/formats/world_format.md) - не уровень X-Ray: он открывается
// командой консоли поверх любого загруженного уровня и живёт своим потоком данных (xrCore/common/LibraryRuntime.hpp):
// ячейки по расстоянию от камеры, модели и уровни детализации по запросу, чтение в своих рабочих потоках.
// Рисование (mm8, LW3d): буферы видеокарты держит dg_library_gpu.cpp (Diligent), вызовы делает pipeline/r2_lw_draw.cpp
// (блендер, шейдеры lw_static). Этот модуль отдаёт им данные через set_gpu и draw_frame; без set_gpu мир только течёт
// и считает, что положил бы на видеокарту.
//
// Заголовок и dg_library.cpp не знают о движке: камера приходит числами, строки лога уходят через set_log.
#include <cstdint>
#include <vector>

namespace xray::render::lw
{
// Камера кадра, как её знает рендер (координаты мира движка).
struct Camera
{
    float pos[3] = { 0.f, 0.f, 0.f };
    float dir[3] = { 0.f, 0.f, 1.f };
    float top[3] = { 0.f, 1.f, 0.f };
    float right[3] = { 1.f, 0.f, 0.f };
    float fov_y = 60.f;     // полный вертикальный угол, градусы (RenderView::fFOV)
    float aspect = 0.5625f; // высота / ширина (RenderView::fASPECT)
    unsigned height = 1080; // высота кадра, пикселей
    unsigned frame = 0;     // номер кадра
};

// Куда писать строки состояния (Msg движка). Без этого мир молчит.
void set_log(void (*line)(const char* text));

// Команда консоли lw_<name> с её аргументами (могут быть пустыми):
//   open [проект | папка проекта | moviedata_<id>] [мир]   без пути - переменная окружения XR_LW_PROJECT
//   close
//   anchor [x y z]      точка мира библиотеки, которая стоит в начале координат мира движка
//   range [м]           дальность
//   budget [треуг.]     бюджет треугольников кадра
//   grass [0|1]
//   threads [n]         рабочих потоков (со следующего open)
//   queue [n]           сколько моделей и уровней может быть в работе на каждый поток (со следующего open)
//   log [кадров]        строка состояния раз в столько кадров (0 - только когда мир успокоился и по stat)
//   stat                строка состояния сейчас
//   draw [0|1]          рисовать ли мир (mm8; по умолчанию 1, без видеокарты ничего не меняет)
//   cull [ccw|cw|none]  какие грани отбрасывать у односторонних материалов (mm8; по умолчанию ccw, как у движка)
//   tex [сторона] [МБ]  текстуры (mm9): наибольшая сторона (0 - без текстур; по умолчанию 512) и сколько мегабайт
//                       видеопамяти можно занять их массивами (по умолчанию 1024); со следующего lw_open
//   accept [мс]         сколько времени кадра можно тратить на приём прочитанного и запись в буферы (mm9; по
//                       умолчанию 2): больше - мир появляется быстрее, кадры при этом длиннее; со следующего lw_open
void command(const char* name, const char* args);

// ---- сторона видеокарты (mm8, LW3d)
// Буферы потока данных: 0 - вершины (24 байта), 1 - индексы (u32), 2 - матрицы расстановок (12 float).
// Зовутся из frame(), то есть из потока рендера. resize: буфер должен вместить столько единиц, прежнее содержимое
// остаётся на местах; false - буфера нет (мир течёт дальше, но не рисуется).
struct Gpu
{
    bool (*resize)(int pool, std::uint32_t units) = nullptr;
    void (*write)(int pool, std::uint32_t at, const void* data, std::uint32_t count) = nullptr;
    // Текстуры (mm9): массив слоёв одного формата (1 - BC1, 3 - BC3, 7 - BC7) и размера - завести; уровень слоя - записать.
    // Номера массивов идут подряд с нуля и живут до release.
    bool (*tex_array)(int array, int format, std::uint32_t width, std::uint32_t height, std::uint32_t mips, std::uint32_t layers) = nullptr;
    void (*tex_write)(int array, std::uint32_t layer, std::uint32_t mip, std::uint32_t width, std::uint32_t height, const void* data,
        std::uint32_t bytes) = nullptr;
    void (*flush)() = nullptr;   // конец frame(): записи кадра сделаны - буферы привести в состояние чтения
    void (*release)() = nullptr; // мир закрыт: буферы больше не нужны
};

void set_gpu(const Gpu& gpu);

// Один вызов рисования кадра: сетка уровня модели и её расстановки подряд в буфере матриц.
struct DrawItem
{
    std::uint32_t count = 0;             // индексов
    std::uint32_t instances = 0;         // расстановок
    std::uint32_t first = 0;             // первый индекс
    std::int32_t base_vertex = 0;        // первая вершина
    std::uint32_t base_instance = 0;     // первая матрица
    float offset[3] = { 0.f, 0.f, 0.f }; // угол ячейки в координатах мира движка
    float tint = 0.f;                    // цвет по имени материала (LibraryStream.hpp: StreamTint)
    int array = -1;                      // массив текстур (mm9); -1 - текстуры нет или ещё нет: цвет по виду материала
    float layer = 0.f;                   // слой в массиве текстур
    float alpha = 0.f;                   // порог вырезания (0 - нет)
    float lod = 0.f;
    bool two_sided = false; // грани не отбрасывать
};

struct DrawFrame
{
    std::vector<DrawItem> items;
    int cull = 0; // 0 - ccw, 1 - cw, 2 - не отбрасывать
};

// Что рисовать в кадре frame (номер из Camera::frame). false - нечего: мир закрыт, рисование выключено, буферов нет
// или frame() этого кадра не было. Можно звать из другого потока, чем frame().
bool draw_frame(unsigned frame, DrawFrame& out);
// Сколько вызовов и треугольников ушло на видеокарту в этом кадре - для строки состояния.
void draw_done(unsigned frame, std::uint32_t draws, std::uint64_t triangles);

// Раз в кадр, из потока рендера. Мир не открыт - ничего не делает.
void frame(const Camera& camera);

// Перед сносом рендера: остановить рабочие потоки и отпустить мир.
void shutdown();
} // namespace xray::render::lw
