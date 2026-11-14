#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
// net412 (F7, doc/fx_plan.md): огонь мира в игре. Сервер ведёт модель горения клеток (xrEngine/world/FireModel.h):
// топливо - из материала земли уровня (configs\fx\fire.ltx), погода - из модели мира (ветер, дождь, влажность),
// поджог - взрывы; живые в горящей клетке получают урон огнём; изменения клеток уходят клиентам (GE_WORLD_FIRE).
// Клиент (и хост) держит зеркало горящих клеток и рисует на них огонь и дым частицами событий (event_particles).

class NET_Packet;

namespace fire_world
{
// fire_world_enable: 1 - огонь мира (net412), 0 - выключен (новые поджоги не принимаются)
extern XRGAMEPLAY_DATA int fire_world_enable;

// Сервер, каждый кадр уровня (CLevel::OnFrame): шаг модели, урон, рассылка
void server_update();
// Сервер: взрыв в точке pos с радиусом взрывной волны - поджечь траву рядом (сухая загорится, мокрая - нет)
XRGAMEPLAY_API void ignite_explosion(const Fvector& pos, float blast_radius);
// Сервер: поджечь круг радиуса radius (консоль, скрипты)
XRGAMEPLAY_API void ignite(const Fvector& pos, float radius);
// net415: сервер - погасить всё (модель - заново, сгоревшее забыто); клиентам - пустой снимок
XRGAMEPLAY_API void clear();

// Клиент: событие GE_WORLD_FIRE (CLevel::cl_Process_Event - до поиска объекта)
void on_event(NET_Packet& packet);
// Клиент и хост, стадия particles: огонь и дым на горящих клетках у камеры
XRGAMEPLAY_API void client_update();

// Снос уровня
void reset();
} // namespace fire_world
