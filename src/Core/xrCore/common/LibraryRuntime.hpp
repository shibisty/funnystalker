#pragma once
// mm5 (doc/library_plan.md LW3b): мир библиотеки в работе.
//
// Одна вещь, которую зовёт рендер раз в кадр: открыть мир (папка библиотеки, часть, название), каждый кадр дать
// камеру - получить команды кадра. Внутри - владелец потока (LibraryOwner.hpp) и свои рабочие потоки: задания на
// чтение уходят им, готовое принимается в потоке, который зовёт step, не дольше отведённого на кадр времени.
// Здесь же - где искать библиотеку и её миры по тому, что дал пользователь (файл проекта, папка проекта, moviedata).
// Видеокарты нет: рендер - OwnerSink. Только стандартная библиотека.
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "LibraryArchive.hpp"
#include "LibraryOwner.hpp"

namespace xray::library
{
// ---------------------------------------------------------------------------------------------- где лежит мир
struct WorldPlace
{
    std::string dir;    // папка библиотеки (moviedata_<id>)
    std::string prefix; // часть библиотеки ("" или "extra/<набор>")
    std::string world;  // название мира (worlds/<world>/)
};

// Папка библиотеки по тому, что дали: файл проекта (.smm), папка проекта или сама moviedata_<id>. "" - не нашлась.
inline std::string library_dir(const std::string& given)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path p = fs_path(given);
    if (fs::is_regular_file(p, ec))
        p = p.parent_path();
    if (!fs::is_directory(p, ec))
        return {};
    const auto holds_library = [&](const fs::path& dir)
    {
        if (fs::is_directory(dir / "rawdata", ec))
            return true;
        for (const auto& it : fs::directory_iterator(dir, ec))
        {
            const std::string name = fs_utf8(it.path().filename());
            if (name.size() >= 13 && name.compare(0, 7, "rawdata") == 0 && name.compare(name.size() - 5, 5, ".zstd") == 0)
                return true;
        }
        return false;
    };
    if (holds_library(p))
        return fs_utf8(p);
    std::vector<std::string> found;
    for (const auto& it : fs::directory_iterator(p, ec))
    {
        const std::string name = fs_utf8(it.path().filename());
        if (name.compare(0, 10, "moviedata_") == 0 && fs::is_directory(it.path(), ec) && holds_library(it.path()))
            found.push_back(fs_utf8(it.path()));
    }
    std::sort(found.begin(), found.end());
    return found.empty() ? std::string() : found.front();
}

// Миры библиотеки - по файлам worlds/<мир>/world.ltx в архивах и россыпью (в корне и в наборах extra/<набор>).
inline std::vector<WorldPlace> find_worlds(const std::string& dir)
{
    namespace fs = std::filesystem;
    std::set<std::pair<std::string, std::string>> found;
    // "[часть/]worlds/<мир>/world.ltx" -> (часть, мир)
    const auto take = [&](const std::string& path)
    {
        static const std::string tail = "/world.ltx", mid = "worlds/";
        if (path.size() <= tail.size() || path.compare(path.size() - tail.size(), tail.size(), tail) != 0)
            return;
        const std::string head = path.substr(0, path.size() - tail.size());
        const std::size_t slash = head.rfind('/');
        if (slash == std::string::npos || slash + 1 >= head.size())
            return;
        const std::string before = head.substr(0, slash + 1); // "[часть/]worlds/"
        if (before.size() < mid.size() || before.compare(before.size() - mid.size(), mid.size(), mid) != 0)
            return;
        std::string part = before.substr(0, before.size() - mid.size());
        if (!part.empty() && part.back() == '/')
            part.pop_back();
        else if (!part.empty())
            return; // "xworlds/" - не то
        found.insert({ part, head.substr(slash + 1) });
    };
    Library library;
    if (!library.open(dir))
        return {};
    for (const auto& archive : library.archives())
        for (const ArchiveEntry& e : archive->entries())
            take(e.path);
    std::error_code ec;
    const fs::path loose = fs_path(dir) / "rawdata";
    const auto scan = [&](const fs::path& root, const std::string& part)
    {
        for (const auto& it : fs::directory_iterator(root / "worlds", ec))
            if (fs::is_regular_file(it.path() / "world.ltx", ec))
                found.insert({ part, fs_utf8(it.path().filename()) });
    };
    scan(loose, {});
    for (const auto& it : fs::directory_iterator(loose / "extra", ec))
        if (fs::is_directory(it.path(), ec))
            scan(it.path(), "extra/" + fs_utf8(it.path().filename()));
    std::vector<WorldPlace> out;
    for (const auto& f : found)
        out.push_back({ dir, f.first, f.second });
    return out;
}

// ---------------------------------------------------------------------------------------------- мир в работе
struct RuntimeOptions
{
    unsigned threads = 2;   // рабочих потоков чтения и разбора
    double accept_ms = 2.0; // столько времени кадра можно тратить на приём готового (один результат принимается всегда)
    OwnerLimits limits;
};

struct RuntimeStats
{
    std::uint64_t steps = 0;                              // кадров
    std::uint64_t jobs = 0;                               // выдано заданий
    std::uint64_t accepted = 0;                           // принято результатов
    std::uint64_t refused = 0;                            // из них не нашлось места
    std::uint64_t missing = 0;                            // файла нет или он испорчен
    std::uint64_t bytes = 0;                              // принято данных, байт
    std::uint64_t read_bytes = 0;                         // прочитано файлов ради этого, байт
    std::uint64_t unpacked_bytes = 0;                     // распаковано из архивов: у файла в общем кадре - весь кадр
    double job_ms = 0.0;                                  // время заданий в рабочих потоках, в сумме
    std::int64_t selects = 0;                             // сколько раз делался отбор (не каждый кадр: reselect в LibraryOwner.hpp)
    std::size_t waiting = 0, ready = 0;                   // заданий ждёт потока, результатов ждёт приёма
    std::size_t in_work = 0;                              // выдано и ещё не принято
    std::size_t cells = 0, cells_total = 0;               // ячеек в памяти, ячеек в мире
    std::size_t levels = 0;                               // уровней моделей в буферах
    std::size_t models = 0, unknown = 0;                  // моделей с заголовком, моделей, о которых ещё не спрашивали
    double ask_ms = 0.0, accept_ms = 0.0, frame_ms = 0.0; // последний кадр
    double worst_ms = 0.0;                                // самый долгий step
    FrameStats frame;                                     // команды последнего кадра
    WorldOwner::GroundStats ground;                       // mm12: земля - плиток в мире, лежит, нарисовано в последнем кадре
    bool settled = false;                                 // читать больше нечего: всё, что просит камера, лежит
};

class WorldRuntime
{
public:
    WorldRuntime() = default;
    WorldRuntime(const WorldRuntime&) = delete;
    WorldRuntime& operator=(const WorldRuntime&) = delete;

    ~WorldRuntime()
    {
        close();
    }

    // Открыть мир. sink - рендер; живёт дольше, чем мир открыт. false - не открылся, error говорит почему.
    bool open(const WorldPlace& place, OwnerSink& sink, std::string& error, const RuntimeOptions& options = {})
    {
        close();
        error.clear();
        if (!m_library.open(place.dir, place.prefix))
        {
            error = "no library folder: " + place.dir;
            return false;
        }
        const std::string root = "worlds/" + place.world + "/";
        std::vector<std::uint8_t> ltx, cells, mats;
        if (!m_library.read(root + "world.ltx", ltx) || !m_library.read(root + "cells.json", cells))
        {
            error = "no world '" + place.world + "' in " + place.dir + (place.prefix.empty() ? std::string() : " (" + place.prefix + ")");
            m_library = Library();
            return false;
        }
        Manifest manifest;
        if (!read_manifest(text_of(ltx), text_of(cells), manifest))
        {
            error = "the world's manifest is damaged: " + root;
            m_library = Library();
            return false;
        }
        m_index.build(manifest);
        StreamMaterials materials;
        if (m_library.read(root + "materials.json", mats))
            read_materials(text_of(mats), materials);
        m_place = place;
        m_options = options;
        m_stats = RuntimeStats();
        m_stats.cells_total = m_index.size();
        m_owner = std::make_unique<WorldOwner>(m_index, std::move(materials), sink, options.limits);
        open_ground(root, place.world, manifest);
        m_stop = false;
        const unsigned threads = (std::max)(options.threads, 1u);
        for (unsigned k = 0; k < threads; ++k)
            m_threads.emplace_back(
                [this]
                {
                    work();
                });
        return true;
    }

    // Остановить потоки и отпустить мир. Рендер сам решает, что делать с тем, что лежит в его буферах.
    void close()
    {
        {
            std::lock_guard<std::mutex> lock(m_lock);
            m_stop = true;
            m_jobs.clear();
        }
        m_wake.notify_all();
        for (std::thread& t : m_threads)
            if (t.joinable())
                t.join();
        m_threads.clear();
        m_results.clear();
        m_owner.reset();
        m_commands.clear();
        m_records.clear();
        m_runs.clear();
        m_library = Library();
    }

    bool is_open() const
    {
        return m_owner != nullptr;
    }

    // Кадр: принять готовое (не дольше accept_ms), отпустить дальнее и попросить нужное, собрать команды.
    // planes и origin - как у Stream::frame. Зовётся из одного потока - того же, в котором живёт рендер.
    FrameStats step(const OwnerView& view, const double* planes, std::size_t plane_count, const double origin[3])
    {
        if (!m_owner)
            return {};
        using clock = std::chrono::steady_clock;
        const auto ms = [](clock::time_point from)
        {
            return std::chrono::duration<double, std::milli>(clock::now() - from).count();
        };
        const clock::time_point start = clock::now();
        // 1. готовое
        std::deque<LoadResult> ready;
        {
            std::lock_guard<std::mutex> lock(m_lock);
            ready.swap(m_results);
        }
        std::size_t taken = 0;
        while (taken < ready.size() && (taken == 0 || ms(start) < m_options.accept_ms))
        {
            LoadResult& r = ready[taken++];
            const std::uint64_t size = r.file.size() +
                r.level.vertices.size() * sizeof(MeshVertex) +
                r.level.indices.size() * 4 +
                r.cell.mats.size() * sizeof(float) +
                r.ground.vertices.size() * sizeof(MeshVertex) +
                r.ground.indices.size() * 4;
            m_stats.missing += r.ok ? 0u : 1u;
            m_stats.read_bytes += r.read_bytes;
            m_stats.job_ms += r.ms;
            if (m_owner->accept(std::move(r)))
                m_stats.bytes += size;
            else
                ++m_stats.refused;
            ++m_stats.accepted;
        }
        if (taken < ready.size()) // не успели: остальное - первым в следующем кадре
        {
            std::lock_guard<std::mutex> lock(m_lock);
            for (std::size_t k = ready.size(); k > taken; --k)
                m_results.push_front(std::move(ready[k - 1]));
        }
        m_stats.accept_ms = ms(start);
        // 2. что нужно камере
        const clock::time_point asked = clock::now();
        std::vector<LoadJob> jobs = m_owner->ask(view);
        m_stats.jobs += jobs.size();
        const bool nothing_asked = jobs.empty();
        if (!jobs.empty())
        {
            {
                std::lock_guard<std::mutex> lock(m_lock);
                for (LoadJob& j : jobs)
                    m_jobs.push_back(std::move(j));
            }
            m_wake.notify_all();
        }
        m_stats.ask_ms = ms(asked);
        // 3. команды кадра
        const clock::time_point framed = clock::now();
        m_stats.frame = m_owner->frame(view.cam, planes, plane_count, origin, m_commands, m_records, m_runs);
        m_stats.frame_ms = ms(framed);
        // счётчики
        {
            std::lock_guard<std::mutex> lock(m_lock);
            m_stats.waiting = m_jobs.size();
            m_stats.ready = m_results.size();
        }
        ++m_stats.steps;
        m_stats.in_work = m_owner->in_work();
        m_stats.cells = m_owner->cells();
        m_stats.levels = m_owner->meshes();
        m_stats.models = m_owner->stream().stats().models;
        m_stats.unknown = m_owner->stream().stats().unknown;
        m_stats.selects = m_owner->stream().tick();
        m_stats.ground = m_owner->ground_stats();
        m_stats.unpacked_bytes = m_library.unpacked_bytes();
        // просьбы, которым нет места в буферах, остаются просьбами - но читать по ним нечего: это тоже покой
        m_stats.settled = nothing_asked && m_stats.in_work == 0;
        m_stats.worst_ms = (std::max)(m_stats.worst_ms, ms(start));
        return m_stats.frame;
    }

    // Команды последнего кадра: аргументы вызовов, запись на вызов, прогоны по (проход, массив текстур).
    const std::vector<DrawCommand>& commands() const
    {
        return m_commands;
    }

    const std::vector<DrawRecord>& records() const
    {
        return m_records;
    }

    const std::vector<DrawRun>& runs() const
    {
        return m_runs;
    }

    // mm14: команды того же отбора для другой пирамиды (каскад тени солнца); кадр камеры не трогает. Зовётся из
    // любого потока, но не одновременно со step (вызывающий держит свой замок).
    FrameStats frame_for(const double cam[3], const double* planes, std::size_t plane_count, const double origin[3], std::vector<DrawCommand>& commands,
        std::vector<DrawRecord>& records, std::vector<DrawRun>& runs, std::vector<WorldOwner::GroundDraw>& extra) const
    {
        commands.clear();
        records.clear();
        runs.clear();
        extra.clear();
        return m_owner ? m_owner->frame_for(cam, planes, plane_count, origin, commands, records, runs, extra) : FrameStats();
    }

    // mm13: плитки земли последнего кадра - что о каждой нужно шейдеру земли (команды земли идут в конце кадра подряд).
    const std::vector<WorldOwner::GroundDraw>& ground_draws() const
    {
        static const std::vector<WorldOwner::GroundDraw> none;
        return m_owner ? m_owner->ground_draws() : none;
    }

    const RuntimeStats& stats() const
    {
        return m_stats;
    }

    const WorldPlace& place() const
    {
        return m_place;
    }

    const CellIndex& index() const
    {
        return m_index;
    }

    WorldOwner& owner() // бюджет, места в буферах; только пока мир открыт
    {
        return *m_owner;
    }

    const WorldOwner& owner() const
    {
        return *m_owner;
    }

private:
    static std::string_view text_of(const std::vector<std::uint8_t>& data)
    {
        return { reinterpret_cast<const char*>(data.data()), data.size() };
    }

    // mm12: земля мира - список плиток папки terrain и одна прочитанная плитка-образец: по ней видна общая сетка
    // (LibraryGround.hpp). Нет плиток или образец не читается - мир без земли.
    void open_ground(const std::string& root, const std::string& world, const Manifest& manifest)
    {
        std::vector<std::pair<int, int>> tiles;
        for (const std::string& name : m_library.list(root + "terrain", ".hf"))
        {
            int bx = 0, by = 0;
            if (parse_tile_name(name, bx, by))
                tiles.emplace_back(bx, by);
        }
        GroundGrid grid;
        std::vector<std::uint8_t> data;
        Tile sample;
        for (std::size_t k = 0; k < tiles.size() && k < 4 && !grid.valid(); ++k) // первая читаемая из первых
            if (m_library.read(tile_path(world, tiles[k].first, tiles[k].second), data) && read_tile(data.data(), data.size(), sample))
                grid.from(sample);
        if (!grid.valid())
            return;
        std::vector<GroundLayer> layers; // mm13: слои земли - по ним плитки с масками рисуются резко
        if (m_library.read(root + "terrain/layers.json", data))
            read_ground_layers(text_of(data), layers);
        m_owner->set_ground(world, grid, tiles, manifest.bounds, std::move(layers));
    }

    void work() // рабочий поток: взять задание, прочитать и разобрать, положить результат
    {
        const ReadFile read = [this](const std::string& rel, std::vector<std::uint8_t>& out)
        {
            return m_library.read(rel, out);
        };
        for (;;)
        {
            LoadJob job;
            {
                std::unique_lock<std::mutex> lock(m_lock);
                m_wake.wait(lock,
                    [this]
                    {
                        return m_stop || !m_jobs.empty();
                    });
                if (m_stop)
                    return;
                job = std::move(m_jobs.front());
                m_jobs.pop_front();
            }
            LoadResult result = run_job(job, read);
            std::lock_guard<std::mutex> lock(m_lock);
            if (m_stop)
                return;
            m_results.push_back(std::move(result));
        }
    }

    WorldPlace m_place;
    RuntimeOptions m_options;
    Library m_library;
    CellIndex m_index;
    std::unique_ptr<WorldOwner> m_owner;
    std::vector<std::thread> m_threads;
    std::mutex m_lock;
    std::condition_variable m_wake;
    std::deque<LoadJob> m_jobs;       // ждут рабочего потока
    std::deque<LoadResult> m_results; // ждут приёма
    bool m_stop = true;
    RuntimeStats m_stats;
    std::vector<DrawCommand> m_commands;
    std::vector<DrawRecord> m_records;
    std::vector<DrawRun> m_runs;
};

// ---------------------------------------------------------------------------------------------- камера движка
// Камера, как её знает рендер: место (в мире библиотеки, double), три оси, тангенсы половин углов, высота кадра.
struct RuntimeCamera
{
    double pos[3] = { 0.0, 0.0, 0.0 };
    double forward[3] = { 0.0, 0.0, 1.0 }, right[3] = { 1.0, 0.0, 0.0 }, up[3] = { 0.0, 1.0, 0.0 };
    double tan_x = 1.0, tan_y = 0.5625; // половина угла по горизонтали и по вертикали
    double height = 1080.0;             // высота кадра, пикселей
    double extent = 100000.0;           // дальняя плоскость, м
};

// Тангенс угла одного пикселя: по нему поток выбирает уровни моделей.
inline double tan_pixel_of(const RuntimeCamera& c)
{
    return 2.0 * c.tan_y / (std::max)(c.height, 1.0);
}

// Плоскости вида для Stream::frame (пять, по четыре числа).
inline std::array<double, 20> planes_of(const RuntimeCamera& c)
{
    return frustum_planes(c.forward, c.right, c.up, c.tan_x, c.tan_y, c.extent);
}
} // namespace xray::library
