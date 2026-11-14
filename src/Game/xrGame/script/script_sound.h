////////////////////////////////////////////////////////////////////////////
//	Module 		: script_sound.h
//	Created 	: 06.02.2004
//  Modified 	: 06.02.2004
//	Author		: Dmitriy Iassenev
//	Description : XRay Script sound class
////////////////////////////////////////////////////////////////////////////

#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1255: экспорт механизмов (xrGameplay)

#include "ai_sounds.h"

class CScriptGameObject;

class XRGAMEPLAY_API CScriptSound
{
    mutable ref_sound m_sound;
    shared_str m_caSoundToPlay;
    bool m_bIsNoSound = false;
    u32 m_net_id = 0; // net197: номер звука у клиентов (mp/server/world_sound.h)

    friend class CScriptSoundAction;

public:
    CScriptSound(LPCSTR caSoundName, ESoundTypes sound_type = SOUND_TYPE_NO_SOUND);
    virtual ~CScriptSound();
    IC u32 Length();
    IC void Play(CScriptGameObject* object);
    IC void Play(CScriptGameObject* object, float delay);
    void Play(CScriptGameObject* object, float delay, int flags);
    IC void PlayAtPos(CScriptGameObject* object, const Fvector& position);
    IC void PlayAtPos(CScriptGameObject* object, const Fvector& position, float delay);
    void PlayAtPos(CScriptGameObject* object, const Fvector& position, float delay, int flags);
    void PlayNoFeedback(
        CScriptGameObject* object, u32 flags /*!< Looping */, float delay /*!< Delay */, Fvector pos, float vol);
    IC void AttachTail(LPCSTR caSoundName);
    void Stop();
    void StopDeferred();
    void SetPosition(const Fvector& position);
    void SetFrequency(float frequency);
    void SetVolume(float volume);
    IC const CSound_params* GetParams();
    IC void SetParams(CSound_params* sound_params);
    void SetMinDistance(const float fMinDistance);
    IC void SetMaxDistance(const float fMaxDistance);
    Fvector GetPosition() const;
    IC float GetFrequency() const;
    IC float GetMinDistance() const;
    IC float GetMaxDistance() const;
    IC float GetVolume() const;
    IC bool IsPlaying() const;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

#include "script_sound_inline.h"
