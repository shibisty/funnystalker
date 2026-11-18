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

    // net1404: для рисования на GPU. Касательные считаются при первом запросе части;
    // начала костей в позе привязки - один раз при загрузке.
    std::vector<std::vector<float>> tangents;
    std::vector<vec3> bind_origins;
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

// Только кости: то же, что repose, без скиннинга вершин на ЦП.
void repose_bones(instance& inst, int motion, float time)
{
    inst.current_motion = motion;
    inst.current_time = time;
    if (motion >= 0 && motion < int(inst.data.motions().size()))
        inst.data.evaluate(motion, time, inst.bones);
    else
        inst.data.rest_pose(inst.bones);
}

// Время анимации по кругу; motion вне списка - поза привязки (-1).
void wrap_time(const instance& inst, int& motion, float& time)
{
    if (motion >= 0 && motion < int(inst.data.motions().size()))
    {
        const float length = float(inst.data.motions()[size_t(motion)].frames) / SAMPLE_FPS;
        if (length > 0.f)
        {
            time = std::fmod(time, length);
            if (time < 0.f)
                time += length;
        }
        else
            time = 0.f;
    }
    else
        motion = -1;
}

// Начало кости в позе привязки, в пространстве модели: перенос матрицы, обратной к "модель -> кость".
void build_bind_origins(instance& inst)
{
    const auto& bones = inst.data.bones();
    inst.bind_origins.resize(bones.size());
    for (size_t i = 0; i < bones.size(); ++i)
    {
        mat bone_to_model;
        bone_to_model.invert(bones[i].m2b);
        inst.bind_origins[i].set(bone_to_model._41, bone_to_model._42, bone_to_model._43);
    }
}

// Касательные по развёртке: сумма по треугольникам, ортогонализация к нормали, знак бинормали в w.
// Тот же расчёт, что computeTangents в gmv, - картинка с картой нормалей совпадает с просмотрщиком.
void build_tangents(const mesh& m, std::vector<float>& out)
{
    const size_t count = m.verts.size();
    std::vector<vec3> tan(count, vec3{ 0.f, 0.f, 0.f });
    std::vector<vec3> bin(count, vec3{ 0.f, 0.f, 0.f });

    for (size_t k = 0; k + 2 < m.indices.size(); k += 3)
    {
        const uint16_t ids[3] = { m.indices[k], m.indices[k + 1], m.indices[k + 2] };
        if (ids[0] >= count || ids[1] >= count || ids[2] >= count)
            continue;
        const vertex& a = m.verts[ids[0]];
        const vertex& b = m.verts[ids[1]];
        const vertex& c = m.verts[ids[2]];

        const vec3 e1{ b.p.x - a.p.x, b.p.y - a.p.y, b.p.z - a.p.z };
        const vec3 e2{ c.p.x - a.p.x, c.p.y - a.p.y, c.p.z - a.p.z };
        const float du1 = b.uv.x - a.uv.x, dv1 = b.uv.y - a.uv.y;
        const float du2 = c.uv.x - a.uv.x, dv2 = c.uv.y - a.uv.y;
        const float det = du1 * dv2 - du2 * dv1;
        if (std::fabs(det) < 1e-12f)
            continue;
        const float f = 1.f / det;
        const vec3 t{ f * (dv2 * e1.x - dv1 * e2.x), f * (dv2 * e1.y - dv1 * e2.y), f * (dv2 * e1.z - dv1 * e2.z) };
        const vec3 s{ f * (du1 * e2.x - du2 * e1.x), f * (du1 * e2.y - du2 * e1.y), f * (du1 * e2.z - du2 * e1.z) };
        for (uint16_t id : ids)
        {
            tan[id].add(t);
            bin[id].add(s);
        }
    }

    out.resize(count * 4);
    for (size_t i = 0; i < count; ++i)
    {
        const vec3& n = m.verts[i].n;
        vec3 t = tan[i];
        const float along = t.x * n.x + t.y * n.y + t.z * n.z;
        t.set(t.x - n.x * along, t.y - n.y * along, t.z - n.z * along);
        if (t.magnitude() < 1e-8f)
        {
            // развёртки нет (вырожденные UV): любая ось, перпендикулярная нормали
            const float ax = std::fabs(n.x) < 0.9f ? 1.f : 0.f, ay = ax != 0.f ? 0.f : 1.f;
            t.set(ay * n.z, -ax * n.z, ax * n.y - ay * n.x);
            if (t.magnitude() < 1e-8f)
                t.set(1.f, 0.f, 0.f);
        }
        t.normalize_safe();
        const vec3 cross{ n.y * t.z - n.z * t.y, n.z * t.x - n.x * t.z, n.x * t.y - n.y * t.x };
        const float sign = cross.x * bin[i].x + cross.y * bin[i].y + cross.z * bin[i].z < 0.f ? -1.f : 1.f;
        out[i * 4 + 0] = t.x;
        out[i * 4 + 1] = t.y;
        out[i * 4 + 2] = t.z;
        out[i * 4 + 3] = sign;
    }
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
    build_bind_origins(*inst);
    inst->tangents.resize(inst->data.meshes().size());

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

    // Заворачиваем время сами: у хоста не должно быть повода помнить
    // длину каждой анимации, чтобы просто крутить её по кругу.
    wrap_time(*inst, motion, time);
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

// --- данные для рисования на GPU (net1404) -----------------------------------

int xrp_mesh_shader(xrp_model model, int mesh, char* buffer, int size)
{
    std::lock_guard<std::mutex> guard(g_lock);
    instance* inst = find(model);
    if (!inst || mesh < 0 || mesh >= int(inst->data.meshes().size()))
        return 0;
    return copy_string(inst->data.meshes()[size_t(mesh)].shader, buffer, size);
}

int xrp_mesh_skin(xrp_model model, int mesh,
    float* positions, float* normals, float* tangents, uint16_t* bones, float* weights)
{
    std::lock_guard<std::mutex> guard(g_lock);
    instance* inst = find(model);
    if (!inst || mesh < 0 || mesh >= int(inst->data.meshes().size()))
        return 0;

    const size_t index = size_t(mesh);
    const xrp::mesh& m = inst->data.meshes()[index];

    if (tangents)
    {
        std::vector<float>& cached = inst->tangents[index];
        if (cached.size() != m.verts.size() * 4)
            build_tangents(m, cached);
        if (!cached.empty())
            std::memcpy(tangents, cached.data(), cached.size() * sizeof(float));
    }

    for (size_t i = 0; i < m.verts.size(); ++i)
    {
        const vertex& v = m.verts[i];
        if (positions)
        {
            positions[i * 3 + 0] = v.p.x;
            positions[i * 3 + 1] = v.p.y;
            positions[i * 3 + 2] = v.p.z;
        }
        if (normals)
        {
            normals[i * 3 + 0] = v.n.x;
            normals[i * 3 + 1] = v.n.y;
            normals[i * 3 + 2] = v.n.z;
        }
        if (!bones && !weights)
            continue;

        // Веса отдаём уже в сумме 1 - как их сводит скиннинг на ЦП (см. skin): шейдеру
        // не нужно знать про связи, обнулённые при загрузке.
        float w[4] = { 0.f, 0.f, 0.f, 0.f };
        float total = 0.f;
        for (int b = 0; b < 4; ++b)
            if (v.weight[b] > 0.f)
            {
                w[b] = v.weight[b];
                total += w[b];
            }
        if (total > 1e-4f)
            for (float& one : w)
                one /= total;
        else
        {
            w[0] = 1.f;
            w[1] = w[2] = w[3] = 0.f;
        }
        for (int b = 0; b < 4; ++b)
        {
            if (bones)
                bones[i * 4 + size_t(b)] = v.bone[b];
            if (weights)
                weights[i * 4 + size_t(b)] = w[b];
        }
    }
    return 1;
}

int xrp_bone_name(xrp_model model, int bone, char* buffer, int size)
{
    std::lock_guard<std::mutex> guard(g_lock);
    instance* inst = find(model);
    if (!inst || bone < 0 || bone >= int(inst->data.bones().size()))
        return 0;
    return copy_string(inst->data.bones()[size_t(bone)].name, buffer, size);
}

int xrp_bone_parent(xrp_model model, int bone)
{
    std::lock_guard<std::mutex> guard(g_lock);
    instance* inst = find(model);
    if (!inst || bone < 0 || bone >= int(inst->data.bones().size()))
        return -1;
    const uint16_t parent = inst->data.bones()[size_t(bone)].parent;
    return parent < inst->data.bones().size() ? int(parent) : -1;
}

int xrp_pose_bones(xrp_model model, int motion, float time)
{
    std::lock_guard<std::mutex> guard(g_lock);
    instance* inst = find(model);
    if (!inst)
        return 0;
    wrap_time(*inst, motion, time);
    repose_bones(*inst, motion, time);
    return 1;
}

int xrp_bone_matrices(xrp_model model, float* out16)
{
    std::lock_guard<std::mutex> guard(g_lock);
    instance* inst = find(model);
    if (!inst)
        return 0;
    if (out16 && !inst->bones.empty())
        std::memcpy(out16, inst->bones.data(), inst->bones.size() * sizeof(mat));
    return int(inst->bones.size());
}

int xrp_bone_positions(xrp_model model, float* out3)
{
    std::lock_guard<std::mutex> guard(g_lock);
    instance* inst = find(model);
    if (!inst)
        return 0;
    const size_t count = inst->bones.size() < inst->bind_origins.size() ? inst->bones.size() : inst->bind_origins.size();
    if (out3)
        for (size_t i = 0; i < count; ++i)
        {
            vec3 p;
            inst->bones[i].transform_tiny(p, inst->bind_origins[i]);
            out3[i * 3 + 0] = p.x;
            out3[i * 3 + 1] = p.y;
            out3[i * 3 + 2] = p.z;
        }
    return int(count);
}

const char* xrp_last_error() { return g_error.c_str(); }
