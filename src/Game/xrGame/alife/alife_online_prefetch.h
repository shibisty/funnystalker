#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
// net918 (RS2, doc/resources_plan.md; ai_plan.md AI16): опережающий прогрев ресурсов объектов, подходящих к онлайну.
// A-Life (поток A-Life или главный) при проверке перехода в онлайн сообщает об офлайн-объекте ближе
// online_distance x res_prefetch_ahead; главный поток раз в кадр разбирает очередь: модель объекта и худ-модели
// его вещей - в кэш файлов xrResources (фоновое чтение), звуки монстра - на поток прогрева голосов (кэш источников).
// Когда объект выйдет в онлайн, его загрузка в кадре берёт всё из памяти.
#include <string>
#include <vector>

namespace alife_online_prefetch
{
// любой поток: объект id (секция, секции вложенных вещей) подходит к онлайну; повтор того же id - пропуск
void request(unsigned short id, const char* section, const char* visual, const std::vector<std::string>& children,
    bool monster);
// главный поток (CLevel::OnFrame)
void update();
// CLevel::CLevel - новый уровень: всё заново
void reset();
} // namespace alife_online_prefetch

extern XRGAMEPLAY_DATA float g_res_prefetch_ahead; // доля online_distance (0 - выкл)
