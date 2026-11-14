#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
// net409-410 (F2/F3, doc/fx_plan.md): частицы событий - капли крови, искры, сколы. Летят по баллистике, путь
// проверяют лучами Jolt пачкой (ph_particle_rays). Касание: след на статике (кровь), отскок, лежат на полу (сколы).
// Картинка (net410): визуал старого эффекта как пачка спрайтов (IParticleCustom::SetDrivenParticles); у капель
// крови её нет - разлёт дают старые эффекты попаданий (hit_fx). Только клиент с рендером.
//
// Описание (F2) - configs\fx\event_particles.ltx, секция на вид частиц; без файла - значения по умолчанию ниже.
// Перечитывается при загрузке уровня.

class IPhysicsShellHolder;

struct ICampfire; // net1217: костёр (objects/base/zone_api.h)

namespace fx
{
// fx_blood_drops: 1 - кровь от попадания каплями (net409), 0 - одним следом по лучу попадания, как было
extern XRGAMEPLAY_DATA int fx_blood_drops;
// fx_impact_particles: 1 - искры о металл и сколы бетона от попаданий пуль (net410), 0 - нет
extern XRGAMEPLAY_DATA int fx_impact_particles;

// Капли крови от попадания: start - точка попадания, dir - направление удара (единичный), power - доля
// номинального удара (0..), owner - кого ранили (сквозь своё тело капли летят дальше)
void spawn_blood(const Fvector& start, const Fvector& dir, float power, const IPhysicsShellHolder* owner);

// Искры или сколы от попадания пули в статику или объект: вид - по материалу (configs\fx\event_particles.ltx,
// materials), разлёт - отражение выстрела к нормали; power - 0..1
void spawn_impact(u16 material, const Fvector& point, const Fvector& normal, const Fvector& shot_dir, float power);

// net412 (F7): огонь и дым горящей клетки (fire_world) - поток частиц за dt: ground - земля в центре клетки,
// intensity - сила горения 0..1
// net416: scale - размер частиц к размеру вида (огонь на теле - 0,5)
void emit_fire(const Fvector& ground, float cell_size, float intensity, float dt, float scale = 1.f);
// net414 (F7): угли (искры) и тление (дымок) сгоревшей клетки - поток за dt; strength 0..1 - гаснет со временем
void emit_embers(const Fvector& ground, float cell_size, float strength, float dt);

// Стадия particles (до рендера): движение, лучи, последствия
XRGAMEPLAY_API void update_event_particles();
// net727 (A2): тела живых рядом с камерой - силовые поля GPU-частиц рендера (раздвигают дым, пыль, туман)
XRGAMEPLAY_API void push_force_fields();
// net731 (B1): огонь на GPU-частицах DG - вид по имени (configs\fx\gpu_particles.ltx), частота в с; gpu_fire - рендер
// умеет (виды есть) - тогда старые частицы огня и дыма не нужны
XRGAMEPLAY_API bool gpu_stream(pcstr kind, const Fvector& p, const Fvector& dir, float rate);
XRGAMEPLAY_API bool gpu_fire();
// net731: костры - GPU-огонь каждый кадр (список живых костров)
XRGAMEPLAY_API void campfire_add(::ICampfire* cf); // net1217
XRGAMEPLAY_API void campfire_remove(::ICampfire* cf);
XRGAMEPLAY_API void update_campfires_gpu();

// Снос уровня: треугольники и тела старого уровня больше недействительны
void clear_event_particles();
} // namespace fx
