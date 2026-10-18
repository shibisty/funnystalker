#pragma once
// net911 (RS1, doc/resources_plan.md): xrResources - единая точка доступа к ресурсам движка.
//
// Шаг RS1 - только синхронно и поверх существующих загрузчиков: владельцы (рендер, звук, пул моделей) по-прежнему
// создают свои объекты, но путь к файлу ищут, файл открывают и загрузку учитывают здесь. Отсюда - реестр ресурсов
// (что, сколько раз, сколько байт и времени), перепись `res` (-frame_diag), подгрузки в кадре (вне загрузки уровня)
// в лог и `res_dump`. Асинхронность, ручки с заглушкой, кэши и бюджеты - RS2+ (те же точки вызова).
//
// Слой: ниже подсистем (рендер, звук), выше платформы (xrCore) - tools/deps/scan_includes.py, слой "resources".

#include "xrCore/xr_types.h"

#include <cstdint>
#include <functional>

class IReader;

#ifdef XRAY_STATIC_BUILD
#   define XRRESOURCES_API
#else
#   ifdef XRRESOURCES_EXPORTS
#       define XRRESOURCES_API XR_EXPORT
#   else
#       define XRRESOURCES_API XR_IMPORT
#   endif
#endif

namespace xray::resources
{
enum class Kind : std::uint8_t
{
    texture,
    model,
    sound,
    other,
    count
};

[[nodiscard]] XRRESOURCES_API const char* kind_name(Kind kind) noexcept;

// Путь к файлу ресурса по правилам вида (папки поиска по порядку; текстура: $level$, $game_saves$,
// $game_textures$). name - без расширения или с ним; ext - с точкой. false - нет (out не определён)
XRRESOURCES_API bool resolve(Kind kind, const char* name, const char* ext, string_path& out);

// Открыть файл ресурса для чтения (единая точка: позже - очередь ввода-вывода и кэш). name - имя для реестра
// (как его знает владелец), path - путь (после resolve или свой). nullptr - нет файла
[[nodiscard]] XRRESOURCES_API IReader* open(Kind kind, const char* name, const char* path);
XRRESOURCES_API void close(IReader*& reader);

// Учёт одной загрузки ресурса владельцем (RAII): время от создания до разрушения, итоговый размер, отказ.
// Вне загрузки уровня - «подгрузка в кадре» (лог до 64 строк на уровень, перепись `res: in_frame_loads`)
class XRRESOURCES_API LoadScope
{
public:
    LoadScope(Kind kind, const char* name) noexcept;
    ~LoadScope();
    LoadScope(const LoadScope&) = delete;
    LoadScope& operator=(const LoadScope&) = delete;

    void bytes(std::uint64_t value) noexcept { m_bytes = value; } // в памяти/на GPU после загрузки
    void fail() noexcept { m_failed = true; }

private:
    std::uint64_t m_start{};
    std::uint64_t m_bytes{};
    Kind m_kind;
    bool m_failed{};
    char m_name[256]{};
};

// Владелец отпустил ресурс (для резидентности в реестре)
XRRESOURCES_API void released(Kind kind, const char* name) noexcept;

// Загрузка уровня / экран загрузки: подгрузки внутри - не «в кадре». Вложенные пары допустимы
XRRESOURCES_API void loading_begin() noexcept;
XRRESOURCES_API void loading_end() noexcept;
[[nodiscard]] XRRESOURCES_API bool loading() noexcept;
// net912: старт движка (до первого кадра) - тоже загрузка: счётчик начинается с 1, первый кадр его снимает (раз)
XRRESOURCES_API void startup_done() noexcept;

// net918 (RS2): кэш файлов. Заказ - с любого потока: файл ищется (resolve) и читается в память фоновым потоком;
// open() того же ресурса берёт его из памяти (диска в кадре нет). Повторный заказ того же - пропуск. Бюджет памяти -
// 256 МБ, сверх - вытесняются самые старые. prefetch_reset - смена уровня: очередь и кэш очистить
XRRESOURCES_API void prefetch(Kind kind, const char* name, const char* ext);
XRRESOURCES_API void prefetch_reset();

// net919 (RS2): работа на фоновом потоке-загрузчике (по очереди с заказами файлов). Задача не трогает shared_str
// и объекты движка с неатомарными счётчиками - только то, что ей передали
XRRESOURCES_API void run_background(std::function<void()> job);
// поток кадра (запомнен на первом кадре; до него - true)
[[nodiscard]] XRRESOURCES_API bool on_main_thread() noexcept;

// Сводка реестра в лог: по видам (ресурсов, загрузок, МБ, мс, подгрузок в кадре) и самые долгие подгрузки в кадре
XRRESOURCES_API void dump(unsigned top = 20);
} // namespace xray::resources
