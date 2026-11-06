#pragma once
#include "Engine/Physics/xrPhysics/IPHCapture.h"
#include "physics/character/CaptureBoneCallback.h"
#include "Engine/xrEngine/api/render/Kinematics.h"
#include "Core/xrCore/common/Noncopyable.hpp"

#define TEMPLATE_SPECIALIZATION \
    template <typename _Object>

#define CStateGroupDragAbstract CStateGroupDrag<_Object>

TEMPLATE_SPECIALIZATION
CStateGroupDragAbstract::CStateGroupDrag(_Object* obj) : inherited(obj) {}
TEMPLATE_SPECIALIZATION
CStateGroupDragAbstract::~CStateGroupDrag() {}
TEMPLATE_SPECIALIZATION
void CStateGroupDragAbstract::initialize()
{
    inherited::initialize();
    IKinematics* K = this->object->EatedCorpse->Visual()->dcast_PKinematics();
    VERIFY(K);
    CInifile* ini = K->LL_UserData();
    VERIFY(ini);

    if (!ini->section_exist("capture_used_bones") || !ini->line_exist("capture_used_bones", "bones"))
    {
        m_failed = true;
        return;
    }
    pcstr const bones = ini->r_string("capture_used_bones", "bones");

    int bone_number = _GetItemCount(bones);
    u16* vbones = (u16*)xr_alloca(bone_number * sizeof(u16));
    u16* I = vbones;
    u16* E = vbones + bone_number;
    for (; I != E; ++I)
    {
        string32 sbone;
        _GetItem(bones, int(I - vbones), sbone);
        *I = K->LL_BoneID(sbone);
        VERIFY(*I != BI_NONE);
    }
    struct callback : public CPHCaptureBoneCallback
    {
        IKinematics* m_K;
        u16 const* use_bones;
        int m_bone_number;
        shared_str m_visual;
        callback(IKinematics* K, u16 const* ub, int const& bone_number, const shared_str& visual)
            : m_K(K), use_bones(ub), m_bone_number(bone_number), m_visual(visual)
        {
        }

        bool operator()(u16 bone)
        {
            // Подъём по иерархии костей от кости элемента физической оболочки к
            // корню скелета. Своего ограничителя у цикла нет: он верит, что
            // номер кости принадлежит ЭТОМУ скелету и что цепочка родителей
            // упирается в корень. Номер приходит из CPHElement::m_SelfID, то
            // есть из оболочки, а скелет берётся из текущего визуала трупа - две
            // разные сущности, обязанные совпадать, но проверки на это нигде
            // нет. Стоит им разойтись (чужой номер, оборванная цепочка) -
            // LL_GetData() читает за границей вектора, родитель приходит
            // случайный, и кадр не кончается никогда: движок висит намертво,
            // процесс приходится убивать.
            //
            // Ограничитель ниже стоит ровно два сравнения и превращает зависание
            // в строку лога с именем модели.
            const u16 root = m_K->LL_GetBoneRoot();
            const u16 bone_count = m_K->LL_BoneCount();

            u16 bi = bone;
            for (u16 step = 0; bi != root; ++step)
            {
                if (bi >= bone_count || step > bone_count)
                {
                    Msg("! capture bone callback: bone %u of [%s] does not reach root %u "
                        "(%u bones, %u step(s) walked) - skeleton and physics shell disagree",
                        u32(bone), m_visual.size() ? m_visual.c_str() : "?", u32(root),
                        u32(bone_count), u32(step));
                    return false;
                }

                struct cmp_pred
                {
                    cmp_pred(u16 i) : m_id(i) {}
                    u16 m_id;
                    bool operator()(u16 id) { return id == m_id; }
                } cmp(bi);

                u16 const* use_bones_end = use_bones + m_bone_number;
                if (std::find_if(use_bones, use_bones_end, cmp) != use_bones_end)
                    return (true);

                bi = m_K->LL_GetData(bi).GetParentID();
            }
            return false;
        }
    } cb(K, vbones, bone_number, this->object->EatedCorpse->cNameVisual());

    this->object->character_physics_support()->movement()->PHCaptureObject(
        const_cast<CEntityAlive*>(this->object->EatedCorpse), &cb);

    m_failed = false;

    IPHCapture* capture = this->object->character_physics_support()->movement()->PHCapture();
    if (capture && !capture->Failed())
    {
        m_cover_vertex_id = this->object->Home->get_place_in_min_home();
        if (m_cover_vertex_id != u32(-1))
        {
            m_cover_position = ai().level_graph().vertex_position(m_cover_vertex_id);
        }
        else
            m_cover_position = this->object->Position();
        if (m_cover_vertex_id == u32(-1) || this->object->Position().distance_to(m_cover_position) < 2.f ||
            !this->object->Home->at_min_home(m_cover_position))
        {
            const CCoverPoint* point =
                this->object->CoverMan->find_cover(this->object->Home->get_home_point(), 1, this->object->Home->get_min_radius());
            if (point)
            {
                m_cover_vertex_id = point->level_vertex_id();
                if (m_cover_vertex_id != u32(-1))
                {
                    m_cover_position = ai().level_graph().vertex_position(m_cover_vertex_id);
                }
            }
        }
    }
    else
        m_failed = true;
    m_corpse_start_position = this->object->EatedCorpse->Position();
    this->object->path().prepare_builder();
}

TEMPLATE_SPECIALIZATION
void CStateGroupDragAbstract::execute()
{
    if (m_failed)
        return;

    // Установить параметры движения
    this->object->set_action(ACT_DRAG);
    this->object->anim().SetSpecParams(ASP_MOVE_BKWD);

    if (m_cover_vertex_id != u32(-1))
    {
        this->object->path().set_target_point(m_cover_position, m_cover_vertex_id);
    }
    else
    {
        this->object->path().set_retreat_from_point(this->object->EatedCorpse->Position());
    }

    this->object->path().set_generic_parameters();
    this->object->anim().accel_activate(eAT_Calm);
}

TEMPLATE_SPECIALIZATION
void CStateGroupDragAbstract::finalize()
{
    inherited::finalize();

    // бросить труп
    if (this->object->character_physics_support()->movement()->PHCapture())
        this->object->character_physics_support()->movement()->PHReleaseObject();
}

TEMPLATE_SPECIALIZATION
void CStateGroupDragAbstract::critical_finalize()
{
    inherited::critical_finalize();

    // бросить труп
    if (this->object->character_physics_support()->movement()->PHCapture())
        this->object->character_physics_support()->movement()->PHReleaseObject();
}

TEMPLATE_SPECIALIZATION
bool CStateGroupDragAbstract::check_completion()
{
    if (m_failed)
    {
        return true;
    }

    if (!this->object->character_physics_support()->movement()->PHCapture())
    {
        return true;
    }

    if (m_cover_vertex_id != u32(-1))
    { // valid vertex so wait path end
        if (this->object->Position().distance_to(m_cover_position) < 2.f)
            return true;
    }
    else
    { // invalid vertex so check distanced that passed
        if (m_corpse_start_position.distance_to(this->object->Position()) > this->object->Home->get_min_radius())
            return true;
    }

    return false;
}

#undef TEMPLATE_SPECIALIZATION
#undef CStateGroupDragAbstract
