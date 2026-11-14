#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1255: экспорт механизмов (xrGameplay)

#include "inventory_item.h"
#include "Game/xrGame/inventory/eatable_data.h" // net1286

class CPhysicItem;
class CEntityAlive;
struct SMedicineInfluenceValues;
struct SBooster; // net1278

class XRGAMEPLAY_API CEatableItem : public CInventoryItem
{
private:
    typedef CInventoryItem inherited;

protected:
    CPhysicItem* m_physic_item;

    u8 m_iRemainingUses; // состояние
    // net1286 (G4.15): дозы, удаление после употребления, вес - gameplay::eatable_data (m_eat->...): своя копия или
    // данные компонента `eatable` (bind_eatable_component)
    gameplay::eatable_data m_eat_unbound;
    gameplay::eatable_data* m_eat{&m_eat_unbound};

public:
    CEatableItem();
    virtual ~CEatableItem();
    virtual IFactoryObject* _construct();
    virtual CEatableItem* cast_eatable_item() { return this; }
    virtual void Load(LPCSTR section);
    void load(IReader& packet) override;
    void save(NET_Packet& packet) override;
    virtual bool Useful() const;

    virtual bool net_Spawn(CSE_Abstract* DC);

    virtual void OnH_B_Independent(bool just_before_destroy);
    virtual void OnH_A_Independent();
    virtual bool UseBy(CEntityAlive* npc);
    // net313: влияния (SMedicineInfluenceValues) и бустеры секции предмета - к состоянию entity_alive.
    // UseBy на месте; у клиента кооператива - по виду ItemEffect от сервера (предмет съеден там)
    static void ApplyEffects(CEntityAlive* entity_alive, const shared_str& section);
    // net1270 (G4.6): влияния секции с блюпринтом поверх (`eatable.eat_health` …) - для ApplyEffects и компонента `eatable`
    static void LoadInfluence(SMedicineInfluenceValues& V, const shared_str& section);
    static bool LoadBooster(SBooster& B, const shared_str& section, int type); // type - EBoostParams; // net1278 (GS3)
    bool RemoveAfterUse() const { return m_eat->remove_after_use; } // net1270: поле компонента
    virtual bool Empty() const { return m_iRemainingUses == 0; }
    bool CanDelete() const { return m_eat->remove_after_use == true; }
    gameplay::eatable_data& eat_data() { return *m_eat; } // net1286
    void bind_eatable_data(gameplay::eatable_data& d) { d = *m_eat; m_eat = &d; } // net1286: данные - в компоненте
    // net1292 (G4.18): надпись действия в инвентаре (st_use / st_eat / st_drink) - секция/блюпринт `use_action`, иначе
    // по классу конфига (аптечка, бинт, антирад - st_use; бутылка - st_drink); было smart_cast<CMedkit/CAntirad>
    pcstr UseActionText() const;
    virtual u8 GetMaxUses() const { return m_eat->max_uses; }
    virtual u8 GetRemainingUses() const { return m_iRemainingUses; }
    void SetRemainingUses(u8 value) { if (value <= m_eat->max_uses) m_iRemainingUses = value; };
    float Weight() const override;
};
