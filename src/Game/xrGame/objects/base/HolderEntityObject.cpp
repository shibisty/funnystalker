#include "StdAfx.h"
#include "objects/base/player.h" // net1182: игрок без CActor

#include "HolderEntityObject.h"

#include "effects/ActorEffector.h"
#include "effects/CameraFirstEye.h"
#include "level/Level.h"

#include "Engine/xrEngine/api/render/Kinematics.h"

#include "Engine/Physics/xrPhysics/PhysicsShell.h"
#include "Engine/Physics/xrPhysics/PHItemShell.h" // net309: P_build_ObjectShellFixed

void CHolderEntityObject::BoneCallbackX(CBoneInstance* B)
{
}

void CHolderEntityObject::BoneCallbackY(CBoneInstance* B)
{
}

CHolderEntityObject::CHolderEntityObject()
    : camera(xr_new<CCameraFirstEye>(this, CCameraBase::flRelativeLink | CCameraBase::flPositionRigid | CCameraBase::flDirectionRigid))
{
    camera->Load("holder_entity_object_cam");
}

CHolderEntityObject::~CHolderEntityObject()
{
    xr_delete(camera);
}

void CHolderEntityObject::SetBoneCallbacks()
{
    m_pPhysicsShell->EnabledCallbacks(false);
}

void CHolderEntityObject::ResetBoneCallbacks()
{
    m_pPhysicsShell->EnabledCallbacks(true);
}

void CHolderEntityObject::Load(LPCSTR section)
{
    inheritedPH::Load(section);
    m_bAllowWeapon = pSettings->r_bool(section, "allow_weapon");
    m_bExitLocked = pSettings->r_bool(section, "lock_exit");
    m_bEnterLocked = pSettings->r_bool(section, "lock_enter");

    m_exit_position = READ_IF_EXISTS(pSettings, r_fvector3, section, "exit_pos", Fvector().set(0.0f, 0.0f, 0.0f));
    m_camera_position = READ_IF_EXISTS(pSettings, r_fvector3, section, "camera_pos", Fvector().set(0.0f, 0.0f, 0.0f));
    m_camera_angle = READ_IF_EXISTS(pSettings, r_fvector3, section, "camera_angle", Fvector().set(0.0f, 0.0f, 0.0f));
    m_sUseAction = READ_IF_EXISTS(pSettings, r_string, section, "use_action_hint", nullptr);
}

bool CHolderEntityObject::net_Spawn(CSE_Abstract* DC)
{
    if (!inheritedPH::net_Spawn(DC))
        return false;

    IKinematics* K = smart_cast<IKinematics*>(Visual());
    xr_vector<u16> fixed_bones;
    fixed_bones.push_back(K->LL_GetBoneRoot());
    PPhysicsShell() = P_build_ObjectShellFixed(this, false, fixed_bones); // net309: Jolt, если модель годится

    processing_activate();
    setVisible(true);
    setEnabled(true);
    return true;
}

void CHolderEntityObject::net_Destroy()
{
    inheritedPH::net_Destroy();
    processing_deactivate();
}

void CHolderEntityObject::net_Export(NET_Packet& P) // export to server
{
    inheritedPH::net_Export(P);
}

void CHolderEntityObject::net_Import(NET_Packet& P) // import from server
{
    inheritedPH::net_Import(P);
}

void CHolderEntityObject::attach_actor_script(bool bForce)
{
    PlayerIf()->player_use_holder(this, bForce);
}

void CHolderEntityObject::detach_actor_script(bool bForce)
{
    PlayerIf()->player_use_holder(nullptr, bForce);
}

void CHolderEntityObject::UpdateCL()
{
    inheritedPH::UpdateCL();

    // net1185: водитель - игрок этого процесса: камеры через IPlayer, класс актёра не нужен
    if (OwnerEntity() && OwnerEntity() == Player() && OwnerEntity()->IsMyCamera())
    {
        cam_Update(Device.fTimeDelta, g_fov);
        PlayerIf()->player_cameras().UpdateFromCamera(Camera());
        PlayerIf()->player_cameras().ApplyDevice();
    }
}

void CHolderEntityObject::Hit(SHit* pHDS)
{
    if (!Owner())
        inheritedPH::Hit(pHDS);
}

void CHolderEntityObject::cam_Update(float dt, float fov)
{
    Fvector P;

    XFORM().transform_tiny(P, m_camera_position);

    if (OwnerEntity() && OwnerEntity() == Player())
        PlayerIf()->player_set_torso(-Camera()->yaw, -Camera()->pitch); // rotate head

    Camera()->f_fov = fov;
    Camera()->Update(P, m_camera_angle);
    Level().Cameras().UpdateFromCamera(Camera());
}

void CHolderEntityObject::renderable_Render(u32 context_id, IRenderable* root)
{
    inheritedPH::renderable_Render(context_id, root);
}

void CHolderEntityObject::Action(u16 id, u32 flags)
{
    inheritedHolder::Action(id, flags);
    /*
    switch (id)
    {
        case kWPN_FIRE:
        {
            if (flags == CMD_START)
                FireStart();
            else
                FireEnd();
            break;
        }
    }
    */
}

void CHolderEntityObject::SetParam(int id, Fvector2 val)
{
    inheritedHolder::SetParam(id, val);
}

bool CHolderEntityObject::attach_Actor(CGameObject* actor)
{
    inheritedHolder::attach_Actor(actor);
    SetBoneCallbacks();
    return true;
}

void CHolderEntityObject::detach_Actor()
{
    inheritedHolder::detach_Actor();
    ResetBoneCallbacks();
}

void CHolderEntityObject::OnMouseMove(int dx, int dy)
{
    if (Remote())
        return;
    CCameraBase* C = camera;
    float scale = (C->f_fov / g_fov) * psMouseSens * psMouseSensScale / 50.f;
    if (dx)
    {
        const float d = float(dx) * scale;
        C->Move((d < 0) ? kLEFT : kRIGHT, _abs(d));
    }
    if (dy)
    {
        const float d = ((psMouseInvert.test(1)) ? -1 : 1) * float(dy) * scale * 3.f / 4.f;
        C->Move((d > 0) ? kUP : kDOWN, _abs(d));
    }
}

void CHolderEntityObject::OnKeyboardPress(int dik)
{
    if (Remote())
        return;

    switch (dik)
    {
    case kWPN_FIRE:
        break;
    }
}

void CHolderEntityObject::OnKeyboardRelease(int dik)
{
    if (Remote())
        return;
    switch (dik)
    {
    case kWPN_FIRE:
        break;
    }
}

void CHolderEntityObject::OnKeyboardHold(int dik)
{
}

void CHolderEntityObject::OnControllerPress(int cmd, const ControllerAxisState& state)
{
}

void CHolderEntityObject::OnControllerRelease(int cmd, const ControllerAxisState& state)
{
}

void CHolderEntityObject::OnControllerHold(int cmd, const ControllerAxisState& state)
{
}

void CHolderEntityObject::OnControllerAttitudeChange(Fvector change)
{
}
