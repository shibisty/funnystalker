#include "pch_script.h"
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
#include "xrServer_Objects_ALife_All.h"
#include "level/Level.h"
#include "game/game_cl_base.h"
#include "net/NET_Queue.h"
#include "ai/ai_space.h"
#include "Game/xrAICore/Navigation/game_level_cross_table.h"
#include "Game/xrAICore/Navigation/level_graph.h"
#include "level/client_spawn_manager.h"
#include "Engine/xrEngine/xr_object.h"
#include "Engine/xrEngine/IGame_Persistent.h"
#include "Core/xrCore/net/NET_Messages.h"
#include "level/spawn_census.h" // net229

void CLevel::cl_Process_Spawn(NET_Packet& P)
{
    // Begin analysis
    shared_str s_name;
    P.r_stringZ(s_name);

    // Create DC (xrSE)
    CSE_Abstract* E = F_entity_Create(s_name.c_str());
    R_ASSERT2(E, s_name.c_str());

    E->Spawn_Read(P);
    if (E->s_flags.is(M_SPAWN_UPDATE))
        E->UPDATE_Read(P);

    if (!E->match_configuration())
    {
        F_entity_Destroy(E);
        return;
    }
    //-------------------------------------------------
    //.	Msg ("M_SPAWN - %s[%d][%x] - %d %d", *s_name,  E->ID, E,E->ID_Parent, Device.dwFrame);
    //-------------------------------------------------
    // force object to be local for server client
    if (OnServer())
    {
        E->s_flags.set(M_SPAWN_OBJECT_LOCAL, TRUE);
    };

    /*
    game_spawn_queue.push_back(E);
    if (g_bDebugEvents)		ProcessGameSpawns();
    /*/
    g_sv_Spawn(E);

    F_entity_Destroy(E);
    //*/
};

void CLevel::g_cl_Spawn(LPCSTR name, u8 rp, u16 flags, Fvector pos)
{
    ZoneScoped;

    // Create
    CSE_Abstract* E = F_entity_Create(name);
    VERIFY(E);

    // Fill
    E->s_name = name;
    E->set_name_replace("");
    //.	E->s_gameid			=	u8(GameID());
    E->s_RP = rp;
    E->ID = 0xffff;
    E->ID_Parent = 0xffff;
    E->ID_Phantom = 0xffff;
    E->s_flags.assign(flags);
    E->RespawnTime = 0;
    E->o_Position = pos;

    // Send
    NET_Packet P;
    E->Spawn_Write(P, TRUE);
    Send(P, net_flags(TRUE));

    // Destroy
    F_entity_Destroy(E);
}

#ifdef DEBUG
extern XRGAMEPLAY_DATA Flags32 psAI_Flags;
extern float debug_on_frame_gather_stats_frequency;
#include "debug/ai/ai_debug.h"
#endif // DEBUG

void CLevel::g_sv_Spawn(CSE_Abstract* E)
{
    ZoneScoped;

//	CTimer		T(false);

#ifdef DEBUG
//	Msg					("* CLIENT: Spawn: %s, ID=%d", *E->s_name, E->ID);
#endif

    // Optimization for single-player only	- minimize traffic between client and server
    psNET_Flags.set(NETFLAG_MINIMIZEUPDATES, net_MinimizeUpdates());

    // net229: разбивка спавна - создание (Load секции), net_Spawn, хвост; внутри - визуал, звуки, физика.
    spawn_census::Parts census_parts;
    spawn_census::Parts* const census_prev = spawn_census::g_current;
    spawn_census::g_current = &census_parts;
    const bool census_on = frame_census::enabled();
    const std::uint64_t census_t0 = census_on ? frame_census::now_ns() : 0;
    std::uint64_t census_t1 = census_t0, census_t2 = census_t0;

    // Client spawn
    //	T.Start		();
    IGameObject* O = Objects.Create(E->s_name.c_str());
    if (census_on)
        census_t1 = frame_census::now_ns();
    const bool spawned = O && O->net_Spawn(E);
    if (census_on)
        census_t2 = frame_census::now_ns();
    if (!spawned)
    {
        O->net_Destroy();
        if (!GEnv.isDedicatedServer)
            client_spawn_manager().clear(O->ID());
        Objects.Destroy(O);
        Msg("! Failed to spawn entity '%s'", E->s_name.c_str());
    }
    else
    {
        if (!GEnv.isDedicatedServer)
            client_spawn_manager().callback(O);
        // Msg			("--spawn--SPAWN: %f ms",1000.f*T.GetAsync());

        if ((E->s_flags.is(M_SPAWN_OBJECT_LOCAL)) && (E->s_flags.is(M_SPAWN_OBJECT_ASPLAYER)))
        {
            {
                if (CurrentEntity() != NULL)
                {
                    CGameObject* pGO = smart_cast<CGameObject*>(CurrentEntity());
                    if (pGO)
                        pGO->On_B_NotCurrentEntity();
                }
                SetControlEntity(O);
                SetEntity(O); // do not switch !!!
            }
        }

        if (0xffff != E->ID_Parent)
        {
            /*
            // Generate ownership-event
            NET_Packet			GEN;
            GEN.w_begin			(M_EVENT);
            GEN.w_u32			(E->m_dwSpawnTime);//-NET_Latency);
            GEN.w_u16			(GE_OWNERSHIP_TAKE);
            GEN.w_u16			(E->ID_Parent);
            GEN.w_u16			(u16(O->ID()));
            game_events->insert	(GEN);
            /*/
            NET_Packet GEN;
            GEN.write_start();
            GEN.read_start();
            GEN.w_u16(u16(O->ID()));
            cl_Process_Event(E->ID_Parent, GE_OWNERSHIP_TAKE, GEN);
            //*/
        }
    }

    /*if (E->s_flags.is(M_SPAWN_UPDATE)) {
		NET_Packet				temp;
		temp.B.count			= 0;
		E->UPDATE_Write			(temp);
		if (temp.B.count > 0)
		{
			temp.r_seek				(0);
			O->net_Import			(temp);
		}
		}*/ //:(

    //---------------------------------------------------------
    Game().OnSpawn(O);

    spawn_census::g_current = census_prev;
    if (census_on)
    {
        const std::uint64_t t3 = frame_census::now_ns();
        frame_census::add_time("spawn", "create", census_t1 - census_t0);
        frame_census::add_time("spawn", "net_spawn", census_t2 - census_t1);
        frame_census::add_time("spawn", "tail", t3 - census_t2);
        const std::uint64_t total = t3 - census_t0;
        frame_census::add_time("spawn", "total", total);
        if (total >= frame_census::slow_threshold_ns())
        {
            const auto ms = [](std::uint64_t ns) { return double(ns) / 1e6; };
            string512 text;
            xr_sprintf(text, "%s create %.1f net_spawn %.1f tail %.1f | visual %.1f/%u sounds %.1f/%u char_ph %.1f",
                E->s_name.c_str(), ms(census_t1 - census_t0), ms(census_t2 - census_t1), ms(t3 - census_t2),
                ms(census_parts.visual_ns), census_parts.visual_n, ms(census_parts.sounds_ns), census_parts.sounds_n,
                ms(census_parts.char_physics_ns));
            frame_census::report_slow("spawn", "total", total, text);
        }
    }
}

CSE_Abstract* CLevel::spawn_item(
    LPCSTR section, const Fvector& position, u32 level_vertex_id, u16 parent_id, bool return_item)
{
    ZoneScoped;

    CSE_Abstract* abstract = F_entity_Create(section);
    R_ASSERT3(abstract, "Cannot find item with section", section);
    CSE_ALifeDynamicObject* dynamic_object = smart_cast<CSE_ALifeDynamicObject*>(abstract);
    if (dynamic_object && ai().get_level_graph())
    {
        dynamic_object->m_tNodeID = level_vertex_id;
        if (ai().level_graph().valid_vertex_id(level_vertex_id) && ai().get_game_graph() && ai().get_cross_table())
            dynamic_object->m_tGraphID = ai().cross_table().vertex(level_vertex_id).game_vertex_id();
    }

    //оружие спавним с полным магазинои
    CSE_ALifeItemWeapon* weapon = smart_cast<CSE_ALifeItemWeapon*>(abstract);
    if (weapon)
        weapon->a_elapsed = weapon->get_ammo_magsize();

    // Fill
    abstract->s_name = section;
    abstract->set_name_replace(section);
    //.	abstract->s_gameid		= u8(GameID());
    abstract->o_Position = position;
    abstract->s_RP = 0xff;
    abstract->ID = 0xffff;
    abstract->ID_Parent = parent_id;
    abstract->ID_Phantom = 0xffff;
    abstract->s_flags.assign(M_SPAWN_OBJECT_LOCAL);
    abstract->RespawnTime = 0;

    if (!return_item)
    {
        NET_Packet P;
        abstract->Spawn_Write(P, TRUE);
        Send(P, net_flags(TRUE));
        F_entity_Destroy(abstract);
        return (0);
    }
    else
        return (abstract);
}

void CLevel::ProcessGameSpawns()
{
    ZoneScoped;

    while (!game_spawn_queue.empty())
    {
        CSE_Abstract* E = game_spawn_queue.front();

        g_sv_Spawn(E);

        F_entity_Destroy(E);

        game_spawn_queue.pop_front();
    }
}
