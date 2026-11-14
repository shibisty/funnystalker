////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_storage_manager.h
//	Created 	: 25.12.2002
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife Simulator storage manager
////////////////////////////////////////////////////////////////////////////

#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1255: экспорт механизмов (xrGameplay)

#include "alife_simulator_base.h"

class NET_Packet;

// net925: сжатие и запись сохранения - на фоновом потоке xrResources. poll - на главном потоке: закрыть готовый
// файл (регистрация в FS); wait = true - дождаться (перед загрузкой, новым сохранением, чтением списка сохранений).
void alife_save_poll(bool wait);

class XRGAMEPLAY_API CALifeStorageManager : public virtual CALifeSimulatorBase
{
    friend class CALifeUpdatePredicate;

protected:
    typedef CALifeSimulatorBase inherited;

protected:
    string_path m_save_name;
    LPCSTR m_section;

private:
    void prepare_objects_for_save();
    void load(void* buffer, const u32& buffer_size, LPCSTR file_name);
    void restore_spawn_properties(); // net1279 (GS4)

public:
    IC CALifeStorageManager(IPureServer* server, LPCSTR section);
    virtual ~CALifeStorageManager();
    bool load(LPCSTR save_name = 0);
    void save(LPCSTR save_name = 0, bool update_name = true);
    void save(NET_Packet& net_packet);
};

#include "alife_storage_manager_inline.h"
