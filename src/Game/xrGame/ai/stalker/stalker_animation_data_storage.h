////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_animation_data_storage.h
//	Created 	: 13.10.2005
//  Modified 	: 13.10.2005
//	Author		: Dmitriy Iassenev
//	Description : Stalker animation data storage
////////////////////////////////////////////////////////////////////////////

#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA

class CStalkerAnimationData;
class IKinematicsAnimated;

class CStalkerAnimationDataStorage
{
public:
    typedef std::pair<IKinematicsAnimated*, CStalkerAnimationData*> OBJECT;
    typedef xr_vector<OBJECT> OBJECTS;

private:
    OBJECTS m_objects;

public:
    virtual ~CStalkerAnimationDataStorage();
    const CStalkerAnimationData* object(IKinematicsAnimated* skeleton_animated);
    void clear();
};

IC CStalkerAnimationDataStorage& stalker_animation_data_storage();

extern XRGAMEPLAY_DATA CStalkerAnimationDataStorage* g_stalker_animation_data_storage;

#include "stalker_animation_data_storage_inline.h"
