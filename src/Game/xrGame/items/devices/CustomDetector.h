#pragma once
#include "inventory/inventory_item_object.h"
#include "Game/xrGame/items/devices/detector_data.h" // net1284
#include "Engine/xrEngine/Feel_Touch.h"
#include "items/hud/HudSound.h"
#include "zones/CustomZone.h"
#include "items/artefacts/Artefact.h"
#include "ai_sounds.h"

class CCustomZone;
class CInventoryOwner;
namespace gameplay { class detector_component; } // net1271

struct ITEM_TYPE
{
    Fvector2 freq; // min,max
    HUD_SOUND_ITEM detect_snds;

    shared_str zone_map_location;
    shared_str nightvision_particle;
};

//описание зоны, обнаруженной детектором
struct ITEM_INFO
{
    ITEM_TYPE* curr_ref;
    float snd_time;
    //текущая частота работы датчика
    float cur_period;
    // particle for night-vision mode
    CParticlesObject* pParticle;

    ITEM_INFO();
    ~ITEM_INFO();
};

template <typename K>
class CDetectList : public Feel::Touch
{
protected:
    typedef xr_map<shared_str, ITEM_TYPE> TypesMap;
    typedef typename TypesMap::iterator TypesMapIt;
    TypesMap m_TypesMap;

public:
    typedef xr_map<K*, ITEM_INFO> ItemsMap;
    typedef typename ItemsMap::iterator ItemsMapIt;
    ItemsMap m_ItemInfos;

protected:
    virtual void feel_touch_new(IGameObject* O)
    {
        K* pK = smart_cast<K*>(O);
        R_ASSERT(pK);
        TypesMapIt it = m_TypesMap.find(O->cNameSect());
        R_ASSERT(it != m_TypesMap.end());
        m_ItemInfos[pK].snd_time = 0.0f;
        m_ItemInfos[pK].curr_ref = &(it->second);
    }
    virtual void feel_touch_delete(IGameObject* O)
    {
        K* pK = smart_cast<K*>(O);
        R_ASSERT(pK);
        m_ItemInfos.erase(pK);
    }

public:
    void destroy()
    {
        TypesMapIt it = m_TypesMap.begin();
        for (; it != m_TypesMap.end(); ++it)
            HUD_SOUND_ITEM::DestroySound(it->second.detect_snds);
    }
    void clear()
    {
        m_ItemInfos.clear();
        Feel::Touch::feel_touch.clear();
    }
    virtual void load(LPCSTR sect, LPCSTR prefix)
    {
        u32 i = 1;
        string256 temp;
        do
        {
            xr_sprintf(temp, "%s_class_%d", prefix, i);
            if (pSettings->line_exist(sect, temp))
            {
                shared_str item_sect = pSettings->r_string(sect, temp);

                m_TypesMap.insert(std::make_pair(item_sect, ITEM_TYPE()));
                ITEM_TYPE& item_type = m_TypesMap[item_sect];

                xr_sprintf(temp, "%s_freq_%d", prefix, i);
                item_type.freq = pSettings->r_fvector2(sect, temp);

                xr_sprintf(temp, "%s_sound_%d_", prefix, i);
                HUD_SOUND_ITEM::LoadSound(sect, temp, item_type.detect_snds, SOUND_TYPE_ITEM);

                ++i;
            }
            else
                break;

        } while (true);
    }
};

class CAfList : public CDetectList<CArtefact>
{
protected:
    virtual bool feel_touch_contact(IGameObject* O);

public:
    CAfList() : m_af_rank(0) {}
    int m_af_rank;
};

class CZoneList : public CDetectList<CCustomZone>
{
protected:
    virtual bool feel_touch_contact(IGameObject* O);

public:
    CZoneList();
    virtual ~CZoneList();
}; // class CZoneList

class CUIArtefactDetectorBase;

class CCustomDetector : public CHudItemObject
{
    typedef CHudItemObject inherited;

protected:
    CUIArtefactDetectorBase* m_ui;
    bool m_bFastAnimMode;
    bool m_bNeedActivation;

public:
    CCustomDetector();
    virtual ~CCustomDetector();

    virtual bool net_Spawn(CSE_Abstract* DC);
    virtual void Load(LPCSTR section);

    virtual void OnH_A_Chield();
    virtual void OnH_B_Independent(bool just_before_destroy);

    virtual void shedule_Update(u32 dt);
    virtual void UpdateCL();

    bool IsWorking();

    virtual void OnMoveToSlot(const SInvItemPlace& prev);
    virtual void OnMoveToRuck(const SInvItemPlace& prev);

    virtual void OnActiveItem();
    virtual void OnHiddenItem();
    virtual void OnStateSwitch(u32 S, u32 oldState);
    virtual void OnAnimationEnd(u32 state);
    virtual void UpdateXForm();

    void ToggleDetector(bool bFastMode);
    void HideDetector(bool bFastMode);
    void ShowDetector(bool bFastMode);
    // net1284 (G4.14): радиусы и износ - gameplay::detector_data (m_det->...): своя копия или данные компонента `detector`
    gameplay::detector_data m_det_unbound;
    gameplay::detector_data* m_det{&m_det_unbound};
    virtual bool CheckCompatibility(CHudItem* itm);

    virtual u32 ef_detector_type() const { return 1; };

    // net1340 (G4.42): вид детектора - данные, а не класс (бывшие CSimpleDetector «Отклик», CAdvancedDetector
    // «Медведь», CEliteDetector «Велес», CScientificDetector): экран и способ показа артефактов. Ключ `detector_ui`
    // секции / `detector.ui` блюпринта (simple/advanced/elite/scientific), по умолчанию - класс конфига; старший ранг
    // видимых артефактов - `af_rank_max` / `detector.af_rank_max` (по умолчанию 1/2/3/3)
    enum class detector_kind : u8
    {
        simple,
        advanced,
        elite,
        scientific,
    };
    detector_kind m_det_kind{detector_kind::simple};
    LPCSTR ui_xml_tag() const { return m_det_kind == detector_kind::scientific ? "scientific" : "elite"; }
    virtual void on_a_hud_attach();
    virtual void on_b_hud_detach();
    virtual void render_item_3d_ui();
    virtual bool render_item_3d_ui_query();

protected:
    void update_af_simple();
    void update_af_advanced();
    void update_af_elite();
    void update_scientific();
    void update_zones();
    void load_detector_kind(LPCSTR section);
    CZoneList m_zones; // scientific: аномалии на экране
protected:
    bool CheckCompatibilityInt(CHudItem* itm, u16* slot_to_activate);
    void TurnDetectorInternal(bool b);
    void UpdateNightVisionMode(bool b_off);
    void UpdateVisibility();
    void UpfateWork();
    void UpdateAf();
    void CreateUI();

    bool m_bWorking;
    CAfList m_artefacts;

public:
    // net1271 (G4.8): компонент `detector` (detector_component.h) - фасад; поля detector.* блюпринта поверх секции
    void add_own_components(gameplay::component_list& list) override;
    friend class gameplay::detector_component;

protected:
    void apply_detector_blueprint();
};
