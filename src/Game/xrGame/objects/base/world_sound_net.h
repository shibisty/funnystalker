#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
// net1222 (G3.1c-14): звук мира по сети (net197) для механизмов (голоса ИИ, звуки скриптов) без mp-типов.
// Тела - world_sound_net.cpp (DOMAIN: роль процесса, mp::server/client::world_sound, протокол).
#include "Engine/xrEngine/api/sound/Sound.h" // ref_sound

class IGameObject;

namespace world_sound_net
{
enum class source { voice, script };
// сервер: сообщить клиентам о запуске; 0 - не отправлен (не сервер, нет клиентов)
u32 play(source src, const ref_sound& sound, const IGameObject* object, const Fvector& position, pcstr bone, u32 flags,
    float delay, bool feedback = true, float volume = -1.f);
void stop(u32 id, bool deferred = false); // сервер: прерван (deferred - доиграть)
void set_position(u32 id, const Fvector& position);
void set_volume(u32 id, float volume);
void set_frequency(u32 id, float frequency);
bool suppress_puppet_voice(const IGameObject& object); // клиент: голос марионетки приходит от сервера

// net1243 (G1b.5): тела - домен (world_sound_net.cpp), для DLL xrGameplay - через таблицу (экземпляр - механизм,
// objects/base/domain_hooks.cpp; заполняет домен при загрузке модуля); объявления выше - справочник.
struct hooks_t // net1243 (G1b.5): тела - домен (world_sound_net.cpp) регистрирует при загрузке модуля
{
    u32 (*play)(source src, const ref_sound& sound, const IGameObject* object, const Fvector& position, pcstr bone, u32 flags, float delay, bool feedback, float volume){};
    void (*stop)(u32 id, bool deferred){};
    void (*set_position)(u32 id, const Fvector& position){};
    void (*set_volume)(u32 id, float volume){};
    void (*set_frequency)(u32 id, float frequency){};
    bool (*suppress_puppet_voice)(const IGameObject& object){};
};
extern XRGAMEPLAY_DATA hooks_t hooks; // экземпляр - механизм (objects/base/domain_hooks.cpp)

inline u32 play(source src, const ref_sound& sound, const IGameObject* object, const Fvector& position, pcstr bone, u32 flags, float delay, bool feedback, float volume) { return hooks.play(src, sound, object, position, bone, flags, delay, feedback, volume); }
inline void stop(u32 id, bool deferred) { hooks.stop(id, deferred); }
inline void set_position(u32 id, const Fvector& position) { hooks.set_position(id, position); }
inline void set_volume(u32 id, float volume) { hooks.set_volume(id, volume); }
inline void set_frequency(u32 id, float frequency) { hooks.set_frequency(id, frequency); }
inline bool suppress_puppet_voice(const IGameObject& object) { return hooks.suppress_puppet_voice(object); }
} // namespace world_sound_net
