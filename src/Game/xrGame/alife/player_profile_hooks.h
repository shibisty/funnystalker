#pragma once
// net1276 (GS1): сейв игрока отдельно от мира. Механизм (CALifeStorageManager) сообщает домену о записи и загрузке
// сейва; тела - в домене (actor/player_profile.cpp), таблицу заполняет его статический регистратор. Экземпляр -
// objects/base/domain_hooks.cpp.
#include "Game/xrGame/objects/base/gameplay_api.h"

namespace player_profile_hooks
{
struct hooks_t
{
    void (*saved)(pcstr save_file) = nullptr; // имя файла сейва мира с расширением ($game_saves$)
    void (*loaded)(pcstr save_file) = nullptr;
    // net1282 (GS6): true - профиль этого актёра будет записан (его предметы не пишутся в сейв мира)
    bool (*writes_profile_of)(u16 actor_id) = nullptr;
};
extern XRGAMEPLAY_DATA hooks_t hooks;
} // namespace player_profile_hooks
