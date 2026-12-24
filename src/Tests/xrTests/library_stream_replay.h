#pragma once

// mm3 (doc/library_plan.md LW2): владелец потока по простым правилам - тем же, по которым поток редактора записан в
// trace.bin (мувимейкер, scripts/engine_fixtures.py, stream_trace). Проигрывает запись со своим потоком и сверяет
// ответ за ответом: какие ячейки читать и отпускать, запросы моделей, уровней и текстур, команды кадра с записями и
// прогонами, простаивающее.
//
// Правила владельца, каждый раунд: отпустить ячейки, которые назвал поток, и прочитать те, что он просит и что есть
// (матрицы ложатся подряд); затем `selects` раз: отбор, кадр, и выдать запрошенное - заголовок каждой модели, первые `serve`
// уровней (вершины и индексы подряд), каждую текстуру (массив = длина имени mod 4 - 1, слой - следующий в этом
// массиве). После раунда с `evict` уровни и текстуры, которые никто не рисовал в последнем отборе, отпускаются.
#include "Core/xrCore/common/LibraryStream.hpp"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace library_stream_replay
{
namespace lib = xray::library;

struct Result
{
    std::size_t rounds = 0, selects = 0, commands = 0, requests = 0, cells = 0;
    std::size_t inexact = 0; // расстояний в запросах, не совпавших до бита (в пределах допуска)
    std::string error;       // первое расхождение; пусто - всё совпало

    bool ok() const
    {
        return error.empty();
    }
};

// Файл части библиотеки по пути от её корня; false - файла нет.
using ReadFile = std::function<bool(const std::string& rel, std::vector<std::uint8_t>& out)>;

namespace detail
{
class Reader
{
public:
    Reader(const std::uint8_t* data, std::size_t size) : m_at(data), m_end(data + size) {}

    template <typename T>
    T get()
    {
        T v{};
        if (static_cast<std::size_t>(m_end - m_at) < sizeof(T))
        {
            m_bad = true;
            return v;
        }
        std::memcpy(&v, m_at, sizeof(T));
        m_at += sizeof(T);
        return v;
    }

    const std::uint8_t* bytes(std::size_t n)
    {
        if (static_cast<std::size_t>(m_end - m_at) < n)
        {
            m_bad = true;
            return nullptr;
        }
        const std::uint8_t* p = m_at;
        m_at += n;
        return p;
    }

    bool bad() const
    {
        return m_bad;
    }

    bool done() const
    {
        return m_at == m_end;
    }

private:
    const std::uint8_t* m_at;
    const std::uint8_t* m_end;
    bool m_bad = false;
};

inline bool close(double a, double b, std::size_t& inexact)
{
    if (a == b)
        return true;
    ++inexact;
    return std::fabs(a - b) <= 1e-12 * (std::max)(1.0, (std::max)(std::fabs(a), std::fabs(b)));
}
} // namespace detail

inline Result replay(const ReadFile& read, const std::string& world, const std::uint8_t* trace, std::size_t trace_size)
{
    Result res;
    const auto fail = [&res](std::size_t round, int select, const std::string& what)
    {
        res.error = "round " + std::to_string(round) + (select >= 0 ? " select " + std::to_string(select) : "") + ": " + what;
        return res;
    };
    std::vector<std::uint8_t> ltx, cells_json, materials_json, data;
    const std::string dir = "worlds/" + world + "/";
    if (!read(dir + "world.ltx", ltx) || !read(dir + "cells.json", cells_json))
        return fail(0, -1, "no manifest");
    lib::Manifest manifest;
    if (!lib::read_manifest(std::string_view(reinterpret_cast<const char*>(ltx.data()), ltx.size()),
            std::string_view(reinterpret_cast<const char*>(cells_json.data()), cells_json.size()), manifest))
        return fail(0, -1, "the manifest is not read");
    lib::CellIndex index;
    index.build(manifest);
    lib::StreamMaterials materials;
    if (read(dir + "materials.json", materials_json))
        lib::read_materials(std::string_view(reinterpret_cast<const char*>(materials_json.data()), materials_json.size()), materials);
    lib::Stream stream(index, materials);
    std::unordered_map<std::string, lib::MeshHead> heads;
    std::map<int, int> layers;
    std::int64_t base = 0, vertex = 0, first = 0;

    detail::Reader in(trace, trace_size);
    if (in.get<std::uint32_t>() != 0x52544D53u)
        return fail(0, -1, "not a trace");
    const std::uint32_t rounds = in.get<std::uint32_t>();
    std::vector<lib::DrawCommand> commands;
    std::vector<lib::DrawRecord> records;
    std::vector<lib::DrawRun> runs;
    for (std::uint32_t r = 0; r < rounds && !in.bad(); ++r)
    {
        double cam[3], planes[20], origin[3];
        for (double& v : cam)
            v = in.get<double>();
        const double range = in.get<double>(), tan_pixel = in.get<double>(), err_px = in.get<double>(), min_px = in.get<double>();
        const double grass_range = in.get<double>(), grass_share = in.get<double>();
        const std::uint32_t max_requests = in.get<std::uint32_t>(), selects = in.get<std::uint32_t>(), serve = in.get<std::uint32_t>();
        const bool evict = in.get<std::uint32_t>() != 0;
        for (double& v : planes)
            v = in.get<double>();
        for (double& v : origin)
            v = in.get<double>();
        // ---- ячейки
        std::vector<int> want, drop;
        stream.want_cells(cam[0], cam[2], range, want, drop);
        for (std::vector<int>* list : { &want, &drop })
        {
            const std::uint32_t n = in.get<std::uint32_t>();
            if (n != list->size())
                return fail(r, -1,
                    std::string(list == &want ? "cells to read: " : "cells to let go: ") + std::to_string(list->size()) + ", the editor " + std::to_string(n));
            for (std::uint32_t k = 0; k < n; ++k)
                if (in.get<std::int32_t>() != (*list)[k])
                    return fail(r, -1, std::string(list == &want ? "cells to read" : "cells to let go") + " differ at " + std::to_string(k));
        }
        for (int i : drop)
            stream.drop_cell(i);
        for (int i : want)
        {
            lib::LoadedCell cell;
            if (!read(index.rel(static_cast<std::size_t>(i)), data) || data.empty())
                continue; // названа в манифесте, но не декомпилирована: поток попросит её снова
            if (!lib::load_cell(data.data(), data.size(), cell))
                return fail(r, -1, "the cell is not read: " + index.rel(static_cast<std::size_t>(i)));
            const std::size_t n = cell.n;
            stream.add_cell(i, std::move(cell), static_cast<std::uint32_t>(base));
            base += static_cast<std::int64_t>(n);
            ++res.cells;
        }
        // ---- отборы
        for (std::uint32_t s = 0; s < selects && !in.bad(); ++s)
        {
            const int si = static_cast<int>(s);
            const lib::StreamRequests req = stream.select(cam, tan_pixel, err_px, min_px, max_requests, grass_range, grass_share);
            std::uint32_t n = in.get<std::uint32_t>();
            if (n != req.models.size())
                return fail(r, si, "models asked for: " + std::to_string(req.models.size()) + ", the editor " + std::to_string(n));
            for (std::uint32_t k = 0; k < n; ++k)
            {
                const std::uint16_t len = in.get<std::uint16_t>();
                const std::uint8_t* key = in.bytes(len);
                const double d = in.get<double>();
                if (!key || req.models[k].first != std::string(reinterpret_cast<const char*>(key), len) || !detail::close(req.models[k].second, d, res.inexact))
                    return fail(r, si, "model request " + std::to_string(k) + " differs: " + req.models[k].first);
            }
            n = in.get<std::uint32_t>();
            if (n != req.meshes.size())
                return fail(r, si, "levels asked for: " + std::to_string(req.meshes.size()) + ", the editor " + std::to_string(n));
            for (std::uint32_t k = 0; k < n; ++k)
            {
                const std::int32_t m = in.get<std::int32_t>(), lod = in.get<std::int32_t>();
                const double d = in.get<double>();
                if (req.meshes[k].model != m || req.meshes[k].lod != lod || !detail::close(req.meshes[k].distance, d, res.inexact))
                    return fail(r, si,
                        "level request " +
                            std::to_string(k) +
                            " differs: model " +
                            std::to_string(req.meshes[k].model) +
                            " level " +
                            std::to_string(req.meshes[k].lod) +
                            ", the editor " +
                            std::to_string(m) +
                            " " +
                            std::to_string(lod));
            }
            n = in.get<std::uint32_t>();
            if (n != req.textures.size())
                return fail(r, si, "textures asked for: " + std::to_string(req.textures.size()) + ", the editor " + std::to_string(n));
            for (std::uint32_t k = 0; k < n; ++k)
            {
                const std::int32_t t = in.get<std::int32_t>();
                const double d = in.get<double>();
                if (req.textures[k].first != t || !detail::close(req.textures[k].second, d, res.inexact))
                    return fail(r, si, "texture request " + std::to_string(k) + " differs");
            }
            res.requests += req.models.size() + req.meshes.size() + req.textures.size();
            // ---- кадр
            const lib::FrameStats fs = stream.frame(cam, planes, 5, origin, commands, records, runs);
            n = in.get<std::uint32_t>();
            if (n != commands.size())
                return fail(r, si, "commands: " + std::to_string(commands.size()) + ", the editor " + std::to_string(n));
            const std::uint8_t* want_commands = in.bytes(std::size_t(n) * sizeof(lib::DrawCommand));
            const std::uint8_t* want_records = in.bytes(std::size_t(n) * sizeof(lib::DrawRecord));
            if (in.bad())
                break;
            for (std::uint32_t k = 0; k < n; ++k)
            {
                lib::DrawCommand c;
                std::memcpy(&c, want_commands + std::size_t(k) * sizeof(c), sizeof(c));
                const lib::DrawCommand& g = commands[k];
                if (c.count != g.count || c.instances != g.instances || c.first != g.first || c.base_vertex != g.base_vertex || c.base_instance != g.base_instance)
                    return fail(r, si,
                        "command " +
                            std::to_string(k) +
                            " differs: count " +
                            std::to_string(g.count) +
                            " instances " +
                            std::to_string(g.instances) +
                            " first " +
                            std::to_string(g.first) +
                            " vertex " +
                            std::to_string(g.base_vertex) +
                            " instance " +
                            std::to_string(g.base_instance) +
                            ", the editor " +
                            std::to_string(c.count) +
                            " " +
                            std::to_string(c.instances) +
                            " " +
                            std::to_string(c.first) +
                            " " +
                            std::to_string(c.base_vertex) +
                            " " +
                            std::to_string(c.base_instance));
                if (std::memcmp(want_records + std::size_t(k) * sizeof(lib::DrawRecord), &records[k], sizeof(lib::DrawRecord)) != 0)
                    return fail(r, si, "the record of command " + std::to_string(k) + " differs");
            }
            n = in.get<std::uint32_t>();
            if (n != runs.size())
                return fail(r, si, "runs: " + std::to_string(runs.size()) + ", the editor " + std::to_string(n));
            for (std::uint32_t k = 0; k < n; ++k)
            {
                const std::int32_t pass = in.get<std::int32_t>(), array = in.get<std::int32_t>();
                const std::uint32_t at = in.get<std::uint32_t>(), count = in.get<std::uint32_t>();
                if (runs[k].pass != pass || runs[k].texture_array != array || runs[k].first != at || runs[k].count != count)
                    return fail(r, si, "run " + std::to_string(k) + " differs");
            }
            const std::uint64_t n_commands = in.get<std::uint64_t>(), n_instances = in.get<std::uint64_t>(), n_triangles = in.get<std::uint64_t>();
            if (fs.commands != n_commands || fs.instances != n_instances || fs.triangles != n_triangles)
                return fail(r, si, "the frame's totals differ: triangles " + std::to_string(fs.triangles) + ", the editor " + std::to_string(n_triangles));
            const lib::StreamStats& ss = stream.stats();
            const std::size_t mine[5] = { ss.groups, ss.selected, ss.cells, ss.models, ss.unknown };
            for (std::size_t v : mine)
                if (in.get<std::uint32_t>() != v)
                    return fail(r, si, "the selection's totals differ");
            res.commands += commands.size();
            ++res.selects;
            // ---- владелец выдаёт запрошенное
            for (const auto& mr : req.models)
            {
                lib::MeshHead head;
                const bool there = read(lib::mesh_path(mr.first), data) && lib::read_mesh_head(data.data(), data.size(), head);
                if (there)
                    heads[mr.first] = head;
                stream.model_head(mr.first, there ? &head : nullptr);
            }
            for (std::size_t k = 0; k < req.meshes.size() && k < serve; ++k)
            {
                const lib::MeshRequest& q = req.meshes[k];
                const lib::MeshLodInfo& level = heads[stream.model_key(q.model)].lods[static_cast<std::size_t>(q.lod)];
                std::vector<lib::IndexRange> ranges;
                for (const lib::MeshRange& mr : level.ranges)
                    ranges.push_back({ mr.part, mr.first * 3, mr.count * 3 });
                stream.mesh_loaded(q.model, q.lod, vertex, first, ranges);
                vertex += level.points;
                first += std::int64_t(level.triangles) * 3;
            }
            for (const auto& tr : req.textures)
            {
                const int array = static_cast<int>(stream.texture_ref(tr.first).size() % 4) - 1;
                stream.tex_loaded(tr.first, array, layers[array]++);
            }
        }
        // ---- простаивающее
        const std::vector<std::pair<int, int>> idle = stream.idle_meshes(1);
        std::uint32_t n = in.get<std::uint32_t>();
        if (n != idle.size())
            return fail(r, -1, "idle levels: " + std::to_string(idle.size()) + ", the editor " + std::to_string(n));
        for (std::uint32_t k = 0; k < n; ++k)
        {
            const std::int32_t m = in.get<std::int32_t>(), lod = in.get<std::int32_t>();
            if (idle[k].first != m || idle[k].second != lod)
                return fail(r, -1, "idle levels differ at " + std::to_string(k));
        }
        const std::vector<int> idle_textures = stream.idle_textures(1);
        n = in.get<std::uint32_t>();
        if (n != idle_textures.size())
            return fail(r, -1, "idle textures: " + std::to_string(idle_textures.size()) + ", the editor " + std::to_string(n));
        for (std::uint32_t k = 0; k < n; ++k)
            if (in.get<std::int32_t>() != idle_textures[k])
                return fail(r, -1, "idle textures differ at " + std::to_string(k));
        if (evict)
        {
            for (const auto& ml : stream.idle_meshes(0))
                stream.mesh_dropped(ml.first, ml.second);
            for (int t : stream.idle_textures(0))
                stream.tex_dropped(t);
        }
        ++res.rounds;
    }
    if (in.bad() || !in.done())
        return fail(res.rounds, -1, "the trace is cut short or has more than was played");
    return res;
}
} // namespace library_stream_replay
