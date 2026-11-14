#pragma once

#include "items/hud/hud_item_object.h"
#include "objects/base/hit_immunity.h"
#include "Game/xrGame/items/artefacts/artefact_data.h" // net1274
#include "Engine/Physics/xrPhysics/PHUpdateObject.h"
#include "Game/xrAICore/Navigation/PatrolPath/patrol_path.h"

class SArtefactActivation;
class af_active; // net1322
namespace gameplay { class artefact_component; } // net1269
struct SArtefactDetectorsSupport;

class CArtefact : public CHudItemObject, public CPHUpdateObject
{
    typedef CHudItemObject inherited;

public:
    CArtefact();
    virtual ~CArtefact();

    virtual void Load(LPCSTR section);
    virtual bool net_Spawn(CSE_Abstract* DC);
    virtual void net_Destroy();

    virtual void OnH_A_Chield();
    virtual void OnH_B_Independent(bool just_before_destroy);
    virtual void OnActiveItem();
    virtual void OnHiddenItem();

    virtual void UpdateCL();
    virtual void shedule_Update(u32 dt);
    void UpdateWorkload(u32 dt);

    virtual bool CanTake() const;

    virtual bool renderable_ShadowGenerate() { return false; }
    virtual bool renderable_ShadowReceive() { return true; }
    virtual void create_physic_shell();

    virtual CArtefact* cast_artefact() { return this; }

    float GetHealthPower() const { return m_art->restore.health; }
    float GetRadiationPower() const { return m_art->restore.radiation; }
    float GetSatietyPower() const { return m_art->restore.satiety; }
    float GetPowerPower() const { return m_art->restore.power; }
    float GetBleedingPower() const { return m_art->restore.bleeding; }

    void SetHealthPower(const float value) { m_art->restore.health = value; }
    void SetRadiationPower(const float value) { m_art->restore.radiation = value; }
    void SetSatietyPower(const float value) { m_art->restore.satiety = value; }
    void SetPowerPower(const float value) { m_art->restore.power = value; }
    void SetBleedingPower(const float value) { m_art->restore.bleeding = value; }

protected:
    // net1294 (G4.20): по умолчанию - следовать за владельцем (было у CElectricBall); «ртутное» подрагивание без
    // владельца - если в секции есть impulse_min (было у CMercuryBall)
    virtual void UpdateCLChild();
    u32 m_jitter_period{};
    u32 m_jitter_last{};
    float m_jitter_min{};
    float m_jitter_max{};
    // net1319 (G4.32): прыжки над землёй - бывший CGraviArtefact (все артефакты ЗП - класс ARTEFACT): `jump_height` секции
    float m_jump_height{};
    virtual void CreateArtefactActivation();

    SArtefactActivation* m_activationObj{};
    SArtefactDetectorsSupport* m_detectorObj{};

    u16 m_CarringBoneID;
    shared_str m_sParticlesName;

    ref_light m_pTrailLight;
    Fcolor m_TrailLightColor;
    float m_fTrailLightRange;
    u8 m_af_rank;
    bool m_bLightsEnabled;

    virtual void UpdateLights();

public:
    IC u8 GetAfRank() const { return m_af_rank; }
    IC bool CanBeActivated() { return m_bCanSpawnZone; };
    void ActivateArtefact();
    void FollowByPath(LPCSTR path_name, int start_idx, Fvector magic_force);
    bool CanBeInvisible();
    void SwitchVisibility(bool);

    void SwitchAfParticles(bool bOn);
    virtual void StartLights();
    virtual void StopLights();

    virtual void PhDataUpdate(float step);
    virtual void PhTune(float step){};

    float AdditionalInventoryWeight() const { return m_art->additional_weight; }
    bool m_bCanSpawnZone;
    // net1274 (G4.11): восстановления и добавка веса - gameplay::artefact_data (m_art->...): своя копия или данные
    // компонента `artefact` после CArtefact::add_own_components
    gameplay::artefact_data m_art_unbound;
    gameplay::artefact_data* m_art{&m_art_unbound};
    CHitImmunity m_ArtefactHitImmunities;

public:
    enum EAFHudStates
    {
        eActivating = eLastBaseState + 1,
    };
    virtual void Interpolate();

    virtual void PlayAnimIdle();
    virtual void MoveTo(Fvector const& position);
    virtual void StopActivation();

    virtual void ForceTransform(const Fmatrix& m);

    virtual void Hide();
    virtual void Show();
    virtual void UpdateXForm();
    virtual bool Action(u16 cmd, u32 flags);
    virtual void OnStateSwitch(u32 S, u32 oldState);
    virtual void OnAnimationEnd(u32 state);
    virtual bool IsHidden() const { return GetState() == eHidden; }
    // optimization FAST/SLOW mode
    u32 o_render_frame;
    BOOL o_fastmode;
    IC void o_switch_2_fast()
    {
        if (o_fastmode)
            return;
        o_fastmode = TRUE;
        // processing_activate		();
    }
    IC void o_switch_2_slow()
    {
        if (!o_fastmode)
            return;
        o_fastmode = FALSE;
        // processing_deactivate		();
    }

    // net1322-1323 (G4.34-35): активные поведения - бывшие CBlackGraviArtefact (gravi_strike: после сильного хита бьёт
    // по округе) и CBastArtefact (bast: «мочалка» - копит энергию от хитов и бросается на живых). Ключ `af_kind`
    // секции (gravi_strike / bast), по умолчанию - класс конфига. Тела и данные - artefact_kinds.cpp
    enum class af_kind : u8
    {
        plain,
        gravi_strike,
        bast,
    };
    af_kind m_af_kind{af_kind::plain};
    af_active* m_active{};
    void Hit(SHit* pHDS) override;
    bool Useful() const override;
    void setup_physic_shell() override;
    bool af_attacking() const; // bast: летит на цель
    void af_bast_collision(class CEntityAlive* pEntityAlive);

protected:
    void net_Relcase(IGameObject* O) override;
    void load_af_kind(LPCSTR section);
    void destroy_af_kind();
    void af_kind_spawn();
    void af_kind_destroy();
    void af_kind_shedule();
    void af_kind_update_cl();

public:
    // net1269 (G4.3): компонент `artefact` (artefact_component.h) - фасад; поля artefact.* блюпринта поверх секции
    void add_own_components(gameplay::component_list& list) override;
    friend class gameplay::artefact_component;

protected:
    void apply_artefact_blueprint();

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CGameObject); // net1257: узел - в .cpp с script_register (домен)
};

struct SArtefactDetectorsSupport
{
    CArtefact* m_parent;
    ref_sound m_sound;

    Fvector m_path_moving_force;
    u32 m_switchVisTime{};
    const CPatrolPath* m_currPatrolPath{};
    const CPatrolPath::CVertex* m_currPatrolVertex{};
    Fvector m_destPoint;

    SArtefactDetectorsSupport(CArtefact* A);
    ~SArtefactDetectorsSupport();
    void SetVisible(bool);
    void FollowByPath(LPCSTR path_name, int start_idx, Fvector force);
    void UpdateOnFrame();
    void Blink();
};
