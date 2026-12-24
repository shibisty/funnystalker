#pragma once
// mm4 (doc/library_plan.md LW3a): владелец потока мира без видеокарты.
//
// Всё, что стоит между потоком (LibraryStream.hpp) и рендером, кроме самих вызовов рисования: какие файлы читать
// сейчас и сколько их держать в работе, разбор прочитанного (в любом потоке), место в общих буферах вершин,
// индексов и матриц (кусками, с возвратом), вытеснение простаивающего, бюджет треугольников. Перенос из окна
// просмотра мувимейкера (suu/ui/world_view.py: Pool, _ask, _pump, _room, бюджет).
//
// Потоков и файлов здесь нет. Владелец отдаёт задания (ask), их выполняет кто угодно и где угодно (run_job - чистая
// функция: чтение через обратный вызов и разбор), результат принимается в потоке рендера (accept) - там выдаётся
// место в буферах и данные уходят в OwnerSink, который и есть рендер. Так чтение можно отдать менеджеру ресурсов
// движка (resources_plan.md, RS4-RS5), а в тестах выполнять на месте. Только стандартная библиотека.
#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "LibraryStream.hpp"
#include "LibraryTexture.hpp"

namespace xray::library
{
// ---------------------------------------------------------------------------------------------- место в буфере
// Буфер видеокарты, который раздаётся кусками: модели и ячейки приходят и уходят. Единица - вершина, индекс или
// матрица; сам буфер держит рендер, здесь только учёт.
class RangePool
{
public:
    static constexpr std::uint32_t none = 0xFFFFFFFFu;

    RangePool(std::uint32_t units, std::uint32_t most) : m_size(units), m_most(most < units ? units : most)
    {
        if (units)
            m_free.emplace_back(0u, units);
    }

    // Первый подходящий кусок. none - места нет.
    std::uint32_t alloc(std::uint32_t n)
    {
        for (std::size_t k = 0; k < m_free.size(); ++k)
        {
            if (m_free[k].second < n)
                continue;
            const std::uint32_t at = m_free[k].first;
            if (m_free[k].second == n)
                m_free.erase(m_free.begin() + static_cast<std::ptrdiff_t>(k));
            else
                m_free[k] = { at + n, m_free[k].second - n };
            m_used += n;
            return at;
        }
        return none;
    }

    // Вернуть кусок; соседние свободные сливаются.
    void release(std::uint32_t at, std::uint32_t n)
    {
        if (!n)
            return;
        m_used -= n;
        insert(at, n);
    }

    // Вдвое больше (или сколько нужно), но не больше предела. true - размер вырос: рендер должен завести буфер
    // такого размера и перенести в него старое.
    bool grow(std::uint32_t need)
    {
        const std::uint64_t twice = static_cast<std::uint64_t>(m_size) * 2, exact = static_cast<std::uint64_t>(m_size) + need;
        const std::uint64_t want = twice > exact ? twice : exact;
        const std::uint32_t next = want > m_most ? m_most : static_cast<std::uint32_t>(want);
        if (next <= m_size)
            return false;
        insert(m_size, next - m_size);
        m_size = next;
        return true;
    }

    // Найдётся ли место под n единиц - свободным куском или ростом буфера (alloc или grow + alloc удадутся).
    bool fits(std::uint32_t n) const
    {
        for (const auto& f : m_free)
            if (f.second >= n)
                return true;
        const std::uint64_t twice = static_cast<std::uint64_t>(m_size) * 2, exact = static_cast<std::uint64_t>(m_size) + n;
        const std::uint64_t want = twice > exact ? twice : exact;
        const std::uint64_t next = want > m_most ? m_most : want;
        const std::uint64_t tail = (!m_free.empty() && m_free.back().first + m_free.back().second == m_size) ? m_free.back().second : 0u;
        return next > m_size && next - m_size + tail >= n;
    }

    std::uint32_t size() const
    {
        return m_size;
    }

    std::uint32_t most() const
    {
        return m_most;
    }

    std::uint32_t used() const
    {
        return m_used;
    }

    const std::vector<std::pair<std::uint32_t, std::uint32_t>>& free_ranges() const
    {
        return m_free;
    }

private:
    void insert(std::uint32_t at, std::uint32_t n)
    {
        std::size_t lo = 0, hi = m_free.size();
        while (lo < hi)
        {
            const std::size_t mid = (lo + hi) / 2;
            if (m_free[mid].first < at)
                lo = mid + 1;
            else
                hi = mid;
        }
        m_free.insert(m_free.begin() + static_cast<std::ptrdiff_t>(lo), { at, n });
        if (lo + 1 < m_free.size() && m_free[lo].first + m_free[lo].second == m_free[lo + 1].first)
        {
            m_free[lo].second += m_free[lo + 1].second;
            m_free.erase(m_free.begin() + static_cast<std::ptrdiff_t>(lo) + 1);
        }
        if (lo > 0 && m_free[lo - 1].first + m_free[lo - 1].second == m_free[lo].first)
        {
            m_free[lo - 1].second += m_free[lo].second;
            m_free.erase(m_free.begin() + static_cast<std::ptrdiff_t>(lo));
        }
    }

    std::vector<std::pair<std::uint32_t, std::uint32_t>> m_free; // (начало, длина), по возрастанию начала
    std::uint32_t m_size, m_most, m_used = 0;
};

// ---------------------------------------------------------------------------------------------- бюджет
// Бюджет треугольников кадра: когда картинка тяжела, первой уступает трава, потом мелкое; когда легка - возвращаются
// в обратном порядке. Числа - как в окне просмотра мувимейкера.
struct TriangleBudget
{
    std::uint64_t triangles = 6000000; // столько треугольников в кадре картинка старается не превышать
    double min_scale = 1.0;            // на что умножается наименьший размер на экране (min_px)
    double grass = 1.0;                // какая доля травы остаётся

    void update(std::uint64_t drawn)
    {
        const double limit = static_cast<double>(triangles);
        if (static_cast<double>(drawn) > limit)
        {
            if (grass > 0.05)
                grass = (std::max)(grass * 0.85, 0.05);
            else
                min_scale = (std::min)(min_scale * 1.15, 40.0);
        }
        else if (static_cast<double>(drawn) < limit * 0.6)
        {
            if (min_scale > 1.0)
                min_scale = (std::max)(min_scale / 1.1, 1.0);
            else if (grass < 1.0)
                grass = (std::min)(grass * 1.1, 1.0);
        }
    }
};

// ---------------------------------------------------------------------------------------------- файлы текстур
// Где в части библиотеки лежит текстура, которую называет часть модели ("/Game/.../T_x_D#hash" ->
// "textures/s2/.../t_x_d.dds"); "" - текстуры нет. Правило имён - декомпилятора S.T.A.L.K.E.R. 2 в мувимейкере.
inline std::string texture_path(std::string_view ref)
{
    if (ref.empty())
        return {};
    const auto strip = [](std::string& s)
    {
        if (s.compare(0, 6, "/game/") == 0)
        {
            s.erase(0, 6);
            if (s.compare(0, 11, "_stalker_2/") == 0)
                s.erase(0, 11);
        }
        while (!s.empty() && s.front() == '/')
            s.erase(0, 1);
        while (!s.empty() && s.back() == '/')
            s.pop_back();
    };
    std::string p(ref.substr(0, ref.find('#')));
    for (char& c : p)
        c = (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c;
    if (p.compare(0, 4, "mat:") == 0) // запечённый вид материала
    {
        std::string q = p.substr(4);
        q = q.substr(0, q.find('@'));
        strip(q);
        p = "mat/" + q;
    }
    strip(p);
    std::string key;
    bool gap = false;
    for (const char c : p)
    {
        const bool good = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || c == '_' || c == '/';
        if (good)
            key += c;
        else if (!gap)
            key += '_';
        gap = !good;
    }
    return "textures/s2/" + key + ".dds";
}

// ---------------------------------------------------------------------------------------------- задания
enum class LoadKind : int
{
    Cell = 0,   // ячейка: расстановки группами
    Model = 1,  // модель, о которой ещё ничего не известно: заголовок и самый грубый уровень
    Mesh = 2,   // уровень известной модели
    Texture = 3 // файл текстуры как есть
};

struct LoadJob
{
    LoadKind kind = LoadKind::Cell;
    int cell = -1;    // Cell: номер ячейки в CellIndex
    std::string key;  // Model, Mesh: ключ модели; Texture: как текстуру называет часть модели
    int lod = -1;     // Mesh: уровень
    int texture = -1; // Texture: номер текстуры в потоке
    std::string rel;  // файл от корня части библиотеки ("" - читать нечего)
    // Texture: не 0 - в потоке чтения сделать из файла картинку рендеру не больше этой стороны (LibraryTexture.hpp)
    std::uint32_t texture_side = 0;
};

struct LoadResult
{
    LoadJob job;
    bool ok = false;                // файл прочитан и разобран
    LoadedCell cell;                // Cell
    MeshHead head;                  // Model, Mesh
    int lod = 0;                    // какой уровень прочитан
    MeshLod level;                  // его вершины (как лягут в буфер) и индексы
    std::vector<IndexRange> ranges; // индексы частей внутри уровня
    std::vector<std::uint8_t> file; // Texture: байты файла (job.texture_side == 0)
    TextureImage image;             // Texture: картинка рендеру (job.texture_side > 0)
    std::uint64_t read_bytes = 0;   // сколько байт файла прочитано (и распаковано) ради этого
    double ms = 0.0;                // сколько заняло задание в своём потоке
};

// Файл части библиотеки по пути от её корня; false - файла нет.
using ReadFile = std::function<bool(const std::string& rel, std::vector<std::uint8_t>& out)>;

// Работа задания: прочитать и разобрать. Общих данных не трогает - зовётся из любого потока.
inline LoadResult run_job(const LoadJob& job, const ReadFile& read)
{
    using clock = std::chrono::steady_clock;
    const clock::time_point start = clock::now();
    LoadResult res;
    res.job = job;
    const auto timed = [&]() -> LoadResult&&
    {
        res.ms = std::chrono::duration<double, std::milli>(clock::now() - start).count();
        return std::move(res);
    };
    std::vector<std::uint8_t> data;
    if (job.rel.empty() || !read(job.rel, data) || data.empty())
        return timed();
    res.read_bytes = data.size();
    switch (job.kind)
    {
    case LoadKind::Cell: res.ok = load_cell(data.data(), data.size(), res.cell); break;
    case LoadKind::Model:
    case LoadKind::Mesh:
    {
        if (!read_mesh_head(data.data(), data.size(), res.head))
            break;
        const int known = static_cast<int>((std::min)(res.head.lods.size(), static_cast<std::size_t>(stream_max_lod)));
        res.lod = job.kind == LoadKind::Model ? known - 1 : (std::min)((std::max)(job.lod, 0), known - 1);
        const std::size_t li = static_cast<std::size_t>(res.lod);
        if (!read_mesh_lod(data.data(), data.size(), res.head, li, res.level))
            break;
        for (const MeshRange& r : res.head.lods[li].ranges)
            res.ranges.push_back({ r.part, r.first * 3, r.count * 3 });
        res.ok = true;
        break;
    }
    case LoadKind::Texture:
        if (job.texture_side)
        {
            std::string error;
            res.ok = make_texture(data.data(), data.size(), job.texture_side, res.image, error);
        }
        else
        {
            res.file = std::move(data);
            res.ok = true;
        }
        break;
    }
    return timed();
}

// ---------------------------------------------------------------------------------------------- рендер
enum class OwnerPool : int
{
    Vertices = 0, // MeshVertex, 24 байта
    Indices = 1,  // std::uint32_t
    Instances = 2 // матрица расстановки, 12 float
};

// Сторона рендера: буферы видеокарты и текстуры. Все вызовы приходят из потока, в котором зовут WorldOwner.
struct OwnerSink
{
    virtual ~OwnerSink() = default;
    // Буфер должен стать таким (в единицах); прежнее содержимое остаётся на своих местах.
    virtual void resize(OwnerPool pool, std::uint32_t units) = 0;
    virtual void write_vertices(std::uint32_t at, const MeshVertex* data, std::uint32_t count) = 0;
    virtual void write_indices(std::uint32_t at, const std::uint32_t* data, std::uint32_t count) = 0;
    virtual void write_instances(std::uint32_t at, const float* data, std::uint32_t count) = 0; // count x 12 float
    // Файл текстуры (DDS). true - положена: array и layer - куда; false - её не будет (рисуется заглушка).
    virtual bool put_texture(int texture, const std::string& ref, const std::vector<std::uint8_t>& file, int& array, int& layer) = 0;

    // То же готовой картинкой (OwnerLimits::texture_side > 0): слои массивов по формату и размеру.
    virtual bool put_image(int /*texture*/, const std::string& /*ref*/, const TextureImage& /*image*/, int& /*array*/, int& /*layer*/)
    {
        return false;
    }

    virtual void drop_texture(int /*texture*/) {}
};

struct OwnerLimits
{
    // буферы: с чего начинаются и до чего могут вырасти (в единицах)
    std::uint32_t vertices = 1u << 20, vertices_most = 48u << 20;
    std::uint32_t indices = 3u << 20, indices_most = 160u << 20;
    std::uint32_t instances = 1u << 18, instances_most = 16u << 20;
    // сколько заданий каждого вида может быть в работе сразу: не больше, чем скоро ляжет на видеокарту
    std::size_t cells = 8, models = 24, meshes = 24, textures = 16;
    std::uint32_t texture_side = 0; // не 0 - текстуры приходят рендеру картинками не больше этой стороны (put_image)
    std::int64_t idle_age = 30;     // уровни, не рисованные столько отборов, уступают место новым
    // Чему не нашлось места, заново читается, только когда место появилось; уровень модели - ещё и когда прошло
    // столько отборов и простаивающие уровни занимают не меньше, чем ему нужно.
    std::int64_t retry = 30;
    std::size_t max_requests = 64;
    // Отбор (самая дорогая часть ask) повторяется, только когда есть зачем: камера сдвинулась на столько метров,
    // изменились настройки вида или бюджет, что-то принято или отпущено; и не реже раза в столько вызовов ask.
    double reselect_move = 0.5;
    std::int64_t reselect_asks = 30;

    // Пределы «в работе» по числу рабочих потоков: очередь пополняется раз в кадр, и при коротких пределах скорость
    // чтения упирается в частоту кадров, а не в потоки.
    void queue_for(unsigned threads, unsigned per_thread = 32)
    {
        const std::size_t t = threads ? threads : 1u;
        models = meshes = (std::max)(static_cast<std::size_t>(24), t * per_thread);
        cells = (std::max)(static_cast<std::size_t>(8), t * (per_thread / 2 ? per_thread / 2 : 1u)); // с ячеек всё начинается
        textures = (std::max)(static_cast<std::size_t>(16), t * (per_thread / 4 ? per_thread / 4 : 1u));
        max_requests = (std::max)(static_cast<std::size_t>(64), models);
    }
};

struct OwnerView // откуда смотрим и как отбираем
{
    double cam[3] = { 0.0, 0.0, 0.0 };
    double range = 150.0;      // дальность, м
    double tan_pixel = 0.001;  // тангенс угла одного пикселя
    double err_px = 1.0;       // допустимая ошибка уровня модели, пикселей
    double min_px = 2.0;       // меньше этого на экране не рисуется (до бюджета)
    double grass_range = 70.0; // дальность травы, м
    bool grass = true;         // трава включена
};

class WorldOwner
{
public:
    WorldOwner(CellIndex& index, StreamMaterials materials, OwnerSink& sink, OwnerLimits limits = {})
        : m_index(&index), m_stream(index, std::move(materials)), m_sink(&sink), m_limits(limits), m_vertices(limits.vertices, limits.vertices_most),
          m_indices(limits.indices, limits.indices_most), m_instances(limits.instances, limits.instances_most)
    {
        sink.resize(OwnerPool::Vertices, m_vertices.size());
        sink.resize(OwnerPool::Indices, m_indices.size());
        sink.resize(OwnerPool::Instances, m_instances.size());
    }

    TriangleBudget budget;

    // Отпускает дальние ячейки, делает отбор и отдаёт новые задания - не больше, чем разрешено держать в работе.
    std::vector<LoadJob> ask(const OwnerView& view)
    {
        std::vector<LoadJob> jobs;
        ++m_asks;
        if (reselect(view))
        {
            std::vector<int> drop;
            m_want.clear();
            // выключенная трава: её ячейки не берутся и отпускаются тем же шагом
            for (std::size_t li = 0; li < m_index->layers.size(); ++li)
                m_index->hidden[li] = (m_index->layers[li].kind == "grass" && !view.grass) ? 1 : 0;
            m_stream.want_cells(view.cam[0], view.cam[2], view.range, m_want, drop);
            for (int i : drop)
                drop_cell(i);
            m_requests =
                m_stream.select(view.cam, view.tan_pixel, view.err_px, view.min_px * budget.min_scale, m_limits.max_requests, view.grass_range, budget.grass);
            m_selected = view;
            m_selected_scale = budget.min_scale;
            m_selected_grass = budget.grass;
            m_selected_ask = m_asks;
            m_changed = false;
        }
        // задания - по последнему отбору: пределы «в работе» могли освободиться и без него
        for (int i : m_want)
        {
            if (m_busy_cells.size() >= m_limits.cells)
                break;
            if (m_cells.count(i) || cell_waits(i) || !m_busy_cells.insert(i).second)
                continue;
            LoadJob job;
            job.kind = LoadKind::Cell;
            job.cell = i;
            job.rel = m_index->rel(static_cast<std::size_t>(i));
            jobs.push_back(std::move(job));
        }
        for (const auto& m : m_requests.models)
        {
            if (m_busy_models.size() >= m_limits.models)
                break;
            if (!m_busy_models.insert(m.first).second)
                continue;
            LoadJob job;
            job.kind = LoadKind::Model;
            job.key = m.first;
            job.rel = mesh_path(m.first);
            jobs.push_back(std::move(job));
        }
        for (const MeshRequest& q : m_requests.meshes)
        {
            if (m_busy_meshes.size() >= m_limits.meshes)
                break;
            const std::pair<int, int> id(q.model, q.lod);
            if (m_meshes.count(id) || mesh_waits(id) || !m_busy_meshes.insert(id).second)
                continue;
            LoadJob job;
            job.kind = LoadKind::Mesh;
            job.key = m_stream.model_key(q.model);
            job.lod = q.lod;
            job.rel = mesh_path(job.key);
            jobs.push_back(std::move(job));
        }
        for (const auto& t : m_requests.textures)
        {
            if (m_busy_textures.size() >= m_limits.textures)
                break;
            if (!m_busy_textures.insert(t.first).second)
                continue;
            LoadJob job;
            job.kind = LoadKind::Texture;
            job.texture = t.first;
            job.key = m_stream.texture_ref(t.first);
            job.rel = texture_path(job.key);
            job.texture_side = m_limits.texture_side;
            jobs.push_back(std::move(job));
        }
        return jobs;
    }

    // Результат задания: место в буферах, запись через рендер, сообщение потоку. false - места не нашлось:
    // результат пропал, поток попросит это снова.
    bool accept(LoadResult&& res)
    {
        m_changed = true; // что бы ни пришло - следующий ask отбирает заново
        switch (res.job.kind)
        {
        case LoadKind::Cell:    return accept_cell(std::move(res));
        case LoadKind::Model:
        case LoadKind::Mesh:    return accept_mesh(std::move(res));
        case LoadKind::Texture: return accept_texture(std::move(res));
        }
        return false;
    }

    // Команды кадра (Stream::frame); нарисованные треугольники идут в бюджет.
    FrameStats frame(const double cam[3], const double* planes, std::size_t plane_count, const double origin[3], std::vector<DrawCommand>& commands,
        std::vector<DrawRecord>& records, std::vector<DrawRun>& runs)
    {
        const FrameStats fs = m_stream.frame(cam, planes, plane_count, origin, commands, records, runs);
        budget.update(fs.triangles);
        return fs;
    }

    // Отпустить текстуру (место под неё понадобилось рендеру): поток попросит её снова, когда она будет нужна.
    void drop_texture(int texture)
    {
        m_changed = true;
        m_stream.tex_dropped(texture);
        m_sink->drop_texture(texture);
    }

    Stream& stream()
    {
        return m_stream;
    }

    const Stream& stream() const
    {
        return m_stream;
    }

    const StreamRequests& requests() const
    {
        return m_requests;
    } // что поток просил в последнем отборе

    const RangePool& pool(OwnerPool which) const
    {
        return which == OwnerPool::Vertices ? m_vertices : (which == OwnerPool::Indices ? m_indices : m_instances);
    }

    std::size_t in_work() const
    {
        return m_busy_cells.size() + m_busy_models.size() + m_busy_meshes.size() + m_busy_textures.size();
    }

    std::size_t cells() const
    {
        return m_cells.size();
    }

    std::size_t meshes() const
    {
        return m_meshes.size();
    }

    // Где лежит уровень модели: (первая вершина, вершин, первый индекс, индексов); nullptr - не лежит.
    const std::array<std::uint32_t, 4>* mesh_place(int model, int lod) const
    {
        const auto it = m_meshes.find({ model, lod });
        return it == m_meshes.end() ? nullptr : &it->second;
    }

    // Где лежат матрицы ячейки: (первая, число); nullptr - ячейки в памяти нет.
    const std::pair<std::uint32_t, std::uint32_t>* cell_place(int cell) const
    {
        const auto it = m_cells.find(cell);
        return it == m_cells.end() ? nullptr : &it->second;
    }

private:
    RangePool& pool_of(OwnerPool which)
    {
        return which == OwnerPool::Vertices ? m_vertices : (which == OwnerPool::Indices ? m_indices : m_instances);
    }

    // n единиц буфера: свободный кусок, иначе буфер растёт, иначе уходят простаивающие уровни моделей.
    std::uint32_t room(OwnerPool which, std::uint32_t n)
    {
        RangePool& pool = pool_of(which);
        std::uint32_t at = pool.alloc(n);
        if (at == RangePool::none && pool.grow(n))
        {
            m_sink->resize(which, pool.size());
            at = pool.alloc(n);
        }
        if (at == RangePool::none && which != OwnerPool::Instances)
            for (const auto& ml : m_stream.idle_meshes(m_limits.idle_age))
            {
                drop_mesh(ml.first, ml.second);
                at = pool.alloc(n);
                if (at != RangePool::none)
                    break;
            }
        return at;
    }

    // Нужен ли новый отбор: первый раз; что-то принято или отпущено; камера сдвинулась; изменились настройки вида
    // или ручки бюджета; давно не было.
    bool reselect(const OwnerView& v) const
    {
        if (m_changed || m_selected_ask < 0 || m_asks - m_selected_ask >= m_limits.reselect_asks)
            return true;
        const OwnerView& w = m_selected;
        const double dx = v.cam[0] - w.cam[0], dy = v.cam[1] - w.cam[1], dz = v.cam[2] - w.cam[2];
        if (dx * dx + dy * dy + dz * dz >= m_limits.reselect_move * m_limits.reselect_move)
            return true;
        if (v.range != w.range || v.tan_pixel != w.tan_pixel || v.err_px != w.err_px || v.min_px != w.min_px || v.grass_range != w.grass_range || v.grass != w.grass)
            return true;
        return budget.min_scale != m_selected_scale || budget.grass != m_selected_grass;
    }

    // Ячейке не нашлось места под матрицы: читать её заново есть смысл, только когда место появилось.
    bool cell_waits(int i) const
    {
        const auto it = m_wait_cells.find(i);
        return it != m_wait_cells.end() && !m_instances.fits(it->second);
    }

    // Уровню модели не нашлось места: заново - когда место есть, или после паузы, если простаивающие уровни
    // занимают не меньше, чем ему нужно (их вытеснит room).
    bool mesh_waits(const std::pair<int, int>& id)
    {
        const auto it = m_wait_meshes.find(id);
        if (it == m_wait_meshes.end())
            return false;
        const MeshWait& w = it->second;
        if (m_vertices.fits(w.vertices) && m_indices.fits(w.indices))
            return false;
        if (m_asks < w.until)
            return true;
        if (m_idle_tick != m_asks) // простаивающее считается раз за отбор, и только когда о нём спросили
        {
            m_idle_tick = m_asks;
            m_idle_vertices = m_idle_indices = 0;
            for (const auto& ml : m_stream.idle_meshes(m_limits.idle_age))
            {
                const auto place = m_meshes.find(ml);
                if (place == m_meshes.end())
                    continue;
                m_idle_vertices += place->second[1];
                m_idle_indices += place->second[3];
            }
        }
        if (m_idle_vertices >= w.vertices && m_idle_indices >= w.indices)
            return false;
        it->second.until = m_asks + m_limits.retry;
        return true;
    }

    void drop_mesh(int model, int lod)
    {
        const auto it = m_meshes.find({ model, lod });
        if (it == m_meshes.end())
            return;
        m_vertices.release(it->second[0], it->second[1]);
        m_indices.release(it->second[2], it->second[3]);
        m_meshes.erase(it);
        m_stream.mesh_dropped(model, lod);
        m_changed = true;
    }

    void drop_cell(int i)
    {
        const auto it = m_cells.find(i);
        if (it == m_cells.end())
            return;
        m_instances.release(it->second.first, it->second.second);
        m_cells.erase(it);
        m_stream.drop_cell(i);
        m_changed = true;
    }

    bool accept_cell(LoadResult&& res)
    {
        const int i = res.job.cell;
        m_busy_cells.erase(i);
        if (!res.ok)
            res.cell = LoadedCell(); // файла нет или он испорчен: пустая ячейка, чтобы её не просили без конца
        const std::uint32_t n = static_cast<std::uint32_t>(res.cell.n);
        std::uint32_t at = 0;
        if (n)
        {
            at = room(OwnerPool::Instances, n);
            if (at == RangePool::none)
            {
                m_wait_cells[i] = n;
                return false;
            }
            m_sink->write_instances(at, res.cell.mats.data(), n);
        }
        m_wait_cells.erase(i);
        drop_cell(i); // пришла повторно: прежнее место возвращается
        m_cells[i] = { at, n };
        res.cell.mats = std::vector<float>(); // матрицы теперь на видеокарте
        m_stream.add_cell(i, std::move(res.cell), at);
        return true;
    }

    bool accept_mesh(LoadResult&& res)
    {
        if (res.job.kind == LoadKind::Model)
            m_busy_models.erase(res.job.key);
        else
            m_busy_meshes.erase({ m_stream.model_of(res.job.key), res.job.lod });
        if (!res.ok)
        {
            m_stream.model_head(res.job.key, nullptr);
            return true;
        }
        const int m = m_stream.model_head(res.job.key, &res.head);
        if (m_stream.model_state(m) != 1 || m_meshes.count({ m, res.lod }))
            return true;
        const std::uint32_t nv = static_cast<std::uint32_t>(res.level.vertices.size()), ni = static_cast<std::uint32_t>(res.level.indices.size());
        const std::uint32_t v0 = room(OwnerPool::Vertices, nv);
        const std::uint32_t i0 = v0 == RangePool::none ? RangePool::none : room(OwnerPool::Indices, ni);
        if (v0 == RangePool::none || i0 == RangePool::none)
        {
            if (v0 != RangePool::none)
                m_vertices.release(v0, nv);
            m_wait_meshes[{ m, res.lod }] = { m_asks + m_limits.retry, nv, ni };
            return false;
        }
        m_wait_meshes.erase({ m, res.lod });
        m_sink->write_vertices(v0, res.level.vertices.data(), nv);
        m_sink->write_indices(i0, res.level.indices.data(), ni);
        m_meshes[{ m, res.lod }] = { v0, nv, i0, ni };
        m_stream.mesh_loaded(m, res.lod, v0, i0, res.ranges);
        return true;
    }

    bool accept_texture(LoadResult&& res)
    {
        const int t = res.job.texture;
        m_busy_textures.erase(t);
        int array = -1, layer = 0;
        const bool put = res.ok &&
            (res.job.texture_side ? m_sink->put_image(t, res.job.key, res.image, array, layer) : m_sink->put_texture(t, res.job.key, res.file, array, layer));
        if (!put || array < 0)
        {
            m_stream.tex_loaded(t, -1, 0);
            return true;
        }
        m_stream.tex_loaded(t, array, layer);
        return true;
    }

    CellIndex* m_index;
    Stream m_stream;
    OwnerSink* m_sink;
    OwnerLimits m_limits;
    RangePool m_vertices, m_indices, m_instances;
    StreamRequests m_requests;
    std::unordered_map<int, std::pair<std::uint32_t, std::uint32_t>> m_cells; // ячейка -> (первая матрица, число)
    std::map<std::pair<int, int>, std::array<std::uint32_t, 4>> m_meshes;     // (модель, уровень) -> место
    std::set<int> m_busy_cells, m_busy_textures;                              // что сейчас в работе
    std::set<std::string> m_busy_models;
    std::set<std::pair<int, int>> m_busy_meshes;

    struct MeshWait
    {
        std::int64_t until = 0; // раньше этого отбора не читать, если места нет
        std::uint32_t vertices = 0, indices = 0;
    };

    // последний отбор: с какого вида и ручек бюджета он сделан, какие ячейки хотел, менялось ли что-то с тех пор
    OwnerView m_selected;
    double m_selected_scale = 1.0, m_selected_grass = 1.0;
    std::int64_t m_selected_ask = -1;
    bool m_changed = true;
    std::vector<int> m_want;
    std::int64_t m_asks = 0, m_idle_tick = -1; // номер вызова ask; за какой вызов посчитано простаивающее
    std::uint64_t m_idle_vertices = 0, m_idle_indices = 0;
    std::map<int, std::uint32_t> m_wait_cells; // ячейка -> сколько матриц ей не нашлось
    std::map<std::pair<int, int>, MeshWait> m_wait_meshes;
};
} // namespace xray::library
