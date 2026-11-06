#pragma once
// net1217 (G3.1c-11): зоны для механизмов - интерфейс, не класс. ИИ (обход аномалий, восприятие), физика персонажа
// (отлёт от удара зоны), огонь мира и GPU-частицы костров смотрели на CCustomZone/CRadioactiveZone/CZoneCampfire.
// CSpaceRestrictor (рестриктор ИИ - механизм) - общая часть: тип, inside(), ID, имя.
class CSpaceRestrictor;
class CGameObject;

struct IZone
{
    virtual CSpaceRestrictor& zone_restrictor() = 0;
    virtual bool zone_is_radioactive() const = 0; // радиация - не обходится ИИ (CRadioactiveZone)

protected:
    ~IZone() = default;
};

// костёр (CZoneCampfire): огонь мира (net412/417) и GPU-частицы (net731)
struct ICampfire
{
    virtual CGameObject& campfire_object() = 0;
    virtual bool campfire_on() = 0;
    virtual void campfire_turn_on() = 0;
    virtual void campfire_turn_off() = 0;
    virtual void campfire_gpu_emit() = 0;

protected:
    ~ICampfire() = default;
};
