////////////////////////////////////////////////////////////////////////////
//	Module 		: script_sound.cpp
//	Created 	: 06.02.2004
//  Modified 	: 06.02.2004
//	Author		: Dmitriy Iassenev
//	Description : XRay Script sound class
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "script_sound.h"
#include "script/game_object/script_game_object.h"
#include "script/game_object/script_game_object_impl.h"
#include "objects/base/GameObject.h"
#include "ai/ai_space.h"
#include "xrScriptEngine/script_engine.hpp"
#include "mp/server/world_sound.h" // net197

CScriptSound::CScriptSound(LPCSTR caSoundName, ESoundTypes sound_type)
{
    m_bIsNoSound = !Engine.Sound.IsSoundEnabled();
    m_caSoundToPlay = caSoundName;
    string_path l_caFileName;
    // net200: звук в любом формате (.wav .flac .mp3 .ogg), не только .ogg
    if (sound_file_exist(l_caFileName, caSoundName))
        m_sound.create(caSoundName, st_Effect, sound_type);
    else
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "File not found \"%s\"!", l_caFileName);
}

CScriptSound::~CScriptSound()
{
    if (m_sound._feedback())
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "Playing sound is not completed, but is destroying \"%s\"!",
            m_sound._handle() ? m_sound._handle()->file_name() : "unknown");
        if (m_net_id)
            if (const std::optional<mp::ServerAuthority> server = mp::as_server())
                mp::server::world_sound::stop(*server, m_net_id, false); // net197
    }
    m_sound.destroy();
}

// net197: звук скрипта сервера - клиентам (голос сталкера у костра,
// гитара, музыка, звуки сцен): скрипты у клиента не работают.
static u32 world_sound_play(const ref_sound& sound, CScriptGameObject* object, const Fvector& position, u32 flags,
    float delay, bool feedback)
{
    const std::optional<mp::ServerAuthority> server = mp::as_server();
    if (!server)
        return 0;
    return mp::server::world_sound::play(*server, mp::protocol::WorldSoundSource::script, sound,
        object ? &object->object() : nullptr, position, nullptr, flags, delay, feedback);
}

Fvector CScriptSound::GetPosition() const
{
    VERIFY(m_sound._handle() || m_bIsNoSound);
    const CSound_params* l_tpSoundParams = m_sound.get_params();
    if (l_tpSoundParams)
        return (l_tpSoundParams->position);
    else
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "Sound was not launched, can't get position!");
        return (Fvector().set(0, 0, 0));
    }
}

void CScriptSound::Play(CScriptGameObject* object, float delay, int flags)
{
    THROW3(m_sound._handle() || m_bIsNoSound, "There is no sound", m_caSoundToPlay.c_str());
    //	Msg							("%6d : CScriptSound::Play (%s), delay %f, flags
    //%d",Device.dwTimeGlobal,m_sound._handle()->file_name(),delay,flags);
    m_sound.play((object) ? &object->object() : NULL, flags, delay);
    const CSound_params* params = m_sound.get_params();
    m_net_id = world_sound_play(m_sound, object, params ? params->position : Fvector().set(0, 0, 0), u32(flags),
        delay, true); // net197
}

void CScriptSound::PlayAtPos(CScriptGameObject* object, const Fvector& position, float delay, int flags)
{
    THROW3(m_sound._handle() || m_bIsNoSound, "There is no sound", m_caSoundToPlay.c_str());
    //	Msg							("%6d : CScriptSound::Play (%s), delay %f, flags
    //%d",m_sound._handle()->file_name(),delay,flags);
    m_sound.play_at_pos((object) ? &object->object() : NULL, position, flags, delay);
    m_net_id = world_sound_play(m_sound, object, position, u32(flags), delay, true); // net197
}

void CScriptSound::PlayNoFeedback(
    CScriptGameObject* object, u32 flags /*!< Looping */, float delay /*!< Delay */, Fvector pos, float vol)
{
    THROW3(m_sound._handle() || m_bIsNoSound, "There is no sound", m_caSoundToPlay.c_str());
    m_sound.play_no_feedback((object) ? &object->object() : NULL, flags, delay, &pos, &vol);
    // net197: без обратной связи - номера нет, громкость - явно.
    if (const std::optional<mp::ServerAuthority> server = mp::as_server())
        (void)mp::server::world_sound::play(*server, mp::protocol::WorldSoundSource::script, m_sound,
            object ? &object->object() : nullptr, pos, nullptr, flags, delay, false, vol);
}

void CScriptSound::Stop()
{
    VERIFY(m_sound._handle() || m_bIsNoSound);
    m_sound.stop();
    if (m_net_id)
        if (const std::optional<mp::ServerAuthority> server = mp::as_server())
            mp::server::world_sound::stop(*server, m_net_id, false); // net197
    m_net_id = 0;
}

void CScriptSound::StopDeferred()
{
    VERIFY(m_sound._handle() || m_bIsNoSound);
    m_sound.stop_deferred();
    if (m_net_id)
        if (const std::optional<mp::ServerAuthority> server = mp::as_server())
            mp::server::world_sound::stop(*server, m_net_id, true); // net197
    m_net_id = 0;
}

void CScriptSound::SetPosition(const Fvector& position)
{
    VERIFY(m_sound._handle() || m_bIsNoSound);
    m_sound.set_position(position);
    if (m_net_id)
        if (const std::optional<mp::ServerAuthority> server = mp::as_server())
            mp::server::world_sound::set_position(*server, m_net_id, position); // net197
}

void CScriptSound::SetFrequency(float frequency)
{
    VERIFY(m_sound._handle() || m_bIsNoSound);
    m_sound.set_frequency(frequency);
    if (m_net_id)
        if (const std::optional<mp::ServerAuthority> server = mp::as_server())
            mp::server::world_sound::set_frequency(*server, m_net_id, frequency); // net197
}

void CScriptSound::SetVolume(float volume)
{
    VERIFY(m_sound._handle() || m_bIsNoSound);
    m_sound.set_volume(volume);
    if (m_net_id)
        if (const std::optional<mp::ServerAuthority> server = mp::as_server())
            mp::server::world_sound::set_volume(*server, m_net_id, volume); // net197
}
