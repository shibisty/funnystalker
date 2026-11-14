////////////////////////////////////////////////////////////////////////////
//	Module 		: script_binder.h
//	Created 	: 26.03.2004
//  Modified 	: 26.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Script objects binder
////////////////////////////////////////////////////////////////////////////

#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1255: экспорт механизмов (xrGameplay)

class CSE_Abstract;
class CScriptBinderObject;
class NET_Packet;
class CGameObject;

class XRGAMEPLAY_API CScriptBinder
{
protected:
    CScriptBinderObject* m_object;
    // Схема молчит, но жива. Отличие от clear(): тот удаляет биндер навсегда,
    // и вернуть персонажа его логике после этого нельзя. Приостановка обратима.
    bool m_suspended = false;
    CGameObject* owner;

public:
    CScriptBinder(CGameObject* owner);
    virtual ~CScriptBinder();
    void init();
    void clear();
    void suspend(bool on) { m_suspended = on; }
    bool suspended() const { return m_suspended; }
    void drop_dangling_callbacks();
    virtual void reinit();
    virtual void reload(LPCSTR section);
    virtual BOOL net_Spawn(CSE_Abstract* DC);
    virtual void net_Destroy();
    virtual void shedule_Update(u32 time_delta);
    virtual void save(NET_Packet& output_packet);
    virtual void load(IReader& input_packet);
    virtual BOOL net_SaveRelevant();
    virtual void net_Relcase(IGameObject* object);
    void set_object(CScriptBinderObject* object);
    IC CScriptBinderObject* object();

    // Шаг 8a. Тот же апдейт, но по воле стороны симуляции: приостановка
    // касается клиентского тика, а не схемы как таковой. Зовётся из
    // CAI_Stalker::simulate(), когда биндер у клиента приостановлен ключом
    // ai_stalker_remote и схемы должны тикать вместе с мозгом, а не с кадром.
    void update_from_simulation(u32 time_delta);
};

#include "script_binder_inline.h"
