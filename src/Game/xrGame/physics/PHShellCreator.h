#include "Game/xrGame/objects/base/gameplay_api.h" // net1255: экспорт механизмов (xrGameplay)
#ifndef PHSHELL_CREATOR_H
#define PHSHELL_CREATOR_H

#include "ph_shell_interface.h"

class XRGAMEPLAY_API CPHShellSimpleCreator : public IPhysicShellCreator
{
public:
    virtual void CreatePhysicsShell();

protected:
private:
};
#endif
