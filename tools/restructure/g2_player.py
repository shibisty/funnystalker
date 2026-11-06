#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
net1182 (G2, шаг 2): игрок для механизмов без класса CActor - objects/base/player.h (Player(), PlayerIf(), IsPlayer()).
Переписывает перечисленные файлы-механизмы; каждый файл - .bak_net1182. Однократный, с проверками.
"""
import os, re, sys
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
GAME = os.path.join(ROOT, 'src', 'Game', 'xrGame')
TAG = '.bak_net1182'
changed = []


def rd(r):
    return open(os.path.join(GAME, r), encoding='utf-8', errors='strict').read()


def wr(r, s):
    p = os.path.join(GAME, r)
    if not os.path.exists(p + TAG):
        open(p + TAG, 'w', encoding='utf-8', newline='').write(rd(r))
    open(p, 'w', encoding='utf-8', newline='').write(s)
    changed.append(r)


def edit(r, pairs, drop_actor_include=True, add_include='#include "objects/base/player.h"'):
    s = rd(r)
    for a, b, *n in pairs:
        cnt = s.count(a)
        want = n[0] if n else 1
        assert cnt == want, f'{r}: {cnt} x {a[:70]!r} (ждали {want})'
        s = s.replace(a, b)
    if drop_actor_include:
        s2, k = re.subn(r'^[ \t]*#include\s*"(?:[^"\n]*/)?Actor\.h"[^\n]*\n', '', s, flags=re.M)
        assert k >= 1, f'{r}: include Actor.h не найден'
        s = s2
    if add_include and add_include not in s:
        # после первого include (stdafx/pch)
        m = re.search(r'^[ \t]*#include[^\n]*\n', s, re.M)
        s = s[:m.end()] + add_include + ' // net1182: игрок без CActor\n' + s[m.end():]
    assert not re.search(r'\bCActor\b|\bActor\s*\(\s*\)|\bg_actor\b', re.sub(r'//[^\n]*', '', s)), f'{r}: остались обращения к CActor'
    wr(r, s)


# ---------------------------------------------------------------- новый заголовок механизма
PLAYER_H = '''#pragma once
// net1182 (G2, game_plan.md правило 2): игрок для механизмов - без класса CActor (домен).
//
// Механизмам (память ИИ, монстры, эффекторы, инвентарь, уровень) от игрока нужно немного: кто он как живая сущность
// (позиция, жив ли, ID, callback, инвентарь через CInventoryOwner, память через visual_memory()), его камеры и пара
// действий. Всё это даёт CEntityAlive плюс маленький интерфейс IPlayer; CActor его реализует и регистрируется здесь
// при спавне. «Это игрок?» - IsPlayer() по CLSID, без smart_cast к классу.
#include "entities/clsid_game.h"
#include "Engine/xrEngine/IGameObject.h"

class CEntityAlive;
class CCameraManager;
class CCameraBase;
class CHolderCustom;

struct IPlayer
{
    virtual CCameraManager& player_cameras() = 0; // эффекторы камеры и постобработки
    virtual CCameraBase* player_camera() = 0; // активная камера (позиция/направление взгляда)
    virtual bool player_use_holder(CHolderCustom* holder, bool force) = 0; // сесть в/выйти из держателя
    virtual void player_lock_accel(u32 ms) = 0; // запрет бега на время (удар монстра)

protected:
    ~IPlayer() = default;
};

// Текущий игрок этого процесса (как g_actor: ставится в net_Spawn актёра, снимается в net_Destroy). Может быть nullptr -
// до спавна, на выделенном сервере, после смерти с выгрузкой.
CEntityAlive* Player();
IPlayer* PlayerIf();
void PlayerSet(CEntityAlive* entity, IPlayer* iface); // зовёт только CActor

inline bool IsPlayer(const IGameObject* o) { return o && o->CLS_ID == CLSID_OBJECT_ACTOR; }
'''

PLAYER_CPP = '''#include "StdAfx.h"
#include "player.h"

namespace
{
CEntityAlive* g_player{};
IPlayer* g_player_if{};
} // namespace

CEntityAlive* Player() { return g_player; }
IPlayer* PlayerIf() { return g_player_if; }
void PlayerSet(CEntityAlive* entity, IPlayer* iface)
{
    g_player = entity;
    g_player_if = iface;
}
'''


def main():
    p = os.path.join(GAME, 'objects/base/player.h')
    open(p, 'w', encoding='utf-8', newline='').write(PLAYER_H)
    open(os.path.join(GAME, 'objects/base/player.cpp'), 'w', encoding='utf-8', newline='').write(PLAYER_CPP)
    changed.append('objects/base/player.h (новый)'); changed.append('objects/base/player.cpp (новый)')

    # --- CActor реализует IPlayer -------------------------------------------------------------------------------
    r = 'actor/Actor.h'
    s = rd(r)
    a = 'class CActor : public CEntityAlive,\n'
    assert a in s
    s = s.replace(a, '#include "objects/base/player.h" // net1182: IPlayer\n\n' + a.replace('\n', '\n               public IPlayer, // net1182: игрок для механизмов без класса\n'), 1)
    a = '    bool try_coop_respawn();\n'
    assert a in s
    s = s.replace(a, '    bool try_coop_respawn() override; // net1182: виртуальный хук CEntityAlive\n', 1)
    a = '    IC CCameraBase* cam_Active() { return cameras[cam_active]; }\n'
    assert a in s
    s = s.replace(a, a + '''    // net1182: IPlayer - то, что механизмам нужно от игрока
    CCameraManager& player_cameras() override;
    CCameraBase* player_camera() override { return cam_Active(); }
    bool player_use_holder(CHolderCustom* holder, bool force) override { return use_HolderEx(holder, force); }
    void player_lock_accel(u32 ms) override { lock_accel_for(ms); }
''', 1)
    wr(r, s)
    r = 'actor/Actor_Network.cpp'
    s = rd(r)
    a = '        g_actor = this;\n'
    assert s.count(a) == 1
    s = s.replace(a, a + '        PlayerSet(this, this); // net1182\n')
    a = '    if (g_actor == this)\n        g_actor = NULL;\n'
    assert s.count(a) == 1
    s = s.replace(a, '    if (g_actor == this)\n    {\n        g_actor = NULL;\n        PlayerSet(nullptr, nullptr); // net1182\n    }\n')
    wr(r, s)
    r = 'actor/Actor.cpp'
    s = rd(r)
    s = s.rstrip('\n') + '\n\n// net1182: IPlayer - CActorCameraManager : CCameraManager, механизмам достаточно базы\nCCameraManager& CActor::player_cameras() { return Cameras(); }\n'
    wr(r, s)

    # CEntityAlive: хук смерти
    r = 'objects/base/entity_alive.h'
    s = rd(r)
    a = '    virtual CVisualMemoryManager* visual_memory() const { return (0); }\n'
    assert a in s
    s = s.replace(a, a + '    // net1182: сущность может отменить смерть (игрок в кооперативе встаёт на точке старта) - без класса актёра в\n    // воронке смерти CEntity::KillEntity\n    virtual bool try_coop_respawn() { return false; }\n', 1)
    wr(r, s)

    # --- файлы-механизмы -----------------------------------------------------------------------------------------
    edit('objects/base/entity.cpp', [
        ('    if (CActor* actor = smart_cast<CActor*>(this))\n        if (actor->try_coop_respawn())\n            return;\n',
         '    if (try_coop_respawn()) // net1182: хук CEntityAlive, актёр переопределяет\n        return;\n'),
        ('    if (IsGameTypeSingle() && this->ID() == Actor()->ID())\n    {\n        Actor()->use_HolderEx(nullptr, true);\n',
         '    if (IsGameTypeSingle() && Player() && this->ID() == Player()->ID())\n    {\n        PlayerIf()->player_use_holder(nullptr, true);\n'),
        ('        Actor()->callback(GameObject::eActorBeforeDeath)(whoID);', '        Player()->callback(GameObject::eActorBeforeDeath)(whoID);'),
    ])
    edit('objects/base/HolderEntityObject.cpp', [
        ('    Actor()->use_HolderEx(this, bForce);', '    PlayerIf()->player_use_holder(this, bForce);'),
        ('    Actor()->use_HolderEx(nullptr, bForce);', '    PlayerIf()->player_use_holder(nullptr, bForce);'),
    ])
    edit('ai/memory/enemy_manager.cpp', [
        ('if (!smart_cast<const CActor*>(entity) || entity == Actor())', 'if (!IsPlayer(entity) || entity == Player())'),
        ('bool actor = (!!smart_cast<CActor const*>(object));', 'bool actor = IsPlayer(object);'),
        ('if (smart_cast<CActor const*>(m_selected))', 'if (IsPlayer(m_selected))'),
        ('if (previous_enemy && smart_cast<CActor const*>(previous_enemy))', 'if (IsPlayer(previous_enemy))'),
    ])
    edit('ai/memory/hit_memory_manager.cpp', [
        ('if (who && smart_cast<CActor const*>(who) && psAI_Flags.test(aiIgnoreActor))', 'if (IsPlayer(who) && psAI_Flags.test(aiIgnoreActor))'),
        ('if (entity_alive && smart_cast<const CActor*>(entity_alive) && entity_alive != Actor())', 'if (IsPlayer(entity_alive) && entity_alive != Player())'),
        ('if (_hit_object.m_object && smart_cast<CActor const*>(_hit_object.m_object) && psAI_Flags.test(aiIgnoreActor))',
         'if (IsPlayer(_hit_object.m_object) && psAI_Flags.test(aiIgnoreActor))'),
    ])
    edit('ai/memory/sound_memory_manager.cpp', [
        ('if (object && smart_cast<CActor*>(object) && psAI_Flags.test(aiIgnoreActor))', 'if (IsPlayer(object) && psAI_Flags.test(aiIgnoreActor))'),
    ])
    edit('ai/memory/visual_memory_manager.cpp', [
        ('if (smart_cast<CActor const*>(object) && psAI_Flags.test(aiIgnoreActor))', 'if (IsPlayer(object) && psAI_Flags.test(aiIgnoreActor))'),
        ('    if (m_object && g_actor)\n    {\n        if (m_object->is_relation_enemy(Actor()))',
         '    if (m_object && Player())\n    {\n        if (m_object->is_relation_enemy(Player()))'),
        ('m_not_yet_visible_objects.end(), CNotYetVisibleObjectPredicate(Actor()));', 'm_not_yet_visible_objects.end(), CNotYetVisibleObjectPredicate(Player()));'),
    ])
    edit('ai/memory/danger_manager.cpp', [
        ('            const CActor* actor = smart_cast<const CActor*>(object.m_object);\n            if (actor && !m_object->is_relation_enemy(actor))\n',
         '            if (IsPlayer(object.m_object) && !m_object->is_relation_enemy(smart_cast<const CEntityAlive*>(object.m_object)))\n'),
    ])
    edit('ai/monsters/common/CustomMonster.cpp', [
        ('if (!psAI_Flags.test(aiStalker) || !!smart_cast<CActor*>(Level().CurrentEntity()))', 'if (!psAI_Flags.test(aiStalker) || IsPlayer(Level().CurrentEntity()))'),
    ])
    edit('ai/monsters/basemonster/base_monster.cpp', [
        ('if (Actor()->Position().distance_to(Position()) > db().m_fDistantIdleSndRange)', 'if (Player() && Player()->Position().distance_to(Position()) > db().m_fDistantIdleSndRange)'),
    ])
    edit('ai/monsters/basemonster/base_monster_feel.cpp', [
        ('if (pEntityNC == Actor() && draw_hit_marks)', 'if (pEntityNC == Player() && draw_hit_marks)'),
        ('Actor()->lock_accel_for(int(time_to_lock * 1000));', 'PlayerIf()->player_lock_accel(u32(time_to_lock * 1000));'),
        ('CEffectorCam* ce = Actor()->Cameras().GetCamEffector((ECamEffectorType)effBigMonsterHit);', 'CEffectorCam* ce = PlayerIf()->player_cameras().GetCamEffector((ECamEffectorType)effBigMonsterHit);'),
        ('Actor()->cam_Active()->Get(cam_pos, cam_dir, cam_norm);', 'PlayerIf()->player_camera()->Get(cam_pos, cam_dir, cam_norm);'),
        ('AddEffector(Actor(), effBigMonsterHit, sect_name, fDamage);', 'AddEffector(PlayerIf(), effBigMonsterHit, sect_name, fDamage);'),
        ('    CActor* pA = smart_cast<CActor*>(Level().CurrentEntity());\n    if (pA)\n', '    if (IsPlayer(Level().CurrentEntity()) && PlayerIf())\n'),
        ('        Actor()->Cameras().AddCamEffector(', '        PlayerIf()->player_cameras().AddCamEffector('),
        ('        Actor()->Cameras().AddPPEffector(xr_new<CMonsterEffector>(', '        PlayerIf()->player_cameras().AddPPEffector(xr_new<CMonsterEffector>('),
    ])
    edit('ai/monsters/control_path_builder.cpp', [
        ('extern CActor* g_actor;\n', ''),
        ('    if (!g_actor)\n', '    if (!Player())\n'),
        ('    VERIFY(Actor());\n', ''),
        ('if (Actor()->memory().visual().visible_right_now(inherited_com::m_object))', 'if (Player()->visual_memory()->visible_right_now(inherited_com::m_object))'),
    ])
    edit('ai/monsters/monster_aura.cpp', [
        ('float const distance = m_object->Position().distance_to(Actor()->Position());', 'float const distance = m_object->Position().distance_to(Player()->Position());'),
        ('return m_enabled && Actor() && Actor()->g_Alive();', 'return m_enabled && Player() && Player()->g_Alive();'),
        ('    if (m_pp_index != 0 && Actor())\n', '    if (m_pp_index != 0 && PlayerIf())\n'),
        ('        RemoveEffector(Actor(), m_pp_index);\n', '        RemoveEffector(PlayerIf(), m_pp_index);\n', 2),
        ('float distance = m_object->Position().distance_to(Actor()->Position());', 'float distance = m_object->Position().distance_to(Player()->Position());'),
        ('m_detect_sound.play_at_pos(Actor(), Fvector().set(0.f, 1.f, 0.f), sm_2D);', 'm_detect_sound.play_at_pos(Player(), Fvector().set(0.f, 1.f, 0.f), sm_2D);'),
        ('m_sound.play_at_pos(Actor(), Fvector().set(0.f, 1.f, 0.f), sm_Looped | sm_2D);', 'm_sound.play_at_pos(Player(), Fvector().set(0.f, 1.f, 0.f), sm_Looped | sm_2D);'),
        ('m_pp_index = Actor()->Cameras().RequestPPEffectorId();', 'm_pp_index = PlayerIf()->player_cameras().RequestPPEffectorId();'),
        ('    Actor(), m_pp_index, m_pp_effector_name, GET_KOEFF_FUNC(this, &monster_aura::get_post_process_factor));',
         '    PlayerIf(), m_pp_index, m_pp_effector_name, GET_KOEFF_FUNC(this, &monster_aura::get_post_process_factor));'),
    ])
    edit('ai/monsters/monster_enemy_manager.cpp', [
        ('    if (Actor() == enemy)\n', '    if (Player() == enemy)\n'),
        ('return Actor()->memory().visual().visible_right_now(monster);', 'return Player()->visual_memory()->visible_right_now(monster);'),
    ])
    edit('ai/monsters/monster_enemy_memory.cpp', [
        ('extern CActor* g_actor;\n', ''),
        ('g_actor->Position()', 'Player()->Position()', 4),
        ('g_actor->memory().visual().visible_now(monster)', 'Player()->visual_memory()->visible_now(monster)', 2),
        ('    if (g_actor)\n', '    if (Player())\n'),
        ('monster->memory().enemy().is_useful(g_actor)', 'monster->memory().enemy().is_useful(Player())'),
        ('add_enemy(g_actor);', 'add_enemy(Player());'),
    ])
    edit('ai/sight/sight_manager_target.cpp', [
        ('extern CActor* g_actor;\n', ''),
        ('    if (g_actor == object)\n', '    if (Player() == object)\n'),
    ])
    edit('effects/CameraLook.cpp', [
        ('Actor()->memory().visual().objects();', 'Player()->visual_memory()->objects();'),
        ('if (!Actor()->memory().visual().visible_now(smart_cast<const CGameObject*>(_object_)))', 'if (!Player()->visual_memory()->visible_now(smart_cast<const CGameObject*>(_object_)))'),
        ('object_->Position().distance_to_xz(Actor()->Position());', 'object_->Position().distance_to_xz(Player()->Position());'),
    ])
    edit('effects/pp_effector_custom.cpp', [
        ('Actor()->Cameras().RemovePPEffector(m_effector->get_type());', 'PlayerIf()->player_cameras().RemovePPEffector(m_effector->get_type());', 2),
        ('Actor()->Cameras().AddPPEffector(m_effector);', 'PlayerIf()->player_cameras().AddPPEffector(m_effector);'),
    ])
    edit('script/script_effector.cpp', [
        ('void CScriptEffector::Add() { Actor()->Cameras().AddPPEffector(this); }', 'void CScriptEffector::Add() { PlayerIf()->player_cameras().AddPPEffector(this); }'),
        ('void CScriptEffector::Remove() { Actor()->Cameras().RemovePPEffector(m_tEffectorType); }', 'void CScriptEffector::Remove() { PlayerIf()->player_cameras().RemovePPEffector(m_tEffectorType); }'),
    ])
    edit('level/save/autosave_manager.cpp', [
        ('if (Device.dwPrecacheFrame || !g_actor || !ready_for_autosave() || !Actor()->g_Alive())', 'if (Device.dwPrecacheFrame || !Player() || !ready_for_autosave() || !Player()->g_Alive())'),
    ])
    edit('mp/diag/census.cpp', [
        ('    if (g_actor)\n', '    if (Player())\n'),
        ('const CInventory& I = Actor()->inventory();', 'const CInventoryOwner& owner = *smart_cast<CInventoryOwner*>(Player());\n        const CInventory& I = owner.inventory();'),
        ('Actor()->get_money()', 'owner.get_money()'),
    ])
    edit('level/Level_input.cpp', [
        ('    if (g_actor)\n', '    if (Player())\n', 8),
        ('    if (!g_bDisableAllInput && g_actor)\n', '    if (!g_bDisableAllInput && Player())\n'),
        ('g_actor->callback(', 'Player()->callback(', 9),
        ('                    CActor* pActor = smart_cast<CActor*>(tpObject);\n                    if (pActor)\n                        pActor->inventory().Items_SetCurrentEntityHud(false);',
         '                    if (IsPlayer(tpObject)) // net1182: инвентарь - через владельца, без класса актёра\n                        smart_cast<CInventoryOwner*>(tpObject)->inventory().Items_SetCurrentEntityHud(false);'),
        ('                CActor* pActor = smart_cast<CActor*>(*I);\n                if (pActor)\n                {\n                    pActor->inventory().Items_SetCurrentEntityHud(true);\n\n                    CHudItem* pHudItem = smart_cast<CHudItem*>(pActor->inventory().ActiveItem());',
         '                if (CInventoryOwner* pOwner = IsPlayer(*I) ? smart_cast<CInventoryOwner*>(*I) : nullptr)\n                {\n                    pOwner->inventory().Items_SetCurrentEntityHud(true);\n\n                    CHudItem* pHudItem = smart_cast<CHudItem*>(pOwner->inventory().ActiveItem());'),
        ('if (smart_cast<CActor*>(CurrentEntity()))', 'if (IsPlayer(CurrentEntity()))'),
    ])
    edit('level/network/Level_network_messages.cpp', [
        ('if (!smart_cast<CActor*>(O))', 'if (!IsPlayer(O))'),
    ])
    edit('physics/character/PHMovementControl.cpp', [
        ('if (smart_cast<CActor*>(pObject))', 'if (IsPlayer(pObject))'),
    ])
    edit('inventory/InventoryOwner.cpp', [
        ('(!smart_cast<CActor*>(this) && m_pTalkPartner->GetTalkPartner() != this);', '(!IsPlayer(smart_cast<const CGameObject*>(this)) && m_pTalkPartner->GetTalkPartner() != this);'),
        ('CInventoryOwner* next = smart_cast<CActor*>(this) ? nullptr : latest_talker_to_me();', 'CInventoryOwner* next = IsPlayer(smart_cast<const CGameObject*>(this)) ? nullptr : latest_talker_to_me();'),
        ('        CActor* actor = smart_cast<CActor*>(Level().Objects.o_get_by_iterator(i));\n        if (!actor || !actor->IsTalking() || actor->GetTalkPartner() != this)',
         '        IGameObject* o = Level().Objects.o_get_by_iterator(i);\n        CInventoryOwner* actor = IsPlayer(o) ? smart_cast<CInventoryOwner*>(o) : nullptr; // net1182\n        if (!actor || !actor->IsTalking() || actor->GetTalkPartner() != this)'),
    ])
    edit('ai/monsters/anti_aim_ability.cpp', [
        ('m_effector_id = Actor()->Cameras().RequestCamEffectorId();', 'm_effector_id = PlayerIf()->player_cameras().RequestCamEffectorId();'),
        ('Actor()->Cameras().AddCamEffector(cam_eff);', 'PlayerIf()->player_cameras().AddCamEffector(cam_eff);'),
        ('    if (Actor())\n', '    if (PlayerIf())\n'),
        ('Actor()->Cameras().RemoveCamEffector((ECamEffectorType)m_effector_id);', 'PlayerIf()->player_cameras().RemoveCamEffector((ECamEffectorType)m_effector_id);'),
        ('if (!m_object->EnemyMan.see_enemy_now(Actor()))', 'if (!m_object->EnemyMan.see_enemy_now(Player()))'),
        ('Fvector const self_dir = Actor()->Cameras().Direction();', 'Fvector const self_dir = PlayerIf()->player_cameras().Direction();'),
        ('Fvector const actor_head = get_head_position(Actor());', 'Fvector const actor_head = get_head_position(Player());'),
        ('extern CActor* g_actor;\n', ''),
        ('if (!m_object->g_Alive() || !g_actor || !Actor()->g_Alive())', 'if (!m_object->g_Alive() || !Player() || !Player()->g_Alive())'),
        ('    if (enemy != Actor())\n', '    if (enemy != Player())\n'),
        ('if (!smart_cast<CWeapon*>(Actor()->inventory().ActiveItem()))', 'if (!smart_cast<CWeapon*>(smart_cast<CInventoryOwner*>(Player())->inventory().ActiveItem()))'),
    ])
    # ActorEffector: сигнатуры на IPlayer*
    r = 'effects/ActorEffector.h'
    s = rd(r)
    for a, b in [('void AddEffector(CActor* A, int type, const shared_str& sect_name);', 'void AddEffector(IPlayer* A, int type, const shared_str& sect_name);'),
                 ('void AddEffector(CActor* A, int type, const shared_str& sect_name, float factor);', 'void AddEffector(IPlayer* A, int type, const shared_str& sect_name, float factor);'),
                 ('void AddEffector(CActor* A, int type, const shared_str& sect_name, GET_KOEFF_FUNC);', 'void AddEffector(IPlayer* A, int type, const shared_str& sect_name, GET_KOEFF_FUNC);'),
                 ('void AddEffector(CActor* A, int type, const shared_str& sect_name, CEffectorController*);', 'void AddEffector(IPlayer* A, int type, const shared_str& sect_name, CEffectorController*);'),
                 ('void RemoveEffector(CActor* A, int type);', 'void RemoveEffector(IPlayer* A, int type);'),
                 ('    CActor* m_actor;\n', '    IPlayer* m_actor;\n'),
                 ('    void Start(CActor* A, float snd_length, float power);', '    void Start(IPlayer* A, float snd_length, float power);'),
                 ('class CActor;\n', 'struct IPlayer; // net1182: эффекторы ставятся игроку через интерфейс, не через класс\n')]:
        assert s.count(a) == 1, (r, a)
        s = s.replace(a, b)
    wr(r, s)
    r = 'effects/ActorEffector.cpp'
    s = rd(r)
    s = s.replace('(CActor* A, ', '(IPlayer* A, ')
    assert s.count('A->Cameras()') == 10
    s = s.replace('A->Cameras()', 'A->player_cameras()')
    s, k = re.subn(r'^[ \t]*#include\s*"actor/Actor\.h"[^\n]*\n', '#include "objects/base/player.h" // net1182\n', s, flags=re.M)
    assert k == 1
    assert not re.search(r'\bCActor\b', s)
    wr(r, s)

    print('изменено файлов:', len(changed))
    for c in changed:
        print(' ', c)


if __name__ == '__main__':
    main()
