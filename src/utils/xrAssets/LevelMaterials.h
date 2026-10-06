#pragma once
// net386 (B3.4.2, doc/assets_plan.md): материалы шейдеров уровня - на каждую строку fsL_SHADERS класс
// поверхности (по шейдеру движка) и материал её текстуры: из textures.b3 (с переопределениями), а если
// записи там нет - по исходнику (.dds в gamedata/textures или в папке уровня: террейн, level_lods).
#include "LevelB3.h"
#include "TexturesB3.h"

#include <map>
#include <string>
#include <vector>

namespace xray::assets
{
// Класс по имени шейдера движка ("def_shaders\\def_aref", "levels\\zaton_asfalt"...).
u8 classify_shader(const std::string& engine_shader);

// Строка fsL_SHADERS: шейдер движка и первая текстура (без лайтмап), нормализованное имя.
struct ShaderString
{
    std::string engine;
    std::string texture;
    bool lightmap{};
};
ShaderString split_shader_string(const std::string& s);

struct MaterialStats
{
    u32 shaders{};      // записей
    u32 from_b3{};      // из textures.b3
    u32 from_source{};  // посчитано по .dds из gamedata/textures (записи в textures.b3 нет)
    u32 level_local{};  // из папки уровня
    u32 missing{};      // текстуры нет нигде
    std::map<u8, u32> by_class;
    std::vector<std::string> missing_names; // первые 16
};

// textures - textures.b3 (может быть nullptr: всё по исходникам). read_textures - относительно
// gamedata/textures, read_level - относительно папки уровня. Заполняет b3.materials / material_names.
void build_level_materials(const Level& level, const TexturesB3* textures, const ReadFile& read_textures,
    const ReadFile& read_level, unsigned max_side, LevelB3& b3, MaterialStats& stats);

// Имя текстуры записи.
const char* material_texture(const LevelB3& b3, const B3ShaderMaterial& m);
} // namespace xray::assets
