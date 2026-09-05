// Реализация C-границы: дескрипторы, текущая поза, скиннинг.
//
// Наружу не выходит ни одного типа C++ - только числа и сырые буферы. Так DLL
// грузится из питона через ctypes без обёрток и переживает пересборку хоста.

#include "xrPreview.h"

#include "ogf.h"
#include "xrp_math.h"

#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <vector>

// Директива на уровне файла, а не внутри безымянного пространства: экспортируемые
// функции ниже тоже пользуются vec3, mat и SAMPLE_FPS.
using namespace xrp;

namespace
{

// Одна загруженная модель плюс её текущая поза.
struct instance
{
    model data;

    // Результат скиннинга: по части - позиции и нормали в позе.
    std::vector<std::vector<vec3>> posed_positions;
    std::vector<std::vector<vec3>> posed_normals;

    std::vector<mat> bones;
    int current_motion = -1;
    float current_time = 0.f;
};

std::mutex g_lock;
std::map<xrp_model, instance*> g_models;
xrp_model g_next = 1;
std::string g_error;

instance* find(xrp_model id)
{
    const auto it = g_models.find(id);
    return it == g_models.end() ? nullptr : it->second;
}

int copy_string(const std::string& s, char* buffer, int size)
{
    const int need = int(s.size()) + 1;
    if (!buffer || size <= 0)
        return need;
    const int room = size < need ? size : need;
    std::memcpy(buffer, s.c_str(), size_t(room) - 1);
    buffer[room - 1] = 0;
    return need;
}

// Скиннинг: та же формула, что в get_pos_bones движка. Матрицы уже сложены как
// (поза кости) * (модель -> кость), поэтому вершина просто взвешенно проходит
// через свои кости.
void skin(const mesh& m, const std::vector<mat>& bones,
    std::vector<vec3>& positions, std::vector<vec3>& normals)
{
    positions.resize(m.verts.size());
    normals.resize(m.verts.size());

    const size_t bone_count = bones.size();

    for (size_t i = 0; i < m.verts.size(); ++i)
    {
        const vertex& v = m.verts[i];

        vec3 p{ 0.f, 0.f, 0.f };
        vec3 n{ 0.f, 0.f, 0.f };
        float total = 0.f;

        for (int b = 0; b < 4; ++b)
        {
            const float w = v.weight[b];
            if (w <= 0.f || v.bone[b] >= bone_count)
                continue;

            const mat& M = bones[v.bone[b]];
            vec3 tp, tn;
            M.transform_tiny(tp, v.p);
            M.transform_dir(tn, v.n);
            tp.mul(w);
            tn.mul(w);
            p.add(tp);
            n.add(tn);
            total += w;
        }

        // Веса в файле иногда не дотягивают до единицы. Молча отдать сжатую
        // модель хуже, чем нормализовать: разница видна глазом, причина - нет.
        if (total > 1e-4f)
        {
            if (total < 0.999f || total > 1.001f)
            {
                const float k = 1.f / total;
                p.mul(k);
                n.mul(k);
            }
        }
        else
        {
            p = v.p;
            n = v.n;
        }

        n.normalize_safe();
        positions[i] = p;
        normals[i] = n;
    }
}

void repose(instance& inst, int motion, float time)
{
    inst.current_motion = motion;
    inst.current_time = time;

    if (motion >= 0 && motion < int(inst.data.motions().size()))
        inst.data.evaluate(motion, time, inst.bones);
    else
        inst.data.rest_pose(inst.bones);

    const auto& meshes = inst.data.meshes();
    inst.posed_positions.resize(meshes.size());
    inst.posed_normals.resize(meshes.size());
    for (size_t i = 0; i < meshes.size(); ++i)
        skin(meshes[i], inst.bones, inst.posed_positions[i], inst.posed_normals[i]);
}

} // namespace

// ---------------------------------------------------------------------------

xrp_model xrp_load(const char* path, const char* meshes_root)
{
    std::lock_guard<std::mutex> guard(g_lock);
    g_error.clear();

    if (!path || !*path)
    {
        g_error = "пустой путь";
        return 0;
    }

    instance* inst = new instance();
    std::string error;
    if (!inst->data.load(path, meshes_root ? meshes_root : "", error))
    {
        g_error = error.empty() ? std::string("модель не загрузилась") : error;
        delete inst;
        return 0;
    }

    repose(*inst, -1, 0.f);

    const xrp_model id = g_next++;
    g_models[id] = inst;
    return id;
}

void xrp_free(xrp_model model)
{
    std::lock_guard<std::mutex> guard(g_lock);
    const auto it = g_models.find(model);
    if (it == g_models.end())
        return;
    delete it->second;
    g_models.erase(it);
}

int xrp_bbox(xrp_model model, float* out6)
{
    std::lock_guard<std::mutex> guard(g_lock);
    instance* inst = find(model);
    if (!inst || !out6)
        return 0;

    out6[0] = inst->data.bb_min().x;
    out6[1] = inst->data.bb_min().y;
    out6[2] = inst->data.bb_min().z;
    out6[3] = inst->data.bb_max().x;
    out6[4] = inst->data.bb_max().y;
    out6[5] = inst->data.bb_max().z;
    return 1;
}

int xrp_mesh_count(xrp_model model)
{
    std::lock_guard<std::mutex> guard(g_lock);
    instance* inst = find(model);
    return inst ? int(inst->data.meshes().size()) : 0;
}

int xrp_mesh_texture(xrp_model model, int mesh, char* buffer, int size)
{
    std::lock_guard<std::mutex> guard(g_lock);
    instance* inst = find(model);
    if (!inst || mesh < 0 || mesh >= int(inst->data.meshes().size()))
        return 0;
    return copy_string(inst->data.meshes()[size_t(mesh)].texture, buffer, size);
}

int xrp_vertex_count(xrp_model model, int mesh)
{
    std::lock_guard<std::mutex> guard(g_lock);
    instance* inst = find(model);
    if (!inst || mesh < 0 || mesh >= int(inst->data.meshes().size()))
        return 0;
    return int(inst->data.meshes()[size_t(mesh)].verts.size());
}

int xrp_index_count(xrp_model model, int mesh)
{
    std::lock_guard<std::mutex> guard(g_lock);
    instance* inst = find(model);
    if (!inst || mesh < 0 || mesh >= int(inst->data.meshes().size()))
        return 0;
    return int(inst->data.meshes()[size_t(mesh)].indices.size());
}

int xrp_bone_count(xrp_model model)
{
    std::lock_guard<std::mutex> guard(g_lock);
    instance* inst = find(model);
    return inst ? int(inst->data.bones().size()) : 0;
}

int xrp_motion_count(xrp_model model)
{
    std::lock_guard<std::mutex> guard(g_lock);
    instance* inst = find(model);
    return inst ? int(inst->data.motions().size()) : 0;
}

int xrp_motion_name(xrp_model model, int motion, char* buffer, int size)
{
    std::lock_guard<std::mutex> guard(g_lock);
    instance* inst = find(model);
    if (!inst || motion < 0 || motion >= int(inst->data.motions().size()))
        return 0;
    return copy_string(inst->data.motions()[size_t(motion)].name, buffer, size);
}

float xrp_motion_length(xrp_model model, int motion)
{
    std::lock_guard<std::mutex> guard(g_lock);
    instance* inst = find(model);
    if (!inst || motion < 0 || motion >= int(inst->data.motions().size()))
        return 0.f;
    return float(inst->data.motions()[size_t(motion)].frames) / SAMPLE_FPS;
}

int xrp_motion_frames(xrp_model model, int motion)
{
    std::lock_guard<std::mutex> guard(g_lock);
    instance* inst = find(model);
    if (!inst || motion < 0 || motion >= int(inst->data.motions().size()))
        return 0;
    return int(inst->data.motions()[size_t(motion)].frames);
}

int xrp_motion_loops(xrp_model model, int motion)
{
    std::lock_guard<std::mutex> guard(g_lock);
    instance* inst = find(model);
    if (!inst || motion < 0 || motion >= int(inst->data.motions().size()))
        return 0;
    // esmStopAtEnd = 1 << 1
    return (inst->data.motions()[size_t(motion)].flags & (1 << 1)) ? 0 : 1;
}

int xrp_pose(xrp_model model, int motion, float time)
{
    std::lock_guard<std::mutex> guard(g_lock);
    instance* inst = find(model);
    if (!inst)
        return 0;

    if (motion >= 0 && motion < int(inst->data.motions().size()))
    {
        const float length = float(inst->data.motions()[size_t(motion)].frames) / SAMPLE_FPS;
        if (length > 0.f)
        {
            // Заворачиваем время сами: у хоста не должно быть повода помнить
            // длину каждой анимации, чтобы просто крутить её по кругу.
            time = std::fmod(time, length);
            if (time < 0.f)
                time += length;
        }
        else
            time = 0.f;
    }
    else
        motion = -1;

    repose(*inst, motion, time);
    return 1;
}

int xrp_mesh_geometry(xrp_model model, int mesh,
    float* positions, float* normals, float* uvs, uint16_t* indices)
{
    std::lock_guard<std::mutex> guard(g_lock);
    instance* inst = find(model);
    if (!inst || mesh < 0 || mesh >= int(inst->data.meshes().size()))
        return 0;

    const size_t index = size_t(mesh);
    const xrp::mesh& m = inst->data.meshes()[index];

    if (positions && index < inst->posed_positions.size())
    {
        const auto& src = inst->posed_positions[index];
        if (!src.empty())
            std::memcpy(positions, src.data(), src.size() * sizeof(vec3));
    }

    if (normals && index < inst->posed_normals.size())
    {
        const auto& src = inst->posed_normals[index];
        if (!src.empty())
            std::memcpy(normals, src.data(), src.size() * sizeof(vec3));
    }

    if (uvs && !m.verts.empty())
    {
        for (size_t i = 0; i < m.verts.size(); ++i)
        {
            uvs[i * 2 + 0] = m.verts[i].uv.x;
            uvs[i * 2 + 1] = m.verts[i].uv.y;
        }
    }

    if (indices && !m.indices.empty())
        std::memcpy(indices, m.indices.data(), m.indices.size() * sizeof(uint16_t));

    return 1;
}

const char* xrp_last_error() { return g_error.c_str(); }
