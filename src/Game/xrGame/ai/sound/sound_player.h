////////////////////////////////////////////////////////////////////////////
//	Module 		: sound_player.h
//	Created 	: 27.12.2003
//  Modified 	: 27.12.2003
//	Author		: Dmitriy Iassenev
//	Description : Sound player
////////////////////////////////////////////////////////////////////////////

#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1255: экспорт механизмов (xrGameplay)

#include "utils/Random.hpp"
#include "ai_sounds.h"
#include "Core/xrCore/Containers/AssociativeVector.hpp"

class XRGAMEPLAY_API CSoundPlayer : public CRandom32
{
public:
    struct CSoundParams
    {
        u32 m_priority;
        u32 m_synchro_mask;
        shared_str m_bone_name;
    };

    struct CSoundCollectionParams
    {
        shared_str m_sound_prefix;
        shared_str m_sound_player_prefix;
        u32 m_max_count;
        ESoundTypes m_type;

        IC bool operator==(const CSoundCollectionParams& object) const
        {
            if (m_sound_prefix != object.m_sound_prefix)
                return (false);

            if (m_sound_player_prefix != object.m_sound_player_prefix)
                return (false);

            if (m_max_count != object.m_max_count)
                return (false);

            if (m_type != object.m_type)
                return (false);

            return (true);
        }
    };

    struct CSoundCollectionParamsFull : public CSoundParams, public CSoundCollectionParams
    {
        CSound_UserDataPtr m_data;
    };

    struct XRGAMEPLAY_API CSoundCollection : public CRandom32
    {
        xr_vector<ref_sound*> m_sounds;
        u32 m_last_sound_id;

        CSoundCollection(const CSoundCollectionParams& params);
        // Names the ctor would load, without touching the sound render.
        // Used to warm the source cache from a worker thread first.
        // xr_string, not shared_str: this runs on a worker, and interning a
        // shared_str takes str_container's global lock - the same one the game
        // thread touches constantly.
        static void enumerate(const CSoundCollectionParams& params, xr_vector<xr_string>& names);
        // net227: прогрев коллекции для скриптов (sound_theme) на потоке прогрева
        // голосов: имена и источники звука готовы до того, как init_npc зовёт
        // add_sound на игровом потоке. false - уже прогрета или в очереди.
        static bool prefetch_async(const CSoundCollectionParams& params);
        // Главный поток: идут ли ещё прогревы, поставленные prefetch_async.
        static bool prefetch_pending();
        // net919: главный поток - прогрев этой коллекции не идёт (готова или не заказывалась)
        static bool prefetch_ready(const CSoundCollectionParams& params);
        // CLevel::CLevel (stalker_voice_warmup::on_level_create): забыть,
        // что прогревали, - источники могли уйти вместе с прошлым уровнем.
        static void prefetch_reset();
        ~CSoundCollection();
        IC ref_sound* add(ESoundTypes type, LPCSTR name) const;
        const ref_sound& random(u32 id);
    };

    struct CSoundSingle : public CSoundParams
    {
        ref_sound* m_sound;
        u32 m_start_time;
        u32 m_stop_time;
        bool m_started;
        u16 m_bone_id;
        u32 m_net_id{ 0 }; // net197: номер звука у клиентов (mp/server/world_sound.h)

        CSoundSingle() { m_started = false; }
        void destroy();
        void play_at_pos(IGameObject* object, const Fvector& position);

        IC bool started() const { return (m_started); }
    };

    struct CInappropriateSoundPredicate
    {
        u32 m_sound_mask;

        CInappropriateSoundPredicate(u32 sound_mask) : m_sound_mask(sound_mask) {}
        bool operator()(CSoundSingle& sound)
        {
            VERIFY(sound.m_sound);
            bool result = (sound.m_synchro_mask & m_sound_mask) ||
                (!sound.m_sound->_feedback() && (sound.m_stop_time <= Device.dwTimeGlobal));
            if (result)
                sound.destroy();
            return (result);
        }
    };

public:
    typedef std::pair<CSoundCollectionParamsFull, CSoundCollection*> SOUND_COLLECTION;
    typedef AssociativeVector<u32, SOUND_COLLECTION> SOUND_COLLECTIONS;

private:
    SOUND_COLLECTIONS m_sounds;
    // net919 (RS2): коллекции, отложенные до прогрева (монстры при выходе в онлайн) - (параметры, внутренний тип)
    xr_vector<std::pair<CSoundCollectionParamsFull, u32>> m_deferred;
    void add_now(const CSoundCollectionParamsFull& params, u32 internal_type);
    void flush_deferred();
    xr_vector<CSoundSingle> m_playing_sounds;
    u32 m_sound_mask;
    IGameObject* m_object;
    shared_str m_sound_prefix;

    IC Fvector compute_sound_point(const CSoundSingle& sound);
    void remove_inappropriate_sounds(u32 sound_mask);
    void update_playing_sounds();
    bool check_sound_legacy(u32 internal_type) const;

public:
    CSoundPlayer(IGameObject* object);
    virtual ~CSoundPlayer();
    virtual void reinit();
    virtual void reload(LPCSTR section);
    void unload();
    u32 add(LPCSTR prefix, u32 max_count, ESoundTypes type, u32 priority, u32 mask, u32 internal_type, LPCSTR bone_name,
        CSound_UserDataPtr data = 0);
    void remove(u32 internal_type);
    void clear();
    void play(u32 internal_type, u32 max_start_time = 0, u32 min_start_time = 0, u32 max_stop_time = 0,
        u32 min_stop_time = 0, u32 id = u32(-1));
    void update(float time_delta);
    IC void set_sound_mask(u32 sound_mask);
    IC void remove_active_sounds(u32 sound_mask);
    IC const xr_vector<CSoundSingle>& playing_sounds() const;
    IC u32 active_sound_count(bool only_playing = false) const;
    bool need_bone_data() const;
    IC const SOUND_COLLECTIONS& objects() const;
    IC bool active_sound_type(u32 synchro_mask) const;
    IC void sound_prefix(const shared_str& sound_prefix);
    IC const shared_str& sound_prefix() const;
};

extern XRGAMEPLAY_DATA int g_snd_defer; // net919 (RS2): snd_defer_load

#include "sound_player_inline.h"
