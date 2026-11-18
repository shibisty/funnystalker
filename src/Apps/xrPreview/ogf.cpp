#include "ogf.h"
#include "xrp_reader.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>

namespace xrp
{

// ---------------------------------------------------------------------------
// Раскладка вершин
//
// Проверено по vertBoned1W..4W (xrCore/Animation/Bone.hpp, pack(2)) и отдельно
// прогнано по 907 моделям SoC, CS и CoP: позиции попадают в габарит из
// заголовка, нормали единичной длины, UV в разумных пределах.
//
//   связей  шаг   позиция  нормаль   UV    кости         веса
//     1      60      0       12      48    u32 @56       -
//     2      64      4       16      56    u16 @0,2      float @52 (вес кости 1)
//     3      70      6       18      62    u16 @0,2,4    2 float @54
//     4      76      8       20      68    u16 @0,2,4,6  3 float @56
//
// Последний вес всегда 1 - сумма остальных: так его и хранит движок.
// ---------------------------------------------------------------------------

namespace
{

constexpr uint32_t FVF_BASE = 0x12071980;

// dwVertType в файле бывает двух видов: множитель от 0x12071980 или просто
// число связей. Движок принимает оба, принимаем и мы.
int links_from_vertex_type(uint32_t type)
{
    switch (type)
    {
    case 1 * FVF_BASE: case 1: return 1;
    case 2 * FVF_BASE: case 2: return 2;
    case 4 * FVF_BASE: case 3: return 3; // да, 3 связи это множитель 4
    case 5 * FVF_BASE: case 4: return 4;
    default: return 0;
    }
}

int stride_for(int links)
{
    switch (links)
    {
    case 1: return 60;
    case 2: return 64;
    case 3: return 70;
    case 4: return 76;
    default: return 0;
    }
}

template <typename T>
T fetch(const uint8_t* p, size_t offset)
{
    T v;
    std::memcpy(&v, p + offset, sizeof(T));
    return v;
}

std::string to_lower(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(),
        [](unsigned char c) { return char(std::tolower(c)); });
    return s;
}

// Ссылки на .omf записаны с обратными слэшами - это Windows-путь внутри файла.
// Приводим их к разделителю той системы, где мы работаем: на Windows это ничего
// не меняет, а в другом месте иначе не открылся бы ни один файл анимаций, и
// проверить разбор .omf было бы нечем.
#if defined(_WIN32)
constexpr char PATH_SEP = '\\';
#else
constexpr char PATH_SEP = '/';
#endif

std::string normalize_slashes(std::string s)
{
    for (char& c : s)
        if (c == '/' || c == '\\')
            c = PATH_SEP;
    return s;
}

bool read_whole_file(const std::string& path, std::vector<uint8_t>& out)
{
    // (реализация ниже; кеш общих файлов - сразу за ней)
    FILE* f = nullptr;
#if defined(_WIN32)
    if (fopen_s(&f, path.c_str(), "rb") != 0)
        f = nullptr;
#else
    f = std::fopen(path.c_str(), "rb");
#endif
    if (!f)
        return false;

    std::fseek(f, 0, SEEK_END);
    const long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (size <= 0)
    {
        std::fclose(f);
        return false;
    }
    out.resize(size_t(size));
    const size_t got = std::fread(out.data(), 1, out.size(), f);
    std::fclose(f);
    out.resize(got);
    return got > 0;
}

// Общий кеш прочитанных файлов.
//
// Один сталкер тянет 45 МБ анимаций из четырёх .omf, и все модели сталкеров
// тянут ровно те же четыре файла. Держать по копии на модель - это и лишняя
// память, и лишние полсекунды на каждой смене модели в просмотрщике.
//
// Ссылки слабые: как только последняя модель, читавшая файл, закрыта, буфер
// освобождается. Кеш не растёт молча.
std::mutex g_cache_lock;
std::map<std::string, std::weak_ptr<std::vector<uint8_t>>> g_cache;

std::shared_ptr<std::vector<uint8_t>> shared_file(const std::string& path)
{
    std::lock_guard<std::mutex> guard(g_cache_lock);

    const auto it = g_cache.find(path);
    if (it != g_cache.end())
    {
        if (auto alive = it->second.lock())
            return alive;
        g_cache.erase(it);
    }

    auto buffer = std::make_shared<std::vector<uint8_t>>();
    if (!read_whole_file(path, *buffer))
        return nullptr;

    g_cache[path] = buffer;
    return buffer;
}

// Строка, завершённая переводом строки, - в таком виде движок пишет имена
// меток анимации. Копия IReader::r_string, нужна только чтобы не сбить поток.
std::string read_term_string(reader& r)
{
    const uint8_t* start = r.pointer();
    size_t sz = 0;
    auto is_term = [](uint8_t c) { return c == 13 || c == 10; };
    while (!r.eof())
    {
        r.advance(1);
        ++sz;
        if (!r.eof() && is_term(*r.pointer()))
        {
            while (!r.eof() && is_term(*r.pointer()))
                r.advance(1);
            break;
        }
    }
    return std::string(reinterpret_cast<const char*>(start), sz);
}

// Каталог из полного пути, без завершающего разделителя.
std::string dir_of(const std::string& path)
{
    const size_t p = path.find_last_of("\\/");
    return p == std::string::npos ? std::string() : path.substr(0, p);
}

bool file_exists(const std::string& path)
{
    FILE* f = nullptr;
#if defined(_WIN32)
    if (fopen_s(&f, path.c_str(), "rb") != 0)
        return false;
#else
    f = std::fopen(path.c_str(), "rb");
#endif
    if (!f)
        return false;
    std::fclose(f);
    return true;
}

// Если корень мешей не задан явно, ищем его вверх по пути модели: файлы всегда
// лежат внутри gamedata\meshes\... Гадать про gamedata не приходится - имя
// каталога "meshes" в этой цепочке единственное.
std::string guess_meshes_root(const std::string& model_path)
{
    std::string dir = dir_of(model_path);
    while (!dir.empty())
    {
        const size_t p = dir.find_last_of("\\/");
        const std::string leaf = p == std::string::npos ? dir : dir.substr(p + 1);
        if (to_lower(leaf) == "meshes")
            return dir;
        if (p == std::string::npos)
            break;
        dir = dir.substr(0, p);
    }
    return std::string();
}

} // namespace

// ---------------------------------------------------------------------------

bool model::load(const std::string& path, const std::string& meshes_root, std::string& error)
{
    auto buffer = shared_file(path);
    if (!buffer)
    {
        error = "не удалось открыть файл";
        return false;
    }
    m_storage.push_back(buffer);

    reader file(buffer->data(), buffer->size());

    reader header;
    if (!file.find_chunk(OGF_HEADER, header) || header.size() < 44)
    {
        error = "это не .ogf: нет заголовка";
        return false;
    }

    const uint8_t format_version = header.r_u8();
    const uint8_t type = header.r_u8();
    header.r_u16(); // shader_id
    m_bb_min = header.r_vec3();
    m_bb_max = header.r_vec3();

    if (format_version != 4)
    {
        error = "версия формата " + std::to_string(int(format_version)) + ", ожидалась 4";
        return false;
    }
    if (type != MT_SKELETON_ANIM && type != MT_SKELETON_RIGID &&
        type != MT_SKELETON_GEOMDEF_ST && type != MT_SKELETON_GEOMDEF_PM)
    {
        error = "тип модели " + std::to_string(int(type)) + " - не скелетная модель";
        return false;
    }

    if (!load_skeleton(file, error))
        return false;

    if (!load_children(file, error))
        return false;

    if (m_meshes.empty())
    {
        error = "в модели нет рисуемой геометрии";
        return false;
    }

    // Анимации: сначала свои, потом внешние .omf по ссылкам.
    load_motions(file, path);

    const std::string root = meshes_root.empty() ? guess_meshes_root(path) : meshes_root;
    if (!root.empty())
        load_motion_refs(file, root);

    return true;
}

bool model::load_skeleton(reader& file, std::string& error)
{
    reader names;
    if (!file.find_chunk(OGF_S_BONE_NAMES, names))
    {
        error = "нет списка костей";
        return false;
    }

    const uint32_t count = names.r_u32();
    if (count == 0 || count > 4096)
    {
        error = "неправдоподобное число костей: " + std::to_string(count);
        return false;
    }

    std::vector<std::string> parents;
    m_bones.resize(count);
    parents.resize(count);

    for (uint32_t i = 0; i < count; ++i)
    {
        m_bones[i].name = to_lower(names.r_stringZ());
        parents[i] = to_lower(names.r_stringZ());
        names.advance(60); // Fobb - габарит кости, для показа не нужен
        m_bones[i].bind.identity();
        m_bones[i].m2b.identity();
    }
    if (!names.ok())
    {
        error = "список костей оборван";
        return false;
    }

    // Родители по именам.
    m_root = 0xffff;
    for (uint32_t i = 0; i < count; ++i)
    {
        if (parents[i].empty())
        {
            if (m_root == 0xffff)
                m_root = uint16_t(i);
            m_bones[i].parent = 0xffff;
            continue;
        }
        uint16_t id = 0xffff;
        for (uint32_t j = 0; j < count; ++j)
            if (m_bones[j].name == parents[i])
            {
                id = uint16_t(j);
                break;
            }
        m_bones[i].parent = id;
        if (id == 0xffff && m_root == 0xffff)
            m_root = uint16_t(i); // родителя нет - считаем корнем, лишь бы не потерять кость
    }
    if (m_root == 0xffff)
        m_root = 0;

    // Привязка костей.
    reader ik;
    if (file.find_chunk(OGF_S_IKDATA, ik))
    {
        for (uint32_t i = 0; i < count; ++i)
        {
            const uint32_t vers = ik.r_u32();
            ik.r_stringZ();  // game_mtl
            ik.advance(112); // SBoneShape
            ik.advance(72);  // SJointIKData без friction
            if (vers > 0)
                ik.advance(4); // friction

            const vec3 xyz = ik.r_vec3();
            const vec3 t = ik.r_vec3();
            ik.advance(4);  // mass
            ik.advance(12); // center_of_mass

            if (!ik.ok())
                break;

            m_bones[i].bind.setXYZi(xyz);
            m_bones[i].bind.translate_over(t);
        }
    }

    build_m2b();
    return true;
}

// Повторяет CBoneData::CalculateM2B: вниз по дереву передаётся накопленная
// привязка, а в кости остаётся её обратная. Рекурсию развернули в стек - у
// некоторых моделей цепочки длинные, а падать в просмотрщике незачем.
void model::build_m2b()
{
    mat identity;
    identity.identity();

    std::vector<std::pair<uint16_t, mat>> stack;
    std::vector<bool> done(m_bones.size(), false);
    stack.emplace_back(m_root, identity);

    // Дети по родителю - строим один раз.
    std::vector<std::vector<uint16_t>> children(m_bones.size());
    for (uint16_t i = 0; i < uint16_t(m_bones.size()); ++i)
        if (m_bones[i].parent != 0xffff && m_bones[i].parent < m_bones.size())
            children[m_bones[i].parent].push_back(i);

    while (!stack.empty())
    {
        const auto item = stack.back();
        stack.pop_back();
        const uint16_t id = item.first;
        if (id >= m_bones.size() || done[id])
            continue;
        done[id] = true;

        mat accumulated;
        accumulated.mul_43(item.second, m_bones[id].bind);
        for (uint16_t child : children[id])
            stack.emplace_back(child, accumulated);

        m_bones[id].m2b.invert(accumulated);
    }

    // Кости, до которых дерево не дошло (битая иерархия), - хотя бы не мусор.
    for (size_t i = 0; i < m_bones.size(); ++i)
        if (!done[i])
            m_bones[i].m2b.invert(m_bones[i].bind);
}

bool model::load_children(reader& file, std::string& error)
{
    reader children;
    if (!file.find_chunk(OGF_CHILDREN, children))
    {
        error = "нет чанка с частями модели";
        return false;
    }

    std::vector<std::pair<uint32_t, reader>> parts;
    children.enumerate(parts);
    for (auto& part : parts)
    {
        std::string ignored;
        load_child(part.second, ignored); // одна битая часть не отменяет модель
    }
    return true;
}

bool model::load_child(reader& child, std::string& error)
{
    mesh m;

    reader texture;
    if (child.find_chunk(OGF_TEXTURE, texture))
    {
        m.texture = texture.r_stringZ();
        m.shader = texture.r_stringZ();
    }

    if (!load_vertices(child, m, error))
        return false;

    reader indices;
    if (!child.find_chunk(OGF_INDICES, indices))
    {
        error = "у части модели нет индексов";
        return false;
    }
    const uint32_t index_count = indices.r_u32();
    // net1403: сравнение без умножения - index_count * 2 в u32 переполняется (0x80000001 -> 2)
    if (index_count == 0 || index_count % 3 != 0 || indices.left() / 2u < index_count)
    {
        error = "битый список индексов";
        return false;
    }
    m.indices.resize(index_count);
    indices.read(m.indices.data(), index_count * 2u);

    // net1404: прогрессивная часть (MT_SKELETON_GEOMDEF_PM) хранит в одном списке индексов ВСЕ
    // уровни детализации - окна скользят по списку (FSlideWindow: смещение, число треугольников,
    // число вершин). Рисовать нужно одно окно; берём первое - самое подробное. Без этого
    // сталкер рисовался 15 тысячами треугольников вместо 2 тысяч: все уровни друг в друге.
    reader swi;
    if (child.find_chunk(OGF_SWIDATA, swi))
    {
        swi.advance(16); // reserved[4]
        const uint32_t windows = swi.r_u32();
        const uint32_t offset = swi.r_u32();
        const uint16_t triangles = swi.r_u16();
        const uint16_t vertices = swi.r_u16();
        (void)vertices;
        const size_t first = offset, count = size_t(triangles) * 3;
        if (swi.ok() && windows > 0 && count > 0 && first <= m.indices.size() && count <= m.indices.size() - first)
        {
            std::vector<uint16_t> window(m.indices.begin() + std::ptrdiff_t(first),
                m.indices.begin() + std::ptrdiff_t(first + count));
            m.indices.swap(window);
        }
        // битое окно - оставляем список как есть: лишние треугольники лучше пустой модели
    }

    // Индекс за пределами вершин уронил бы рисование в хосте - лучше отбросить
    // такой треугольник здесь, где ещё видно, что происходит.
    const uint16_t limit = uint16_t(m.verts.size());
    for (size_t i = 0; i + 2 < m.indices.size(); i += 3)
        if (m.indices[i] >= limit || m.indices[i + 1] >= limit || m.indices[i + 2] >= limit)
            m.indices[i] = m.indices[i + 1] = m.indices[i + 2] = 0;

    m_meshes.push_back(std::move(m));
    return true;
}

bool model::load_vertices(reader& child, mesh& m, std::string& error)
{
    reader v;
    if (!child.find_chunk(OGF_VERTICES, v))
    {
        error = "у части модели нет вершин";
        return false;
    }

    const uint32_t vertex_type = v.r_u32();
    const uint32_t count = v.r_u32();
    const int links = links_from_vertex_type(vertex_type);
    const int stride = stride_for(links);

    if (!links || !count)
    {
        error = "неизвестный формат вершин: " + std::to_string(vertex_type);
        return false;
    }
    if (v.left() < size_t(count) * size_t(stride))
    {
        error = "вершин меньше, чем обещает заголовок";
        return false;
    }

    const uint8_t* src = v.pointer();
    m.verts.resize(count);

    for (uint32_t i = 0; i < count; ++i)
    {
        const uint8_t* p = src + size_t(i) * size_t(stride);
        vertex& out = m.verts[i];
        out.bone[0] = out.bone[1] = out.bone[2] = out.bone[3] = 0;
        out.weight[0] = 1.f;
        out.weight[1] = out.weight[2] = out.weight[3] = 0.f;

        switch (links)
        {
        case 1:
            out.p = fetch<vec3>(p, 0);
            out.n = fetch<vec3>(p, 12);
            out.uv = fetch<vec2>(p, 48);
            out.bone[0] = uint16_t(fetch<uint32_t>(p, 56));
            break;

        case 2:
        {
            out.bone[0] = fetch<uint16_t>(p, 0);
            out.bone[1] = fetch<uint16_t>(p, 2);
            out.p = fetch<vec3>(p, 4);
            out.n = fetch<vec3>(p, 16);
            const float w = fetch<float>(p, 52);
            out.uv = fetch<vec2>(p, 56);
            // В движке это lerp(P0, P1, w): w - вес ВТОРОЙ кости.
            out.weight[0] = 1.f - w;
            out.weight[1] = w;
            break;
        }

        case 3:
        {
            out.bone[0] = fetch<uint16_t>(p, 0);
            out.bone[1] = fetch<uint16_t>(p, 2);
            out.bone[2] = fetch<uint16_t>(p, 4);
            out.p = fetch<vec3>(p, 6);
            out.n = fetch<vec3>(p, 18);
            out.weight[0] = fetch<float>(p, 54);
            out.weight[1] = fetch<float>(p, 58);
            out.weight[2] = 1.f - out.weight[0] - out.weight[1];
            out.uv = fetch<vec2>(p, 62);
            break;
        }

        case 4:
        {
            out.bone[0] = fetch<uint16_t>(p, 0);
            out.bone[1] = fetch<uint16_t>(p, 2);
            out.bone[2] = fetch<uint16_t>(p, 4);
            out.bone[3] = fetch<uint16_t>(p, 6);
            out.p = fetch<vec3>(p, 8);
            out.n = fetch<vec3>(p, 20);
            out.weight[0] = fetch<float>(p, 56);
            out.weight[1] = fetch<float>(p, 60);
            out.weight[2] = fetch<float>(p, 64);
            out.weight[3] = 1.f - out.weight[0] - out.weight[1] - out.weight[2];
            out.uv = fetch<vec2>(p, 68);
            break;
        }
        }

        // Кость за пределами скелета - вершина уехала бы в бесконечность.
        const uint16_t bone_limit = uint16_t(m_bones.size());
        for (int b = 0; b < 4; ++b)
            if (out.bone[b] >= bone_limit)
            {
                out.bone[b] = 0;
                out.weight[b] = 0.f;
            }
    }

    return true;
}

// ---------------------------------------------------------------------------
// Анимации
// ---------------------------------------------------------------------------

bool model::load_motions(reader& file, const std::string& source)
{
    (void)source;

    reader params;
    if (!file.find_chunk(OGF_S_SMPARAMS, params))
        return false;

    const uint16_t version = params.r_u16();
    if (version > 4)
        return false;

    // Имена костей - в словарь: у сталкера 47 костей и 2543 анимации, перебором
    // это превращается в квадрат на ровном месте.
    std::map<std::string, uint16_t> by_name;
    for (uint16_t i = 0; i < uint16_t(m_bones.size()); ++i)
        by_name.emplace(m_bones[i].name, i);

    // Разделы: они же дают соответствие "номер кости в анимации" -> кость модели.
    std::vector<uint16_t> remap;
    const uint16_t part_count = params.r_u16();
    for (uint16_t part = 0; part < part_count; ++part)
    {
        params.r_stringZ(); // имя раздела
        const uint16_t bone_count = params.r_u16();
        for (uint16_t b = 0; b < bone_count; ++b)
        {
            const std::string name = to_lower(params.r_stringZ());
            const uint32_t index = params.r_u32();

            const auto found = by_name.find(name);
            const uint16_t id = found == by_name.end() ? uint16_t(0xffff) : found->second;

            // net1403: индекс из файла - размер таблицы. Битый файл (0xFFFFFFFF) писал мимо памяти или
            // просил гигабайты; костей не бывает больше 4096 (см. load_skeleton).
            if (index >= 4096)
                return false;
            if (index >= remap.size())
                remap.resize(index + 1, 0xffff);
            remap[index] = id;
        }
        if (!params.ok())
            return false;
    }

    if (remap.size() != m_bones.size())
        return false; // анимации не от этого скелета

    // Описания анимаций.
    const uint16_t motion_count = params.r_u16();
    std::vector<motion> loaded(motion_count);
    for (uint16_t i = 0; i < motion_count; ++i)
    {
        loaded[i].name = to_lower(params.r_stringZ());
        const uint32_t flags = params.r_u32();
        loaded[i].flags = uint16_t(flags);

        params.r_u16(); // bone_or_part
        params.r_u16(); // motion id
        params.advance(16); // speed, power, accrue, falloff

        if (version >= 4)
        {
            const uint32_t marks = params.r_u32();
            for (uint32_t k = 0; k < marks && params.ok(); ++k)
            {
                read_term_string(params);
                const uint32_t intervals = params.r_u32();
                params.advance(size_t(intervals) * 8);
            }
        }
        if (!params.ok())
            return false;
    }

    // Сами ключи.
    reader motions;
    if (!file.find_chunk(OGF_S_MOTIONS, motions))
        return false;

    std::vector<std::pair<uint32_t, reader>> chunks;
    motions.enumerate(chunks);
    if (chunks.empty())
        return false;

    // Номер чанка - это номер анимации плюс один, но полагаться на порядок в
    // файле нельзя, а искать перебором по 2543 чанкам для каждой из 2543
    // анимаций - это те самые полсекунды на загрузку сталкера.
    std::map<uint32_t, reader*> by_id;
    for (auto& c : chunks)
        by_id.emplace(c.first, &c.second);

    for (uint16_t index = 0; index < motion_count; ++index)
    {
        const auto slot = by_id.find(uint32_t(index) + 1);
        if (slot == by_id.end())
            continue;
        reader* body = slot->second;

        motion& M = loaded[index];
        body->r_stringZ(); // имя, дублирует описание
        const uint32_t frames = body->r_u32();
        M.frames = frames;
        M.bones.assign(m_bones.size(), bone_motion{});

        bool damaged = false;
        for (size_t i = 0; i < m_bones.size(); ++i)
        {
            bone_motion track;
            track.count = frames;
            track.flags = body->r_u8();

            if (track.flags & flRKeyAbsent)
            {
                track.keys_r = reinterpret_cast<const int16_t*>(body->pointer());
                body->advance(8);
            }
            else
            {
                body->advance(4); // crc
                track.keys_r = reinterpret_cast<const int16_t*>(body->pointer());
                body->advance(size_t(frames) * 8);
            }

            if (track.flags & flTKeyPresent)
            {
                body->advance(4); // crc
                if (track.flags & flTKey16IsBit)
                {
                    track.keys_t16 = reinterpret_cast<const int16_t*>(body->pointer());
                    body->advance(size_t(frames) * 6);
                }
                else
                {
                    track.keys_t8 = reinterpret_cast<const int8_t*>(body->pointer());
                    body->advance(size_t(frames) * 3);
                }
                track.size_t_ = body->r_vec3();
                track.init_t = body->r_vec3();
            }
            else
            {
                track.init_t = body->r_vec3();
            }

            if (!body->ok())
            {
                damaged = true;
                break;
            }

            const uint16_t target = remap[i];
            if (target < M.bones.size())
                M.bones[target] = track;
        }

        if (damaged || M.frames == 0)
            continue;

        m_motions.push_back(std::move(M));
    }

    return true;
}

void model::load_motion_refs(reader& file, const std::string& meshes_root)
{
    std::vector<std::string> refs;

    reader chunk;
    if (file.find_chunk(OGF_S_MOTION_REFS, chunk))
    {
        // Одна строка, элементы через запятую.
        const std::string list = chunk.r_stringZ();
        size_t start = 0;
        while (start <= list.size())
        {
            const size_t comma = list.find(',', start);
            std::string item = list.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
            while (!item.empty() && (item.front() == ' ' || item.front() == '\t'))
                item.erase(item.begin());
            while (!item.empty() && (item.back() == ' ' || item.back() == '\t'))
                item.pop_back();
            if (!item.empty())
                refs.push_back(item + ".omf");
            if (comma == std::string::npos)
                break;
            start = comma + 1;
        }
    }
    else if (file.find_chunk(OGF_S_MOTION_REFS2, chunk))
    {
        const uint32_t count = chunk.r_u32();
        for (uint32_t i = 0; i < count && chunk.ok(); ++i)
            refs.push_back(chunk.r_stringZ() + ".omf");
    }

    for (const std::string& ref : refs)
    {
        // Маску вида "папка\*.omf" не раскрываем: движку она нужна ради полного
        // набора анимаций, просмотрщику - нет, а рыться по диску за него дорого.
        if (ref.find('*') != std::string::npos)
            continue;

        const std::string path = meshes_root + PATH_SEP + normalize_slashes(ref);
        if (!file_exists(path))
            continue;

        auto buffer = shared_file(path);
        if (!buffer)
            continue;
        m_storage.push_back(buffer);

        reader omf(buffer->data(), buffer->size());
        load_motions(omf, path);
    }
}

// ---------------------------------------------------------------------------
// Поза
// ---------------------------------------------------------------------------

// Поза покоя даёт единичные матрицы, и это не заглушка: скиннинг умножает на
// (привязка кости в модели) * (модель -> кость), а это взаимно обратные матрицы.
// Модель без анимаций так и должна рисоваться прямо из своих вершин.
void model::rest_pose(std::vector<mat>& out) const
{
    out.assign(m_bones.size(), mat{});
    for (auto& m : out)
        m.identity();
}

void model::evaluate(int motion_index, float time, std::vector<mat>& out) const
{
    out.assign(m_bones.size(), mat{});
    for (auto& m : out)
        m.identity();

    if (m_bones.empty())
        return;

    if (motion_index < 0 || motion_index >= int(m_motions.size()))
    {
        rest_pose(out);
        return;
    }

    const motion& M = m_motions[size_t(motion_index)];
    const uint32_t count = M.frames ? M.frames : 1;

    // Кадр как его считает Dequantize: время в кадрах, целая часть - ключ,
    // дробная - доля до следующего. Зацикливание по модулю, как в движке.
    float frames = time * SAMPLE_FPS;
    if (frames < 0.f)
        frames = 0.f;
    const uint32_t frame = uint32_t(frames);
    const float delta = frames - float(frame);

    // Локальные позы.
    std::vector<mat> local(m_bones.size());
    for (size_t i = 0; i < m_bones.size(); ++i)
    {
        static const bone_motion empty_track;
        const bone_motion& track = i < M.bones.size() ? M.bones[i] : empty_track;

        if (!track.keys_r)
        {
            local[i] = m_bones[i].bind;
            continue;
        }

        quat q{ 0.f, 0.f, 0.f, 1.f };
        if (track.flags & flRKeyAbsent)
        {
            q.x = float(track.keys_r[0]) * KEY_QuantI;
            q.y = float(track.keys_r[1]) * KEY_QuantI;
            q.z = float(track.keys_r[2]) * KEY_QuantI;
            q.w = float(track.keys_r[3]) * KEY_QuantI;
        }
        else
        {
            const uint32_t a = (frame + 0) % count;
            const uint32_t b = (frame + 1) % count;
            quat q0, q1;
            q0.x = float(track.keys_r[a * 4 + 0]) * KEY_QuantI;
            q0.y = float(track.keys_r[a * 4 + 1]) * KEY_QuantI;
            q0.z = float(track.keys_r[a * 4 + 2]) * KEY_QuantI;
            q0.w = float(track.keys_r[a * 4 + 3]) * KEY_QuantI;
            q1.x = float(track.keys_r[b * 4 + 0]) * KEY_QuantI;
            q1.y = float(track.keys_r[b * 4 + 1]) * KEY_QuantI;
            q1.z = float(track.keys_r[b * 4 + 2]) * KEY_QuantI;
            q1.w = float(track.keys_r[b * 4 + 3]) * KEY_QuantI;
            q.slerp(q0, q1, delta < 0.f ? 0.f : (delta > 1.f ? 1.f : delta));
        }

        vec3 t = track.init_t;
        if (track.flags & flTKeyPresent)
        {
            const uint32_t a = (frame + 0) % count;
            const uint32_t b = (frame + 1) % count;
            vec3 t0, t1;
            if (track.keys_t16)
            {
                t0.set(float(track.keys_t16[a * 3 + 0]) * track.size_t_.x + track.init_t.x,
                       float(track.keys_t16[a * 3 + 1]) * track.size_t_.y + track.init_t.y,
                       float(track.keys_t16[a * 3 + 2]) * track.size_t_.z + track.init_t.z);
                t1.set(float(track.keys_t16[b * 3 + 0]) * track.size_t_.x + track.init_t.x,
                       float(track.keys_t16[b * 3 + 1]) * track.size_t_.y + track.init_t.y,
                       float(track.keys_t16[b * 3 + 2]) * track.size_t_.z + track.init_t.z);
            }
            else if (track.keys_t8)
            {
                t0.set(float(track.keys_t8[a * 3 + 0]) * track.size_t_.x + track.init_t.x,
                       float(track.keys_t8[a * 3 + 1]) * track.size_t_.y + track.init_t.y,
                       float(track.keys_t8[a * 3 + 2]) * track.size_t_.z + track.init_t.z);
                t1.set(float(track.keys_t8[b * 3 + 0]) * track.size_t_.x + track.init_t.x,
                       float(track.keys_t8[b * 3 + 1]) * track.size_t_.y + track.init_t.y,
                       float(track.keys_t8[b * 3 + 2]) * track.size_t_.z + track.init_t.z);
            }
            else
            {
                t0 = t1 = track.init_t;
            }
            t.lerp(t0, t1, delta);
        }

        local[i].mk_xform(q, t);
    }

    // Собираем иерархию сверху вниз и сразу домножаем на "модель -> кость",
    // как это делает CKinematics::Bone_Calculate + mRenderTransform.
    std::vector<std::vector<uint16_t>> children(m_bones.size());
    for (uint16_t i = 0; i < uint16_t(m_bones.size()); ++i)
        if (m_bones[i].parent != 0xffff && m_bones[i].parent < m_bones.size())
            children[m_bones[i].parent].push_back(i);

    std::vector<mat> world(m_bones.size());
    std::vector<bool> done(m_bones.size(), false);
    std::vector<uint16_t> stack;
    stack.push_back(m_root);
    world[m_root] = local[m_root];
    done[m_root] = true;

    while (!stack.empty())
    {
        const uint16_t id = stack.back();
        stack.pop_back();
        for (uint16_t child : children[id])
        {
            if (done[child])
                continue;
            done[child] = true;
            world[child].mul_43(world[id], local[child]);
            stack.push_back(child);
        }
    }

    for (size_t i = 0; i < m_bones.size(); ++i)
    {
        if (!done[i])
            world[i] = local[i];
        out[i].mul_43(world[i], m_bones[i].m2b);
    }
}

} // namespace xrp
