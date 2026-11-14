#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
// net1247 (G1b.13): контейнер реестров A-Life (инфопорции, отношения, контакты, статьи, новости, задания, метки карты,
// статистика) - шаблоны над ДОМЕННЫМИ типами; их сохранение/загрузка и деструкторы - код домена. Симулятор (механизм)
// держит контейнер по указателю, load/save зовёт виртуально, а создаёт/удаляет через эту таблицу: экземпляр -
// objects/base/domain_hooks.cpp, заполняет alife_registry_container.cpp (домен) при загрузке модуля.
class CALifeRegistryContainer;

namespace alife_registries
{
struct hooks_t
{
    CALifeRegistryContainer* (*create)(){};
    void (*destroy)(CALifeRegistryContainer*& container){};
};
extern XRGAMEPLAY_DATA hooks_t hooks;

inline CALifeRegistryContainer* create() { return hooks.create(); }
inline void destroy(CALifeRegistryContainer*& container)
{
    if (container)
        hooks.destroy(container);
}
} // namespace alife_registries
