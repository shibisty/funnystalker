// net190 (R3): намерение «использовать объект» (net158) - из CActor::OnEvent.
#include "StdAfx.h"

#include "mp/core/player_context.h"
#include "mp/server/intent_guard.h"
#include "mp/server/intents.h"

#include "actor/Actor.h"
#include "inventory/InventoryOwner.h"
#include "objects/physics/PhysicObject.h" // net320

namespace mp::server
{
// Исполняется на сервере от имени актёра игрока. Контекст игрока (17.1)
// открыт на время вызова: скрипт, спросивший level.acting_actor(), получит его.
void use_object(const ServerAuthority& server, CActor& actor, const protocol::UseObject& msg)
{
    const IntentGuard guard(server, actor, "use");
    float distance = 0.f;
    CGameObject* object = guard.require_near(msg.object, distance);
    if (!object)
        return;
    bool result = false;
    {
        player_context ctx(&actor);
        result = object->use(&actor);
        // net162: движковый путь разговора (CActor::ActorUse): НПС без
        // скриптового use - разговор начинает сам движок.
        CInventoryOwner* person = smart_cast<CInventoryOwner*>(object);
        CEntityAlive* alive = smart_cast<CEntityAlive*>(object);
        if (person && alive && alive->g_Alive() && object->nonscript_usable() && !actor.IsTalking())
            actor.RunTalkDialog(person, false);
    }
    if (CPhysicObject* door = smart_cast<CPhysicObject*>(object)) // net320: замер двери
        door->diag_door_track();
    DiagMsg("~ net158 use: actor #%u -> [%s] #%u dist=%.1f result=%d", u32(actor.ID()), object->cName().c_str(), u32(raw(msg.object)), distance, result ? 1 : 0);
}
} // namespace mp::server
