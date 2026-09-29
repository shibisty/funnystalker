////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_human_abstract.cpp
//	Created 	: 27.10.2005
//  Modified 	: 27.10.2005
//	Author		: Dmitriy Iassenev
//	Description : ALife human abstract class
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "debug/ai/ai_trace.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "alife_human_brain.h"
#include "alife_human_object_handler.h"
#include "ai/ai_space.h"
#include "alife/alife_simulator.h"
#include "gameplay/relations/relation_registry.h"

void CSE_ALifeHumanAbstract::update()
{
    if (!bfActive())
        return;

    // Замер 4a. Три числа на одну строку, потому что поодиночке каждое врёт:
    //   online   - сколько обновлений досталось онлайновым (правило 9: доказать,
    //              что ветка вообще работает, иначе пустая трасса неотличима);
    //   assigned - сколько из них закончились назначенной работой;
    //   changed  - сколько сменили смарт-террейн. Именно changed отвечает на
    //              вопрос, делает ли правка что-нибудь, а не просто крутится.
    if (ai_trace::enabled())
    {
        static u32 s_online = 0;
        static u32 s_assigned = 0;
        static u32 s_changed = 0;

        const bool online = m_bOnline;
        const u16 before = m_smart_terrain_id;

        brain().update();

        if (online)
        {
            ++s_online;
            if (m_smart_terrain_id != ALife::INVALID_TERRAIN_ID)
                ++s_assigned;

            // Шаг обхода реестра - 10 объектов на тик при тысяче в нём, то есть
            // одно обновление на объект примерно раз в сто тиков. Печатать раз
            // в 200 срабатываний, как у частых счётчиков, здесь бессмысленно:
            // первая запись дала "online=1" и больше ничего, и по ней нельзя
            // отличить единицу от ста девяноста девяти.
            if (s_online == 1 || (s_online % 20) == 0)
                ai_trace::note(nullptr, "alife_online_brain", "kind=%s;online=%u;assigned=%u;changed=%u", "human",
                    s_online, s_assigned, s_changed);

            // Смена работы - редкое событие и главный ответ шага, поэтому
            // пишется каждая, а не счётчиком. Если их окажется много - счётчик
            // рядом это покажет, и тогда правка отбирает работу у скриптов.
            if (m_smart_terrain_id != before)
            {
                ++s_changed;
                ai_trace::note(nullptr, "alife_online_task", "kind=%s;id=%u;from=%u;to=%u;total=%u", "human", u32(ID),
                    u32(before), u32(m_smart_terrain_id), s_changed);
            }
        }

        return;
    }

    brain().update();
}

bool CSE_ALifeHumanAbstract::bfPerformAttack() { return (brain().perform_attack()); }
ALife::EMeetActionType CSE_ALifeHumanAbstract::tfGetActionType(
    CSE_ALifeSchedulable* schedulable, int iGroupIndex, bool bMutualDetection)
{
    return (brain().action_type(schedulable, iGroupIndex, bMutualDetection));
}

void CSE_ALifeHumanAbstract::vfDetachAll(bool bFictitious) { brain().objects().detach_all(bFictitious); }
void CSE_ALifeHumanAbstract::vfUpdateWeaponAmmo() { brain().objects().update_weapon_ammo(); }
void CSE_ALifeHumanAbstract::vfProcessItems() { brain().objects().process_items(); }
void CSE_ALifeHumanAbstract::vfAttachItems(ALife::ETakeType tTakeType) { brain().objects().attach_items(); }
CSE_ALifeDynamicObject* CSE_ALifeHumanAbstract::tpfGetBestDetector() { return (brain().objects().best_detector()); }
CSE_ALifeItemWeapon* CSE_ALifeHumanAbstract::tpfGetBestWeapon(ALife::EHitType& tHitType, float& fHitPower)
{
    return (brain().objects().best_weapon());
}

void CSE_ALifeHumanAbstract::on_register()
{
    inherited2::on_register();
    // because we need to load profile to setup graph vertex masks
    specific_character();
}

void CSE_ALifeHumanAbstract::on_unregister() { inherited2::on_unregister(); }
void CSE_ALifeHumanAbstract::spawn_supplies()
{
    specific_character();
    inherited1::spawn_supplies();
    inherited2::spawn_supplies();
}

void CSE_ALifeHumanAbstract::add_online(const bool& update_registries)
{
    CSE_ALifeTraderAbstract::add_online(update_registries);
    brain().on_switch_online();
}

void CSE_ALifeHumanAbstract::add_offline(
    const xr_vector<ALife::_OBJECT_ID>& saved_children, const bool& update_registries)
{
    CSE_ALifeTraderAbstract::add_offline(saved_children, update_registries);
    brain().on_switch_offline();
}
