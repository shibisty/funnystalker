// xrPreview - просмотр моделей отдельно от игры.
//
// Зачем отдельная библиотека, а не код в хосте на питоне: разбор .ogf, скелет и
// скиннинг - это работа, которую нельзя делать в питоне быстро, и которую нельзя
// делать наугад. Здесь она написана один раз на C++, с раскладкой вершин,
// проверенной на настоящих файлах всех трёх игр (см. ogf.cpp).
//
// Зачем не движок: движок умеет всё это лучше, но он тянет за собой рендер,
// уровень и своё окно. Просмотрщик модели должен открываться до запуска игры и
// не зависеть от того, загружен ли уровень. По той же причине библиотека не
// зависит и от xrCore.dll - ей нечего инициализировать.
//
// Библиотека НИЧЕГО не рисует сама. Она отдаёт готовую геометрию - позиции,
// нормали, UV, имена текстур, - а рисует хост. Так граница проходит по данным, а
// не по картинке: хост волен показывать это чем угодно, от QPainter до GPU.
//
// Порядок работы за кадр:
//     xrp_pose(model, motion, time);              // одна поза на всю модель
//     для каждой части: xrp_mesh_geometry(...);   // забрать её вершины
// UV и индексы от позы не зависят - их достаточно забрать один раз и дальше
// передавать сюда нули.

#pragma once

// Не только ради Windows: без этой ветки файл нельзя даже синтаксически
// проверить компилятором, отличным от MSVC, а проверять его чем-то надо.
#if defined(_WIN32)
#   ifdef XRPREVIEW_EXPORTS
#       define XRPREVIEW_API __declspec(dllexport)
#   else
#       define XRPREVIEW_API __declspec(dllimport)
#   endif
#else
#   define XRPREVIEW_API
#endif

#include <cstdint>

extern "C"
{

// Дескриптор загруженной модели. 0 - неудача.
typedef uint32_t xrp_model;

// Загрузить .ogf по полному пути.
//
// meshes_root - каталог gamedata\meshes той же сборки: оттуда берутся внешние
// файлы анимаций .omf, на которые ссылается модель. Можно передать nullptr -
// тогда каталог ищется вверх по пути самой модели, что верно для всех трёх игр.
//
// Возвращает 0, если файл не открылся, не тот формат или в нём нет рисуемой
// геометрии; причину скажет xrp_last_error().
XRPREVIEW_API xrp_model xrp_load(const char* path, const char* meshes_root);
XRPREVIEW_API void xrp_free(xrp_model model);

// Габарит из заголовка: шесть float - минимум и максимум.
XRPREVIEW_API int xrp_bbox(xrp_model model, float* out6);

// Сколько частей у модели. Часть - это одна текстура и один набор треугольников.
XRPREVIEW_API int xrp_mesh_count(xrp_model model);

// Имя текстуры части, как оно записано в файле (без пути к gamedata и без
// расширения). Возвращает длину, включая ноль; buffer может быть нулевым для замера.
XRPREVIEW_API int xrp_mesh_texture(xrp_model model, int mesh, char* buffer, int size);

XRPREVIEW_API int xrp_vertex_count(xrp_model model, int mesh);
XRPREVIEW_API int xrp_index_count(xrp_model model, int mesh);

// Сколько костей в скелете - для отладки и для оценки стоимости позы.
XRPREVIEW_API int xrp_bone_count(xrp_model model);

// --- анимации ---------------------------------------------------------------

XRPREVIEW_API int xrp_motion_count(xrp_model model);
XRPREVIEW_API int xrp_motion_name(xrp_model model, int motion, char* buffer, int size);

// Длина в секундах и в кадрах. Кадры идут по 30 в секунду - это константа
// формата (SAMPLE_FPS в движке), а не настройка.
XRPREVIEW_API float xrp_motion_length(xrp_model model, int motion);
XRPREVIEW_API int xrp_motion_frames(xrp_model model, int motion);

// 1 - анимация зациклена, 0 - играет один раз и замирает (флаг esmStopAtEnd).
// Просмотрщик всё равно волен крутить её по кругу; это подсказка, а не запрет.
XRPREVIEW_API int xrp_motion_loops(xrp_model model, int motion);

// Поставить модель в позу: анимация motion в момент time (секунды). motion = -1
// или модель без анимаций - поза покоя. Время за пределами длины заворачивается
// по кругу, как это делает движок.
//
// Один вызов пересчитывает кости и заново скиннит ВСЕ части. Дальше геометрию
// частей можно забирать сколько угодно раз без пересчёта.
XRPREVIEW_API int xrp_pose(xrp_model model, int motion, float time);

// --- геометрия --------------------------------------------------------------

// Геометрия части в один заход, в текущей позе. Каждый указатель может быть
// нулевым, если эти данные не нужны: позиции - 3 float на вершину, нормали - 3,
// UV - 2, индексы - по одному uint16 на вершину треугольника.
//
// Один вызов на часть, а не по вершине: через ctypes каждый вызов стоит дороже
// самих данных, и покадровая выборка по одной вершине была бы медленнее того
// питоновского разбора, ради ухода от которого всё и затевалось.
XRPREVIEW_API int xrp_mesh_geometry(xrp_model model, int mesh,
    float* positions, float* normals, float* uvs, uint16_t* indices);

// --- данные для рисования на GPU (net1404) -----------------------------------
//
// Хост с OpenGL/D3D скиннит сам, в вершинном шейдере: ему нужны вершины в позе
// привязки, номера костей с весами и матрицы костей на кадр. Это дешевле
// xrp_pose + xrp_mesh_geometry: на кадр считаются только кости, вершины лежат
// в видеопамяти.

// Имя шейдера части, как в файле ("models\\model", "models\\model_aref" ...). По
// нему хост решает, резать ли по альфе. Договор о буфере - как у xrp_mesh_texture.
XRPREVIEW_API int xrp_mesh_shader(xrp_model model, int mesh, char* buffer, int size);

// Вершины части в позе привязки, от позы не зависят. Любой указатель может быть
// нулевым. positions, normals - по 3 float на вершину; tangents - 4 (xyz и знак
// бинормали: B = cross(N, T) * w), посчитаны по развёртке; bones - 4 uint16;
// weights - 4 float, в сумме 1, неиспользуемые связи - вес 0.
XRPREVIEW_API int xrp_mesh_skin(xrp_model model, int mesh,
    float* positions, float* normals, float* tangents, uint16_t* bones, float* weights);

// Кость: имя (договор о буфере общий) и номер родителя, -1 у корня и у неверного номера.
XRPREVIEW_API int xrp_bone_name(xrp_model model, int bone, char* buffer, int size);
XRPREVIEW_API int xrp_bone_parent(xrp_model model, int bone);

// Поставить в позу только кости, без пересчёта вершин на ЦП. Время заворачивается
// как в xrp_pose. Геометрия xrp_mesh_geometry при этом остаётся от последнего xrp_pose.
XRPREVIEW_API int xrp_pose_bones(xrp_model model, int motion, float time);

// Матрицы скиннинга текущей позы: 16 float на кость, раскладка движка (строки -
// оси, четвёртая строка - перенос, точка умножается слева). Те же 16 чисел,
// прочитанные по столбцам, - матрица для умножения точки справа (OpenGL), без
// транспонирования. Возвращает число костей; out может быть нулевым.
XRPREVIEW_API int xrp_bone_matrices(xrp_model model, float* out16);

// Положения суставов в текущей позе, 3 float на кость, в пространстве модели -
// чтобы нарисовать скелет линиями кость-родитель. Возвращает число костей.
XRPREVIEW_API int xrp_bone_positions(xrp_model model, float* out3);

// Последняя ошибка словами. Пустая строка - ошибки не было.
XRPREVIEW_API const char* xrp_last_error();

}
