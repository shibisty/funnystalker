#pragma once
// net1373 (NG1a, doc/ng_plan.md): граф кадра NG - описание. Фазы кадра (rp_*, таблица CRender::Render) получают
// объявленные входы и выходы (логические ресурсы: zbuffer, gbuf, view_z, accum...). Поведение кадра не меняется:
//   ng_graph 1 - один раз вывести в лог порядок фаз, связи «кто пишет - кто читает» и проблемы (чтение без записи);
//   ng_graph 2 - на один кадр записать, какие цели рендера и глубины каждая фаза привязывала (CBackend::set_RT/set_ZB),
//                и сверить с объявленными выходами (лишнее / объявленное, но не привязанное).
// Основа для кластеров (NG2), барьеров из графа и bindless (NG1b).

namespace xray::render::RENDER_NAMESPACE::ng
{
// in - читает; out - пишет (производит); bind - привязывает как цель/глубину без производства (тест глубины, запросы,
// захват). Логические ресурсы - строки (zbuffer, gbuf, view_z, ...), см. ng_frame_graph.cpp
struct Decl
{
    pcstr name;
    pcstr in[12];
    pcstr out[12];
    pcstr bind[8];
};

// net1374 (NG1b): узел графа NG, который не входит в таблицу фаз DG: исполняется сразу после фазы `after`
// (run_frame_phases), с маркером GPU, переписью ЦП и описанием в графе (ng_graph 1/2). Так NG добавляет свои проходы
// (сетка кластеров, NG2) без правки таблицы фаз. Структура - статическая (живёт до ClearEnv).
struct Node
{
    Decl decl;
    pcstr after; // имя фазы, после которой исполняется
    bool (*enabled)(); // nullptr - всегда
    void (*run)();
};

void register_node(const Node* node); // SetupEnv модуля
void clear_nodes(); // ClearEnv модуля
void register_builtin_nodes();
int nodes_after(pcstr phase, const Node** out, int max); // узлы, включённые сейчас, после фазы

extern int ps_ng_graph; // консоль `ng_graph` 0..2
extern int ps_ng_test_node; // консоль `ng_test_node` 0/1: пробный узел (без работы) - проверка встраивания
extern bool g_trace; // идёт запись привязок целей (ng_graph 2, один кадр)

void frame_begin(); // начало кадра уровня (CRender::Render, до фаз)
void frame_end(); // конец кадра: сверка и сброс ng_graph
void phase_enter(pcstr name); // run_frame_phases
void phase_exit();
void note_rt(const void* rtv); // CBackend::set_RT, только при g_trace
void note_zb(const void* dsv); // CBackend::set_ZB, только при g_trace

void dump_graph(); // порядок, связи, проблемы
} // namespace xray::render::RENDER_NAMESPACE::ng
