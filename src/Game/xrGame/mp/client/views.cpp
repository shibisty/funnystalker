// net192 (R4): диспетчер видов с сервера - см. views.h
#include "StdAfx.h"

#include "mp/client/pda.h"
#include "mp/client/present.h"
#include "mp/client/talk.h"
#include "mp/client/upgrade.h"
#include "mp/client/views.h"

#include "actor/Actor.h"          // net313
#include "actor/ActorCondition.h" // net316
#include "inventory/eatable_item.h"

namespace mp::client
{
namespace
{
// Перегрузка на нагрузку каждого вида реестра: забыли - не соберётся
// (static_assert в protocol::receive).
struct ViewHandlers
{
    const ClientView& client;
    CActor& actor;

    void operator()(const protocol::DialogView& msg) const
    {
        talk::apply_view(client, actor, msg);
    }

    void operator()(const protocol::PdaChunk& msg) const
    {
        pda::receive(client, actor, msg);
    }

    void operator()(const protocol::PresentCmd& msg) const
    {
        present::apply(client, actor, msg);
    }

    void operator()(const protocol::UpgradeView& msg) const
    {
        upgrade::apply(client, actor, msg);
    }

    // net313: предмет съеден на сервере - его действие своему актёру
    void operator()(const protocol::ItemEffect& msg) const
    {
        if (!msg.section.size() || !pSettings->section_exist(msg.section))
        {
            Msg("! net313 item effect: unknown section [%s] - ignored", msg.section.size() ? msg.section.c_str() : "");
            return;
        }
        const float health = actor.GetfHealth();
        CEatableItem::ApplyEffects(&actor, msg.section);
        DiagMsg("~ net313 item effect: [%s] -> actor #%u (health %.2f)", msg.section.c_str(), u32(actor.ID()), health);
    }

    // net316: скрипт хоста поменял состояние актёра - то же у своего
    void operator()(const protocol::ConditionChange& msg) const
    {
        if (!_valid(msg.value))
            return;
        const float health = actor.GetfHealth();
        CActorCondition& c = actor.conditions();
        switch (msg.param)
        {
        case protocol::ConditionParam::health:     c.ChangeHealth(msg.value); break;
        case protocol::ConditionParam::psy_health: c.ChangePsyHealth(msg.value); break;
        case protocol::ConditionParam::power:      c.ChangePower(msg.value); break;
        case protocol::ConditionParam::satiety:    c.ChangeSatiety(msg.value); break;
        case protocol::ConditionParam::radiation:  c.ChangeRadiation(msg.value); break;
        case protocol::ConditionParam::bleeding:   c.ChangeBleeding(msg.value); break;
        case protocol::ConditionParam::health_set: actor.SetfHealth(std::clamp(msg.value, -0.01f, 1.f)); break;
        }
        static u32 logged = 0;
        if (logged++ < 64)
            DiagMsg("~ net316 condition: %s %+.3f -> actor #%u (health %.2f)", protocol::condition_name(msg.param), msg.value, u32(actor.ID()), health);
    }
};
} // namespace

protocol::Received on_view(const ClientView& client, CActor& actor, protocol::PlayerMsg msg, NET_Packet& packet)
{
    return protocol::receive<protocol::Side::client>(msg, packet, ViewHandlers{ client, actor });
}
} // namespace mp::client
