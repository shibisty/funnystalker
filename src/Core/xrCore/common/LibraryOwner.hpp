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
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "LibraryGround.hpp"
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
    const std::size_t baked = p.compare(0, 4, "mat:") == 0 ? 4 : (p.compare(0, 5, "mask:") == 0 ? 5 : 0);
    if (baked) // запечённый вид материала; mm21: его гладкость, металл и затенение
    {
        std::string q = p.substr(baked);
        q = q.substr(0, q.find('@'));
        strip(q);
        p = (baked == 4 ? "mat/" : "mask/") + q;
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
    Cell = 0,    // ячейка: расстановки группами
    Model = 1,   // модель, о которой ещё ничего не известно: заголовок и самый грубый уровень
    Mesh = 2,    // уровень известной модели
    Texture = 3, // файл текстуры как есть
    Ground = 4   // mm12: плитка земли - её сетка с шагом lod (LibraryGround.hpp); cell - номер плитки у владельца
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
    bool texture_sized = false;  // mm24: сторона выбрана по нужде (TextureSizes)
    GroundColour ground_colour;  // Ground: куда на карту цвета попадают точки плитки
    std::string rel2;            // Ground (mm13): файл маски слоёв плитки ("" или файла нет - без маски)
    bool texture_height = false; // Texture (mm13): альфа - высота (текстура слоя земли): make_texture(..., height)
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
    GroundMesh ground;              // Ground: сетка плитки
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
        {
            res.ranges.push_back({ r.part, r.first * 3, r.count * 3 });
            if (std::size_t(r.first + r.count) * 3 <= res.level.indices.size()) // mm24
                res.ranges.back().density =
                    part_density(res.level.vertices.data(), res.level.indices.data() + std::size_t(r.first) * 3, std::size_t(r.count) * 3);
        }
        res.ok = true;
        break;
    }
    case LoadKind::Texture:
        if (job.texture_side)
        {
            std::string error;
            res.ok = make_texture(data.data(), data.size(), job.texture_side, res.image, error, 90, job.texture_height);
        }
        else
        {
            res.file = std::move(data);
            res.ok = true;
        }
        break;
    case LoadKind::Ground:
    {
        Tile tile;
        if (!read_tile(data.data(), data.size(), tile))
            break;
        std::vector<std::uint8_t> mdata;
        Mask mask;
        const bool masked = !job.rel2.empty() && read(job.rel2, mdata) && read_mask(mdata.data(), mdata.size(), mask);
        res.read_bytes += mdata.size();
        build_ground_mesh(tile, job.lod, job.ground_colour, res.ground, masked ? &mask : nullptr);
        res.lod = job.lod;
        res.ok = true;
        break;
    }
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
// mm16: часть сетки для структуры ускорения лучей - диапазон индексов от начала сетки и вид поверхности
struct GeometryPart
{
    std::uint32_t first = 0, count = 0; // первый индекс от начала сетки; индексов (по три на треугольник)
    std::uint32_t part = 0;             // номер части модели (MeshHead::parts): по нему - материал того, во что попал луч
    // Вид в собственных материалах модели (part_kind): 0 непрозрачная, 1 вырезанная по альфе, 2 полупрозрачная,
    // -1 не рисуется. Замены материалов ячейки могут дать расстановке другой вид - это решает тот, кто пускает луч
    int kind = 0;
    // mm23: у полупрозрачной части есть толщина - луч сквозь неё проходит две грани (part_closed)
    bool closed = false;
};

// mm23: замкнута ли поверхность: стекло окна в играх - то пластина с двумя гранями, то одна плоскость. У замкнутой
// площади граней, взятые с их сторонами, в сумме дают ноль, у плоскости - всю площадь.
inline bool part_closed(const MeshVertex* vertices, const std::uint32_t* indices, std::size_t count)
{
    double sum[3] = { 0.0, 0.0, 0.0 }, all = 0.0;
    for (std::size_t k = 0; k + 3 <= count; k += 3)
    {
        const float* a = vertices[indices[k]].pos;
        const float* b = vertices[indices[k + 1]].pos;
        const float* c = vertices[indices[k + 2]].pos;
        const double u[3] = { double(b[0]) - a[0], double(b[1]) - a[1], double(b[2]) - a[2] };
        const double v[3] = { double(c[0]) - a[0], double(c[1]) - a[1], double(c[2]) - a[2] };
        const double n[3] = { u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0] };
        for (int q = 0; q < 3; ++q)
            sum[q] += n[q];
        all += std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    }
    return all > 0.0 && std::sqrt(sum[0] * sum[0] + sum[1] * sum[1] + sum[2] * sum[2]) < 0.25 * all;
}

// Имя сетки для структур ускорения: уровень модели или плитка земли
inline std::uint64_t geometry_id_mesh(int model, int lod)
{
    return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(model)) << 8) | static_cast<std::uint64_t>(static_cast<std::uint32_t>(lod) & 0xFFu);
}

inline std::uint64_t geometry_id_ground(int tile)
{
    return (std::uint64_t(1) << 62) | static_cast<std::uint64_t>(static_cast<std::uint32_t>(tile));
}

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

    // mm24: put_image кладёт и текстуру, что уже лежит другим размером (новая вместо прежней; false - прежняя осталась).
    // Кого отпустить, чтобы картинке нашлось место (idle - TextureArrays::room); сколько байт есть у текстур мира (0 - без счёта).
    virtual std::vector<int> room_for(const TextureImage& /*image*/, const std::function<std::int64_t(int)>& /*idle*/)
    {
        return {};
    }

    virtual std::uint64_t texture_budget() const
    {
        return 0;
    }

    virtual void drop_texture(int /*texture*/) {}

    // mm16: сетка (уровень модели или плитка земли) легла в буферы - вершины v0..v0+nv и индексы i0..i0+ni уже
    // записаны, индексы считают вершины от v0; затем - ушла из буферов (её место может занять другая). Рендеру,
    // который трассирует лучи, это повод построить и отпустить её структуру ускорения. Закрытие мира отдельно о
    // каждой сетке не сообщает.
    virtual void geometry_placed(std::uint64_t /*id*/, std::uint32_t /*v0*/, std::uint32_t /*nv*/, std::uint32_t /*i0*/, std::uint32_t /*ni*/,
        const GeometryPart* /*parts*/, std::uint32_t /*count*/)
    {}

    virtual void geometry_dropped(std::uint64_t /*id*/) {}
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
    double texture_texels = 0.0;    // mm24: не 0 - размер каждой по нужде (TextureSizes::texels), texture_side - наибольший
    std::uint64_t texture_bytes = 192ull << 20; // mm24: сколько байт картинок может быть в работе сразу
    std::int64_t idle_age = 30;     // уровни, не рисованные столько отборов, уступают место новым
    // Чему не нашлось места, заново читается, только когда место появилось; уровень модели - ещё и когда прошло
    // столько отборов и простаивающие уровни занимают не меньше, чем ему нужно.
    std::int64_t retry = 30;
    std::size_t max_requests = 64;
    // Отбор (самая дорогая часть ask) повторяется, только когда есть зачем: камера сдвинулась на столько метров,
    // изменились настройки вида или бюджет, что-то принято или отпущено; и не реже раза в столько вызовов ask.
    double reselect_move = 0.5;
    std::int64_t reselect_asks = 30;

    // mm12: земля
    std::size_t ground = 4;                   // плиток земли в работе сразу
    std::uint32_t ground_texture_side = 1024; // сторона куска карты цвета земли (при texture_side > 0)
    std::uint32_t ground_detail_side = 2048;  // mm13: сторона текстуры слоя земли (mm18: 2048 - 2 мм на точку)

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

    bool ground = true;          // mm12: земля включена
    double ground_range = 640.0; // mm12: дальность земли, м (до края плитки)
    bool ground_detail = true;   // mm13: слои земли по маскам плиток (резкость)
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
            if (m_limits.texture_texels > 0.0 && m_limits.texture_side) // mm24
            {
                TextureSizes sizes;
                sizes.most = m_limits.texture_side;
                sizes.least = (std::min)(sizes.least, sizes.most);
                sizes.texels = m_limits.texture_texels;
                sizes.budget = m_sink->texture_budget();
                m_stream.texture_sizes(sizes);
            }
            m_requests =
                m_stream.select(view.cam, view.tan_pixel, view.err_px, view.min_px * budget.min_scale, m_limits.max_requests, view.grass_range, budget.grass);
            select_ground(view);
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
            const std::uint64_t bytes = std::uint64_t(t.side) * t.side * 4 / 3; // mm24
            if (m_busy_bytes && m_busy_bytes + bytes > m_limits.texture_bytes)
                break;
            if (!m_busy_textures.insert(t.first).second)
                continue;
            m_busy_bytes += bytes;
            LoadJob job;
            job.kind = LoadKind::Texture;
            job.texture = t.first;
            job.key = m_stream.texture_ref(t.first);
            job.rel = texture_path(job.key);
            job.texture_side = t.side ? t.side : m_limits.texture_side;
            job.texture_sized = t.side != 0;
            jobs.push_back(std::move(job));
        }
        ask_ground(jobs);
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
        case LoadKind::Ground:  return accept_ground(std::move(res));
        }
        return false;
    }

    // Команды кадра (Stream::frame); нарисованные треугольники идут в бюджет.
    FrameStats frame(const double cam[3], const double* planes, std::size_t plane_count, const double origin[3], std::vector<DrawCommand>& commands,
        std::vector<DrawRecord>& records, std::vector<DrawRun>& runs)
    {
        FrameStats fs = m_stream.frame(cam, planes, plane_count, origin, commands, records, runs);
        budget.update(fs.triangles); // земля в бюджет не идёт: его ручки её не трогают
        frame_ground(cam, planes, plane_count, origin, commands, records, runs, fs, m_ground_frame, m_ground_extra);
        return fs;
    }

    // mm12: земля мира. world - имя мира (для путей), grid - общая сетка плиток, tiles - номера (bx, by) плиток,
    // что есть в библиотеке, bounds - границы мира (по ним карта цвета ложится на землю). Зовётся раз, до первого ask.
    // layers (mm13) - слои земли мира (terrain/layers.json), по именам: по ним плитки с масками рисуются резко.
    void set_ground(std::string world, const GroundGrid& grid, const std::vector<std::pair<int, int>>& tiles, const double bounds[4],
        std::vector<GroundLayer> layers = {})
    {
        m_ground_world = std::move(world);
        m_grid = grid;
        m_layers = std::move(layers);
        m_details.assign(m_layers.size() * 2, GroundPiece()); // mm18: сперва цвета всех слоёв, за ними нормали
        m_detail_array = -1;
        for (int k = 0; k < 4; ++k)
            m_colour.bounds[k] = bounds[k];
        m_tiles.clear();
        if (!grid.valid())
            return;
        m_tiles.reserve(tiles.size());
        for (const auto& t : tiles)
        {
            GroundTile g;
            g.bx = t.first;
            g.by = t.second;
            grid.tile_box(g.bx, g.by, g.box);
            m_tiles.push_back(g);
        }
        if (m_identity == RangePool::none && !m_tiles.empty())
        {
            m_identity = room(OwnerPool::Instances, 1); // одна единичная матрица на все плитки
            static const float one[12] = { 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f };
            if (m_identity != RangePool::none)
                m_sink->write_instances(m_identity, one, 1);
        }
        m_changed = true;
    }

    struct GroundStats
    {
        std::size_t tiles = 0, loaded = 0, pieces = 0;   // плиток в мире, лежит в буферах, кусков карты цвета на видеокарте
        std::uint64_t drawn = 0, triangles = 0;          // плиток и треугольников в последнем кадре
        std::size_t masked = 0, layers = 0, details = 0; // mm13: лежащих плиток с маской; слоёв земли в мире; их текстур на видеокарте
        std::uint64_t sharp = 0;                         // плиток последнего кадра, нарисованных со слоями
    };

    // mm13: что шейдеру земли нужно знать о плитке кадра сверх записи команды.
    struct GroundDraw
    {
        std::uint32_t command = 0;      // номер команды кадра
        float uv0[2] = {}, duv[2] = {}; // карта цвета: в углу плитки и на метр вдоль z и вдоль x
        float world[2] = {};            // угол плитки в мире, x и z по модулю 4096 м (зерно плиток без маски)
        float detail0[2] = {};          // текстуры слоёв: uv в углу плитки (доля повтора)
        float inv_repeat = 0.25f;       // 1 / метров на повтор
        float layers[4] = {};           // слои массива текстур слоёв для четырёх весов вершины: цвет с высотой
        float normals[4] = {};          // mm18: и нормали
        int detail_array = -1;          // массив текстур слоёв; -1 - без слоёв (нет маски или её текстур)
    };

    const std::vector<GroundDraw>& ground_draws() const
    {
        return m_ground_extra;
    }

    // mm14: те же команды последнего отбора, но для другой пирамиды (каскад тени солнца): ничего не меняет - ни
    // бюджет, ни счётчики кадра камеры. extra - что нужно шейдеру земли о плитках этого списка.
    FrameStats frame_for(const double cam[3], const double* planes, std::size_t plane_count, const double origin[3], std::vector<DrawCommand>& commands,
        std::vector<DrawRecord>& records, std::vector<DrawRun>& runs, std::vector<GroundDraw>& extra) const
    {
        FrameStats fs = m_stream.frame(cam, planes, plane_count, origin, commands, records, runs);
        GroundStats stats;
        frame_ground(cam, planes, plane_count, origin, commands, records, runs, fs, stats, extra);
        return fs;
    }

    GroundStats ground_stats() const
    {
        GroundStats g = m_ground_frame;
        g.tiles = m_tiles.size();
        for (const GroundTile& t : m_tiles)
            g.loaded += t.step > 0 ? 1u : 0u;
        for (const auto& p : m_pieces)
            g.pieces += p.second.state == 2 ? 1u : 0u;
        for (const GroundTile& t : m_tiles)
            g.masked += (t.step > 0 && t.nlayers > 0) ? 1u : 0u;
        g.layers = m_layers.size();
        for (std::size_t k = 0; k < m_layers.size(); ++k)
            g.details += layer_ready(static_cast<int>(k)) ? 1u : 0u;
        return g;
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
        return m_busy_cells.size() + m_busy_models.size() + m_busy_meshes.size() + m_busy_textures.size() + m_ground_busy + m_pieces_busy;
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
        if (v.ground != w.ground || v.ground_range != w.ground_range || v.ground_detail != w.ground_detail)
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
        m_sink->geometry_dropped(geometry_id_mesh(model, lod)); // mm16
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
        if (!res.cell.grass && n) // mm24: места остаются - по ним видно, какая из одинаковых вещей ближе
        {
            res.cell.places.resize(std::size_t(n) * 3);
            for (std::size_t k = 0; k < n; ++k)
                for (std::size_t c = 0; c < 3; ++c)
                    res.cell.places[k * 3 + c] = res.cell.mats[k * 12 + c * 4 + 3];
        }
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
        // mm16: части уровня - рендеру для структуры ускорения. Идут все части с треугольниками, и та, что в
        // собственных материалах модели не рисуется: замена материала в ячейке может её показать (и наоборот), а
        // структура у модели одна на все расстановки. Вид - по собственным материалам
        const std::vector<MeshPart>& own = m_stream.model_parts(m);
        std::vector<GeometryPart> parts;
        parts.reserve(res.ranges.size());
        for (const IndexRange& r : res.ranges)
            if (r.count >= 3 && r.first + r.count <= ni)
            {
                parts.push_back({ r.first, r.count, r.part, r.part < own.size() ? part_kind(own[r.part]) : -1 });
                if (parts.back().kind == 2 || (r.part < own.size() && tint_of(own[r.part].material) == TINT_GLASS)) // mm23
                    parts.back().closed = part_closed(res.level.vertices.data(), res.level.indices.data() + r.first, r.count);
            }
        m_sink->geometry_placed(geometry_id_mesh(m, res.lod), v0, nv, i0, ni, parts.data(), static_cast<std::uint32_t>(parts.size()));
        return true;
    }

    // ---- mm12: земля
    struct GroundTile
    {
        int bx = 0, by = 0;
        double box[4] = {};      // x0, z0, x1, z1
        int step = 0, asked = 0; // шаг сетки, что лежит в буферах (0 - не лежит); шаг, что сейчас читается
        std::uint32_t v0 = 0, nv = 0, i0 = 0, ni = 0;
        double origin[3] = {}, centre[3] = {}, radius = 0.0;
        std::uint32_t triangles = 0;
        int piece = -1;         // кусок карты цвета над серединой плитки
        std::int64_t until = 0; // сетке не нашлось места: раньше этого вызова ask не читать
        // mm13: маска - сколько у плитки слоёв (0 - маски нет) и их номера в списке слоёв мира (-1 - такого слоя нет)
        int nlayers = 0, layer_ids[4] = { -1, -1, -1, -1 };
        double uv0[2] = {}, duv[2] = {};
    };

    struct GroundPiece
    {
        int state = 0; // 0 - не просили, 1 - читается, 2 - лежит, 3 - нет и не будет
        int array = -1, layer = 0;
    };

    void drop_ground(GroundTile& t)
    {
        if (t.step <= 0)
            return;
        m_vertices.release(t.v0, t.nv);
        m_indices.release(t.i0, t.ni);
        t.step = 0;
        m_sink->geometry_dropped(geometry_id_ground(static_cast<int>(&t - m_tiles.data()))); // mm16
        t.nv = t.ni = 0;
    }

    // Какие плитки нужны с этого места (ближние первыми); дальние отпускаются.
    void select_ground(const OwnerView& view)
    {
        m_ground_want.clear();
        const bool on = view.ground && m_grid.valid();
        for (std::size_t i = 0; i < m_tiles.size(); ++i)
        {
            GroundTile& t = m_tiles[i];
            const double d = on ? ground_distance(t.box, view.cam[0], view.cam[2]) : 1e300;
            if (d <= view.ground_range)
                m_ground_want.emplace_back(d, static_cast<int>(i));
            else if (t.step > 0 && (!on || d > view.ground_range * 1.25))
                drop_ground(t);
        }
        std::stable_sort(m_ground_want.begin(), m_ground_want.end());
    }

    void ask_ground(std::vector<LoadJob>& jobs)
    {
        for (const auto& w : m_ground_want)
        {
            GroundTile& t = m_tiles[static_cast<std::size_t>(w.second)];
            // кусок карты цвета - когда рендеру вообще нужны текстуры
            if (t.piece < 0)
                t.piece = m_colour.piece(0.5 * (t.box[0] + t.box[2]), 0.5 * (t.box[1] + t.box[3]));
            if (t.piece >= 0 && m_limits.texture_side > 0 && m_pieces_busy < 2)
            {
                GroundPiece& p = m_pieces[t.piece];
                if (p.state == 0)
                {
                    p.state = 1;
                    ++m_pieces_busy;
                    LoadJob job;
                    job.kind = LoadKind::Texture;
                    job.texture = ground_texture_base + t.piece;
                    job.key = "ground";
                    job.rel = m_colour.path(m_ground_world, t.piece);
                    job.texture_side = m_limits.ground_texture_side;
                    jobs.push_back(std::move(job));
                }
            }
            const int step = ground_step(w.first, t.step);
            if (step == t.step || t.asked != 0 || m_asks < t.until || m_ground_busy >= m_limits.ground)
                continue;
            t.asked = step;
            ++m_ground_busy;
            LoadJob job;
            job.kind = LoadKind::Ground;
            job.cell = w.second;
            job.lod = step;
            job.rel = tile_path(m_ground_world, t.bx, t.by);
            job.rel2 = tile_path(m_ground_world, t.bx, t.by, true);
            job.ground_colour = m_colour;
            jobs.push_back(std::move(job));
        }
        // mm13: текстуры слоёв, которые называют маски лежащих плитк
        if (!m_selected.ground_detail || m_limits.texture_side == 0)
            return;
        for (const auto& w : m_ground_want)
        {
            const GroundTile& t = m_tiles[static_cast<std::size_t>(w.second)];
            for (int k = 0; t.step > 0 && k < t.nlayers; ++k)
            {
                const int id = t.layer_ids[k];
                for (int which = 0; id >= 0 && which < 2; ++which) // mm18: цвет с высотой и нормаль
                {
                    const std::size_t at = static_cast<std::size_t>(id) + (which ? m_layers.size() : 0);
                    GroundPiece& d = m_details[at];
                    if (d.state != 0 || m_pieces_busy >= 2)
                        continue;
                    const GroundLayer& l = m_layers[static_cast<std::size_t>(id)];
                    const std::string rel = texture_path(which ? l.normal : l.colour);
                    if (rel.empty())
                    {
                        d.state = 3;
                        continue;
                    }
                    d.state = 1;
                    ++m_pieces_busy;
                    LoadJob job;
                    job.kind = LoadKind::Texture;
                    job.texture = ground_detail_base + static_cast<int>(at);
                    job.key = which ? "ground layer normal" : "ground layer";
                    job.rel = rel;
                    job.texture_side = m_limits.ground_detail_side;
                    job.texture_height = true;
                    jobs.push_back(std::move(job));
                }
            }
        }
    }

    bool accept_ground(LoadResult&& res)
    {
        if (res.job.cell < 0 || static_cast<std::size_t>(res.job.cell) >= m_tiles.size())
            return true;
        GroundTile& t = m_tiles[static_cast<std::size_t>(res.job.cell)];
        t.asked = 0;
        if (m_ground_busy)
            --m_ground_busy;
        if (!res.ok)
        {
            t.until = (std::numeric_limits<std::int64_t>::max)(); // файла нет или он испорчен: больше не просить
            return true;
        }
        const std::uint32_t nv = static_cast<std::uint32_t>(res.ground.vertices.size()), ni = static_cast<std::uint32_t>(res.ground.indices.size());
        const std::uint32_t v0 = room(OwnerPool::Vertices, nv);
        const std::uint32_t i0 = v0 == RangePool::none ? RangePool::none : room(OwnerPool::Indices, ni);
        if (v0 == RangePool::none || i0 == RangePool::none)
        {
            if (v0 != RangePool::none)
                m_vertices.release(v0, nv);
            t.until = m_asks + m_limits.retry;
            return false;
        }
        m_sink->write_vertices(v0, res.ground.vertices.data(), nv);
        m_sink->write_indices(i0, res.ground.indices.data(), ni);
        drop_ground(t); // прежний шаг уходит, когда новый уже лежит
        t.step = res.lod;
        t.v0 = v0;
        t.nv = nv;
        t.i0 = i0;
        t.ni = ni;
        if (ni >= 3) // mm16: плитка - одна непрозрачная часть
        {
            const GeometryPart whole{ 0, ni - ni % 3, 0, 0 };
            m_sink->geometry_placed(geometry_id_ground(res.job.cell), v0, nv, i0, ni, &whole, 1);
        }
        t.radius = res.ground.radius;
        t.triangles = res.ground.triangles;
        t.nlayers = static_cast<int>((std::min)(res.ground.layers.size(), std::size_t(4)));
        for (int k = 0; k < 4; ++k)
        {
            t.layer_ids[k] = -1;
            for (std::size_t l = 0; k < t.nlayers && l < m_layers.size(); ++l)
                if (m_layers[l].name == res.ground.layers[static_cast<std::size_t>(k)])
                    t.layer_ids[k] = static_cast<int>(l);
        }
        for (int k = 0; k < 2; ++k)
        {
            t.uv0[k] = res.ground.uv0[k];
            t.duv[k] = res.ground.duv[k];
        }
        for (int k = 0; k < 3; ++k)
        {
            t.origin[k] = res.ground.origin[k];
            t.centre[k] = res.ground.centre[k];
        }
        return true;
    }

    // mm18: у слоя земли лежат обе картинки
    bool layer_ready(int id) const
    {
        const std::size_t k = static_cast<std::size_t>(id);
        return id >= 0 && k < m_layers.size() && m_details[k].state == 2 && m_details[k + m_layers.size()].state == 2;
    }

    // mm13: текстура слоя земли - в свой массив рендера; все слои должны лежать в одном массиве
    bool accept_detail(LoadResult&& res)
    {
        const std::size_t id = static_cast<std::size_t>(res.job.texture - ground_detail_base);
        if (m_pieces_busy)
            --m_pieces_busy;
        if (id >= m_details.size())
            return true;
        GroundPiece& d = m_details[id];
        int array = -1, layer = 0;
        bool put = res.ok && res.job.texture_side && m_sink->put_image(res.job.texture, res.job.key, res.image, array, layer) && array >= 0;
        if (put && m_detail_array >= 0 && array != m_detail_array)
        {
            m_sink->drop_texture(res.job.texture);
            put = false;
        }
        if (put)
            m_detail_array = array;
        d.state = put ? 2 : 3;
        d.array = put ? array : -1;
        d.layer = put ? layer : 0;
        return true;
    }

    bool accept_piece(LoadResult&& res)
    {
        if (res.job.texture >= ground_detail_base)
            return accept_detail(std::move(res));
        GroundPiece& p = m_pieces[res.job.texture - ground_texture_base];
        if (m_pieces_busy)
            --m_pieces_busy;
        int array = -1, layer = 0;
        const bool put = res.ok && res.job.texture_side && m_sink->put_image(res.job.texture, res.job.key, res.image, array, layer);
        p.state = (put && array >= 0) ? 2 : 3;
        p.array = p.state == 2 ? array : -1;
        p.layer = p.state == 2 ? layer : 0;
        return true;
    }

    // Плитки, что лежат и видны, - командами в конец кадра: проход сплошного, прогоны по массиву текстур.
    // stats и extra - счётчики кадра и то, что нужно шейдеру земли (mm13); свои у кадра камеры и у кадра теней (mm14).
    void frame_ground(const double cam[3], const double* planes, std::size_t plane_count, const double origin[3], std::vector<DrawCommand>& commands,
        std::vector<DrawRecord>& records, std::vector<DrawRun>& runs, FrameStats& fs, GroundStats& stats, std::vector<GroundDraw>& extra) const
    {
        stats = GroundStats();
        extra.clear();
        if (m_identity == RangePool::none || !m_selected.ground)
            return;
        std::vector<std::array<int, 3>> draw; // (массив текстур, слой, плитка) кадра
        for (const auto& w : m_ground_want)
        {
            const GroundTile& t = m_tiles[static_cast<std::size_t>(w.second)];
            if (t.step <= 0)
                continue;
            const double r0 = t.centre[0] - cam[0], r1 = t.centre[1] - cam[1], r2 = t.centre[2] - cam[2];
            bool visible = true;
            for (std::size_t k = 0; k < plane_count && visible; ++k)
            {
                const double* pl = planes + k * 4;
                visible = r0 * pl[0] + r1 * pl[1] + r2 * pl[2] + pl[3] >= -t.radius;
            }
            if (!visible)
                continue;
            const auto p = t.piece >= 0 ? m_pieces.find(t.piece) : m_pieces.end();
            const bool tex = p != m_pieces.end() && p->second.state == 2;
            draw.push_back({ tex ? p->second.array : -1, tex ? p->second.layer : 0, w.second });
        }
        std::stable_sort(draw.begin(), draw.end(),
            [](const std::array<int, 3>& a, const std::array<int, 3>& b)
            {
                return a[0] < b[0];
            });
        int last = -2;
        for (const auto& d : draw)
        {
            const GroundTile& t = m_tiles[static_cast<std::size_t>(d[2])];
            if (d[0] != last)
            {
                runs.push_back({ static_cast<int>(PASS_SOLID), d[0], static_cast<std::uint32_t>(commands.size()), 0 });
                last = d[0];
            }
            ++runs.back().count;
            commands.push_back({ t.ni, 1u, t.i0, static_cast<std::int32_t>(t.v0), m_identity });
            DrawRecord rec;
            for (int k = 0; k < 3; ++k)
                rec.offset[k] = static_cast<float>(t.origin[k] - origin[k]);
            rec.layer = static_cast<float>(d[1]);
            rec.alpha = 0.0f;
            rec.lod = static_cast<float>(t.step);
            rec.tint = static_cast<float>(TINT_GROUND);
            rec.no_shadow = 0.0f;
            records.push_back(rec);
            ++stats.drawn;
            stats.triangles += t.ni / 3;
            // mm13: что нужно шейдеру земли
            GroundDraw g;
            g.command = static_cast<std::uint32_t>(commands.size() - 1);
            for (int k = 0; k < 2; ++k)
            {
                g.uv0[k] = static_cast<float>(t.uv0[k]);
                g.duv[k] = static_cast<float>(t.duv[k]);
            }
            g.world[0] = static_cast<float>(std::fmod(t.origin[0], 4096.0));
            g.world[1] = static_cast<float>(std::fmod(t.origin[2], 4096.0));
            bool sharp = m_selected.ground_detail && t.nlayers > 0 && m_detail_array >= 0;
            for (int k = 0; sharp && k < t.nlayers; ++k)
                sharp = layer_ready(t.layer_ids[k]);
            if (sharp)
            {
                const double repeat = m_layers[static_cast<std::size_t>(t.layer_ids[0])].tile;
                g.inv_repeat = static_cast<float>(1.0 / repeat);
                g.detail0[0] = static_cast<float>(std::fmod(t.origin[0], repeat) / repeat);
                g.detail0[1] = static_cast<float>(std::fmod(t.origin[2], repeat) / repeat);
                for (int k = 0; k < 4; ++k) // весу без своего слоя (их меньше четырёх) - слой первого: вес там нулевой
                {
                    const std::size_t id = static_cast<std::size_t>(t.layer_ids[k < t.nlayers ? k : 0]);
                    g.layers[k] = static_cast<float>(m_details[id].layer);
                    g.normals[k] = static_cast<float>(m_details[id + m_layers.size()].layer);
                }
                g.detail_array = m_detail_array;
                ++stats.sharp;
            }
            extra.push_back(g);
        }
        fs.commands = commands.size();
        fs.instances += stats.drawn;
        fs.triangles += stats.triangles;
    }

    bool accept_texture(LoadResult&& res)
    {
        const int t = res.job.texture;
        if (t >= ground_texture_base)
            return accept_piece(std::move(res));
        m_busy_textures.erase(t);
        int array = -1, layer = 0;
        if (res.job.texture_sized) // mm24
        {
            m_busy_bytes -= (std::min)(m_busy_bytes, std::uint64_t(res.job.texture_side) * res.job.texture_side * 4 / 3);
            const bool lies = m_stream.texture_state(t) == 1;
            if (!res.ok)
            {
                if (lies)
                    m_stream.tex_refused(t, true);
                else
                    m_stream.tex_loaded(t, -1, 0);
                return true;
            }
            bool done = m_sink->put_image(t, res.job.key, res.image, array, layer) && array >= 0;
            if (!done)
            {
                const auto idle = [this, t](int k)
                {
                    return k == t || k >= ground_texture_base ? std::int64_t(-1) : m_stream.tex_idle(k);
                };
                const std::vector<int> old = m_sink->room_for(res.image, idle);
                for (const int k : old)
                    drop_texture(k);
                done = !old.empty() && m_sink->put_image(t, res.job.key, res.image, array, layer) && array >= 0;
            }
            if (done)
                m_stream.tex_loaded(t, array, layer, res.job.texture_side, res.image.full, res.image.bytes());
            else
                m_stream.tex_refused(t);
            return done;
        }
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
    std::uint64_t m_busy_bytes = 0; // mm24: байт картинок в работе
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
    // mm12: земля
    std::string m_ground_world;
    GroundGrid m_grid;
    GroundColour m_colour;
    std::vector<GroundTile> m_tiles;
    std::unordered_map<int, GroundPiece> m_pieces;
    std::vector<std::pair<double, int>> m_ground_want; // (расстояние, плитка), ближние первыми
    std::size_t m_ground_busy = 0, m_pieces_busy = 0;
    std::uint32_t m_identity = RangePool::none;
    GroundStats m_ground_frame;
    // mm13: слои земли
    std::vector<GroundLayer> m_layers;
    std::vector<GroundPiece> m_details; // картинки слоёв: состояние и место в массиве; цвета всех слоёв, за ними нормали
    int m_detail_array = -1;
    std::vector<GroundDraw> m_ground_extra;
};
} // namespace xray::library
