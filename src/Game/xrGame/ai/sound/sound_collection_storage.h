////////////////////////////////////////////////////////////////////////////
//	Module 		: sound_collection_storage.h
//	Created 	: 13.10.2005
//  Modified 	: 13.10.2005
//	Author		: Dmitriy Iassenev
//	Description : sound collection storage
////////////////////////////////////////////////////////////////////////////

#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA

#include "sound_player.h"

class CSoundCollectionStorage
{
public:
    typedef CSoundPlayer::CSoundCollectionParams CSoundCollectionParams;
    typedef CSoundPlayer::CSoundCollection CSoundCollection;
    typedef std::pair<CSoundCollectionParams, CSoundCollection*> SOUND_COLLECTION_PAIR;
    typedef xr_vector<SOUND_COLLECTION_PAIR> OBJECTS;

private:
    OBJECTS m_objects;
    // SDK: O(1) lookup index into m_objects (was a linear find_if over ~569
    // collections, quadratic per NPC spawn). Key = the 4 CSoundCollectionParams
    // fields packed into a shared_str.
    // Cheap key = the already-interned shared_str fields + the two u32s; no
    // per-lookup sprintf or new intern (shared_str compares by interned ptr).
    struct coll_key
    {
        shared_str prefix, player_prefix;
        u32 max_count;
        u32 type;
        bool operator==(const coll_key& o) const
        {
            return prefix == o.prefix && player_prefix == o.player_prefix && max_count == o.max_count && type == o.type;
        }
    };
    struct coll_key_hash
    {
        size_t operator()(const coll_key& k) const
        {
            std::hash<shared_str> h;
            return h(k.prefix) ^ (h(k.player_prefix) << 1) ^ (size_t(k.max_count) * 2654435761u) ^ (size_t(k.type) * 40503u);
        }
    };
    xr_unordered_map<coll_key, size_t, coll_key_hash> m_index;

public:
    virtual ~CSoundCollectionStorage();
    const SOUND_COLLECTION_PAIR& object(const CSoundCollectionParams& params);
};

extern XRGAMEPLAY_DATA CSoundCollectionStorage* g_sound_collection_storage;

IC CSoundCollectionStorage& sound_collection_storage();

#include "sound_collection_storage_inline.h"
