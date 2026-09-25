// net192 (R4): диспетчер видов с сервера - см. views.h
#include "StdAfx.h"

#include "mp/client/pda.h"
#include "mp/client/present.h"
#include "mp/client/talk.h"
#include "mp/client/upgrade.h"
#include "mp/client/views.h"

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
};
} // namespace

protocol::Received on_view(const ClientView& client, CActor& actor, protocol::PlayerMsg msg, NET_Packet& packet)
{
    return protocol::receive<protocol::Side::client>(msg, packet, ViewHandlers{ client, actor });
}
} // namespace mp::client
