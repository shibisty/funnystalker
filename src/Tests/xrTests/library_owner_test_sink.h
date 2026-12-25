#pragma once
// mm4, mm5 (doc/library_plan.md LW3a, LW3b): рендер в памяти для тестов владельца потока и рантайма мира. Буферы
// вершин, индексов и матриц лежат векторами; broken_commands сверяет с ними каждую команду кадра.
#include "Core/xrCore/common/LibraryOwner.hpp"

#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace library_owner_test
{
namespace lib = xray::library;

// Рендер в памяти: что владелец положил бы на видеокарту.
struct MemorySink : lib::OwnerSink
{
    std::vector<lib::MeshVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<float> instances; // по 12 на матрицу
    std::map<int, std::pair<int, int>> textures;
    int resizes = 0, next_layer = 0, dropped = 0;
    bool overrun = false; // запись за пределы буфера

    void resize(lib::OwnerPool pool, std::uint32_t units) override
    {
        ++resizes;
        if (pool == lib::OwnerPool::Vertices)
            vertices.resize(units);
        else if (pool == lib::OwnerPool::Indices)
            indices.resize(units);
        else
            instances.resize(std::size_t(units) * 12);
    }

    void write_vertices(std::uint32_t at, const lib::MeshVertex* data, std::uint32_t count) override
    {
        if (std::size_t(at) + count > vertices.size())
            overrun = true;
        else if (count)
            std::memcpy(vertices.data() + at, data, std::size_t(count) * sizeof(lib::MeshVertex));
    }

    void write_indices(std::uint32_t at, const std::uint32_t* data, std::uint32_t count) override
    {
        if (std::size_t(at) + count > indices.size())
            overrun = true;
        else if (count)
            std::memcpy(indices.data() + at, data, std::size_t(count) * 4);
    }

    void write_instances(std::uint32_t at, const float* data, std::uint32_t count) override
    {
        if ((std::size_t(at) + count) * 12 > instances.size())
            overrun = true;
        else if (count)
            std::memcpy(instances.data() + std::size_t(at) * 12, data, std::size_t(count) * 12 * sizeof(float));
    }

    bool put_texture(int texture, const std::string&, const std::vector<std::uint8_t>& file, int& array, int& layer) override
    {
        if (file.size() < 4 || std::memcmp(file.data(), "DDS ", 4) != 0)
            return false;
        array = 0;
        layer = next_layer++;
        textures[texture] = { array, layer };
        return true;
    }

    void drop_texture(int texture) override
    {
        textures.erase(texture);
        ++dropped;
    }

    // mm16: сетки, о которых владелец сообщил для структур ускорения лучей
    struct Placed
    {
        std::uint32_t v0 = 0, nv = 0, i0 = 0, ni = 0;
        std::vector<lib::GeometryPart> parts;
    };

    std::map<std::uint64_t, Placed> placed;
    int placements = 0, leavings = 0;
    int geometry_errors = 0; // сообщений о том, чего в буферах нет, повторных и о неизвестном

    void geometry_placed(std::uint64_t id, std::uint32_t v0, std::uint32_t nv, std::uint32_t i0, std::uint32_t ni, const lib::GeometryPart* parts,
        std::uint32_t count) override
    {
        ++placements;
        bool ok = !placed.count(id) && nv && ni && std::size_t(v0) + nv <= vertices.size() && std::size_t(i0) + ni <= indices.size();
        Placed p;
        p.v0 = v0;
        p.nv = nv;
        p.i0 = i0;
        p.ni = ni;
        for (std::uint32_t k = 0; ok && k < count; ++k)
        {
            const lib::GeometryPart& part = parts[k];
            ok = part.count >= 3 && part.count % 3 == 0 && std::uint64_t(part.first) + part.count <= ni && part.kind >= -1 && part.kind <= 2;
            for (std::uint32_t j = 0; ok && j < part.count; ++j)
                ok = indices[std::size_t(i0) + part.first + j] < nv; // индексы считают вершины от v0
            for (std::uint32_t j = 0; ok && j < k; ++j)              // части не перекрываются
                ok = part.first >= parts[j].first + parts[j].count || parts[j].first >= part.first + part.count;
            p.parts.push_back(part);
        }
        geometry_errors += ok ? 0 : 1;
        placed[id] = p;
    }

    void geometry_dropped(std::uint64_t id) override
    {
        ++leavings;
        geometry_errors += placed.erase(id) ? 0 : 1;
    }
};

struct Frame
{
    std::vector<lib::DrawCommand> commands;
    std::vector<lib::DrawRecord> records;
    std::vector<lib::DrawRun> runs;
    lib::FrameStats stats;
};

// Каждая команда кадра указывает на то, что действительно лежит в буферах: матрицы - внутри матриц одной ячейки в
// памяти, индексы - внутри одного уровня модели, а вершины по этим индексам - внутри его же вершин. -> число ошибок
inline int broken_commands(const lib::WorldOwner& owner, const MemorySink& sink, const std::vector<lib::DrawCommand>& commands)
{
    int bad = 0;
    for (const lib::DrawCommand& c : commands)
    {
        bool cell_ok = false;
        for (int i : owner.stream().cells_in_memory())
            if (const auto* place = owner.cell_place(i))
                cell_ok = cell_ok || (c.base_instance >= place->first && c.base_instance + c.instances <= place->first + place->second);
        bool mesh_ok = false;
        for (int m = 0; m < static_cast<int>(owner.stream().models()) && !mesh_ok; ++m)
            for (int lod = 0; lod < lib::stream_max_lod && !mesh_ok; ++lod)
                if (const auto* place = owner.mesh_place(m, lod))
                {
                    const std::uint32_t v0 = (*place)[0], nv = (*place)[1], i0 = (*place)[2], ni = (*place)[3];
                    if (static_cast<std::uint32_t>(c.base_vertex) != v0 || c.first < i0 || c.first + c.count > i0 + ni)
                        continue;
                    mesh_ok = true;
                    for (std::uint32_t k = 0; k < c.count; ++k)
                        mesh_ok = mesh_ok && sink.indices[c.first + k] < nv;
                }
        bad += (cell_ok && mesh_ok && c.count % 3 == 0 && c.instances > 0) ? 0 : 1;
    }
    return bad;
}

inline int broken_commands(const lib::WorldOwner& owner, const MemorySink& sink, const Frame& f)
{
    return broken_commands(owner, sink, f.commands);
}

inline lib::OwnerView view_at(double x, double y, double z, double range = 150.0)
{
    lib::OwnerView v;
    v.cam[0] = x;
    v.cam[1] = y;
    v.cam[2] = z;
    v.range = range;
    return v;
}
} // namespace library_owner_test
