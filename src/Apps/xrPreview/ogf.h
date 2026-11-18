// Разбор .ogf/.omf: геометрия, скелет, анимации.
//
// Раскладка вершин здесь не угадана. Она сверена со структурами vertBoned1..4W
// из xrCore/Animation/Bone.hpp и отдельно проверена на 907 моделях всех трёх
// игр - см. таблицу в ogf.cpp.

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "xrp_math.h"

namespace xrp
{

// Идентификаторы чанков - копия OGF_Chuncks из xrCore/FMesh.hpp.
enum : uint32_t
{
    OGF_HEADER = 1,
    OGF_TEXTURE = 2,
    OGF_VERTICES = 3,
    OGF_INDICES = 4,
    OGF_SWIDATA = 6,
    OGF_CHILDREN = 9,
    OGF_S_BONE_NAMES = 13,
    OGF_S_MOTIONS = 14,
    OGF_S_SMPARAMS = 15,
    OGF_S_IKDATA = 16,
    OGF_S_MOTION_REFS = 19,
    OGF_S_MOTION_REFS2 = 24,
};

// Типы модели - MT из xrCore/FMesh.hpp; нам важны только скелетные.
enum : uint8_t
{
    MT_SKELETON_ANIM = 3,
    MT_SKELETON_GEOMDEF_PM = 4,
    MT_SKELETON_GEOMDEF_ST = 5,
    MT_SKELETON_RIGID = 10,
};

// Вершина после разбора: скиннинг уже разложен в четыре пары кость/вес,
// сколько бы связей ни было в файле. Один формат в памяти - одна ветка в коде,
// который её потом крутит.
struct vertex
{
    vec3 p;
    vec3 n;
    vec2 uv;
    uint16_t bone[4];
    float weight[4];
};

// Часть модели: одна текстура и один набор треугольников. В файле это
// вложенный визуал внутри OGF_CHILDREN.
struct mesh
{
    std::string texture;
    std::string shader;
    std::vector<vertex> verts;
    std::vector<uint16_t> indices;
};

struct bone
{
    std::string name;
    uint16_t parent = 0xffff;
    mat bind;  // локальная привязка относительно родителя
    mat m2b;   // модель -> кость, обратная к накопленной привязке
};

// Ключи одной кости в одной анимации. Указатели смотрят прямо в буфер файла:
// анимации занимают мегабайты, и копировать их в свои вектора незачем.
struct bone_motion
{
    uint8_t flags = 0;
    uint32_t count = 0;
    const int16_t* keys_r = nullptr;   // по 4 int16 на ключ
    const int8_t* keys_t8 = nullptr;   // по 3 int8
    const int16_t* keys_t16 = nullptr; // по 3 int16
    vec3 init_t{ 0.f, 0.f, 0.f };
    vec3 size_t_{ 0.f, 0.f, 0.f };
};

struct motion
{
    std::string name;
    uint32_t frames = 0;
    uint16_t flags = 0;                 // esm*, нам нужен esmStopAtEnd = 1
    std::vector<bone_motion> bones;     // по индексу кости модели
};

// Флаги ключей - копия из xrCore/Animation/SkeletonMotions.hpp.
enum : uint8_t
{
    flTKeyPresent = 1 << 0,
    flRKeyAbsent = 1 << 1,
    flTKey16IsBit = 1 << 2,
};

constexpr float SAMPLE_FPS = 30.f;
constexpr float KEY_QuantI = 1.f / 32767.f;

class model
{
public:
    bool load(const std::string& path, const std::string& meshes_root, std::string& error);

    const std::vector<mesh>& meshes() const { return m_meshes; }
    const std::vector<bone>& bones() const { return m_bones; }
    const std::vector<motion>& motions() const { return m_motions; }
    const vec3& bb_min() const { return m_bb_min; }
    const vec3& bb_max() const { return m_bb_max; }

    // Посчитать матрицы костей для кадра анимации и разложить их так, как их
    // ждёт скиннинг: mRenderTransform = поза * (модель -> кость).
    void evaluate(int motion_index, float time, std::vector<mat>& out) const;

    // Поза покоя - то же самое при отсутствии анимаций.
    void rest_pose(std::vector<mat>& out) const;

private:
    bool load_skeleton(class reader& file, std::string& error);
    bool load_children(class reader& file, std::string& error);
    bool load_child(class reader& child, std::string& error);
    bool load_vertices(class reader& child, mesh& m, std::string& error);
    bool load_motions(class reader& file, const std::string& source);
    void load_motion_refs(class reader& file, const std::string& meshes_root);
    void build_m2b();

    std::vector<mesh> m_meshes;
    std::vector<bone> m_bones;
    std::vector<motion> m_motions;
    vec3 m_bb_min{ 0.f, 0.f, 0.f };
    vec3 m_bb_max{ 0.f, 0.f, 0.f };
    uint16_t m_root = 0xffff;

    // Буферы файлов держим живыми: bone_motion смотрит в них указателями.
    std::vector<std::shared_ptr<std::vector<uint8_t>>> m_storage;
};

} // namespace xrp
