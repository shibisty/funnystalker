////////////////////////////////////////////////////////////////////////////
//	Module 		: sound_collection_storage.cpp
//	Created 	: 13.10.2005
//  Modified 	: 13.10.2005
//	Author		: Dmitriy Iassenev
//	Description : sound collection storage
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
#include "sound_collection_storage.h"
#include "Core/xrCore/common/object_broker.h"

XRGAMEPLAY_DATA CSoundCollectionStorage* g_sound_collection_storage = 0;

class collection_predicate
{
private:
    typedef CSoundCollectionStorage::CSoundCollectionParams CSoundCollectionParams;
    typedef CSoundCollectionStorage::SOUND_COLLECTION_PAIR SOUND_COLLECTION_PAIR;

private:
    const CSoundCollectionParams* m_params;

public:
    IC collection_predicate(const CSoundCollectionParams& params) { m_params = &params; }
    IC bool operator()(const SOUND_COLLECTION_PAIR& pair) const { return (*m_params == pair.first); }
};

CSoundCollectionStorage::~CSoundCollectionStorage() { delete_data(m_objects); }
const CSoundCollectionStorage::SOUND_COLLECTION_PAIR& CSoundCollectionStorage::object(
    const CSoundCollectionParams& params)
{
    const coll_key key{params.m_sound_prefix, params.m_sound_player_prefix, params.m_max_count, (u32)params.m_type};
    const auto it = m_index.find(key);
    if (it != m_index.end())
        return m_objects[it->second];

    const size_t idx = m_objects.size();
    m_objects.emplace_back(params, xr_new<CSoundCollection>(params));
    m_index.emplace(key, idx);
    return m_objects[idx];
}
