////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_sound_data.h
//	Created 	: 02.02.2005
//  Modified 	: 02.02.2005
//	Author		: Dmitriy Iassenev
//	Description : Stalker sound data
////////////////////////////////////////////////////////////////////////////

#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1255: экспорт механизмов (xrGameplay)

class CAI_Stalker;

class XRGAMEPLAY_API CStalkerSoundData : public CSound_UserData
{
private:
    CAI_Stalker* m_object;

public:
    IC CStalkerSoundData(CAI_Stalker* object);
    virtual ~CStalkerSoundData();
    virtual void invalidate();
    virtual void accept(CSound_UserDataVisitor* visitor);
    IC CAI_Stalker& object() const;
};

#include "stalker_sound_data_inline.h"
