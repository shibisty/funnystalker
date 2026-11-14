#include "pch_script.h"

#include "PhysicsShellHolder.h"
#include "Engine/Physics/xrPhysics/PhysicsShell.h"
#include "xrMessages.h"
#include "physics/ph_shell_interface.h"
#include "Engine/xrEngine/api/render/Kinematics.h"
#include "Engine/xrEngine/script/script_callback_ex.h"
#include "level/Level.h"
#include "Engine/Physics/xrPhysics/PHCommander.h"
#include "Engine/Physics/xrPhysics/PHScriptCall.h"
#include "inventory/weapon_api.h" // net1224: IExplosiveSource
#include "objects/base/component.h" // net1236: события shell_on/shell_off

#include "Engine/Physics/xrPhysics/IPHWorld.h"
#include "Engine/Physics/xrPhysics/IActivationShape.h"

#include "physics/character/CharacterPhysicsSupport.h"
#include "physics/character/PHMovementControl.h"
#include "physics/character/physics_shell_animated.h"
#include "PHCollisionDamageReceiver.h"
#include "Engine/xrEngine/IPhysicsShell.h"
#ifdef DEBUG
#include "Engine/xrEngine/ObjectDump.h"
#include "Engine/xrEngine/materials/GameMtlLib.h" // net398: проходимость стены
#endif

CPhysicsShellHolder::CPhysicsShellHolder()
{
    init();
}

CPhysicsShellHolder::~CPhysicsShellHolder()
{
    VERIFY(!m_pPhysicsShell);
    //#ifndef MASTER_GOLD
    // R_ASSERT( !m_pPhysicsShell );
    //#endif
    xr_delete(m_phSoundPlayer);
    destroy_physics_shell(m_pPhysicsShell);
}

const IObjectPhysicsCollision* CPhysicsShellHolder::physics_collision()
{
    CCharacterPhysicsSupport* char_support = character_physics_support();
    if (char_support)
        char_support->create_animation_collision();
    return this;
}
const IPhysicsShell* CPhysicsShellHolder::physics_shell() const
{
    if (m_pPhysicsShell)
        return m_pPhysicsShell;
    const CCharacterPhysicsSupport* char_support = character_physics_support();
    if (!char_support || !char_support->animation_collision())
        return 0;
    return char_support->animation_collision()->shell();
}

IPhysicsShell* CPhysicsShellHolder::physics_shell() { return m_pPhysicsShell; }
const IPhysicsElement* CPhysicsShellHolder::physics_character() const
{
    const CCharacterPhysicsSupport* char_support = character_physics_support();
    if (!char_support)
        return 0;
    const CPHMovementControl* mov = character_physics_support()->movement();
    VERIFY(mov);
    return mov->IElement();
}
void CPhysicsShellHolder::net_Destroy()
{
    // remove calls
    CPHSriptReqGObjComparer cmpr(this);
    Level().ph_commander_scripts().remove_calls(&cmpr);
    //удалить партиклы из ParticlePlayer
    CParticlesPlayer::net_DestroyParticles();
    CCharacterPhysicsSupport* char_support = character_physics_support();
    if (char_support)
        char_support->destroy_imotion();
    inherited::net_Destroy();
    b_sheduled = false;

    deactivate_physics_shell();
    xr_delete(m_pPhysicsShell);
}

enum EEnableState { stEnable = 0, stDisable, stNotDefitnite }; // stNotDefitnite? Possibly mistaken name
static u8 st_enable_state = (u8)stNotDefitnite;
bool CPhysicsShellHolder::net_Spawn(CSE_Abstract* DC)
{
    CParticlesPlayer::net_SpawnParticles();
    st_enable_state = (u8)stNotDefitnite;
    b_sheduled = true;
    BOOL ret = inherited::net_Spawn(DC); // load
    // create_physic_shell			();
    if (PPhysicsShell() && PPhysicsShell()->isFullActive())
    {
        PPhysicsShell()->GetGlobalTransformDynamic(&XFORM());
        PPhysicsShell()->mXFORM = XFORM();
        switch (EEnableState(st_enable_state))
        {
        case stEnable: PPhysicsShell()->Enable(); break;
        case stDisable: PPhysicsShell()->Disable(); break;
        case stNotDefitnite:; break;
        }
        ApplySpawnIniToPhysicShell(pSettings, PPhysicsShell(), false);

        st_enable_state = (u8)stNotDefitnite;
    }
    return ret;
}

void CPhysicsShellHolder::PHHit(SHit& H)
{
    if (H.phys_impulse() > 0)
        if (m_pPhysicsShell)
            m_pPhysicsShell->applyHit(H.bone_space_position(), H.direction(), H.phys_impulse(), H.bone(), H.type());
}

// void	CPhysicsShellHolder::Hit(float P, Fvector &dir, IGameObject* who, s16 element,
//						 Fvector p_in_object_space, float impulse, ALife::EHitType hit_type)
void CPhysicsShellHolder::Hit(SHit* pHDS)
{
    bool const is_special_burn_hit_2_self = (pHDS->who == this) && (pHDS->boneID == BI_NONE) &&
        ((pHDS->hit_type == ALife::eHitTypeBurn) || (pHDS->hit_type == ALife::eHitTypeLightBurn));
    if (!is_special_burn_hit_2_self)
    {
        PHHit(*pHDS);
    }
}

void CPhysicsShellHolder::create_physic_shell()
{
    VERIFY(!m_pPhysicsShell);
    IPhysicShellCreator* shell_creator = smart_cast<IPhysicShellCreator*>(this);
    if (shell_creator)
        shell_creator->CreatePhysicsShell();
}

void CPhysicsShellHolder::init()
{
    m_pPhysicsShell = NULL;
    m_phSoundPlayer = xr_new<CPHSoundPlayer>(this);
    b_sheduled = false;
}

bool CPhysicsShellHolder::has_shell_collision_place(const CPhysicsShellHolder* obj) const
{
    if (character_physics_support())
        return character_physics_support()->has_shell_collision_place(obj);
    return false;
}
void CPhysicsShellHolder::on_child_shell_activate(CPhysicsShellHolder* obj)
{
    if (character_physics_support())
        character_physics_support()->on_child_shell_activate(obj);
}

namespace
{
// net398: предмет из рук у стены. Кость руки модели владельца у стены уже в стене (капсула актёра
// 0.35 м, рука дальше); пистолет помещается в стену целиком, за лицевой стороной треугольников -
// бокс активации касаний не видит (статика односторонняя) и оставляет его там: предмет пропадает.
// Автомат длиннее, торчит наружу - выталкивается. Луч от оси владельца на высоте предмета к центру
// бокса: непроходимая статика раньше - центр к владельцу, бокс целиком перед стеной.
bool spawn_pos_before_wall(const IGameObject& owner, const Fmatrix& xform, const Fvector& size, Fvector& c)
{
    const Fvector& base = owner.Position();
    Fvector from;
    from.set(base.x, std::clamp(c.y, base.y + 0.2f, base.y + 1.7f), base.z);
    Fvector dir;
    dir.sub(c, from);
    const float dist = dir.magnitude();
    if (dist < 0.05f)
        return false;
    dir.div(dist);
    // полуразмер бокса вдоль луча
    const float half = 0.5f * (size.x * _abs(dir.dotproduct(xform.i)) + size.y * _abs(dir.dotproduct(xform.j)) +
        size.z * _abs(dir.dotproduct(xform.k)));
    collide::rq_result R;
    if (!Level().ObjectSpace.RayPick(from, dir, dist + half, collide::rqtStatic, R, nullptr) || R.element < 0)
        return false;
    const CDB::TRI& tri = Level().ObjectSpace.GetStaticTris()[R.element];
    const SGameMtl* mtl = GMLib.GetMaterialByIdx(u16(tri.material));
    if (mtl && mtl->Flags.test(SGameMtl::flPassable))
        return false;
    c.mad(from, dir, std::max(R.range - half - 0.02f, 0.f));
    return true;
}
} // namespace

void CPhysicsShellHolder::correct_spawn_pos()
{
    VERIFY(PPhysicsShell());

    if (H_Parent())
    {
        CPhysicsShellHolder* P = smart_cast<CPhysicsShellHolder*>(H_Parent());
        if (P && P->has_shell_collision_place(this))
            return;
    }

    Fvector size;
    Fvector c;
    get_box(PPhysicsShell(), XFORM(), size, c);

    R_ASSERT2(_valid(c), make_string("object: %s model: %s ", cName().c_str(), cNameVisual().c_str()));
    R_ASSERT2(_valid(size), make_string("object: %s model: %s ", cName().c_str(), cNameVisual().c_str()));
    R_ASSERT2(_valid(XFORM()), make_string("object: %s model: %s ", cName().c_str(), cNameVisual().c_str()));
    PPhysicsShell()->DisableCollision();

    // net398: бокс - перед стеной, а не в ней (сдвиг ниже - от исходного центра)
    const Fvector c0 = c;
    if (H_Parent() && spawn_pos_before_wall(*H_Parent(), XFORM(), size, c))
    {
        static u32 s_logged = 0;
        if (s_logged++ < 16)
            DiagMsg("~ [ph] spawn before wall: [%s] from [%s] pulled %.2f m", cName().c_str(), H_Parent()->cName().c_str(),
                c0.distance_to(c));
    }

    Fvector ap = Fvector().set(0, 0, 0);
    ActivateShapePhysShellHolder(this, XFORM(), size, c, ap);

    ////	VERIFY								(valid_pos(activation_shape.Position(),phBoundaries));
    //	if (!valid_pos(activation_shape.Position(),phBoundaries)) {
    //		CPHActivationShape				activation_shape;
    //		activation_shape.Create			(c,size,this);
    //		activation_shape.set_rotation	(XFORM());
    //		activation_shape.Activate		(size,1,1.f,M_PI/8.f);
    ////		VERIFY							(valid_pos(activation_shape.Position(),phBoundaries));
    //	}

    PPhysicsShell()->EnableCollision();

    Fmatrix trans;
    trans.identity();
    trans.c.sub(ap, c0);
    PPhysicsShell()->TransformPosition(trans, mh_clear);
    PPhysicsShell()->GetGlobalTransformDynamic(&XFORM());
}

// net125/net126: через activate_physic_shell проходят ВСЕ выбросы предметов
// (инвентарь -> мир), броски гранат и отрывы от владельца. Матрица объекта
// уходит в шелл, а коллбек кости (CPHElement::BonesCallBack) делает с ней вот
// что (PHElementInline.h):
//
//     Fmatrix parent;
//     parent.invert( m_shell->mXFORM );          // <- ОБРАЩЕНИЕ
//     bone_transform.mul_43( parent, mXFORM );
//
// то есть матрицу шелла ОБРАЩАЮТ. Fmatrix::invert делит на детерминант без
// проверки, а _valid() вырожденную матрицу пропускает: нули - это конечные
// числа. Значит det==0 -> Inf/NaN в костной матрице -> R_ASSERT2
// "callback kils bone matrix" в CKinematics::CLBone (SkeletonRigid.cpp:223).
// Поэтому net125 (проверка на _valid) этот вылет не поймал: проверять надо
// ОБРАТИМОСТЬ, а не конечность.
//
// Откуда берётся вырожденная матрица у предмета из инвентаря:
// CInventoryItem::activate_physic_shell -> UpdateXForm (inventory_item.cpp)
// заканчивается строкой object().Position().set(mRes.c) - выставляется ТОЛЬКО
// позиция, базис (i/j/k) остаётся таким, каким был. Затем эта же функция
// вызывает object().CPhysicsShellHolder::activate_physic_shell() напрямую,
// минуя CPhysicItem::activate_physic_shell (который единственный копирует
// матрицу владельца целиком) - поэтому правка net125 в physic_item.cpp на
// этот путь не попадает.
static float net126_basis_det(const Fmatrix& m)
{
    Fvector n;
    n.crossproduct(m.i, m.j);
    return n.dotproduct(m.k);
}

static bool net126_invertible(const Fmatrix& m) { return _valid(m) && fabsf(net126_basis_det(m)) > 1.e-6f; }

// Позицию держим, базис делаем единичным: обратимая матрица, предмет ложится
// осями по миру. Вертикали инвентарные предметы при выбросе всё равно не
// сохраняют - UpdateXForm им её и не задаёт.
static void net126_repair(Fmatrix& m, const Fvector& fallback_pos)
{
    Fvector pos = m.c;
    if (!_valid(pos))
        pos.set(fallback_pos);
    m.identity();
    m.c.set(pos);
}

// Проверяем ровно те два сомножителя, которые перемножает коллбек: матрицу
// шелла (её обращают) и mXFORM каждого элемента.
static bool net126_shell_transforms_ok(CPhysicsShell* shell, float& out_det)
{
    out_det = 0.f;
    if (!shell || !shell->isActive())
        return true;

    out_det = net126_basis_det(shell->XFORM());
    if (!net126_invertible(shell->XFORM()))
        return false;

    const u16 count = shell->get_ElementsNumber();
    for (u16 i = 0; i < count; ++i)
    {
        const CPhysicsElement* e = shell->get_ElementByStoreOrder(i);
        if (!e)
            continue;
        if (!_valid(e->mXFORM))
            return false;
        Fmatrix m;
        e->GetGlobalTransformDynamic(&m);
        if (!_valid(m))
            return false;
    }
    return true;
}

void CPhysicsShellHolder::activate_physic_shell()
{
    VERIFY(!m_pPhysicsShell);

    // net126: входная матрица должна быть ОБРАТИМОЙ, а не просто конечной.
    if (!net126_invertible(XFORM()))
    {
        static u32 s_reported_in = 0;
        if (s_reported_in < 8)
        {
            ++s_reported_in;
            Msg("! net126: activate_physic_shell: необратимая XFORM у [%d][%s] visual[%s] parent[%s] det=%g "
                "i=(%g,%g,%g) j=(%g,%g,%g) k=(%g,%g,%g) c=(%g,%g,%g)",
                ID(), cName().c_str(), cNameVisual().c_str(), H_Parent() ? H_Parent()->cName().c_str() : "none",
                net126_basis_det(XFORM()), XFORM().i.x, XFORM().i.y, XFORM().i.z, XFORM().j.x, XFORM().j.y,
                XFORM().j.z, XFORM().k.x, XFORM().k.y, XFORM().k.z, XFORM().c.x, XFORM().c.y, XFORM().c.z);
        }
        Fvector fallback;
        fallback.set(0.f, 0.f, 0.f);
        if (H_Parent() && _valid(H_Parent()->XFORM()))
            fallback.set(H_Parent()->XFORM().c);
        net126_repair(XFORM(), fallback);
    }

    create_physic_shell();
    Fvector l_fw, l_up;
    l_fw.set(XFORM().k);
    l_up.set(XFORM().j);
    l_fw.mul(2.f);
    l_up.mul(2.f);

    Fmatrix l_p1, l_p2;
    l_p1.set(XFORM());
    l_p2.set(XFORM());
    l_fw.mul(2.f);
    l_p2.c.add(l_fw);

    m_pPhysicsShell->Activate(l_p1, 0, l_p2);

    // net126: последний рубеж. Матрица объекта была обратимой, но шелл мог
    // переписать свою mXFORM в TransformPosition (PHShellActivate.cpp:57), и
    // элементы могли получить NaN из ODE. Следующей же строкой считаются
    // кости - там коллбек и упадёт. Гасим шелл (Deactivate снимает коллбеки
    // костей) и выходим: объект остаётся без физики, но живой.
    {
        float shell_det = 0.f;
        if (!net126_shell_transforms_ok(m_pPhysicsShell, shell_det))
        {
            static u32 s_reported_out = 0;
            if (s_reported_out < 8)
            {
                ++s_reported_out;
                Msg("! net126: activate_physic_shell: шелл негоден после Activate у [%d][%s] visual[%s] "
                    "parent[%s] shell_det=%g elements=%u",
                    ID(), cName().c_str(), cNameVisual().c_str(),
                    H_Parent() ? H_Parent()->cName().c_str() : "none", shell_det,
                    u32(m_pPhysicsShell->get_ElementsNumber()));
            }
            m_pPhysicsShell->Deactivate();
            return;
        }
    }

    if (H_Parent() && H_Parent()->Visual())
    {
        smart_cast<IKinematics*>(H_Parent()->Visual())->CalculateBones_Invalidate();
        smart_cast<IKinematics*>(H_Parent()->Visual())->CalculateBones(TRUE);
    }
    smart_cast<IKinematics*>(Visual())->CalculateBones_Invalidate();
    smart_cast<IKinematics*>(Visual())->CalculateBones(TRUE);
    if (!IsGameTypeSingle())
    {
        if (!smart_cast<IExplosiveSource*>(this)) // net1224: ракета/граната (и прочая взрывчатка) - сама
            PPhysicsShell()->SetIgnoreDynamic();
    }
    //	XFORM().set					(l_p1);
    correct_spawn_pos();

    Fvector overriden_vel;
    if (ActivationSpeedOverriden(overriden_vel, true))
    {
        m_pPhysicsShell->set_LinearVel(overriden_vel);
    }
    else
    {
        m_pPhysicsShell->set_LinearVel(l_fw);
    }
    m_pPhysicsShell->GetGlobalTransformDynamic(&XFORM());

    if (H_Parent() && H_Parent()->Visual())
    {
        smart_cast<IKinematics*>(H_Parent()->Visual())->CalculateBones_Invalidate();
        smart_cast<IKinematics*>(H_Parent()->Visual())->CalculateBones(TRUE);
    }
    CPhysicsShellHolder* P = smart_cast<CPhysicsShellHolder*>(H_Parent());
    if (P)
        P->on_child_shell_activate(this);

    gameplay::component_event e{gameplay::component_event::shell_on}; // net1236 (G2.14)
    component_event(e);
}

void CPhysicsShellHolder::setup_physic_shell()
{
    VERIFY(!m_pPhysicsShell);

    // net126: тот же вход в шелл, что и в activate_physic_shell, - та же
    // проверка на обратимость.
    if (!net126_invertible(XFORM()))
    {
        static u32 s_reported_setup = 0;
        if (s_reported_setup < 8)
        {
            ++s_reported_setup;
            Msg("! net126: setup_physic_shell: необратимая XFORM у [%d][%s] visual[%s] det=%g", ID(),
                cName().c_str(), cNameVisual().c_str(), net126_basis_det(XFORM()));
        }
        Fvector fallback;
        fallback.set(0.f, 0.f, 0.f);
        net126_repair(XFORM(), fallback);
    }

    create_physic_shell();
    m_pPhysicsShell->Activate(XFORM(), 0, XFORM());
    smart_cast<IKinematics*>(Visual())->CalculateBones_Invalidate();
    smart_cast<IKinematics*>(Visual())->CalculateBones(TRUE);

    ApplySpawnIniToPhysicShell(spawn_ini(), PPhysicsShell(), false);
    correct_spawn_pos();
    m_pPhysicsShell->GetGlobalTransformDynamic(&XFORM());
}

void CPhysicsShellHolder::deactivate_physics_shell()
{
    if (m_pPhysicsShell) // net1236 (G2.14): событие до снятия - компоненты ещё видят оболочку
    {
        gameplay::component_event e{gameplay::component_event::shell_off};
        component_event(e);
    }
    destroy_physics_shell(m_pPhysicsShell);
}
void CPhysicsShellHolder::PHSetMaterial(u16 m)
{
    if (m_pPhysicsShell)
        m_pPhysicsShell->SetMaterial(m);
}

void CPhysicsShellHolder::PHSetMaterial(LPCSTR m)
{
    if (m_pPhysicsShell)
        m_pPhysicsShell->SetMaterial(m);
}

void CPhysicsShellHolder::PHGetLinearVell(Fvector& velocity)
{
    if (!m_pPhysicsShell)
    {
        velocity.set(0, 0, 0);
        return;
    }
    m_pPhysicsShell->get_LinearVel(velocity);
}

void CPhysicsShellHolder::PHSetLinearVell(Fvector& velocity)
{
    if (!m_pPhysicsShell)
    {
        return;
    }
    m_pPhysicsShell->set_LinearVel(velocity);
}

f32 CPhysicsShellHolder::GetMass() { return m_pPhysicsShell ? m_pPhysicsShell->getMass() : 0; }
u16 CPhysicsShellHolder::PHGetSyncItemsNumber()
{
    if (m_pPhysicsShell)
        return m_pPhysicsShell->get_ElementsNumber();
    else
        return 0;
}

CPHSynchronize* CPhysicsShellHolder::PHGetSyncItem(u16 item)
{
    if (m_pPhysicsShell)
        return m_pPhysicsShell->get_ElementSync(item);
    else
        return 0;
}
void CPhysicsShellHolder::PHUnFreeze()
{
    if (m_pPhysicsShell)
        m_pPhysicsShell->UnFreeze();
}

void CPhysicsShellHolder::PHFreeze()
{
    if (m_pPhysicsShell)
        m_pPhysicsShell->Freeze();
}

void CPhysicsShellHolder::OnChangeVisual()
{
    inherited::OnChangeVisual();

    if (0 == renderable.visual)
    {
        CCharacterPhysicsSupport* char_support = character_physics_support();
        if (char_support)
            char_support->destroy_imotion();

        VERIFY(!character_physics_support() || !character_physics_support()->is_interactive_motion());
        if (m_pPhysicsShell)
            m_pPhysicsShell->Deactivate();
        xr_delete(m_pPhysicsShell);
        VERIFY(0 == m_pPhysicsShell);
    }
}

void CPhysicsShellHolder::UpdateCL()
{
    inherited::UpdateCL();
    //обновить присоединенные партиклы
    UpdateParticles();
}
float CPhysicsShellHolder::EffectiveGravity() { return physics_world()->Gravity(); }
void CPhysicsShellHolder::save(NET_Packet& output_packet)
{
    inherited::save(output_packet);
    u8 enable_state = (u8)stNotDefitnite;
    if (PPhysicsShell() && PPhysicsShell()->isActive())
    {
        enable_state = u8(PPhysicsShell()->isEnabled() ? stEnable : stDisable);
    }
    output_packet.w_u8(enable_state);
}

void CPhysicsShellHolder::load(IReader& input_packet)
{
    inherited::load(input_packet);
    st_enable_state = input_packet.r_u8();
}

void CPhysicsShellHolder::PHSaveState(NET_Packet& P)
{
    // CPhysicsShell* pPhysicsShell=PPhysicsShell();
    IKinematics* K = smart_cast<IKinematics*>(Visual());
    // Flags8 lflags;
    // if(pPhysicsShell&&pPhysicsShell->isActive())
    // lflags.set(CSE_PHSkeleton::flActive,pPhysicsShell->isEnabled());

    //	P.w_u8 (lflags.get());
    if (K)
    {
        P.w_u64(K->LL_GetBonesVisible());
        P.w_u16(K->LL_GetBoneRoot());
    }
    else
    {
        P.w_u64(u64(-1));
        P.w_u16(0);
    }
    /////////////////////////////
    Fvector min, max;

    min.set(flt_max, flt_max, flt_max);
    max.set(-flt_max, -flt_max, -flt_max);
    /////////////////////////////////////

    u16 bones_number = PHGetSyncItemsNumber();
    for (u16 i = 0; i < bones_number; i++)
    {
        SPHNetState state;
        PHGetSyncItem(i)->get_State(state);
        Fvector& p = state.position;
        if (p.x < min.x)
            min.x = p.x;
        if (p.y < min.y)
            min.y = p.y;
        if (p.z < min.z)
            min.z = p.z;

        if (p.x > max.x)
            max.x = p.x;
        if (p.y > max.y)
            max.y = p.y;
        if (p.z > max.z)
            max.z = p.z;
    }

    min.sub(2.f * EPS_L);
    max.add(2.f * EPS_L);

    VERIFY(!min.similar(max));
    P.w_vec3(min);
    P.w_vec3(max);

    P.w_u16(bones_number);

    for (u16 i = 0; i < bones_number; i++)
    {
        SPHNetState state;
        PHGetSyncItem(i)->get_State(state);
        state.net_Save(P, min, max);
    }
}
void CPhysicsShellHolder::PHLoadState(IReader& P)
{
    //	Flags8 lflags;
    IKinematics* K = smart_cast<IKinematics*>(Visual());
    //	P.r_u8 (lflags.flags);
    if (K)
    {
        K->LL_SetBonesVisible(P.r_u64());
        K->LL_SetBoneRoot(P.r_u16());
    }

    Fvector min = P.r_vec3();
    Fvector max = P.r_vec3();

    VERIFY(!min.similar(max));

    u16 bones_number = P.r_u16();
    for (u16 i = 0; i < bones_number; i++)
    {
        SPHNetState state;
        state.net_Load(P, min, max);
        PHGetSyncItem(i)->set_State(state);
    }
}

bool CPhysicsShellHolder::register_schedule() const { return (b_sheduled); }
void CPhysicsShellHolder::on_physics_disable()
{
    if (IsGameTypeSingle())
        return;

    /*NET_Packet			net_packet;
    u_EventGen			(net_packet,GE_FREEZE_OBJECT,ID());
    Level().Send		(net_packet,net_flags(TRUE,TRUE));*/
}

Fmatrix& CPhysicsShellHolder::ObjectXFORM() { return XFORM(); }
Fvector& CPhysicsShellHolder::ObjectPosition() { return Position(); }
LPCSTR CPhysicsShellHolder::ObjectName() const { return cName().c_str(); }
LPCSTR CPhysicsShellHolder::ObjectNameVisual() const { return cNameVisual().c_str(); }
LPCSTR CPhysicsShellHolder::ObjectNameSect() const { return cNameSect().c_str(); }
bool CPhysicsShellHolder::ObjectGetDestroy() const { return CGameObject::getDestroy(); }
ICollisionHitCallback* CPhysicsShellHolder::ObjectGetCollisionHitCallback() { return get_collision_hit_callback(); }
u16 CPhysicsShellHolder::ObjectID() const { return ID(); }

IGameObject* CPhysicsShellHolder::IObject() //--#SM+#--
{
    return smart_cast<IGameObject*>(this);
}

ICollisionForm* CPhysicsShellHolder::ObjectCollisionModel()
{
    return CForm; // XXX: use ICollidable::GetCForm() instead
}

IKinematics* CPhysicsShellHolder::ObjectKinematics()
{
    VERIFY(Visual());
    return Visual()->dcast_PKinematics();
}
IDamageSource* CPhysicsShellHolder::ObjectCastIDamageSource() { return cast_IDamageSource(); }
void CPhysicsShellHolder::ObjectProcessingDeactivate() { processing_deactivate(); }
void CPhysicsShellHolder::ObjectProcessingActivate() { processing_activate(); }
void CPhysicsShellHolder::ObjectSpatialMove() { spatial_move(); }
CPhysicsShell*& CPhysicsShellHolder::ObjectPPhysicsShell() { return PPhysicsShell(); }
// void CPhysicsShellHolder::enable_notificate()
//{
//
//}
bool CPhysicsShellHolder::has_parent_object() { return !!H_Parent(); }
// void CPhysicsShellHolder::on_physics_disable()
//{
//
//}
IPHCapture* CPhysicsShellHolder::PHCapture()
{
    CCharacterPhysicsSupport* ph_sup = character_physics_support();
    if (!ph_sup)
        return 0;
    CPHMovementControl* mov = ph_sup->movement();
    if (!mov)
        return 0;
    return mov->PHCapture();
}
bool CPhysicsShellHolder::IsInventoryItem() { return !!cast_inventory_item(); }
bool CPhysicsShellHolder::IsActor() { return !!cast_actor(); }
bool CPhysicsShellHolder::IsStalker() { return !!cast_stalker(); }
bool CPhysicsShellHolder::IsCollideWithBullets() { return true; }
bool CPhysicsShellHolder::IsCollideWithActorCamera() { return true; }

// void						SetWeaponHideState( u16 State, bool bSet )
void CPhysicsShellHolder::HideAllWeapons(bool v) {}
void CPhysicsShellHolder::MovementCollisionEnable(bool enable)
{
    VERIFY(character_physics_support());
    VERIFY(character_physics_support()->movement());
    character_physics_support()->movement()->CollisionEnable(enable);
}

ICollisionDamageReceiver* CPhysicsShellHolder::ObjectPhCollisionDamageReceiver() { return PHCollisionDamageReceiver(); }
void CPhysicsShellHolder::BonceDamagerCallback(float& damage_factor)
{
    // CCharacterPhysicsSupport* phs=static_cast<CPhysicsShellHolder*>(o_damager)->character_physics_support();
    // if(phs->IsSpecificDamager())damager_material_factor=phs->BonceDamageFactor();
    CCharacterPhysicsSupport* phs = character_physics_support();
    if (phs->IsSpecificDamager())
        damage_factor = phs->BonceDamageFactor();
}

#ifdef DEBUG
std::string CPhysicsShellHolder::dump(EDumpType type) const
{
    switch (type)
    {
    case base: return dbg_object_base_dump_string(this); break;
    case poses: return dbg_object_poses_dump_string(this); break;
    case vis_geom: return dbg_object_visual_geom_dump_string(this); break;
    case props: return dbg_object_props_dump_string(this); break;
    case full: return dbg_object_full_dump_string(this); break;
    case full_capped: return dbg_object_full_capped_dump_string(this); break;
    default: NODEFAULT; return std::string("fail!");
    }
}
#endif
