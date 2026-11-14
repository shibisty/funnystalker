////////////////////////////////////////////////////////////////////////////
//	Module 		: object_factory_register.cpp
//	Created 	: 27.05.2004
//  Modified 	: 27.05.2004
//	Author		: Dmitriy Iassenev
//	Description : Object factory
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#pragma hdrstop

#include "object_factory_impl.h"

// server entities includes
#include "xrServer_Objects_ALife_All.h"
#include "xrServer_Objects_Alife_Smartcovers.h"
#include "clsid_game.h"

// client entities includes
#include "actor/Actor.h"

#include "ai/stalker/ai_stalker.h"
#include "ai/monsters/generic/generic_monster.h" // net1344
#include "ai/monsters/rats/ai_rat.h"

#include "ai/phantom/phantom.h"

#include "ai/trader/ai_trader.h"

#include "ai/crow/ai_crow.h"

#ifdef DEBUG
#include "Engine/xrEngine/StatGraph.h"
#include "debug/PHDebug.h"
#endif // DEBUG

#include "physics/Hit.h"
#include "objects/physics/PHDestroyable.h"
#include "vehicles/car/Car.h"

#include "vehicles/heli/helicopter.h"


#include "items/weapons/WeaponAmmo.h"
#include "items/weapons/WeaponBinoculars.h"
#include "items/weapons/WeaponShotgun.h"
#include "items/weapons/WeaponKnife.h"
#include "items/weapons/WeaponStatMgun.h"


#include "items/weapons/Bolt.h"
#include "items/explosives/ExplosiveItem.h"

#include "inventory/attachable_item.h"

#include "items/outfit/ActorHelmet.h"
#include "items/outfit/ActorBackpack.h"


#include "items/weapons/ExplosiveRocket.h"

#include "zones/CustomZone.h"
#include "zones/level_changer.h"
#include "zones/script_zone.h"
#include "zones/team_base_zone.h"

#include "items/devices/Torch.h"
#include "items/devices/CustomDetector.h" // net1340
#include "items/pda/PDA.h"
#include "items/devices/flare.h"

#include "objects/searchlight.h"

#include "objects/HangingLamp.h"
#include "inventory/eatable_item_object.h" // net1292
#include "inventory/inventory_item_object.h"
#include "items/outfit/CustomOutfit.h" // net1288
#include "items/weapons/WeaponMagazinedWGrenade.h" // net1288
#include "items/weapons/Grenade.h" // net1288
#include "items/weapons/WeaponCustomPistol.h" // net1288
#include "items/weapons/WeaponCustomPistol.h" // net1320: CWeaponPistol убран
#include "objects/physics/PhysicObject.h"
#include "script/entities/script_object.h"
#include "objects/physics/BreakableObject.h"
#include "objects/physics/PhysicsSkeletonObject.h"
#include "objects/base/HolderEntityObject.h"

#include "game/game_sv_single.h"
#include "game/game_cl_single.h"
#include "ui/game/UIGameSP.h"
#include "objects/physics/ClimableObject.h"
#include "zones/space_restrictor.h"
#include "zones/smart_zone.h"
#include "objects/InventoryBox.h"

#include "ai/cover/smart_cover_object.h"

#define ADD(a, b, c, d) add<a, b>(c, d)

void CObjectFactory::register_classes_domain() // net1248 (G1b.15): механизм зовёт register_classes
{
    using namespace xray;

    ZoneScoped;

    // Server Game type
    // net181: режимы DM/TDM/AHunt/CTA (их game_sv/game_cl/UI и CActorMP/CSE_ActorMP)
    // удалены; сетевая игра идёт на типе single.
    add<game_sv_Single>(CLSID_SV_GAME_SINGLE, "game_sv_single");
    // Client Game type
    add<game_cl_Single>(CLSID_CL_GAME_SINGLE, "game_cl_single");

    add<CUIGameSP>(CLSID_GAME_UI_SINGLE, "game_ui_single");

    ADD(CActor, CSE_ALifeCreatureActor, CLSID_OBJECT_ACTOR, "actor");

    // server entities
    add<CSE_ALifeGroupTemplate<CSE_ALifeMonsterBase>>(CLSID_AI_FLESH_GROUP, "flesh_group");
    //	add<CSE_SpawnGroup>											(CLSID_AI_SPAWN_GROUP			,"spawn_group");
    add<CSE_ALifeGraphPoint>(CLSID_AI_GRAPH, "graph_point");
    add<CSE_ALifeOnlineOfflineGroup>(CLSID_ONLINE_OFFLINE_GROUP, "online_offline_group");
    // client and server entities
    ADD(CGenericMonster, CSE_ALifeMonsterBase, CLSID_AI_FLESH, "flesh"); // net1346 (G5.2)
    ADD(CGenericMonster, CSE_ALifeMonsterBase, CLSID_AI_CHIMERA, "chimera"); // net1349 (G5.5)
    ADD(CGenericMonster, CSE_ALifeMonsterBase, CLSID_AI_DOG_RED, "dog_red"); // net1348 (G5.4)
    ADD(CAI_Stalker, CSE_ALifeHumanStalker, CLSID_AI_STALKER, "stalker");
    ADD(CGenericMonster, CSE_ALifeMonsterBase, CLSID_AI_BLOODSUCKER, "bloodsucker");
    ADD(CGenericMonster, CSE_ALifeMonsterBase, CLSID_AI_BOAR, "boar"); // net1346 (G5.2)
    ADD(CGenericMonster, CSE_ALifeMonsterBase, CLSID_AI_DOG_BLACK, "dog_black"); // net1352 (G5.6)
    ADD(CGenericMonster, CSE_ALifeMonsterBase, CLSID_AI_DOG_PSY, "psy_dog"); // net1352 (G5.6)
    ADD(CGenericMonster, CSE_ALifePsyDogPhantom, CLSID_AI_DOG_PSY_PHANTOM, "psy_dog_phantom"); // net1352 (G5.6)
    ADD(CGenericMonster, CSE_ALifeMonsterBase, CLSID_AI_BURER, "burer");
    ADD(CGenericMonster, CSE_ALifeMonsterBase, CLSID_AI_GIANT, "pseudo_gigant"); // net1349 (G5.5)
    ADD(CGenericMonster, CSE_ALifeMonsterBase, CLSID_AI_CONTROLLER, "controller");
    ADD(CGenericMonster, CSE_ALifeMonsterBase, CLSID_AI_POLTERGEIST, "poltergeist");
    ADD(CGenericMonster, CSE_ALifeMonsterBase, CLSID_AI_ZOMBIE, "zombie"); // net1347 (G5.3)
    ADD(CGenericMonster, CSE_ALifeMonsterBase, CLSID_AI_FRACTURE, "fracture"); // net1344 (G5.1): вид - monster_kind
    ADD(CGenericMonster, CSE_ALifeMonsterBase, CLSID_AI_SNORK, "snork"); // net1348 (G5.4)
    ADD(CGenericMonster, CSE_ALifeMonsterBase, CLSID_AI_CAT, "cat"); // net1346 (G5.2)
    ADD(CGenericMonster, CSE_ALifeMonsterBase, CLSID_AI_TUSHKANO, "tushkano"); // net1344 (G5.1): вид - monster_kind

    ADD(CPhantom, CSE_ALifeCreaturePhantom, CLSID_AI_PHANTOM, "phantom");

    // Trader
    ADD(CAI_Trader, CSE_ALifeTrader, CLSID_AI_TRADER, "trader");

    ADD(CAI_Crow, CSE_ALifeCreatureCrow, CLSID_AI_CROW, "crow");
    ADD(CAI_Rat, CSE_ALifeMonsterRat, CLSID_AI_RAT, "rat");
    ADD(CCar, CSE_ALifeCar, CLSID_CAR, "car");

    ADD(CHelicopter, CSE_ALifeHelicopter, CLSID_VEHICLE_HELICOPTER, "helicopter");
    // Artefacts
    ADD(CArtefact, CSE_ALifeItemArtefact, CLSID_AF_MERCURY_BALL, "art_mercury_ball"); // net1294 (G4.20): был CMercuryBall
    ADD(CArtefact, CSE_ALifeItemArtefact, CLSID_AF_BLACKDROPS, "art_black_drops"); // net1268 (G4.1): был CBlackDrops - пустой класс
    ADD(CArtefact, CSE_ALifeItemArtefact, CLSID_AF_NEEDLES, "art_needles"); // net1322 (G4.34): был CBlackGraviArtefact - af_kind gravi_strike
    ADD(CArtefact, CSE_ALifeItemArtefact, CLSID_AF_BAST, "art_bast_artefact"); // net1323 (G4.35): был CBastArtefact - af_kind bast
    ADD(CArtefact, CSE_ALifeItemArtefact, CLSID_AF_BLACK_GRAVI, "art_gravi_black"); // net1322 (G4.34): был CBlackGraviArtefact - af_kind gravi_strike
    ADD(CArtefact, CSE_ALifeItemArtefact, CLSID_AF_DUMMY, "art_dummy"); // net1268 (G4.1): был CDummyArtefact - пустой класс
    ADD(CArtefact, CSE_ALifeItemArtefact, CLSID_AF_ZUDA, "art_zuda"); // net1268 (G4.1): был CZudaArtefact - пустой класс
    ADD(CArtefact, CSE_ALifeItemArtefact, CLSID_AF_THORN, "art_thorn"); // net1268 (G4.1): был CThornArtefact - пустой класс
    ADD(CArtefact, CSE_ALifeItemArtefact, CLSID_AF_FADED_BALL, "art_faded_ball"); // net1268 (G4.1): был CFadedBall - пустой класс
    ADD(CArtefact, CSE_ALifeItemArtefact, CLSID_AF_ELECTRIC_BALL, "art_electric_ball"); // net1294 (G4.20): был CElectricBall
    ADD(CArtefact, CSE_ALifeItemArtefact, CLSID_AF_RUSTY_HAIR, "art_rusty_hair"); // net1268 (G4.1): был CRustyHairArtefact - пустой класс
    ADD(CArtefact, CSE_ALifeItemArtefact, CLSID_AF_GALANTINE, "art_galantine"); // net1268 (G4.1): был CGalantineArtefact - пустой класс
    ADD(CArtefact, CSE_ALifeItemArtefact, CLSID_AF_GRAVI, "art_gravi"); // net1319 (G4.32): был CGraviArtefact - jump_height
    ADD(CArtefact, CSE_ALifeItemArtefact, CLSID_ARTEFACT, "artefact"); // net1319 (G4.32): был CGraviArtefact - jump_height

    //  [8/15/2006]
    ADD(CWeaponMagazined, CSE_ALifeItemWeaponMagazined, CLSID_OBJECT_W_MAGAZINED, "wpn_wmagaz");
    //  [8/15/2006]
    //  [8/17/2006]
    ADD(CWeaponMagazinedWGrenade, CSE_ALifeItemWeaponMagazinedWGL, CLSID_OBJECT_W_MAGAZWGL, "wpn_wmaggl");
    //  [8/17/2006]
    ADD(CWeaponMagazined, CSE_ALifeItemWeaponMagazinedWGL, CLSID_OBJECT_W_FN2000, "wpn_fn2000"); // net1268 (G4.1): был CWeaponFN2000 - пустой класс
    ADD(CWeaponMagazinedWGrenade, CSE_ALifeItemWeaponMagazinedWGL, CLSID_OBJECT_W_AK74, "wpn_ak74"); // net1288 (G4.17): был CWeaponAK74 - пустой класс
    ADD(CWeaponMagazined, CSE_ALifeItemWeaponMagazined, CLSID_OBJECT_W_LR300, "wpn_lr300"); // net1309 (G4.27): был CWeaponLR300
    ADD(CWeaponCustomPistol, CSE_ALifeItemWeaponMagazined, CLSID_OBJECT_W_HPSA, "wpn_hpsa"); // net1288 (G4.17): был CWeaponHPSA - пустой класс; net1320 (G4.33): был CWeaponPistol - pistol_anims
    ADD(CWeaponCustomPistol, CSE_ALifeItemWeaponMagazined, CLSID_OBJECT_W_PM, "wpn_pm"); // net1288 (G4.17): был CWeaponPM - пустой класс; net1320 (G4.33): был CWeaponPistol - pistol_anims
    ADD(CWeaponCustomPistol, CSE_ALifeItemWeaponMagazined, CLSID_OBJECT_W_FORT, "wpn_fort"); // net1309 (G4.27): был CWeaponFORT; net1320 (G4.33): был CWeaponPistol - pistol_anims
    ADD(CWeaponBinoculars, CSE_ALifeItemWeaponMagazined, CLSID_OBJECT_W_BINOCULAR, "wpn_binocular");
    ADD(CWeaponShotgun, CSE_ALifeItemWeaponShotGun, CLSID_OBJECT_W_SHOTGUN, "wpn_shotgun");
    ADD(CWeaponCustomPistol, CSE_ALifeItemWeaponMagazined, CLSID_OBJECT_W_SVD, "wpn_svd"); // net1310 (G4.28): был CWeaponSVD
    ADD(CWeaponCustomPistol, CSE_ALifeItemWeaponMagazined, CLSID_OBJECT_W_SVU, "wpn_svu"); // net1288 (G4.17): был CWeaponSVU - пустой класс
    ADD(CWeaponCustomPistol, CSE_ALifeItemWeaponMagazined, CLSID_OBJECT_W_RPG7, "wpn_rpg7"); // net1341 (G4.43): был CWeaponRPG7 - rocket_mode single
    ADD(CWeaponMagazined, CSE_ALifeItemWeaponMagazined, CLSID_OBJECT_W_VAL, "wpn_val"); // net1288 (G4.17): был CWeaponVal - пустой класс
    ADD(CWeaponMagazined, CSE_ALifeItemWeaponMagazined, CLSID_OBJECT_W_VINTOREZ, "wpn_vintorez"); // net1288 (G4.17): был CWeaponVintorez - пустой класс
    ADD(CWeaponCustomPistol, CSE_ALifeItemWeaponMagazined, CLSID_OBJECT_W_WALTHER, "wpn_walther"); // net1288 (G4.17): был CWeaponWalther - пустой класс; net1320 (G4.33): был CWeaponPistol - pistol_anims
    ADD(CWeaponCustomPistol, CSE_ALifeItemWeaponMagazined, CLSID_OBJECT_W_USP45, "wpn_usp45"); // net1288 (G4.17): был CWeaponUSP45 - пустой класс; net1320 (G4.33): был CWeaponPistol - pistol_anims
    ADD(CWeaponMagazinedWGrenade, CSE_ALifeItemWeaponMagazinedWGL, CLSID_OBJECT_W_GROZA, "wpn_groza"); // net1288 (G4.17): был CWeaponGroza - пустой класс
    ADD(CWeaponKnife, CSE_ALifeItemWeapon, CLSID_OBJECT_W_KNIFE, "wpn_knife");
    ADD(CWeaponShotgun, CSE_ALifeItemWeaponShotGun, CLSID_OBJECT_W_BM16, "wpn_bm16"); // net1312 (G4.29): был CWeaponBM16 - anim_by_rounds
    ADD(CWeaponShotgun, CSE_ALifeItemWeaponShotGun, CLSID_OBJECT_W_RG6, "wpn_rg6"); // net1341 (G4.43): был CWeaponRG6 - rocket_mode drum
    //-----------------------------------------------------------------------------------------------------
    ADD(CWeaponAmmo, CSE_ALifeItemAmmo, CLSID_OBJECT_AMMO, "wpn_ammo");
    ADD(CWeaponAmmo, CSE_ALifeItemAmmo, CLSID_OBJECT_A_VOG25, "wpn_ammo_vog25");
    ADD(CWeaponAmmo, CSE_ALifeItemAmmo, CLSID_OBJECT_A_OG7B, "wpn_ammo_og7b");
    ADD(CWeaponAmmo, CSE_ALifeItemAmmo, CLSID_OBJECT_A_M209, "wpn_ammo_m209");
    //-----------------------------------------------------------------------------------------------------

    // Weapons Add-on
    ADD(CInventoryItemObject, CSE_ALifeItem, CLSID_OBJECT_W_SCOPE, "wpn_scope"); // net1293 (G4.19): был CScope - метка типа
    ADD(CInventoryItemObject, CSE_ALifeItem, CLSID_OBJECT_W_SILENCER, "wpn_silencer"); // net1307 (G4.25): был CSilencer
    ADD(CInventoryItemObject, CSE_ALifeItem, CLSID_OBJECT_W_GLAUNCHER, "wpn_grenade_launcher"); // net1307 (G4.25): был CGrenadeLauncher

    // Inventory
    ADD(CBolt, CSE_ALifeItemBolt, CLSID_IITEM_BOLT, "obj_bolt");
    ADD(CEatableItemObject, CSE_ALifeItem, CLSID_IITEM_MEDKIT, "obj_medkit"); // net1292 (G4.18): был CMedkit - метка типа
    ADD(CEatableItemObject, CSE_ALifeItem, CLSID_IITEM_BANDAGE, "obj_bandage"); // net1292 (G4.18): был CMedkit - метка типа
    ADD(CEatableItemObject, CSE_ALifeItem, CLSID_IITEM_ANTIRAD, "obj_antirad"); // net1292 (G4.18): был CAntirad - метка типа
    ADD(CEatableItemObject, CSE_ALifeItem, CLSID_IITEM_FOOD, "obj_food"); // net1292 (G4.18): был CFoodItem - метка типа
    ADD(CEatableItemObject, CSE_ALifeItem, CLSID_IITEM_BOTTLE, "obj_bottle"); // net1308 (G4.26): был CBottleItem
    ADD(CExplosiveItem, CSE_ALifeItemExplosive, CLSID_IITEM_EXPLOSIVE, "obj_explosive");

    // Info Document
    ADD(CInventoryItemObject, CSE_ALifeItemDocument, CLSID_IITEM_DOCUMENT, "obj_document"); // net1328 (G4.37): был CInfoDocument - информация из серверного объекта
    ADD(CInventoryItemObject, CSE_ALifeItem, CLSID_IITEM_ATTACH, "obj_attachable");

    // Equipment outfit
    ADD(CCustomOutfit, CSE_ALifeItemCustomOutfit, CLSID_EQUIPMENT_SCIENTIFIC, "equ_scientific"); // net1268 (G4.1): был CScientificOutfit - пустой класс
    ADD(CCustomOutfit, CSE_ALifeItemCustomOutfit, CLSID_EQUIPMENT_STALKER, "equ_stalker"); // net1288 (G4.17): был CStalkerOutfit - пустой класс
    ADD(CCustomOutfit, CSE_ALifeItemCustomOutfit, CLSID_EQUIPMENT_MILITARY, "equ_military"); // net1268 (G4.1): был CMilitaryOutfit - пустой класс
    ADD(CCustomOutfit, CSE_ALifeItemCustomOutfit, CLSID_EQUIPMENT_EXO, "equ_exo"); // net1268 (G4.1): был CExoOutfit - пустой класс
    ADD(CHelmet, CSE_ALifeItem, CLSID_EQUIPMENT_HELMET, "helmet");
    ADD(CBackpack, CSE_ALifeItem, CLSID_EQUIPMENT_BACKPACK, "equ_backpack");

    // Grenades
    ADD(CGrenade, CSE_ALifeItemGrenade, CLSID_GRENADE_F1, "wpn_grenade_f1"); // net1288 (G4.17): был CF1 - пустой класс
    ADD(CGrenade, CSE_ALifeItemGrenade, CLSID_GRENADE_RGD5, "wpn_grenade_rgd5"); // net1288 (G4.17): был CRGD5 - пустой класс

    // Rockets
    ADD(CExplosiveRocket, CSE_Temporary, CLSID_OBJECT_G_RPG7, "wpn_grenade_rpg7");
    ADD(CExplosiveRocket, CSE_Temporary, CLSID_OBJECT_G_FAKE, "wpn_grenade_fake");


    // Zones
    ADD(CCustomZone, CSE_ALifeCustomZone, CLSID_ZONE, "zone");
    ADD(CCustomZone, CSE_ALifeAnomalousZone, CLSID_Z_MBALD, "zone_mosquito_bald"); // net1296 (G4.22): был CMosquitoBald - поведение zone_kind
    ADD(CCustomZone, CSE_ALifeAnomalousZone, CLSID_Z_MINCER, "zone_mincer"); // net1335 (G4.39): был CMincer - zone_kind gravi
    ADD(CCustomZone, CSE_ALifeAnomalousZone, CLSID_Z_ACIDF, "zone_acid_fog"); // net1296 (G4.22): был CMosquitoBald - поведение zone_kind
    ADD(CCustomZone, CSE_ALifeAnomalousZone, CLSID_Z_GALANT, "zone_galantine"); // net1335 (G4.39): был CMincer - zone_kind gravi
    ADD(CCustomZone, CSE_ALifeAnomalousZone, CLSID_Z_RADIO, "zone_radioactive"); // net1296 (G4.22): был CRadioactiveZone - поведение zone_kind
    ADD(CCustomZone, CSE_ALifeZoneVisual, CLSID_Z_BFUZZ, "zone_bfuzz"); // net1306 (G4.24): был CHairsZone - поведение zone_kind hairs; net1336 (G4.40): был CVisualZone - модель по серверному объекту
    ADD(CCustomZone, CSE_ALifeZoneVisual, CLSID_Z_RUSTYH, "zone_rusty_hair"); // net1306 (G4.24): был CHairsZone - поведение zone_kind hairs; net1336 (G4.40): был CVisualZone - модель по серверному объекту
    ADD(CCustomZone, CSE_ALifeAnomalousZone, CLSID_Z_DEAD, "zone_dead"); // net1296 (G4.22): был CMosquitoBald - поведение zone_kind

    // We can't register both, since CLSID_LEVEL_CHANGER_S is created in COP scripts as "level_changer_s"
    // But in SOC scripts CLSID_LEVEL_CHANGER_S may be used as "level_changer"
    //
    // Clear Sky is in the same boat as SOC: its [level_changer] declares class = LVL_CHNG,
    // and its class_registrator.script does not register that clsid at all. Without this the
    // clsid is simply missing from the factory, and all 88 level changers in the Clear Sky
    // all.spawn resolve to whatever entry std::lower_bound happens to land on.
    if (ShadowOfChernobylMode || ClearSkyMode)
        ADD(CLevelChanger, CSE_ALifeLevelChanger, CLSID_LEVEL_CHANGER_S, "level_changer");
    else
        ADD(CLevelChanger, CSE_ALifeLevelChanger, CLSID_LEVEL_CHANGER, "level_changer");

    ADD(CScriptZone, CSE_ALifeSpaceRestrictor, CLSID_SCRIPT_ZONE, "script_zone");
    ADD(CSmartZone, CSE_ALifeSmartZone, CLSID_SMART_ZONE, "smart_zone");
    ADD(CTeamBaseZone, CSE_ALifeTeamBaseZone, CLSID_Z_TEAM_BASE, "team_base_zone");
    ADD(CCustomZone, CSE_ALifeTorridZone, CLSID_Z_TORRID, "torrid_zone"); // net1316 (G4.30): был CTorridZone - движение по пути спавна
    ADD(CSpaceRestrictor, CSE_ALifeSpaceRestrictor, CLSID_SPACE_RESTRICTOR, "space_restrictor");
    ADD(CCustomZone, CSE_ALifeZoneVisual, CLSID_Z_AMEBA, "ameba_zone"); // net1317 (G4.31): был CAmebaZone - zone_kind ameba; net1336 (G4.40): был CVisualZone - модель по серверному объекту
    ADD(CCustomZone, CSE_ALifeAnomalousZone, CLSID_Z_NOGRAVITY, "nogravity_zone"); // net1295 (G4.21): был CNoGravityZone
    ADD(CCustomZone, CSE_ALifeAnomalousZone, CLSID_Z_CAMPFIRE, "zone_campfire"); // net1327 (G4.36): был CZoneCampfire - campfire
    // Detectors
    ADD(CCustomDetector, CSE_ALifeItemDetector, CLSID_DETECTOR_SIMPLE, "device_detector_simple"); // net1340 (G4.42): вид - detector_ui
    ADD(CCustomDetector, CSE_ALifeItemDetector, CLSID_DETECTOR_ADVANCED, "device_detector_advanced"); // net1340 (G4.42): вид - detector_ui
    ADD(CCustomDetector, CSE_ALifeItemDetector, CLSID_DETECTOR_ELITE, "device_detector_elite"); // net1340 (G4.42): вид - detector_ui
    ADD(CCustomDetector, CSE_ALifeItemDetector, CLSID_DETECTOR_SCIENTIFIC, "device_detector_scientific"); // net1340 (G4.42): вид - detector_ui

    // Devices
    ADD(CTorch, CSE_ALifeItemTorch, CLSID_DEVICE_TORCH, "device_torch");
    ADD(CPda, CSE_ALifeItemPDA, CLSID_DEVICE_PDA, "device_pda");
    ADD(CFlare, CSE_ALifeItem, CLSID_DEVICE_FLARE, "device_flare");

    // objects
    ADD(CProjector, CSE_ALifeObjectProjector, CLSID_OBJECT_PROJECTOR, "projector");
    ADD(CWeaponStatMgun, CSE_ALifeStationaryMgun, CLSID_OBJECT_W_STATMGUN, "wpn_stat_mgun");
    //	ADD(CTrigger				,CSE_Trigger					,CLSID_OBJECT_TRIGGER			,"trigger");

    // entity
    ADD(CHangingLamp, CSE_ALifeObjectHangingLamp, CLSID_OBJECT_HLAMP, "hanging_lamp");
    ADD(CPhysicObject, CSE_ALifeObjectPhysic, CLSID_OBJECT_PHYSIC, "obj_physic");
    ADD(CScriptObject, CSE_ALifeDynamicObjectVisual, CLSID_SCRIPT_OBJECT, "script_object");
    ADD(CBreakableObject, CSE_ALifeObjectBreakable, CLSID_OBJECT_BREAKABLE, "obj_breakable");
    ADD(CClimableObject, CSE_ALifeObjectClimable, CLSID_OBJECT_CLIMABLE, "obj_climable");
    ADD(CPhysicsSkeletonObject, CSE_ALifePHSkeletonObject, CLSID_PH_SKELETON_OBJECT, "obj_phskeleton");
    ADD(CPhysicObject, CSE_ALifeObjectPhysic, CLSID_PHYSICS_DESTROYABLE, "obj_phys_destroyable"); // net1343 (G4.44): был CDestroyablePhysicsObject - destroyable
    ADD(CHolderEntityObject, CSE_ALifeDynamicObjectVisual, CLSID_OBJECT_HOLDER_ENT, "obj_holder_ent");

    ADD(CInventoryBox, CSE_ALifeInventoryBox, CLSID_INVENTORY_BOX, "inventory_box");
    ADD(smart_cover::object, CSE_SmartCover, make_clsid("SMRTCOVR"), "smart_cover");

    // hack, for dedicated server only
    // because we do not have scripts
    // and script functionality is not
    // needed here
    if (!GEnv.isDedicatedServer)
        return;

    ADD(CArtefact, CSE_ALifeItemArtefact, make_clsid("SCRPTART"), "artefact_s"); // net1294 (G4.20): был CElectricBall
    // ADD(CtaGameArtefact, CSE_ALifeItemArtefact, make_clsid("AF_CTA  "), "ctaartefact_s");
    ADD(CTorch, CSE_ALifeItemTorch, make_clsid("TORCH_S "), "device_torch_s");
    ADD(CHangingLamp, CSE_ALifeObjectHangingLamp, make_clsid("SO_HLAMP"), "hlamp_s");
    ADD(CCustomOutfit, CSE_ALifeItemCustomOutfit, make_clsid("E_STLK  "), "equ_stalker_s"); // net1288 (G4.17): был CStalkerOutfit - пустой класс
    ADD(CInventoryItemObject, CSE_ALifeItem, make_clsid("WP_SCOPE"), "wpn_scope_s"); // net1293 (G4.19): был CScope - метка типа
    ADD(CWeaponMagazinedWGrenade, CSE_ALifeItemWeaponMagazinedWGL, make_clsid("WP_AK74 "), "wpn_ak74_s"); // net1288 (G4.17): был CWeaponAK74 - пустой класс
    ADD(CWeaponMagazined, CSE_ALifeItemWeaponMagazined, make_clsid("WP_LR300"), "wpn_lr300_s"); // net1309 (G4.27): был CWeaponLR300
    ADD(CWeaponBinoculars, CSE_ALifeItemWeaponMagazined, make_clsid("WP_BINOC"), "wpn_binocular_s");
    ADD(CWeaponShotgun, CSE_ALifeItemWeaponShotGun, make_clsid("WP_BM16 "), "wpn_bm16_s"); // net1312 (G4.29): был CWeaponBM16 - anim_by_rounds
    ADD(CWeaponMagazinedWGrenade, CSE_ALifeItemWeaponMagazinedWGL, make_clsid("WP_GROZA"), "wpn_groza_s"); // net1288 (G4.17): был CWeaponGroza - пустой класс
    ADD(CWeaponCustomPistol, CSE_ALifeItemWeaponMagazined, make_clsid("WP_SVD  "), "wpn_svd_s"); // net1310 (G4.28): был CWeaponSVD
    ADD(CWeaponCustomPistol, CSE_ALifeItemWeaponMagazined, make_clsid("WP_HPSA "), "wpn_hpsa_s"); // net1288 (G4.17): был CWeaponHPSA - пустой класс; net1320 (G4.33): был CWeaponPistol - pistol_anims
    ADD(CWeaponKnife, CSE_ALifeItemWeapon, make_clsid("WP_KNIFE"), "wpn_knife_s");
    ADD(CWeaponCustomPistol, CSE_ALifeItemWeaponMagazined, make_clsid("WP_PM   "), "wpn_pm_s"); // net1288 (G4.17): был CWeaponPM - пустой класс; net1320 (G4.33): был CWeaponPistol - pistol_anims
    ADD(CWeaponShotgun, CSE_ALifeItemWeaponShotGun, make_clsid("WP_RG6  "), "wpn_rg6_s"); // net1341 (G4.43): был CWeaponRG6 - rocket_mode drum
    ADD(CWeaponCustomPistol, CSE_ALifeItemWeaponMagazined, make_clsid("WP_RPG7 "), "wpn_rpg7_s"); // net1341 (G4.43): был CWeaponRPG7 - rocket_mode single
    ADD(CWeaponShotgun, CSE_ALifeItemWeaponShotGun, make_clsid("WP_SHOTG"), "wpn_shotgun_s");
    ADD(CWeaponCustomPistol, CSE_ALifeItemWeaponMagazined, make_clsid("WP_SVU  "), "wpn_svu_s"); // net1288 (G4.17): был CWeaponSVU - пустой класс
    ADD(CWeaponCustomPistol, CSE_ALifeItemWeaponMagazined, make_clsid("WP_USP45"), "wpn_usp45_s"); // net1288 (G4.17): был CWeaponUSP45 - пустой класс; net1320 (G4.33): был CWeaponPistol - pistol_anims
    ADD(CWeaponMagazined, CSE_ALifeItemWeaponMagazined, make_clsid("WP_VAL  "), "wpn_val_s"); // net1288 (G4.17): был CWeaponVal - пустой класс
    ADD(CWeaponMagazined, CSE_ALifeItemWeaponMagazined, make_clsid("WP_VINT "), "wpn_vintorez_s"); // net1288 (G4.17): был CWeaponVintorez - пустой класс
    ADD(CWeaponCustomPistol, CSE_ALifeItemWeaponMagazined, make_clsid("WP_WALTH"), "wpn_walther_s"); // net1288 (G4.17): был CWeaponWalther - пустой класс; net1320 (G4.33): был CWeaponPistol - pistol_anims
    ADD(CCustomZone, CSE_ALifeZoneVisual, make_clsid("ZS_BFUZZ"), "zone_bfuzz_s"); // net1306 (G4.24): был CHairsZone - поведение zone_kind hairs; net1336 (G4.40): был CVisualZone - модель по серверному объекту
    ADD(CCustomZone, CSE_ALifeAnomalousZone, make_clsid("ZS_MBALD"), "zone_mbald_s"); // net1296 (G4.22): был CMosquitoBald - поведение zone_kind
    ADD(CCustomZone, CSE_ALifeAnomalousZone, make_clsid("ZS_GALAN"), "zone_galant_s"); // net1335 (G4.39): был CMincer - zone_kind gravi
    ADD(CCustomZone, CSE_ALifeAnomalousZone, make_clsid("ZS_MINCE"), "zone_mincer_s"); // net1335 (G4.39): был CMincer - zone_kind gravi
    ADD(CCustomZone, CSE_ALifeZoneVisual, make_clsid("ZS_AMEBA"), "zone_ameba_s"); // net1317 (G4.31): был CAmebaZone; net1336 (G4.40): был CVisualZone - модель по серверному объекту
    ADD(CCustomZone, CSE_ALifeAnomalousZone, make_clsid("ZS_RADIO"), "zone_radio_s"); // net1296 (G4.22): был CRadioactiveZone - поведение zone_kind
    ADD(CCustomZone, CSE_ALifeAnomalousZone, make_clsid("ZS_NGRAV"), "zone_nograv_s"); // net1295 (G4.21): был CNoGravityZone
    ADD(CSpaceRestrictor, CSE_ALifeSpaceRestrictor, make_clsid("SPC_RS_S"), "script_restr");
}

// net1248 (G1b.15): регистрация тел фабрики в таблице механизма (тела спаунера - object_factory_spawner.cpp)
static const bool s_object_factory_hooks = []
{
    object_factory_hooks.register_classes = &CObjectFactory::register_classes_domain;
#ifndef MASTER_GOLD
    object_factory_hooks.on_tool_frame = &CObjectFactory::on_tool_frame_domain;
    object_factory_hooks.init_spawn_data = &CObjectFactory::init_spawn_data_domain;
#endif
    return true;
}();
