# Опись xrGame: механизмы и домен (G0)

*Сгенерировано `tools/deps/game_census.py` (net1178). Файлов 2321, строк 362,530.*

Домен задаёт фабрика объектов: `ADD(Client, Server, CLSID, "clsid")` в `entities/object_factory_register.cpp` - 128 записей, 158 доменных классов (без CActor). Файл - **M** (механизм), если не включает заголовки доменных классов и не делает к ним `smart_cast`; **D** - объявляет/реализует доменный класс; **X** - шов: не доменный файл, знающий домен (правило 2 плана - разрезать интерфейсом/событием). `Actor()`/`smart_cast<CActor*>` считается отдельно: это самый частый шов и он не делает файл доменным.

**Итог по строкам:** M 192,681 (53%), X 124,780 (34%), D 45,069 (12%).

## 1. По каталогам

| Каталог | План | Файлов | Строк | M строк | X строк (шов) | D строк | Actor() |
|---|---|---|---|---|---|---|---|
| `ai/monsters` | X | 484 | 56,473 | 37,198 | 11,297 | 7,978 | 154 |
| `ui` | X | 208 | 42,443 | 26,845 | 15,009 | 589 | 68 |
| `ai/stalker` | X | 177 | 29,784 | 6,893 | 19,947 | 2,944 | 11 |
| `entities` | X | 111 | 20,633 | 10,387 | 2,483 | 7,763 | 0 |
| `items/weapons` | X | 92 | 16,930 | 4,895 | 5,267 | 6,768 | 39 |
| `script` | M | 98 | 15,135 | 6,993 | 8,068 | 74 | 40 |
| `alife` | X | 120 | 13,103 | 9,715 | 3,388 | 0 | 0 |
| `actor` | X | 34 | 12,949 | 2,230 | 10,719 | 0 | 13 |
| `level` | M | 37 | 9,911 | 4,408 | 5,503 | 0 | 46 |
| `vehicles` | D | 24 | 8,809 | 209 | 4,837 | 3,763 | 2 |
| `inventory` | M | 45 | 8,780 | 5,690 | 2,852 | 238 | 10 |
| `physics` | M | 47 | 8,693 | 6,038 | 2,655 | 0 | 2 |
| `ik` | M | 35 | 7,202 | 7,202 | 0 | 0 | 0 |
| `objects/base` | M | 35 | 7,101 | 4,155 | 2,630 | 316 | 7 |
| `gameplay` | D | 47 | 6,485 | 4,644 | 1,841 | 0 | 20 |
| `ai/movement` | M | 40 | 6,230 | 6,230 | 0 | 0 | 0 |
| `mp` | D | 60 | 6,210 | 5,807 | 403 | 0 | 7 |
| `effects` | M | 39 | 5,849 | 3,743 | 2,106 | 0 | 13 |
| `server` | M | 41 | 5,745 | 4,562 | 1,183 | 0 | 0 |
| `ai/memory` | M | 35 | 5,363 | 2,317 | 3,046 | 0 | 8 |
| `zones` | D | 39 | 4,872 | 321 | 271 | 4,280 | 12 |
| `game` | D | 24 | 4,733 | 1,909 | 1,769 | 1,055 | 1 |
| `objects/physics` | D | 23 | 4,660 | 1,718 | 473 | 2,469 | 0 |
| `.` | M | 5 | 4,456 | 352 | 4,104 | 0 | 3 |
| `debug` | M | 20 | 3,921 | 3,037 | 884 | 0 | 0 |
| `ai/object_handler` | M | 16 | 3,666 | 999 | 2,667 | 0 | 0 |
| `console` | M | 2 | 3,593 | 625 | 2,968 | 0 | 16 |
| `ai/agent_manager` | M | 47 | 3,352 | 1,757 | 1,595 | 0 | 0 |
| `items/hud` | M | 10 | 2,957 | 1,800 | 1,157 | 0 | 7 |
| `ai/sight` | M | 20 | 2,769 | 1,201 | 1,568 | 0 | 2 |
| `ai/cover` | M | 31 | 2,610 | 2,610 | 0 | 0 | 0 |
| `ai/restrictions` | M | 23 | 2,338 | 1,698 | 640 | 0 | 0 |
| `items/artefacts` | D | 31 | 2,320 | 870 | 296 | 1,154 | 0 |
| `items/devices` | D | 13 | 2,218 | 350 | 211 | 1,657 | 8 |
| `ai/decision` | M | 39 | 2,126 | 2,126 | 0 | 0 | 0 |
| `utils` | M | 25 | 2,057 | 2,057 | 0 | 0 | 0 |
| `ai/eval` | M | 9 | 1,834 | 1,215 | 619 | 0 | 0 |
| `ai/moving_objects` | M | 13 | 1,709 | 1,709 | 0 | 0 | 0 |
| `items/explosives` | D | 7 | 1,639 | 1,507 | 0 | 132 | 1 |
| `items/outfit` | D | 17 | 1,442 | 185 | 622 | 635 | 4 |
| `trade` | D | 17 | 1,138 | 653 | 485 | 0 | 5 |
| `objects` | D | 8 | 1,128 | 120 | 0 | 1,008 | 1 |
| `ai` | M | 10 | 1,077 | 845 | 232 | 0 | 0 |
| `ai/sound` | M | 7 | 968 | 968 | 0 | 0 | 0 |
| `ai/doors` | M | 7 | 904 | 296 | 608 | 0 | 0 |
| `ai/hierarchy` | M | 13 | 732 | 542 | 190 | 0 | 0 |
| `ai/trader` | D | 5 | 725 | 48 | 164 | 513 | 0 |
| `ai/crow` | D | 3 | 675 | 0 | 23 | 652 | 2 |
| `ai/components` | M | 7 | 552 | 552 | 0 | 0 | 0 |
| `ai/phantom` | D | 2 | 517 | 0 | 0 | 517 | 0 |
| `net` | M | 5 | 393 | 393 | 0 | 0 | 0 |
| `items/pda` | D | 4 | 354 | 57 | 0 | 297 | 0 |
| `items/consumables` | D | 8 | 180 | 0 | 0 | 180 | 0 |
| `items/misc` | D | 2 | 87 | 0 | 0 | 87 | 0 |

## 2. Классы фабрики: чем отличаются от родителя

params (блюпринт) 43, logic (Lua-хук/компонент) 72, compute (механизм) 13, не найдено 0.

| clsid | Класс | Родитель | Вид | Файл | Строк cpp | Методов cpp | Объявлений | Чтений ltx |
|---|---|---|---|---|---|---|---|---|
| wpn_fort | `CWeaponFORT` | `CWeaponPistol` | params | `items/weapons/WeaponFORT.h` | 0 | 0 | 3 | 0 |
| wpn_svu | `CWeaponSVU` | `CWeaponCustomPistol` | params | `items/weapons/WeaponSVU.h` | 0 | 0 | 3 | 0 |
| wpn_walther | `CWeaponWalther` | `CWeaponPistol` | params | `items/weapons/WeaponWalther.h` | 0 | 0 | 3 | 0 |
| wpn_usp45 | `CWeaponUSP45` | `CWeaponPistol` | params | `items/weapons/WeaponUSP45.h` | 0 | 0 | 3 | 0 |
| wpn_grenade_f1 | `CF1` | `CGrenade` | params | `items/weapons/F1.h` | 0 | 0 | 3 | 0 |
| wpn_grenade_rgd5 | `CRGD5` | `CGrenade` | params | `items/weapons/RGD5.h` | 0 | 0 | 3 | 0 |
| smart_zone | `CSmartZone` | `CSpaceRestrictor` | params | `zones/smart_zone.h` | 0 | 0 | 2 | 0 |
| wpn_fn2000 | `CWeaponFN2000` | `CWeaponMagazined` | params | `items/weapons/WeaponFN2000.h` | 6 | 1 | 3 | 0 |
| wpn_ak74 | `CWeaponAK74` | `CWeaponMagazinedWGrenade` | params | `items/weapons/WeaponAK74.h` | 6 | 1 | 3 | 0 |
| wpn_lr300 | `CWeaponLR300` | `CWeaponMagazined` | params | `items/weapons/WeaponLR300.h` | 6 | 1 | 3 | 0 |
| wpn_hpsa | `CWeaponHPSA` | `CWeaponPistol` | params | `items/weapons/WeaponHPSA.h` | 6 | 1 | 3 | 0 |
| wpn_pm | `CWeaponPM` | `CWeaponPistol` | params | `items/weapons/WeaponPM.h` | 6 | 1 | 3 | 0 |
| wpn_val | `CWeaponVal` | `CWeaponMagazined` | params | `items/weapons/WeaponVal.h` | 6 | 1 | 3 | 0 |
| wpn_vintorez | `CWeaponVintorez` | `CWeaponMagazined` | params | `items/weapons/WeaponVintorez.h` | 6 | 1 | 3 | 0 |
| wpn_groza | `CWeaponGroza` | `CWeaponMagazinedWGrenade` | params | `items/weapons/WeaponGroza.h` | 6 | 1 | 3 | 0 |
| obj_food | `CFoodItem` | `CEatableItemObject` | params | `items/consumables/FoodItem.h` | 6 | 1 | 2 | 0 |
| equ_scientific | `CScientificOutfit` | `CCustomOutfit` | params | `items/outfit/ScientificOutfit.h` | 11 | 1 | 2 | 0 |
| equ_military | `CMilitaryOutfit` | `CCustomOutfit` | params | `items/outfit/MilitaryOutfit.h` | 11 | 1 | 2 | 0 |
| equ_exo | `CExoOutfit` | `CCustomOutfit` | params | `items/outfit/ExoOutfit.h` | 11 | 1 | 2 | 0 |
| art_rusty_hair | `CRustyHairArtefact` | `CArtefact` | params | `items/artefacts/RustyHairArtifact.h` | 12 | 2 | 3 | 0 |
| art_galantine | `CGalantineArtefact` | `CArtefact` | params | `items/artefacts/GalantineArtifact.h` | 12 | 2 | 3 | 0 |
| art_black_drops | `CBlackDrops` | `CArtefact` | params | `items/artefacts/BlackDrops.h` | 13 | 2 | 3 | 0 |
| art_dummy | `CDummyArtefact` | `CArtefact` | params | `items/artefacts/DummyArtifact.h` | 13 | 2 | 3 | 0 |
| art_zuda | `CZudaArtefact` | `CArtefact` | params | `items/artefacts/ZudaArtifact.h` | 13 | 2 | 3 | 0 |
| art_thorn | `CThornArtefact` | `CArtefact` | params | `items/artefacts/ThornArtifact.h` | 13 | 2 | 3 | 0 |
| art_faded_ball | `CFadedBall` | `CArtefact` | params | `items/artefacts/FadedBall.h` | 13 | 2 | 3 | 0 |
| obj_medkit | `CMedkit` | `CEatableItemObject` | params | `items/consumables/medkit.h` | 13 | 1 | 2 | 0 |
| obj_bandage | `CMedkit` | `CEatableItemObject` | params | `items/consumables/medkit.h` | 13 | 1 | 2 | 0 |
| obj_antirad | `CAntirad` | `CEatableItemObject` | params | `items/consumables/antirad.h` | 13 | 1 | 2 | 0 |
| equ_stalker | `CStalkerOutfit` | `CCustomOutfit` | params | `items/outfit/StalkerOutfit.h` | 15 | 1 | 1 | 0 |
| art_electric_ball | `CElectricBall` | `CArtefact` | params | `items/artefacts/ElectricBall.h` | 20 | 3 | 4 | 0 |
| wpn_scope | `CScope` | `CInventoryItemObject` | params | `items/weapons/Scope.h` | 22 | 1 | 1 | 0 |
| wpn_svd | `CWeaponSVD` | `CWeaponCustomPistol` | params | `items/weapons/WeaponSVD.h` | 25 | 3 | 5 | 0 |
| equ_backpack | `CBackpack` | `CInventoryItemObject` | params | `items/outfit/ActorBackpack.h` | 49 | 4 | 4 | 2 |
| art_mercury_ball | `CMercuryBall` | `CArtefact` | params | `items/artefacts/MercuryBall.h` | 50 | 3 | 4 | 3 |
| nogravity_zone | `CNoGravityZone` | `CCustomZone` | params | `zones/NoGravityZone.h` | 64 | 4 | 4 | 0 |
| obj_bottle | `CBottleItem` | `CFoodItem` | params | `items/consumables/BottleItem.h` | 73 | 5 | 6 | 2 |
| art_gravi | `CGraviArtefact` | `CArtefact` | params | `items/artefacts/GraviArtifact.h` | 93 | 3 | 4 | 1 |
| artefact | `CGraviArtefact` | `CArtefact` | params | `items/artefacts/GraviArtifact.h` | 93 | 3 | 4 | 1 |
| zone_bfuzz | `CHairsZone` | `CVisualZone` | params | `zones/HairsZone.h` | 98 | 5 | 5 | 1 |
| zone_rusty_hair | `CHairsZone` | `CVisualZone` | params | `zones/HairsZone.h` | 98 | 5 | 5 | 1 |
| fracture | `CFracture` | `CBaseMonster` | params | `ai/monsters/fracture/fracture.h` | 100 | 4 | 6 | 0 |
| tushkano | `CTushkano` | `CBaseMonster, public CControlledEntity<CTushkano>` | params | `ai/monsters/tushkano/tushkano.h` | 105 | 4 | 6 | 0 |
| psy_dog_phantom | `CPsyDogPhantom` | `CAI_PseudoDog` | logic | `ai/monsters/pseudodog/psy_dog.h` | 0 | 0 | 19 | 0 |
| device_detector_advanced | `CAdvancedDetector` | `CCustomDetector` | logic | `items/devices/AdvancedDetector.h` | 0 | 0 | 7 | 0 |
| device_detector_scientific | `CScientificDetector` | `CEliteDetector` | logic | `items/devices/EliteDetector.h` | 0 | 0 | 7 | 0 |
| graph_point | `CSE_ALifeGraphPoint` | `CSE_Abstract` | logic | `entities/xrServer_Objects_ALife.h` | 0 | 0 | 9 | 0 |
| wpn_silencer | `CSilencer` | `CInventoryItemObject` | logic | `items/weapons/Silencer.h` | 18 | 7 | 8 | 0 |
| wpn_grenade_launcher | `CGrenadeLauncher` | `CInventoryItemObject` | logic | `items/weapons/GrenadeLauncher.h` | 26 | 7 | 9 | 1 |
| script_object | `CScriptObject` | `CGameObject, public CScriptEntity` | logic | `script/entities/script_object.h` | 46 | 8 | 10 | 0 |
| obj_document | `CInfoDocument` | `CInventoryItemObject` | logic | `items/misc/InfoDocument.h` | 55 | 8 | 8 | 0 |
| obj_bolt | `CBolt` | `CMissile, public IDamageSource` | logic | `items/weapons/Bolt.h` | 62 | 8 | 11 | 0 |
| torrid_zone | `CTorridZone` | `CMosquitoBald` | logic | `zones/TorridZone.h` | 68 | 8 | 10 | 0 |
| obj_explosive | `CExplosiveItem` | `CInventoryItemObject, public CDelayedActionFuse, public CExplosive` | logic | `items/explosives/ExplosiveItem.h` | 91 | 12 | 25 | 4 |
| game_cl_single | `game_cl_Single` | `game_cl_GameState` | logic | `game/game_cl_single.h` | 93 | 11 | 13 | 0 |
| obj_phskeleton | `CPhysicsSkeletonObject` | `CPhysicsShellHolder, public CPHSkeleton` | logic | `objects/physics/PhysicsSkeletonObject.h` | 94 | 12 | 16 | 0 |
| ameba_zone | `CAmebaZone` | `CVisualZone` | logic | `zones/AmebaZone.h` | 100 | 7 | 9 | 1 |
| wpn_bm16 | `CWeaponBM16` | `CWeaponShotgun` | logic | `items/weapons/weaponBM16.h` | 127 | 10 | 12 | 0 |
| zone_mosquito_bald | `CMosquitoBald` | `CCustomZone` | logic | `zones/MosquitoBald.h` | 138 | 6 | 7 | 0 |
| zone_acid_fog | `CMosquitoBald` | `CCustomZone` | logic | `zones/MosquitoBald.h` | 138 | 6 | 7 | 0 |
| zone_dead | `CMosquitoBald` | `CCustomZone` | logic | `zones/MosquitoBald.h` | 138 | 6 | 7 | 0 |
| wpn_grenade_rpg7 | `CExplosiveRocket` | `CCustomRocket, public CInventoryItem, public CExplosive` | logic | `items/weapons/ExplosiveRocket.h` | 140 | 24 | 52 | 0 |
| wpn_grenade_fake | `CExplosiveRocket` | `CCustomRocket, public CInventoryItem, public CExplosive` | logic | `items/weapons/ExplosiveRocket.h` | 140 | 24 | 52 | 0 |
| zone_radioactive | `CRadioactiveZone` | `CCustomZone` | logic | `zones/RadioactiveZone.h` | 146 | 8 | 9 | 0 |
| obj_attachable | `CInventoryItemObject` | `CInventoryItem, public CPhysicItem` | logic | `inventory/inventory_item_object.h` | 154 | 31 | 44 | 0 |
| cat | `CCat` | `CBaseMonster` | logic | `ai/monsters/cat/cat.h` | 161 | 8 | 10 | 0 |
| script_zone | `CScriptZone` | `CSpaceRestrictor, public Feel::Touch` | logic | `zones/script_zone.h` | 161 | 12 | 15 | 0 |
| zone_mincer | `CMincer` | `CBaseGraviZone, public CPHDestroyableNotificator` | logic | `zones/Mincer.h` | 165 | 15 | 18 | 5 |
| zone_galantine | `CMincer` | `CBaseGraviZone, public CPHDestroyableNotificator` | logic | `zones/Mincer.h` | 165 | 15 | 18 | 5 |
| obj_phys_destroyable | `CDestroyablePhysicsObject` | `CPhysicObject` | logic | `objects/physics/DestroyablePhysicsObject.h` | 169 | 11 | 17 | 0 |
| wpn_rg6 | `CWeaponRG6` | `CRocketLauncher, public CWeaponShotgun` | logic | `items/weapons/WeaponRG6.h` | 171 | 5 | 7 | 2 |
| device_detector_simple | `CSimpleDetector` | `CCustomDetector` | logic | `items/devices/SimpleDetector.h` | 171 | 4 | 5 | 2 |
| wpn_binocular | `CWeaponBinoculars` | `CWeaponCustomPistol` | logic | `items/weapons/WeaponBinoculars.h` | 172 | 18 | 21 | 1 |
| team_base_zone | `CTeamBaseZone` | `CGameObject, public Feel::Touch` | logic | `zones/team_base_zone.h` | 173 | 11 | 13 | 0 |
| chimera | `CChimera` | `CBaseMonster` | logic | `ai/monsters/chimera/chimera.h` | 176 | 9 | 12 | 7 |
| flesh | `CAI_Flesh` | `CBaseMonster, public CControlledEntity<CAI_Flesh>` | logic | `ai/monsters/flesh/flesh.h` | 177 | 6 | 9 | 0 |
| wpn_rpg7 | `CWeaponRPG7` | `CWeaponCustomPistol, public CRocketLauncher` | logic | `items/weapons/WeaponRPG7.h` | 180 | 16 | 19 | 2 |
| inventory_box | `CInventoryBox` | `CGameObject` | logic | `objects/InventoryBox.h` | 182 | 11 | 18 | 0 |
| boar | `CAI_Boar` | `CBaseMonster, public CControlledEntity<CAI_Boar>` | logic | `ai/monsters/boar/boar.h` | 200 | 8 | 12 | 0 |
| dog_black | `CAI_PseudoDog` | `CBaseMonster` | logic | `ai/monsters/pseudodog/pseudodog.h` | 207 | 10 | 14 | 3 |
| device_flare | `CFlare` | `CHudItemObject` | logic | `items/devices/flare.h` | 211 | 14 | 14 | 2 |
| device_pda | `CPda` | `CInventoryItemObject, public Feel::Touch` | logic | `items/pda/PDA.h` | 222 | 18 | 29 | 2 |
| level_changer | `CLevelChanger` | `CGameObject, public Feel::Touch` | logic | `zones/level_changer.h` | 223 | 12 | 19 | 0 |
| level_changer | `CLevelChanger` | `CGameObject, public Feel::Touch` | logic | `zones/level_changer.h` | 223 | 12 | 19 | 0 |
| projector | `CProjector` | `CScriptObject` | logic | `objects/searchlight.h` | 224 | 14 | 17 | 0 |
| zone_campfire | `CZoneCampfire` | `CMosquitoBald` | logic | `zones/ZoneCampfire.h` | 226 | 13 | 14 | 3 |
| art_needles | `CBlackGraviArtefact` | `CGraviArtefact, public Feel::Touch` | logic | `items/artefacts/BlackGraviArtifact.h` | 228 | 10 | 11 | 4 |
| art_gravi_black | `CBlackGraviArtefact` | `CGraviArtefact, public Feel::Touch` | logic | `items/artefacts/BlackGraviArtifact.h` | 228 | 10 | 11 | 4 |
| obj_holder_ent | `CHolderEntityObject` | `CPhysicsShellHolder, public CHolderCustom` | logic | `objects/base/HolderEntityObject.h` | 236 | 28 | 37 | 7 |
| zombie | `CZombie` | `CBaseMonster, public CControlledEntity<CZombie>` | logic | `ai/monsters/zombie/zombie.h` | 247 | 13 | 17 | 2 |
| wpn_ammo | `CWeaponAmmo` | `CInventoryItemObject` | logic | `items/weapons/WeaponAmmo.h` | 257 | 14 | 15 | 35 |
| wpn_ammo_vog25 | `CWeaponAmmo` | `CInventoryItemObject` | logic | `items/weapons/WeaponAmmo.h` | 257 | 14 | 15 | 35 |
| wpn_ammo_og7b | `CWeaponAmmo` | `CInventoryItemObject` | logic | `items/weapons/WeaponAmmo.h` | 257 | 14 | 15 | 35 |
| wpn_ammo_m209 | `CWeaponAmmo` | `CInventoryItemObject` | logic | `items/weapons/WeaponAmmo.h` | 257 | 14 | 15 | 35 |
| device_detector_elite | `CEliteDetector` | `CCustomDetector` | logic | `items/devices/EliteDetector.h` | 270 | 6 | 8 | 2 |
| art_bast_artefact | `CBastArtefact` | `CArtefact, public Feel::Touch` | logic | `items/artefacts/BastArtifact.h` | 275 | 14 | 16 | 6 |
| wpn_shotgun | `CWeaponShotgun` | `CWeaponCustomPistol` | logic | `items/weapons/WeaponShotgun.h` | 276 | 19 | 22 | 1 |
| obj_breakable | `CBreakableObject` | `CPhysicsShellHolder, public ICollisionDamageReceiver` | logic | `objects/physics/BreakableObject.h` | 318 | 23 | 28 | 4 |
| snork | `CSnork` | `CBaseMonster` | logic | `ai/monsters/snork/snork.h` | 328 | 14 | 19 | 0 |
| pseudo_gigant | `CPseudoGigant` | `CBaseMonster, public CControlledEntity<CPseudoGigant>` | logic | `ai/monsters/pseudogigant/pseudo_gigant.h` | 331 | 10 | 13 | 26 |
| space_restrictor | `CSpaceRestrictor` | `CGameObject` | logic | `zones/space_restrictor.h` | 337 | 11 | 18 | 0 |
| psy_dog | `CPsyDog` | `CAI_PseudoDog` | logic | `ai/monsters/pseudodog/psy_dog.h` | 350 | 14 | 19 | 4 |
| obj_climable | `CClimableObject` | `CPhysicsShellHolder` | logic | `objects/physics/ClimableObject.h` | 370 | 31 | 38 | 0 |
| helmet | `CHelmet` | `CInventoryItemObject` | logic | `items/outfit/ActorHelmet.h` | 377 | 16 | 18 | 20 |
| online_offline_group | `CSE_ALifeOnlineOfflineGroup` | `CSE_ALifeDynamicObject` | logic | `entities/xrServer_Objects_ALife_Monsters.h` | 382 | 26 | 46 | 0 |
| trader | `CAI_Trader` | `CEntityAlive, public CInventoryOwner, public CScriptEntity, public CAI_PhraseDialogManager` | logic | `ai/trader/ai_trader.h` | 391 | 36 | 75 | 2 |
| phantom | `CPhantom` | `CEntity` | logic | `ai/phantom/phantom.h` | 424 | 21 | 30 | 12 |
| hanging_lamp | `CHangingLamp` | `CPhysicsShellHolder, public CPHSkeleton` | logic | `objects/HangingLamp.h` | 424 | 24 | 30 | 0 |
| dog_red | `CAI_Dog` | `CBaseMonster, public CControlledEntity<CAI_Dog>` | logic | `ai/monsters/dog/dog.h` | 437 | 22 | 25 | 0 |
| game_ui_single | `CUIGameSP` | `CUIGameCustom` | logic | `ui/game/UIGameSP.h` | 494 | 18 | 20 | 0 |
| crow | `CAI_Crow` | `CEntity` | logic | `ai/crow/ai_crow.h` | 524 | 26 | 42 | 6 |
| poltergeist | `CPoltergeist` | `CBaseMonster, public CTelekinesis, public CEnergyHolder` | logic | `ai/monsters/poltergeist/poltergeist.h` | 543 | 33 | 50 | 19 |
| burer | `CBurer` | `CBaseMonster, public CTelekinesis` | logic | `ai/monsters/burer/burer.h` | 573 | 24 | 34 | 37 |
| wpn_stat_mgun | `CWeaponStatMgun` | `CPhysicsShellHolder, public CHolderCustom, public CShootingObject` | logic | `items/weapons/WeaponStatMgun.h` | 581 | 37 | 48 | 3 |
| device_torch | `CTorch` | `CInventoryItemObject` | logic | `items/devices/Torch.h` | 617 | 20 | 27 | 3 |
| game_sv_single | `game_sv_Single` | `game_sv_GameState` | compute | `game/game_sv_single.h` | 802 | 32 | 43 | 2 |
| controller | `CController` | `CBaseMonster, public CControlledActor` | compute | `ai/monsters/controller/controller.h` | 820 | 39 | 52 | 29 |
| bloodsucker | `CAI_Bloodsucker` | `CBaseMonster, public CControlledActor` | compute | `ai/monsters/bloodsucker/bloodsucker.h` | 858 | 57 | 72 | 29 |
| wpn_knife | `CWeaponKnife` | `CWeapon` | compute | `items/weapons/WeaponKnife.h` | 1023 | 30 | 39 | 9 |
| wpn_wmaggl | `CWeaponMagazinedWGrenade` | `CWeaponMagazined, public CRocketLauncher` | compute | `items/weapons/WeaponMagazinedWGrenade.h` | 1029 | 46 | 50 | 9 |
| obj_physic | `CPhysicObject` | `CPhysicsShellHolder, public CPHSkeleton` | compute | `objects/physics/PhysicObject.h` | 1152 | 47 | 51 | 1 |
| wpn_wmagaz | `CWeaponMagazined` | `CWeapon` | compute | `items/weapons/WeaponMagazined.h` | 1553 | 63 | 75 | 26 |
| zone | `CCustomZone` | `CSpaceRestrictor, public Feel::Touch` | compute | `zones/CustomZone.h` | 1675 | 71 | 83 | 61 |
| helicopter | `CHelicopter` | `CEntity` | compute | `vehicles/heli/helicopter.h` | 1876 | 63 | 0 | 43 |
| rat | `CAI_Rat` | `CCustomMonster, public CEatableItem` | compute | `ai/monsters/rats/ai_rat.h` | 2954 | 122 | 169 | 36 |
| car | `CCar` | `CEntity` | compute | `vehicles/car/Car.h` | 4703 | 164 | 303 | 13 |
| stalker | `CAI_Stalker` | `CCustomMonster, public CObjectHandler, public CAI_PhraseDialogManager, public CStepManager` | compute | `ai/stalker/ai_stalker.h` | 6649 | 170 | 320 | 73 |
| actor | `CActor` | `CEntityAlive` | compute | `actor/Actor.h` | 9790 | 210 | 282 | 50 |

## 3. Швы: файлы-механизмы, знающие домен (X), по числу обращений

| Файл | План | Строк | smart_cast к домену | include домена | Actor() | Чаще всего |
|---|---|---|---|---|---|---|
| `script/game_object/script_game_object3.cpp` | M | 1643 | 62 | 4 | 3 | CAI_Stalker×52, CCustomZone×4, CWeaponAmmo×3, CSpaceRestrictor×2 |
| `script/game_object/script_game_object_inventory_owner.cpp` | M | 2276 | 42 | 8 | 22 | CAI_Stalker×25, CUIGameSP×4, CTorch×4, CBackpack×4 |
| `entities/object_factory_register.cpp` | X | 397 | 0 | 108 | 0 |  |
| `script/game_object/script_game_object_smart_covers.cpp` | M | 509 | 35 | 1 | 0 | CAI_Stalker×35 |
| `script/game_object/script_game_object2.cpp` | M | 631 | 20 | 4 | 6 | CAI_Stalker×18, CScriptZone×1, CCar×1 |
| `ui/UIActorMenuInventory.cpp` | X | 1608 | 17 | 9 | 0 | CWeaponMagazined×4, CBottleItem×2, CMedkit×2, CAntirad×2 |
| `script/game_object/script_game_object_use2.cpp` | M | 394 | 17 | 4 | 0 | CAI_Bloodsucker×11, CBurer×2, CPoltergeist×2, CZombie×2 |
| `ui/UIActorMenu.cpp` | X | 1260 | 14 | 9 | 0 | CWeaponAmmo×4, CWeaponMagazinedWGrenade×2, CScope×2, CSilencer×2 |
| `script/game_object/script_game_object4.cpp` | M | 432 | 12 | 12 | 0 | CAI_Stalker×5, CInventoryBox×5, CZoneCampfire×1, CPhysicObject×1 |
| `level/Level.cpp` | M | 1537 | 9 | 6 | 2 | CAI_Stalker×4, CPhysicObject×1, CSpaceRestrictor×1, CClimableObject×1 |
| `items/weapons/WeaponScript.cpp` | X | 326 | 0 | 30 | 0 |  |
| `ai/memory/enemy_manager.cpp` | M | 449 | 9 | 1 | 2 | CAI_Stalker×9 |
| `actor/ActorInput.cpp` | X | 1018 | 7 | 5 | 0 | CTorch×3, CCar×2, CUIGameSP×2 |
| `script/game_object/script_game_object.cpp` | M | 796 | 6 | 6 | 5 | CHelicopter×1, CHangingLamp×1, CWeaponMagazined×1, CSpaceRestrictor×1 |
| `items/weapons/Weapon.cpp` | X | 2072 | 7 | 2 | 7 | CTorch×2, CWeaponAmmo×2, CSE_ALifeItemWeapon×1, CWeaponKnife×1 |
| `trade/trade.cpp` | D | 189 | 7 | 2 | 3 | CAI_Trader×5, CAI_Stalker×2 |
| `console/console_commands.cpp` | M | 2968 | 6 | 4 | 14 | game_sv_Single×3, CUIGameSP×2, game_cl_Single×1 |
| `debug/ai/LevelGraphDebugRender.cpp` | M | 884 | 6 | 4 | 0 | CSE_ALifeHumanStalker×2, CSE_ALifeCreatureActor×1, CSE_ALifeTrader×1, CSE_ALifeSmartZone×1 |
| `script/game_object/script_game_object_script3.cpp` | M | 604 | 5 | 7 | 0 | CLevelChanger×5 |
| `actor/actor_communication.cpp` | X | 371 | 6 | 3 | 1 | CUIGameSP×4, CAI_Trader×2 |
| `inventory/InventoryOwner.cpp` | M | 669 | 6 | 3 | 3 | CUIGameSP×2, CSE_ALifeItemPDA×1, CBackpack×1, CBolt×1 |
| `xrGame.cpp` | M | 3870 | 6 | 2 | 3 | CAI_Stalker×6 |
| `ai/monsters/controller/controller_psy_hit.cpp` | X | 376 | 6 | 1 | 29 | CController×6 |
| `actor/Actor.cpp` | X | 2498 | 4 | 5 | 0 | CHelmet×2, CInventoryBox×1, CTorch×1 |
| `ui/UITalkWnd.cpp` | X | 624 | 5 | 2 | 6 | CUIGameSP×5 |
| `script/game_object/script_game_object_trader.cpp` | M | 64 | 5 | 1 | 0 | CAI_Trader×5 |
| `ui/UIHudStatesWnd.cpp` | X | 980 | 4 | 4 | 4 | CHelmet×2, CWeaponMagazinedWGrenade×1, CWeaponMagazined×1 |
| `ai/object_handler/object_actions.cpp` | M | 894 | 4 | 3 | 0 | CWeaponAmmo×2, CWeaponMagazined×2 |
| `ai/stalker/ai_stalker_fire.cpp` | X | 1329 | 4 | 3 | 0 | CAI_Stalker×2, CCustomZone×1, CRadioactiveZone×1 |
| `vehicles/heli/Helicopter2.cpp` | D | 439 | 4 | 3 | 1 | CHelicopter×2, CAI_Stalker×1, CCustomZone×1 |
| `actor/ActorVehicle.cpp` | X | 162 | 4 | 1 | 0 | CCar×4 |
| `ai/memory/memory_manager.cpp` | M | 379 | 4 | 1 | 0 | CAI_Stalker×4 |
| `effects/world_fire.cpp` | M | 1231 | 4 | 1 | 0 | CZoneCampfire×4 |
| `gameplay/relations/relation_registry_actions.cpp` | D | 362 | 4 | 1 | 1 | CAI_Stalker×4 |
| `ai/stalker/ai_stalker_script_entity.cpp` | X | 341 | 3 | 3 | 0 | CTorch×2, CWeaponMagazined×1 |
| `alife/alife_simulator_script.cpp` | X | 616 | 4 | 0 | 0 | CSE_ALifeItemAmmo×2, CSE_ALifeItemWeaponMagazined×2 |
| `items/artefacts/artefact_script.cpp` | D | 55 | 0 | 12 | 0 |  |
| `objects/base/entity.cpp` | M | 438 | 4 | 0 | 4 | CSE_ALifeCar×1, CSE_ALifeTrader×1, CSE_ALifeHelicopter×1, CSE_ALifeMonsterBase×1 |
| `actor/Actor_Network.cpp` | X | 2144 | 3 | 2 | 2 | CSE_ALifeCreatureActor×1, CWeaponKnife×1, CWeaponMagazined×1 |
| `actor/Actor_Feel.cpp` | X | 374 | 2 | 4 | 0 | CCustomZone×1, CExplosiveRocket×1 |
| `actor/Actor_Weapon.cpp` | X | 346 | 3 | 1 | 0 | CWeaponMagazined×2, CWeaponAmmo×1 |
| `ai/agent_manager/agent_enemy_manager.cpp` | M | 706 | 3 | 1 | 0 | CAI_Stalker×3 |
| `ai/stalker/stalker_anomaly_actions.cpp` | X | 166 | 2 | 4 | 0 | CCustomZone×1, CRadioactiveZone×1 |
| `items/weapons/ballistics/Level_bullet_manager_firetrace.cpp` | X | 547 | 3 | 1 | 2 | CAI_Stalker×3 |
| `objects/base/GameObject.cpp` | M | 1539 | 2 | 4 | 0 | CSE_Temporary×1, CSE_ALifeItemWeapon×1 |
| `ui/UIGameTutorialSimpleItem.cpp` | X | 395 | 3 | 1 | 0 | CUIGameSP×3 |
| `ui/UIItemInfo.cpp` | X | 438 | 3 | 1 | 0 | CHelmet×2, CWeaponAmmo×1 |
| `StdAfx.h` | M | 234 | 0 | 9 | 0 |  |
| `ai/eval/ef_primary.cpp` | M | 619 | 3 | 0 | 0 | CSE_ALifeItemWeapon×3 |
| `ai/monsters/common/CustomMonster.cpp` | X | 1518 | 2 | 3 | 1 | CCustomZone×2 |
| `ai/object_handler/object_handler.cpp` | M | 361 | 2 | 3 | 0 | CWeaponAmmo×1, CTorch×1 |
| `alife/alife_simulator_base.cpp` | X | 382 | 3 | 0 | 0 | CSE_ALifeItemWeapon×1, CSE_ALifeCreatureActor×1, CSE_ALifeAnomalousZone×1 |
| `alife/alife_update_manager.cpp` | X | 822 | 3 | 0 | 0 | CSE_ALifeSpaceRestrictor×2, CSE_ALifeCreatureActor×1 |
| `physics/character/death_anims_predicates.cpp` | M | 337 | 2 | 3 | 0 | CWeaponShotgun×1, CWeaponMagazined×1 |
| `ui/UIMainIngameWnd.cpp` | X | 1089 | 1 | 6 | 7 | CHelmet×1 |
| `ui/rml_game.cpp` | X | 2243 | 2 | 3 | 0 | CWeaponAmmo×1, CHelmet×1 |
| `actor/Actor_Movement.cpp` | X | 1066 | 2 | 2 | 1 | CWeaponMagazined×2 |
| `ai/stalker/ai_stalker_misc.cpp` | X | 226 | 2 | 2 | 0 | CBolt×1, CAI_Stalker×1 |
| `items/outfit/CustomOutfit.cpp` | D | 475 | 2 | 2 | 2 | CTorch×2 |
| `level/level_script.cpp` | M | 1356 | 2 | 2 | 19 | game_cl_Single×1, game_sv_Single×1 |
| `physics/character/CharacterPhysicsSupport.cpp` | M | 2133 | 2 | 2 | 1 | CPoltergeist×1, CAI_Stalker×1 |
| `script/game_object/script_game_object_use.cpp` | M | 219 | 2 | 2 | 0 | CProjector×1, CAI_Stalker×1 |
| `trade/trade2.cpp` | D | 296 | 2 | 2 | 2 | CAI_Trader×2 |
| `ui/UIInventoryUpgradeWnd.cpp` | X | 416 | 2 | 2 | 0 | CWeaponRPG7×1, CHelmet×1 |
| `actor/ActorMountedWeapon.cpp` | X | 66 | 2 | 1 | 0 | CCar×2 |
| `ai/agent_manager/agent_member_manager.cpp` | M | 274 | 2 | 1 | 0 | CAI_Stalker×2 |
| `ai/ai_monsters_misc.cpp` | M | 232 | 2 | 1 | 0 | CAI_Stalker×2 |
| `ai/monsters/monster_enemy_memory.cpp` | X | 261 | 2 | 1 | 0 | CAI_Dog×2 |
| `ai/monsters/rats/ai_rat_templates.cpp` | X | 594 | 2 | 1 | 0 | CAI_Rat×2 |
| `inventory/upgrades/inventory_item_upgrade.cpp` | M | 293 | 2 | 1 | 0 | CWeaponMagazined×1, CWeaponMagazinedWGrenade×1 |
| `level/GamePersistent.cpp` | M | 890 | 2 | 1 | 18 | CSE_ALifeCreatureActor×1, game_sv_Single×1 |
| `ai/object_handler/object_property_evaluators.cpp` | M | 211 | 1 | 3 | 0 | CWeaponMagazined×1 |
| `ai/stalker/ai_stalker_alife.cpp` | X | 433 | 1 | 3 | 0 | CPda×1 |
| `alife/alife_group_registry.cpp` | X | 49 | 2 | 0 | 0 | CSE_ALifeOnlineOfflineGroup×2 |
| `alife/alife_smart_terrain_registry.cpp` | X | 34 | 2 | 0 | 0 | CSE_ALifeSmartZone×2 |
| `alife/objects/alife_object.cpp` | X | 239 | 2 | 0 | 0 | CSE_ALifeItemWeapon×2 |
| `server/xrServer_perform_sls_default.cpp` | M | 82 | 2 | 0 | 0 | CSE_ALifeCreatureActor×2 |
| `actor/Actor_Events.cpp` | X | 411 | 0 | 5 | 1 |  |
| `ai/object_handler/object_handler_planner.cpp` | M | 622 | 1 | 2 | 0 | CWeaponMagazined×1 |
| `ai/stalker/ai_stalker_debug.cpp` | X | 1807 | 1 | 2 | 6 | CWeaponMagazined×1 |
| `ai/stalker/stalker_animation_head.cpp` | X | 50 | 1 | 2 | 0 | CUIGameSP×1 |
| `ai/stalker/stalker_combat_actions.cpp` | X | 1433 | 1 | 2 | 0 | CWeaponMagazined×1 |
| `ai/stalker/stalker_combat_planner.cpp` | X | 563 | 1 | 2 | 0 | CWeaponMagazined×1 |
| `ai/stalker/stalker_death_actions.cpp` | X | 132 | 1 | 2 | 0 | CWeaponMagazined×1 |
| `ai/stalker/stalker_kill_wounded_actions.cpp` | X | 374 | 1 | 2 | 0 | CWeaponMagazined×1 |
| `gameplay/map/map_location.cpp` | D | 956 | 1 | 2 | 8 | CHelmet×1 |
| `items/devices/torch_script.cpp` | D | 29 | 0 | 5 | 0 |  |
| `ui/UIActorMenuTrade.cpp` | X | 572 | 1 | 2 | 1 | CUIGameSP×1 |
| `vehicles/heli/HelicopterWeapon.cpp` | D | 350 | 1 | 2 | 0 | CExplosiveRocket×1 |
| `actor/ActorAnimation.cpp` | X | 751 | 1 | 1 | 0 | CCar×1 |
| `ai/hierarchy/group_hierarchy_holder.cpp` | M | 190 | 1 | 1 | 0 | CAI_Stalker×1 |
| `ai/memory/item_manager.cpp` | M | 136 | 1 | 1 | 0 | CAI_Stalker×1 |
| `ai/monsters/anomaly_detector.cpp` | X | 92 | 1 | 1 | 0 | CCustomZone×1 |
| `ai/monsters/controller/controller_animation.cpp` | X | 395 | 1 | 1 | 0 | CController×1 |
| `ai/monsters/controller/controller_direction.cpp` | X | 125 | 1 | 1 | 0 | CController×1 |
| `ai/monsters/pseudodog/psy_dog_aura.cpp` | X | 135 | 1 | 1 | 2 | CPsyDogPhantom×1 |
| `ai/monsters/pseudodog/psy_dog_state_manager.cpp` | X | 38 | 1 | 1 | 1 | CPsyDog×1 |
| `ai/monsters/rats/ai_rat_behaviour.cpp` | X | 53 | 1 | 1 | 0 | CAI_Rat×1 |
| `ai/monsters/states/monster_state_smart_terrain_task_inline.h` | X | 184 | 1 | 1 | 0 | CSE_ALifePsyDogPhantom×1 |
| `ai/restrictions/space_restriction_composition.cpp` | M | 211 | 1 | 1 | 0 | CSpaceRestrictor×1 |
| `ai/stalker/cover_evaluators.cpp` | X | 375 | 1 | 1 | 0 | CAI_Stalker×1 |
| `ai/stalker/stalker_danger_property_evaluators.cpp` | X | 347 | 1 | 1 | 0 | CAI_Stalker×1 |
| `ai/stalker/stalker_property_evaluators.cpp` | X | 589 | 1 | 1 | 4 | CAI_Stalker×1 |
| `gameplay/dialogs/AI_PhraseDialogManager.cpp` | D | 92 | 1 | 1 | 0 | CUIGameSP×1 |
| `items/hud/player_hud.cpp` | M | 1116 | 1 | 1 | 1 | CWeaponMagazinedWGrenade×1 |
| `mp/client/talk.cpp` | D | 61 | 1 | 1 | 0 | CUIGameSP×1 |
| `mp/diag/census.cpp` | D | 246 | 1 | 1 | 2 | CPda×1 |
| `mp/server/use.cpp` | D | 39 | 1 | 1 | 0 | CPhysicObject×1 |
| `mp/server/vehicle.cpp` | D | 57 | 1 | 1 | 0 | CCar×1 |
| `physics/character/character_shell_control.cpp` | M | 185 | 1 | 1 | 0 | CCustomZone×1 |
| `server/xrServer_CL_connect.cpp` | M | 272 | 1 | 1 | 0 | game_sv_Single×1 |
| `server/xrServer_process_event.cpp` | M | 412 | 1 | 1 | 0 | CSE_ALifeInventoryBox×1 |
| `server/xrServer_process_event_destroy.cpp` | M | 132 | 1 | 1 | 0 | game_sv_Single×1 |
| `ui/HUDTarget.cpp` | X | 384 | 1 | 1 | 0 | CPoltergeist×1 |
| `ui/UIActorMenuUpgrade.cpp` | X | 175 | 1 | 1 | 0 | CUIGameSP×1 |
| `ui/UIActorStateInfo.cpp` | X | 461 | 1 | 1 | 1 | CHelmet×1 |
| `ui/hud/HUDManager.cpp` | X | 312 | 1 | 1 | 3 | CCar×1 |
| `vehicles/heli/Helicopter.cpp` | D | 503 | 1 | 1 | 0 | CSE_ALifeHelicopter×1 |
| `zones/ZoneVisual.cpp` | D | 61 | 1 | 1 | 0 | CSE_ALifeZoneVisual×1 |
| `alife/alife_graph_registry.cpp` | X | 274 | 1 | 0 | 0 | CSE_ALifeCreatureActor×1 |

Всего X-файлов: 341; показаны первые 120.

## 4. Механизмы (M) в каталогах, размеченных планом как домен/смешанные

Кандидаты на перенос в `xrGameplay` на шаге G1 без разреза (ничего доменного не знают):

| Файл | План | Строк | Чтений ltx |
|---|---|---|---|
| `ui/UIDragDropListEx.cpp` | X | 1203 | 4 |
| `items/weapons/ballistics/Level_Bullet_Manager.cpp` | X | 1002 | 13 |
| `alife/alife_communication_manager.cpp` | X | 965 | 0 |
| `ai/monsters/basemonster/base_monster_debug.cpp` | X | 927 | 0 |
| `items/weapons/Missile.cpp` | X | 872 | 11 |
| `actor/Actor.h` | X | 863 | 0 |
| `ui/UIMapWnd.cpp` | X | 853 | 0 |
| `items/explosives/Explosive.cpp` | D | 843 | 0 |
| `entities/PropertiesListTypes.h` | X | 838 | 0 |
| `ui/UIDialogHolder.cpp` | X | 774 | 0 |
| `ai/monsters/control_animation_base.cpp` | X | 747 | 3 |
| `ai/monsters/control_jump.cpp` | X | 738 | 11 |
| `objects/physics/PhysicsShellHolder.cpp` | D | 734 | 0 |
| `ui/MainMenu.cpp` | X | 723 | 0 |
| `ai/monsters/control_manager_custom.cpp` | X | 714 | 0 |
| `gameplay/tasks/GameTask.cpp` | D | 711 | 0 |
| `ui/UIMap.cpp` | X | 705 | 0 |
| `items/weapons/CustomRocket.cpp` | X | 679 | 14 |
| `alife/objects/alife_human_object_handler_save.h` | X | 651 | 0 |
| `ai/monsters/states/monster_state_attack_on_run_inline.h` | X | 643 | 0 |
| `ui/UIActorMenuInitialize.cpp` | X | 641 | 0 |
| `ui/UICellCustomItems.cpp` | X | 632 | 12 |
| `ai/monsters/basemonster/base_monster.h` | X | 629 | 0 |
| `items/artefacts/Artefact.cpp` | D | 614 | 18 |
| `ui/UITalkDialogWnd.cpp` | X | 608 | 0 |
| `entities/script_properties_list_helper.cpp` | X | 584 | 0 |
| `entities/smart_cast_impl1.h` | X | 583 | 0 |
| `mp/protocol/codec.h` | D | 583 | 0 |
| `entities/object_factory_spawner.cpp` | X | 580 | 6 |
| `ui/UIMMShniaga.cpp` | X | 573 | 0 |
| `ui/UIGameTutorial.cpp` | X | 548 | 0 |
| `ai/monsters/ai_monster_defs.h` | X | 538 | 5 |
| `ai/monsters/monster_home.cpp` | X | 531 | 0 |
| `ai/monsters/group_states/group_state_attack_inline.h` | X | 527 | 0 |
| `ui/game/UIGameCustom.cpp` | X | 524 | 0 |
| `alife/alife_combat_manager.cpp` | X | 514 | 0 |
| `ui/UIRankingWnd.cpp` | X | 514 | 13 |
| `ui/UITaskWnd.cpp` | X | 508 | 0 |
| `ai/monsters/chimera/chimera_attack_state_inline.h` | X | 507 | 0 |
| `game/game_cl_base.cpp` | D | 503 | 0 |
| `entities/xrServer_script_macroses.h` | X | 500 | 0 |
| `ai/monsters/burer/burer_state_attack_tele_inline.h` | X | 494 | 0 |
| `ui/UIInvUpgrade.cpp` | X | 486 | 0 |
| `entities/xrServer_Objects_Alife_Smartcovers.cpp` | X | 473 | 3 |
| `ai/monsters/control_manager.cpp` | X | 455 | 0 |
| `items/explosives/wallmark_manager.cpp` | D | 447 | 4 |
| `entities/object_factory_spawner.h` | X | 446 | 0 |
| `ui/UIActorMenu.h` | X | 443 | 0 |
| `ui/UISecondTaskWnd.cpp` | X | 421 | 0 |
| `mp/protocol/pda.h` | D | 414 | 0 |
| `ui/UILogsWnd.cpp` | X | 409 | 0 |
| `objects/physics/PHDestroyable.cpp` | D | 390 | 4 |
| `mp/protocol/messages.h` | D | 389 | 0 |
| `alife/objects/alife_online_offline_group.cpp` | X | 382 | 0 |
| `items/weapons/Grenade.cpp` | X | 379 | 3 |
| `ui/UIActorInfo.cpp` | X | 379 | 0 |
| `ai/monsters/basemonster/base_monster_feel.cpp` | X | 376 | 1 |
| `ai/monsters/control_animation.cpp` | X | 375 | 0 |
| `mp/server/pda.cpp` | D | 365 | 3 |
| `ui/map_spot.cpp` | X | 351 | 0 |
| `ai/monsters/group_states/group_state_eat_inline.h` | X | 350 | 0 |
| `items/devices/CustomDetector.cpp` | D | 350 | 1 |
| `ai/monsters/control_animation_base_update.cpp` | X | 349 | 0 |
| `entities/script_properties_list_helper_script.cpp` | X | 344 | 0 |
| `ai/monsters/common/CustomMonster.h` | X | 341 | 0 |
| `ai/monsters/common/TeleWhirlwind.cpp` | X | 340 | 0 |
| `entities/smart_cast.h` | X | 339 | 0 |
| `ai/monsters/anti_aim_ability.cpp` | X | 338 | 9 |
| `ai/stalker/stalker_combat_actions.h` | X | 336 | 0 |
| `ai/monsters/ai_monster_squad.cpp` | X | 335 | 0 |
| `gameplay/dialogs/PhraseDialog.cpp` | D | 335 | 1 |
| `ai/monsters/ai_monster_squad_attack.cpp` | X | 333 | 0 |
| `mp/client/pda.cpp` | D | 333 | 0 |
| `ai/monsters/bloodsucker/bloodsucker_attack_state_inline.h` | X | 330 | 0 |
| `entities/xrMessages.h` | X | 329 | 0 |
| `ai/monsters/control_path_builder.cpp` | X | 326 | 0 |
| `ai/monsters/steering/steering_behaviour.h` | X | 324 | 0 |
| `ai/monsters/telekinetic_object.cpp` | X | 322 | 0 |
| `gameplay/map/map_manager.cpp` | D | 320 | 0 |
| `alife/objects/alife_monster_abstract.cpp` | X | 317 | 0 |
| `alife/alife_storage_manager.cpp` | X | 312 | 0 |
| `ai/monsters/monster_enemy_manager.cpp` | X | 311 | 0 |
| `ui/ui_af_params.cpp` | X | 310 | 5 |
| `ai/monsters/steering/steering_behaviour.cpp` | X | 307 | 0 |
| `items/weapons/WeaponUpgrade.cpp` | X | 305 | 11 |
| `ui/UIMapWndActions.cpp` | X | 303 | 0 |
| `ui/UIHelper.cpp` | X | 302 | 0 |
| `ui/UIEditKeyBind.cpp` | X | 298 | 0 |
| `ai/monsters/states/monster_state_eat_inline.h` | X | 290 | 0 |
| `actor/player_db_actor.cpp` | X | 289 | 0 |
| `alife/objects/alife_dynamic_object.cpp` | X | 288 | 0 |
| `ui/UIMotionIcon.cpp` | X | 280 | 0 |
| `game/game_base.cpp` | D | 279 | 0 |
| `alife/objects/alife_monster_detail_path_manager.cpp` | X | 278 | 0 |
| `game/game_sv_base.h` | D | 275 | 0 |
| `zones/GraviZone.cpp` | D | 272 | 11 |
| `ui/UIDragDropListEx.h` | X | 270 | 0 |
| `ai/monsters/control_rotation_jump.cpp` | X | 266 | 0 |
| `mp/server/talk.cpp` | D | 266 | 0 |
| `ai/stalker/stalker_movement_params.cpp` | X | 260 | 0 |

Всего таких: 146 (≥200 строк); показаны первые 100.

## 5. Файлы по разметке (полный список)

| Файл | План | Вердикт | Строк | cast | inc | Actor | ltx |
|---|---|---|---|---|---|---|---|
| `StdAfx.cpp` | M | M | 3 | 0 | 0 | 0 | 0 |
| `StdAfx.h` | M | X | 234 | 0 | 9 | 0 | 0 |
| `actor/Actor.cpp` | X | X | 2498 | 4 | 5 | 0 | 45 |
| `actor/Actor.h` | X | M | 863 | 0 | 0 | 1 | 0 |
| `actor/ActorAnimation.cpp` | X | X | 751 | 1 | 1 | 0 | 0 |
| `actor/ActorAnimation.h` | X | M | 48 | 0 | 0 | 0 | 0 |
| `actor/ActorCameras.cpp` | X | X | 555 | 0 | 1 | 0 | 0 |
| `actor/ActorCondition.cpp` | X | X | 929 | 0 | 1 | 4 | 37 |
| `actor/ActorCondition.h` | X | M | 197 | 0 | 0 | 0 | 0 |
| `actor/ActorCondition_script.cpp` | X | M | 105 | 0 | 0 | 0 | 0 |
| `actor/ActorFollowers.cpp` | X | M | 93 | 0 | 0 | 0 | 0 |
| `actor/ActorFollowers.h` | X | M | 23 | 0 | 0 | 0 | 0 |
| `actor/ActorInput.cpp` | X | X | 1018 | 7 | 5 | 0 | 1 |
| `actor/ActorMountedWeapon.cpp` | X | X | 66 | 2 | 1 | 0 | 0 |
| `actor/ActorVehicle.cpp` | X | X | 162 | 4 | 1 | 0 | 0 |
| `actor/Actor_Events.cpp` | X | X | 411 | 0 | 5 | 1 | 0 |
| `actor/Actor_Feel.cpp` | X | X | 374 | 2 | 4 | 0 | 0 |
| `actor/Actor_Flags.h` | X | M | 43 | 0 | 0 | 0 | 0 |
| `actor/Actor_Movement.cpp` | X | X | 1066 | 2 | 2 | 1 | 7 |
| `actor/Actor_Network.cpp` | X | X | 2144 | 3 | 2 | 2 | 3 |
| `actor/Actor_Sleep.cpp` | X | M | 2 | 0 | 0 | 0 | 0 |
| `actor/Actor_Weapon.cpp` | X | X | 346 | 3 | 1 | 0 | 0 |
| `actor/actor_anim_defs.h` | X | M | 108 | 0 | 0 | 0 | 0 |
| `actor/actor_communication.cpp` | X | X | 371 | 6 | 3 | 1 | 0 |
| `actor/actor_defs.h` | X | M | 140 | 0 | 0 | 0 | 0 |
| `actor/actor_input_handler.cpp` | X | M | 33 | 0 | 0 | 2 | 0 |
| `actor/actor_input_handler.h` | X | M | 19 | 0 | 0 | 0 | 0 |
| `actor/actor_memory.cpp` | X | M | 35 | 0 | 0 | 0 | 0 |
| `actor/actor_memory.h` | X | M | 29 | 0 | 0 | 0 | 0 |
| `actor/actor_script.cpp` | X | X | 28 | 0 | 1 | 0 | 0 |
| `actor/fire_disp_controller.cpp` | X | M | 57 | 0 | 0 | 1 | 0 |
| `actor/fire_disp_controller.h` | X | M | 21 | 0 | 0 | 0 | 0 |
| `actor/player_db_actor.cpp` | X | M | 289 | 0 | 0 | 0 | 0 |
| `actor/player_db_actor.h` | X | M | 38 | 0 | 0 | 0 | 0 |
| `actor/player_msg.cpp` | X | M | 31 | 0 | 0 | 0 | 0 |
| `actor/player_msg.h` | X | M | 56 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/agent_corpse_manager.cpp` | M | X | 106 | 0 | 1 | 0 | 0 |
| `ai/agent_manager/agent_corpse_manager.h` | M | M | 40 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/agent_corpse_manager_inline.h` | M | M | 31 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/agent_enemy_manager.cpp` | M | X | 706 | 3 | 1 | 0 | 0 |
| `ai/agent_manager/agent_enemy_manager.h` | M | M | 67 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/agent_enemy_manager_inline.h` | M | M | 26 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/agent_explosive_manager.cpp` | M | X | 131 | 0 | 1 | 0 | 0 |
| `ai/agent_manager/agent_explosive_manager.h` | M | M | 42 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/agent_explosive_manager_inline.h` | M | M | 24 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/agent_location_manager.cpp` | M | X | 208 | 0 | 1 | 0 | 0 |
| `ai/agent_manager/agent_location_manager.h` | M | M | 48 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/agent_location_manager_inline.h` | M | M | 45 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/agent_manager.cpp` | M | M | 126 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/agent_manager.h` | M | M | 81 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/agent_manager_actions.cpp` | M | X | 100 | 0 | 1 | 0 | 0 |
| `ai/agent_manager/agent_manager_actions.h` | M | M | 74 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/agent_manager_inline.h` | M | M | 53 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/agent_manager_planner.cpp` | M | M | 72 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/agent_manager_planner.h` | M | M | 27 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/agent_manager_properties.cpp` | M | X | 70 | 0 | 1 | 0 | 0 |
| `ai/agent_manager/agent_manager_properties.h` | M | M | 63 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/agent_manager_properties_inline.h` | M | M | 27 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/agent_manager_space.h` | M | M | 35 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/agent_member_manager.cpp` | M | X | 274 | 2 | 1 | 0 | 0 |
| `ai/agent_manager/agent_member_manager.h` | M | M | 76 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/agent_member_manager_inline.h` | M | M | 80 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/agent_memory_manager.cpp` | M | M | 95 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/agent_memory_manager.h` | M | M | 65 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/agent_memory_manager_inline.h` | M | M | 49 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/danger_cover_location.cpp` | M | M | 14 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/danger_cover_location.h` | M | M | 27 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/danger_cover_location_inline.h` | M | M | 21 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/danger_explosive.cpp` | M | M | 23 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/danger_explosive.h` | M | M | 33 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/danger_explosive_inline.h` | M | M | 22 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/danger_location.cpp` | M | M | 13 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/danger_location.h` | M | M | 37 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/danger_location_inline.h` | M | M | 14 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/danger_object_location.cpp` | M | M | 16 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/danger_object_location.h` | M | M | 29 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/danger_object_location_inline.h` | M | M | 21 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/member_corpse.h` | M | M | 32 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/member_corpse_inline.h` | M | M | 23 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/member_enemy.h` | M | M | 36 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/member_enemy_inline.h` | M | M | 21 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/member_order.h` | M | M | 88 | 0 | 0 | 0 | 0 |
| `ai/agent_manager/member_order_inline.h` | M | M | 41 | 0 | 0 | 0 | 0 |
| `ai/ai_monsters_anims.h` | M | M | 68 | 0 | 0 | 0 | 0 |
| `ai/ai_monsters_misc.cpp` | M | X | 232 | 2 | 1 | 0 | 0 |
| `ai/ai_monsters_misc.h` | M | M | 135 | 0 | 0 | 0 | 0 |
| `ai/ai_space.cpp` | M | M | 268 | 0 | 0 | 0 | 1 |
| `ai/ai_space.h` | M | M | 107 | 0 | 0 | 0 | 0 |
| `ai/ai_space_inline.h` | M | M | 43 | 0 | 0 | 0 | 0 |
| `ai/components/damage_manager.cpp` | M | M | 140 | 0 | 0 | 0 | 0 |
| `ai/components/damage_manager.h` | M | M | 32 | 0 | 0 | 0 | 0 |
| `ai/components/material_manager.cpp` | M | M | 128 | 0 | 0 | 0 | 2 |
| `ai/components/material_manager.h` | M | M | 43 | 0 | 0 | 0 | 0 |
| `ai/components/material_manager_inline.h` | M | M | 18 | 0 | 0 | 0 | 0 |
| `ai/components/setup_manager.h` | M | M | 53 | 0 | 0 | 0 | 0 |
| `ai/components/setup_manager_inline.h` | M | M | 138 | 0 | 0 | 0 | 0 |
| `ai/cover/cover_manager.cpp` | M | M | 269 | 0 | 0 | 0 | 0 |
| `ai/cover/cover_manager.h` | M | M | 92 | 0 | 0 | 0 | 0 |
| `ai/cover/cover_manager_inline.h` | M | M | 117 | 0 | 0 | 0 | 0 |
| `ai/cover/cover_point.h` | M | M | 29 | 0 | 0 | 0 | 0 |
| `ai/cover/cover_point_inline.h` | M | M | 19 | 0 | 0 | 0 | 0 |
| `ai/cover/cover_point_script.cpp` | M | M | 28 | 0 | 0 | 0 | 0 |
| `ai/cover/smart_cover.cpp` | M | M | 306 | 0 | 0 | 0 | 0 |
| `ai/cover/smart_cover.h` | M | M | 94 | 0 | 0 | 0 | 0 |
| `ai/cover/smart_cover_action.cpp` | M | M | 78 | 0 | 0 | 0 | 0 |
| `ai/cover/smart_cover_action.h` | M | M | 54 | 0 | 0 | 0 | 0 |
| `ai/cover/smart_cover_action_inline.h` | M | M | 26 | 0 | 0 | 0 | 0 |
| `ai/cover/smart_cover_description.cpp` | M | M | 219 | 0 | 0 | 0 | 0 |
| `ai/cover/smart_cover_description.h` | M | M | 59 | 0 | 0 | 0 | 0 |
| `ai/cover/smart_cover_description_inline.h` | M | M | 19 | 0 | 0 | 0 | 0 |
| `ai/cover/smart_cover_detail.cpp` | M | M | 116 | 0 | 0 | 0 | 0 |
| `ai/cover/smart_cover_detail.h` | M | M | 39 | 0 | 0 | 0 | 0 |
| `ai/cover/smart_cover_inline.h` | M | M | 60 | 0 | 0 | 0 | 0 |
| `ai/cover/smart_cover_loophole.cpp` | M | M | 195 | 0 | 0 | 0 | 0 |
| `ai/cover/smart_cover_loophole.h` | M | M | 85 | 0 | 0 | 0 | 0 |
| `ai/cover/smart_cover_loophole_inline.h` | M | M | 35 | 0 | 0 | 0 | 0 |
| `ai/cover/smart_cover_object.cpp` | M | M | 217 | 0 | 0 | 0 | 0 |
| `ai/cover/smart_cover_object.h` | M | M | 64 | 0 | 0 | 0 | 0 |
| `ai/cover/smart_cover_object_inline.h` | M | M | 21 | 0 | 0 | 0 | 0 |
| `ai/cover/smart_cover_object_script.cpp` | M | M | 26 | 0 | 0 | 0 | 0 |
| `ai/cover/smart_cover_storage.cpp` | M | M | 65 | 0 | 0 | 0 | 0 |
| `ai/cover/smart_cover_storage.h` | M | M | 36 | 0 | 0 | 0 | 0 |
| `ai/cover/smart_cover_transition.cpp` | M | M | 107 | 0 | 0 | 0 | 0 |
| `ai/cover/smart_cover_transition.hpp` | M | M | 48 | 0 | 0 | 0 | 0 |
| `ai/cover/smart_cover_transition_animation.cpp` | M | M | 20 | 0 | 0 | 0 | 0 |
| `ai/cover/smart_cover_transition_animation.hpp` | M | M | 43 | 0 | 0 | 0 | 0 |
| `ai/cover/smart_cover_transition_animation_inline.hpp` | M | M | 24 | 0 | 0 | 0 | 0 |
| `ai/crow/ai_crow.cpp` | D | D | 501 | 0 | 1 | 2 | 6 |
| `ai/crow/ai_crow.h` | D | D | 151 | 0 | 0 | 0 | 0 |
| `ai/crow/ai_crow_script.cpp` | D | X | 23 | 0 | 1 | 0 | 0 |
| `ai/decision/action_base.h` | M | M | 92 | 0 | 0 | 0 | 0 |
| `ai/decision/action_base_inline.h` | M | M | 168 | 0 | 0 | 0 | 0 |
| `ai/decision/action_base_script.cpp` | M | M | 48 | 0 | 0 | 0 | 0 |
| `ai/decision/action_management_config.h` | M | M | 14 | 0 | 0 | 0 | 0 |
| `ai/decision/action_planner.h` | M | M | 100 | 0 | 0 | 0 | 0 |
| `ai/decision/action_planner_action.h` | M | M | 67 | 0 | 0 | 0 | 0 |
| `ai/decision/action_planner_action_inline.h` | M | M | 76 | 0 | 0 | 0 | 0 |
| `ai/decision/action_planner_action_script.cpp` | M | M | 41 | 0 | 0 | 0 | 0 |
| `ai/decision/action_planner_action_script.h` | M | M | 35 | 0 | 0 | 0 | 0 |
| `ai/decision/action_planner_action_script_inline.h` | M | M | 57 | 0 | 0 | 0 | 0 |
| `ai/decision/action_planner_inline.h` | M | M | 356 | 0 | 0 | 0 | 0 |
| `ai/decision/action_planner_script.cpp` | M | M | 69 | 0 | 0 | 0 | 0 |
| `ai/decision/action_planner_script.h` | M | M | 31 | 0 | 0 | 0 | 0 |
| `ai/decision/action_planner_script_inline.h` | M | M | 28 | 0 | 0 | 0 | 0 |
| `ai/decision/action_script_base.h` | M | M | 34 | 0 | 0 | 0 | 0 |
| `ai/decision/action_script_base_inline.h` | M | M | 50 | 0 | 0 | 0 | 0 |
| `ai/decision/property_evaluator.h` | M | M | 51 | 0 | 0 | 0 | 0 |
| `ai/decision/property_evaluator_const.h` | M | M | 38 | 0 | 0 | 0 | 0 |
| `ai/decision/property_evaluator_inline.h` | M | M | 48 | 0 | 0 | 0 | 0 |
| `ai/decision/property_evaluator_member.h` | M | M | 36 | 0 | 0 | 0 | 0 |
| `ai/decision/property_evaluator_member_inline.h` | M | M | 39 | 0 | 0 | 0 | 0 |
| `ai/decision/property_evaluator_script.cpp` | M | M | 37 | 0 | 0 | 0 | 0 |
| `ai/decision/property_storage.h` | M | M | 34 | 0 | 0 | 0 | 0 |
| `ai/decision/property_storage_inline.h` | M | M | 28 | 0 | 0 | 0 | 0 |
| `ai/decision/property_storage_script.cpp` | M | M | 25 | 0 | 0 | 0 | 0 |
| `ai/decision/script_action_planner_action_wrapper.cpp` | M | M | 55 | 0 | 0 | 0 | 0 |
| `ai/decision/script_action_planner_action_wrapper.h` | M | M | 35 | 0 | 0 | 0 | 0 |
| `ai/decision/script_action_planner_action_wrapper_inline.h` | M | M | 15 | 0 | 0 | 0 | 0 |
| `ai/decision/script_action_planner_wrapper.cpp` | M | M | 41 | 0 | 0 | 0 | 0 |
| `ai/decision/script_action_planner_wrapper.h` | M | M | 23 | 0 | 0 | 0 | 0 |
| `ai/decision/script_action_planner_wrapper_inline.h` | M | M | 10 | 0 | 0 | 0 | 0 |
| `ai/decision/script_action_wrapper.cpp` | M | M | 47 | 0 | 0 | 0 | 0 |
| `ai/decision/script_action_wrapper.h` | M | M | 30 | 0 | 0 | 0 | 0 |
| `ai/decision/script_action_wrapper_inline.h` | M | M | 15 | 0 | 0 | 0 | 0 |
| `ai/decision/script_property_evaluator_wrapper.cpp` | M | M | 58 | 0 | 0 | 0 | 0 |
| `ai/decision/script_property_evaluator_wrapper.h` | M | M | 28 | 0 | 0 | 0 | 0 |
| `ai/decision/script_property_evaluator_wrapper_inline.h` | M | M | 15 | 0 | 0 | 0 | 0 |
| `ai/decision/wrapper_abstract.h` | M | M | 73 | 0 | 0 | 0 | 0 |
| `ai/decision/wrapper_abstract_inline.h` | M | M | 79 | 0 | 0 | 0 | 0 |
| `ai/doors/doors.h` | M | M | 27 | 0 | 0 | 0 | 0 |
| `ai/doors/doors_actor.cpp` | M | X | 295 | 0 | 1 | 0 | 0 |
| `ai/doors/doors_actor.h` | M | M | 57 | 0 | 0 | 0 | 0 |
| `ai/doors/doors_door.cpp` | M | X | 313 | 0 | 1 | 0 | 0 |
| `ai/doors/doors_door.h` | M | M | 63 | 0 | 0 | 0 | 0 |
| `ai/doors/doors_manager.cpp` | M | M | 94 | 0 | 0 | 0 | 0 |
| `ai/doors/doors_manager.h` | M | M | 55 | 0 | 0 | 0 | 0 |
| `ai/eval/ef_base.h` | M | M | 64 | 0 | 0 | 0 | 0 |
| `ai/eval/ef_pattern.cpp` | M | M | 151 | 0 | 0 | 0 | 0 |
| `ai/eval/ef_pattern.h` | M | M | 67 | 0 | 0 | 0 | 0 |
| `ai/eval/ef_primary.cpp` | M | X | 619 | 3 | 0 | 0 | 1 |
| `ai/eval/ef_primary.h` | M | M | 485 | 0 | 0 | 0 | 0 |
| `ai/eval/ef_storage.cpp` | M | M | 95 | 0 | 0 | 0 | 0 |
| `ai/eval/ef_storage.h` | M | M | 192 | 0 | 0 | 0 | 0 |
| `ai/eval/ef_storage_inline.h` | M | M | 21 | 0 | 0 | 0 | 0 |
| `ai/eval/ef_storage_script.cpp` | M | M | 140 | 0 | 0 | 0 | 0 |
| `ai/hierarchy/group_hierarchy_holder.cpp` | M | X | 190 | 1 | 1 | 0 | 0 |
| `ai/hierarchy/group_hierarchy_holder.h` | M | M | 106 | 0 | 0 | 0 | 0 |
| `ai/hierarchy/group_hierarchy_holder_inline.h` | M | M | 64 | 0 | 0 | 0 | 0 |
| `ai/hierarchy/seniority_hierarchy_holder.cpp` | M | M | 40 | 0 | 0 | 0 | 0 |
| `ai/hierarchy/seniority_hierarchy_holder.h` | M | M | 37 | 0 | 0 | 0 | 0 |
| `ai/hierarchy/seniority_hierarchy_holder_inline.h` | M | M | 17 | 0 | 0 | 0 | 0 |
| `ai/hierarchy/seniority_hierarchy_space.h` | M | M | 35 | 0 | 0 | 0 | 0 |
| `ai/hierarchy/squad_hierarchy_holder.cpp` | M | M | 50 | 0 | 0 | 0 | 0 |
| `ai/hierarchy/squad_hierarchy_holder.h` | M | M | 58 | 0 | 0 | 0 | 0 |
| `ai/hierarchy/squad_hierarchy_holder_inline.h` | M | M | 36 | 0 | 0 | 0 | 0 |
| `ai/hierarchy/team_hierarchy_holder.cpp` | M | M | 34 | 0 | 0 | 0 | 0 |
| `ai/hierarchy/team_hierarchy_holder.h` | M | M | 40 | 0 | 0 | 0 | 0 |
| `ai/hierarchy/team_hierarchy_holder_inline.h` | M | M | 25 | 0 | 0 | 0 | 0 |
| `ai/memory/danger_manager.cpp` | M | M | 324 | 0 | 0 | 1 | 0 |
| `ai/memory/danger_manager.h` | M | M | 77 | 0 | 0 | 0 | 0 |
| `ai/memory/danger_manager_inline.h` | M | M | 27 | 0 | 0 | 0 | 0 |
| `ai/memory/danger_object.cpp` | M | M | 13 | 0 | 0 | 0 | 0 |
| `ai/memory/danger_object.h` | M | M | 60 | 0 | 0 | 0 | 0 |
| `ai/memory/danger_object_inline.h` | M | M | 42 | 0 | 0 | 0 | 0 |
| `ai/memory/enemy_manager.cpp` | M | X | 449 | 9 | 1 | 2 | 4 |
| `ai/memory/enemy_manager.h` | M | M | 87 | 0 | 0 | 0 | 0 |
| `ai/memory/enemy_manager_inline.h` | M | M | 33 | 0 | 0 | 0 | 0 |
| `ai/memory/hit_memory_manager.cpp` | M | X | 453 | 0 | 1 | 2 | 1 |
| `ai/memory/hit_memory_manager.h` | M | M | 94 | 0 | 0 | 0 | 0 |
| `ai/memory/hit_memory_manager_inline.h` | M | M | 40 | 0 | 0 | 0 | 0 |
| `ai/memory/item_manager.cpp` | M | X | 136 | 1 | 1 | 0 | 0 |
| `ai/memory/item_manager.h` | M | M | 36 | 0 | 0 | 0 | 0 |
| `ai/memory/item_manager_inline.h` | M | M | 16 | 0 | 0 | 0 | 0 |
| `ai/memory/memory_manager.cpp` | M | X | 379 | 4 | 1 | 0 | 0 |
| `ai/memory/memory_manager.h` | M | M | 92 | 0 | 0 | 0 | 0 |
| `ai/memory/memory_manager_inline.h` | M | M | 83 | 0 | 0 | 0 | 0 |
| `ai/memory/memory_space.h` | M | M | 217 | 0 | 0 | 0 | 0 |
| `ai/memory/memory_space_impl.h` | M | M | 132 | 0 | 0 | 0 | 0 |
| `ai/memory/memory_space_script.cpp` | M | M | 153 | 0 | 0 | 0 | 0 |
| `ai/memory/object_manager.h` | M | M | 39 | 0 | 0 | 0 | 0 |
| `ai/memory/object_manager_inline.h` | M | M | 92 | 0 | 0 | 0 | 0 |
| `ai/memory/sound_memory_manager.cpp` | M | X | 629 | 0 | 1 | 1 | 12 |
| `ai/memory/sound_memory_manager.h` | M | M | 135 | 0 | 0 | 0 | 0 |
| `ai/memory/sound_memory_manager_inline.h` | M | M | 53 | 0 | 0 | 0 | 0 |
| `ai/memory/sound_user_data_visitor.h` | M | M | 20 | 0 | 0 | 0 | 0 |
| `ai/memory/vision_client.cpp` | M | M | 114 | 0 | 0 | 0 | 0 |
| `ai/memory/vision_client.h` | M | M | 71 | 0 | 0 | 0 | 0 |
| `ai/memory/vision_client_inline.h` | M | M | 19 | 0 | 0 | 0 | 0 |
| `ai/memory/visual_memory_manager.cpp` | M | X | 1000 | 0 | 1 | 2 | 4 |
| `ai/memory/visual_memory_manager.h` | M | M | 162 | 0 | 0 | 0 | 0 |
| `ai/memory/visual_memory_manager_inline.h` | M | M | 29 | 0 | 0 | 0 | 0 |
| `ai/memory/visual_memory_params.cpp` | M | M | 31 | 0 | 0 | 0 | 10 |
| `ai/memory/visual_memory_params.h` | M | M | 26 | 0 | 0 | 0 | 0 |
| `ai/monsters/ai_monster_bones.cpp` | X | M | 191 | 0 | 0 | 0 | 0 |
| `ai/monsters/ai_monster_bones.h` | X | M | 56 | 0 | 0 | 0 | 0 |
| `ai/monsters/ai_monster_defs.h` | X | M | 538 | 0 | 0 | 0 | 5 |
| `ai/monsters/ai_monster_effector.cpp` | X | M | 99 | 0 | 0 | 0 | 0 |
| `ai/monsters/ai_monster_effector.h` | X | M | 41 | 0 | 0 | 0 | 0 |
| `ai/monsters/ai_monster_motion_stats.cpp` | X | M | 64 | 0 | 0 | 0 | 0 |
| `ai/monsters/ai_monster_motion_stats.h` | X | M | 31 | 0 | 0 | 0 | 0 |
| `ai/monsters/ai_monster_shared_data.h` | X | M | 42 | 0 | 0 | 0 | 0 |
| `ai/monsters/ai_monster_squad.cpp` | X | M | 335 | 0 | 0 | 0 | 0 |
| `ai/monsters/ai_monster_squad.h` | X | M | 221 | 0 | 0 | 0 | 0 |
| `ai/monsters/ai_monster_squad_attack.cpp` | X | M | 333 | 0 | 0 | 0 | 0 |
| `ai/monsters/ai_monster_squad_manager.cpp` | X | M | 169 | 0 | 0 | 0 | 0 |
| `ai/monsters/ai_monster_squad_manager.h` | X | M | 40 | 0 | 0 | 0 | 0 |
| `ai/monsters/ai_monster_squad_manager_inline.h` | X | M | 9 | 0 | 0 | 0 | 0 |
| `ai/monsters/ai_monster_squad_rest.cpp` | X | M | 232 | 0 | 0 | 0 | 0 |
| `ai/monsters/ai_monster_utils.cpp` | X | M | 50 | 0 | 0 | 0 | 0 |
| `ai/monsters/ai_monster_utils.h` | X | M | 117 | 0 | 0 | 0 | 2 |
| `ai/monsters/anim_triple.cpp` | X | M | 109 | 0 | 0 | 0 | 0 |
| `ai/monsters/anim_triple.h` | X | M | 52 | 0 | 0 | 0 | 0 |
| `ai/monsters/anomaly_detector.cpp` | X | X | 92 | 1 | 1 | 0 | 2 |
| `ai/monsters/anomaly_detector.h` | X | M | 48 | 0 | 0 | 0 | 0 |
| `ai/monsters/anti_aim_ability.cpp` | X | M | 338 | 0 | 0 | 10 | 9 |
| `ai/monsters/anti_aim_ability.h` | X | M | 64 | 0 | 0 | 0 | 0 |
| `ai/monsters/basemonster/base_monster.cpp` | X | X | 1123 | 0 | 1 | 1 | 18 |
| `ai/monsters/basemonster/base_monster.h` | X | M | 629 | 0 | 0 | 0 | 0 |
| `ai/monsters/basemonster/base_monster_anim.cpp` | X | M | 21 | 0 | 0 | 0 | 0 |
| `ai/monsters/basemonster/base_monster_debug.cpp` | X | M | 927 | 0 | 0 | 3 | 0 |
| `ai/monsters/basemonster/base_monster_feel.cpp` | X | M | 376 | 0 | 0 | 8 | 1 |
| `ai/monsters/basemonster/base_monster_inline.h` | X | M | 5 | 0 | 0 | 0 | 0 |
| `ai/monsters/basemonster/base_monster_misc.cpp` | X | M | 44 | 0 | 0 | 0 | 0 |
| `ai/monsters/basemonster/base_monster_net.cpp` | X | M | 158 | 0 | 0 | 0 | 0 |
| `ai/monsters/basemonster/base_monster_path.cpp` | X | M | 82 | 0 | 0 | 0 | 0 |
| `ai/monsters/basemonster/base_monster_script.cpp` | X | X | 573 | 0 | 1 | 0 | 2 |
| `ai/monsters/basemonster/base_monster_startup.cpp` | X | X | 541 | 0 | 2 | 0 | 40 |
| `ai/monsters/basemonster/base_monster_think.cpp` | X | M | 131 | 0 | 0 | 0 | 0 |
| `ai/monsters/bloodsucker/bloodsucker.cpp` | X | D | 842 | 0 | 1 | 8 | 32 |
| `ai/monsters/bloodsucker/bloodsucker.h` | X | D | 233 | 0 | 0 | 0 | 0 |
| `ai/monsters/bloodsucker/bloodsucker_alien.cpp` | X | X | 263 | 0 | 1 | 9 | 0 |
| `ai/monsters/bloodsucker/bloodsucker_alien.h` | X | M | 30 | 0 | 0 | 0 | 0 |
| `ai/monsters/bloodsucker/bloodsucker_attack_state.h` | X | M | 74 | 0 | 0 | 0 | 0 |
| `ai/monsters/bloodsucker/bloodsucker_attack_state_hide.h` | X | M | 31 | 0 | 0 | 0 | 0 |
| `ai/monsters/bloodsucker/bloodsucker_attack_state_hide_inline.h` | X | M | 143 | 0 | 0 | 0 | 0 |
| `ai/monsters/bloodsucker/bloodsucker_attack_state_inline.h` | X | M | 330 | 0 | 0 | 0 | 0 |
| `ai/monsters/bloodsucker/bloodsucker_predator.h` | X | M | 39 | 0 | 0 | 0 | 0 |
| `ai/monsters/bloodsucker/bloodsucker_predator_inline.h` | X | M | 227 | 0 | 0 | 1 | 0 |
| `ai/monsters/bloodsucker/bloodsucker_predator_lite.h` | X | M | 33 | 0 | 0 | 0 | 0 |
| `ai/monsters/bloodsucker/bloodsucker_predator_lite_inline.h` | X | M | 252 | 0 | 0 | 0 | 0 |
| `ai/monsters/bloodsucker/bloodsucker_script.cpp` | X | X | 16 | 0 | 1 | 0 | 0 |
| `ai/monsters/bloodsucker/bloodsucker_state_capture_jump.h` | X | M | 26 | 0 | 0 | 0 | 0 |
| `ai/monsters/bloodsucker/bloodsucker_state_capture_jump_inline.h` | X | M | 48 | 0 | 0 | 0 | 0 |
| `ai/monsters/bloodsucker/bloodsucker_state_manager.cpp` | X | X | 166 | 0 | 1 | 0 | 0 |
| `ai/monsters/bloodsucker/bloodsucker_state_manager.h` | X | M | 18 | 0 | 0 | 0 | 0 |
| `ai/monsters/bloodsucker/bloodsucker_vampire.h` | X | M | 37 | 0 | 0 | 0 | 0 |
| `ai/monsters/bloodsucker/bloodsucker_vampire_approach.h` | X | M | 20 | 0 | 0 | 0 | 0 |
| `ai/monsters/bloodsucker/bloodsucker_vampire_approach_inline.h` | X | M | 37 | 0 | 0 | 0 | 0 |
| `ai/monsters/bloodsucker/bloodsucker_vampire_effector.cpp` | X | M | 141 | 0 | 0 | 0 | 0 |
| `ai/monsters/bloodsucker/bloodsucker_vampire_effector.h` | X | M | 43 | 0 | 0 | 0 | 0 |
| `ai/monsters/bloodsucker/bloodsucker_vampire_execute.h` | X | M | 42 | 0 | 0 | 0 | 0 |
| `ai/monsters/bloodsucker/bloodsucker_vampire_execute_inline.h` | X | M | 250 | 0 | 0 | 9 | 0 |
| `ai/monsters/bloodsucker/bloodsucker_vampire_hide.h` | X | M | 26 | 0 | 0 | 0 | 0 |
| `ai/monsters/bloodsucker/bloodsucker_vampire_hide_inline.h` | X | M | 68 | 0 | 0 | 0 | 0 |
| `ai/monsters/bloodsucker/bloodsucker_vampire_inline.h` | X | M | 177 | 0 | 0 | 1 | 0 |
| `ai/monsters/boar/boar.cpp` | X | D | 185 | 0 | 1 | 0 | 1 |
| `ai/monsters/boar/boar.h` | X | D | 37 | 0 | 0 | 0 | 0 |
| `ai/monsters/boar/boar_script.cpp` | X | X | 15 | 0 | 1 | 0 | 0 |
| `ai/monsters/boar/boar_state_manager.cpp` | X | X | 83 | 0 | 1 | 0 | 0 |
| `ai/monsters/boar/boar_state_manager.h` | X | M | 16 | 0 | 0 | 0 | 0 |
| `ai/monsters/burer/burer.cpp` | X | D | 558 | 0 | 1 | 8 | 37 |
| `ai/monsters/burer/burer.h` | X | D | 176 | 0 | 0 | 0 | 0 |
| `ai/monsters/burer/burer_fast_gravi.cpp` | X | X | 46 | 0 | 1 | 0 | 0 |
| `ai/monsters/burer/burer_fast_gravi.h` | X | M | 17 | 0 | 0 | 0 | 0 |
| `ai/monsters/burer/burer_script.cpp` | X | X | 15 | 0 | 1 | 0 | 0 |
| `ai/monsters/burer/burer_state_attack.h` | X | M | 29 | 0 | 0 | 0 | 0 |
| `ai/monsters/burer/burer_state_attack_antiaim.h` | X | M | 30 | 0 | 0 | 0 | 0 |
| `ai/monsters/burer/burer_state_attack_antiaim_inline.h` | X | M | 57 | 0 | 0 | 0 | 0 |
| `ai/monsters/burer/burer_state_attack_gravi.h` | X | M | 37 | 0 | 0 | 0 | 0 |
| `ai/monsters/burer/burer_state_attack_gravi_inline.h` | X | M | 148 | 0 | 0 | 0 | 0 |
| `ai/monsters/burer/burer_state_attack_inline.h` | X | M | 243 | 0 | 0 | 0 | 0 |
| `ai/monsters/burer/burer_state_attack_melee.h` | X | M | 18 | 0 | 0 | 0 | 0 |
| `ai/monsters/burer/burer_state_attack_melee_inline.h` | X | M | 36 | 0 | 0 | 0 | 0 |
| `ai/monsters/burer/burer_state_attack_run_around.h` | X | M | 25 | 0 | 0 | 0 | 0 |
| `ai/monsters/burer/burer_state_attack_run_around_inline.h` | X | M | 88 | 0 | 0 | 0 | 0 |
| `ai/monsters/burer/burer_state_attack_shield.h` | X | M | 29 | 0 | 0 | 0 | 0 |
| `ai/monsters/burer/burer_state_attack_shield_inline.h` | X | M | 83 | 0 | 0 | 0 | 0 |
| `ai/monsters/burer/burer_state_attack_tele.h` | X | M | 75 | 0 | 0 | 0 | 0 |
| `ai/monsters/burer/burer_state_attack_tele_inline.h` | X | M | 494 | 0 | 0 | 0 | 0 |
| `ai/monsters/burer/burer_state_manager.cpp` | X | X | 81 | 0 | 1 | 0 | 0 |
| `ai/monsters/burer/burer_state_manager.h` | X | M | 16 | 0 | 0 | 0 | 0 |
| `ai/monsters/cat/cat.cpp` | X | D | 146 | 0 | 1 | 0 | 0 |
| `ai/monsters/cat/cat.h` | X | D | 28 | 0 | 0 | 0 | 0 |
| `ai/monsters/cat/cat_script.cpp` | X | X | 15 | 0 | 1 | 0 | 0 |
| `ai/monsters/cat/cat_state_manager.cpp` | X | X | 87 | 0 | 1 | 0 | 0 |
| `ai/monsters/cat/cat_state_manager.h` | X | M | 19 | 0 | 0 | 0 | 0 |
| `ai/monsters/chimera/chimera.cpp` | X | D | 161 | 0 | 1 | 0 | 7 |
| `ai/monsters/chimera/chimera.h` | X | D | 46 | 0 | 0 | 0 | 0 |
| `ai/monsters/chimera/chimera_attack_state.h` | X | M | 81 | 0 | 0 | 0 | 0 |
| `ai/monsters/chimera/chimera_attack_state_inline.h` | X | M | 507 | 0 | 0 | 0 | 0 |
| `ai/monsters/chimera/chimera_script.cpp` | X | X | 15 | 0 | 1 | 0 | 0 |
| `ai/monsters/chimera/chimera_state_hunting.h` | X | M | 26 | 0 | 0 | 0 | 0 |
| `ai/monsters/chimera/chimera_state_hunting_come_out.h` | X | M | 19 | 0 | 0 | 0 | 0 |
| `ai/monsters/chimera/chimera_state_hunting_come_out_inline.h` | X | M | 28 | 0 | 0 | 0 | 0 |
| `ai/monsters/chimera/chimera_state_hunting_inline.h` | X | M | 36 | 0 | 0 | 0 | 0 |
| `ai/monsters/chimera/chimera_state_hunting_move_to_cover.h` | X | M | 20 | 0 | 0 | 0 | 0 |
| `ai/monsters/chimera/chimera_state_hunting_move_to_cover_inline.h` | X | M | 19 | 0 | 0 | 0 | 0 |
| `ai/monsters/chimera/chimera_state_manager.cpp` | X | X | 78 | 0 | 1 | 0 | 0 |
| `ai/monsters/chimera/chimera_state_manager.h` | X | M | 18 | 0 | 0 | 0 | 0 |
| `ai/monsters/chimera/chimera_state_threaten.h` | X | M | 44 | 0 | 0 | 0 | 0 |
| `ai/monsters/chimera/chimera_state_threaten_inline.h` | X | M | 112 | 0 | 0 | 0 | 0 |
| `ai/monsters/chimera/chimera_state_threaten_roar.h` | X | M | 20 | 0 | 0 | 0 | 0 |
| `ai/monsters/chimera/chimera_state_threaten_roar_inline.h` | X | M | 31 | 0 | 0 | 0 | 0 |
| `ai/monsters/chimera/chimera_state_threaten_steal.h` | X | M | 21 | 0 | 0 | 0 | 0 |
| `ai/monsters/chimera/chimera_state_threaten_steal_inline.h` | X | M | 63 | 0 | 0 | 0 | 0 |
| `ai/monsters/chimera/chimera_state_threaten_walk.h` | X | M | 20 | 0 | 0 | 0 | 0 |
| `ai/monsters/chimera/chimera_state_threaten_walk_inline.h` | X | M | 65 | 0 | 0 | 0 | 0 |
| `ai/monsters/common/CustomMonster.cpp` | X | X | 1518 | 2 | 3 | 1 | 9 |
| `ai/monsters/common/CustomMonster.h` | X | M | 341 | 0 | 0 | 0 | 0 |
| `ai/monsters/common/CustomMonster_VCPU.cpp` | X | M | 43 | 0 | 0 | 0 | 0 |
| `ai/monsters/common/CustomMonster_inline.h` | X | M | 72 | 0 | 0 | 0 | 0 |
| `ai/monsters/common/TeleWhirlwind.cpp` | X | M | 340 | 0 | 0 | 0 | 0 |
| `ai/monsters/common/TeleWhirlwind.h` | X | M | 71 | 0 | 0 | 0 | 0 |
| `ai/monsters/common/ai_monster_space.h` | X | M | 145 | 0 | 0 | 0 | 0 |
| `ai/monsters/common/trajectories.cpp` | X | M | 196 | 0 | 0 | 0 | 0 |
| `ai/monsters/common/trajectories.h` | X | M | 29 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_animation.cpp` | X | M | 375 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_animation.h` | X | M | 148 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_animation_base.cpp` | X | M | 747 | 0 | 0 | 0 | 3 |
| `ai/monsters/control_animation_base.h` | X | M | 230 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_animation_base_accel.cpp` | X | M | 170 | 0 | 0 | 0 | 2 |
| `ai/monsters/control_animation_base_load.cpp` | X | M | 159 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_animation_base_update.cpp` | X | M | 349 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_com_defs.h` | X | M | 82 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_combase.h` | X | M | 163 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_critical_wound.cpp` | X | M | 48 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_critical_wound.h` | X | M | 19 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_direction.cpp` | X | M | 212 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_direction.h` | X | M | 65 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_direction_base.cpp` | X | M | 73 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_direction_base.h` | X | M | 40 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_jump.cpp` | X | M | 738 | 0 | 0 | 0 | 11 |
| `ai/monsters/control_jump.h` | X | M | 149 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_manager.cpp` | X | M | 455 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_manager.h` | X | M | 114 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_manager_custom.cpp` | X | M | 714 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_manager_custom.h` | X | M | 115 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_melee_jump.cpp` | X | M | 91 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_melee_jump.h` | X | M | 32 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_movement.cpp` | X | M | 48 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_movement.h` | X | M | 26 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_movement_base.cpp` | X | M | 131 | 0 | 0 | 0 | 1 |
| `ai/monsters/control_movement_base.h` | X | M | 32 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_path_builder.cpp` | X | M | 326 | 0 | 0 | 2 | 0 |
| `ai/monsters/control_path_builder.h` | X | M | 66 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_path_builder_base.cpp` | X | M | 159 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_path_builder_base.h` | X | M | 183 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_path_builder_base_inline.h` | X | M | 21 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_path_builder_base_path.cpp` | X | M | 233 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_path_builder_base_set.cpp` | X | M | 69 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_path_builder_base_update.cpp` | X | M | 119 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_rotation_jump.cpp` | X | M | 266 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_rotation_jump.h` | X | M | 62 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_run_attack.cpp` | X | M | 145 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_run_attack.h` | X | M | 23 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_sequencer.cpp` | X | M | 64 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_sequencer.h` | X | M | 28 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_threaten.cpp` | X | M | 90 | 0 | 0 | 0 | 0 |
| `ai/monsters/control_threaten.h` | X | M | 22 | 0 | 0 | 0 | 0 |
| `ai/monsters/controlled_actor.cpp` | X | M | 123 | 0 | 0 | 0 | 0 |
| `ai/monsters/controlled_actor.h` | X | M | 38 | 0 | 0 | 0 | 0 |
| `ai/monsters/controlled_entity.h` | X | X | 75 | 0 | 1 | 0 | 0 |
| `ai/monsters/controlled_entity_inline.h` | X | M | 71 | 0 | 0 | 0 | 0 |
| `ai/monsters/controller/controller.cpp` | X | D | 805 | 0 | 1 | 9 | 32 |
| `ai/monsters/controller/controller.h` | X | D | 176 | 0 | 0 | 0 | 0 |
| `ai/monsters/controller/controller_animation.cpp` | X | X | 395 | 1 | 1 | 0 | 0 |
| `ai/monsters/controller/controller_animation.h` | X | M | 112 | 0 | 0 | 0 | 0 |
| `ai/monsters/controller/controller_direction.cpp` | X | X | 125 | 1 | 1 | 0 | 0 |
| `ai/monsters/controller/controller_direction.h` | X | M | 36 | 0 | 0 | 0 | 0 |
| `ai/monsters/controller/controller_psy_hit.cpp` | X | X | 376 | 6 | 1 | 29 | 1 |
| `ai/monsters/controller/controller_psy_hit.h` | X | M | 59 | 0 | 0 | 0 | 0 |
| `ai/monsters/controller/controller_psy_hit_effector.cpp` | X | M | 40 | 0 | 0 | 0 | 0 |
| `ai/monsters/controller/controller_psy_hit_effector.h` | X | M | 39 | 0 | 0 | 0 | 0 |
| `ai/monsters/controller/controller_script.cpp` | X | X | 15 | 0 | 1 | 0 | 0 |
| `ai/monsters/controller/controller_state_attack.h` | X | M | 28 | 0 | 0 | 0 | 0 |
| `ai/monsters/controller/controller_state_attack_camp.h` | X | M | 30 | 0 | 0 | 0 | 0 |
| `ai/monsters/controller/controller_state_attack_camp_inline.h` | X | M | 116 | 0 | 0 | 0 | 0 |
| `ai/monsters/controller/controller_state_attack_fast_move.h` | X | M | 21 | 0 | 0 | 0 | 0 |
| `ai/monsters/controller/controller_state_attack_fast_move_inline.h` | X | M | 41 | 0 | 0 | 0 | 0 |
| `ai/monsters/controller/controller_state_attack_fire.h` | X | M | 25 | 0 | 0 | 0 | 0 |
| `ai/monsters/controller/controller_state_attack_fire_inline.h` | X | M | 82 | 0 | 0 | 0 | 0 |
| `ai/monsters/controller/controller_state_attack_hide.h` | X | M | 38 | 0 | 0 | 0 | 0 |
| `ai/monsters/controller/controller_state_attack_hide_inline.h` | X | M | 110 | 0 | 0 | 0 | 0 |
| `ai/monsters/controller/controller_state_attack_hide_lite.h` | X | M | 37 | 0 | 0 | 0 | 0 |
| `ai/monsters/controller/controller_state_attack_hide_lite_inline.h` | X | M | 89 | 0 | 0 | 0 | 0 |
| `ai/monsters/controller/controller_state_attack_inline.h` | X | M | 125 | 0 | 0 | 0 | 0 |
| `ai/monsters/controller/controller_state_attack_moveout.h` | X | M | 42 | 0 | 0 | 0 | 0 |
| `ai/monsters/controller/controller_state_attack_moveout_inline.h` | X | M | 131 | 0 | 0 | 0 | 0 |
| `ai/monsters/controller/controller_state_control_hit.h` | X | M | 38 | 0 | 0 | 0 | 0 |
| `ai/monsters/controller/controller_state_control_hit_inline.h` | X | M | 111 | 0 | 0 | 0 | 0 |
| `ai/monsters/controller/controller_state_manager.cpp` | X | X | 98 | 0 | 1 | 0 | 0 |
| `ai/monsters/controller/controller_state_manager.h` | X | M | 19 | 0 | 0 | 0 | 0 |
| `ai/monsters/controller/controller_state_panic.h` | X | M | 26 | 0 | 0 | 0 | 0 |
| `ai/monsters/controller/controller_state_panic_inline.h` | X | M | 21 | 0 | 0 | 0 | 0 |
| `ai/monsters/controller/controller_tube.h` | X | M | 18 | 0 | 0 | 0 | 0 |
| `ai/monsters/controller/controller_tube_inline.h` | X | M | 35 | 0 | 0 | 0 | 0 |
| `ai/monsters/corpse_cover.cpp` | X | M | 33 | 0 | 0 | 0 | 0 |
| `ai/monsters/corpse_cover.h` | X | M | 25 | 0 | 0 | 0 | 0 |
| `ai/monsters/custom_events.h` | X | M | 23 | 0 | 0 | 0 | 0 |
| `ai/monsters/dog/dog.cpp` | X | D | 422 | 0 | 1 | 2 | 0 |
| `ai/monsters/dog/dog.h` | X | D | 68 | 0 | 0 | 0 | 0 |
| `ai/monsters/dog/dog_script.cpp` | X | X | 15 | 0 | 1 | 0 | 0 |
| `ai/monsters/dog/dog_state_manager.cpp` | X | X | 175 | 0 | 1 | 0 | 0 |
| `ai/monsters/dog/dog_state_manager.h` | X | M | 16 | 0 | 0 | 0 | 0 |
| `ai/monsters/energy_holder.cpp` | X | M | 83 | 0 | 0 | 0 | 5 |
| `ai/monsters/energy_holder.h` | X | M | 53 | 0 | 0 | 0 | 0 |
| `ai/monsters/flesh/flesh.cpp` | X | D | 162 | 0 | 1 | 0 | 0 |
| `ai/monsters/flesh/flesh.h` | X | D | 29 | 0 | 0 | 0 | 0 |
| `ai/monsters/flesh/flesh_script.cpp` | X | X | 15 | 0 | 1 | 0 | 0 |
| `ai/monsters/flesh/flesh_state_manager.cpp` | X | X | 78 | 0 | 1 | 0 | 0 |
| `ai/monsters/flesh/flesh_state_manager.h` | X | M | 15 | 0 | 0 | 0 | 0 |
| `ai/monsters/fracture/fracture.cpp` | X | D | 85 | 0 | 1 | 0 | 0 |
| `ai/monsters/fracture/fracture.h` | X | D | 22 | 0 | 0 | 0 | 0 |
| `ai/monsters/fracture/fracture_script.cpp` | X | X | 15 | 0 | 1 | 0 | 0 |
| `ai/monsters/fracture/fracture_state_manager.cpp` | X | X | 70 | 0 | 1 | 0 | 0 |
| `ai/monsters/fracture/fracture_state_manager.h` | X | M | 17 | 0 | 0 | 0 | 0 |
| `ai/monsters/group_states/group_state_attack.h` | X | M | 38 | 0 | 0 | 0 | 0 |
| `ai/monsters/group_states/group_state_attack_inline.h` | X | M | 527 | 0 | 0 | 1 | 0 |
| `ai/monsters/group_states/group_state_attack_run.h` | X | M | 38 | 0 | 0 | 0 | 0 |
| `ai/monsters/group_states/group_state_attack_run_inline.h` | X | M | 256 | 0 | 0 | 0 | 0 |
| `ai/monsters/group_states/group_state_custom.h` | X | M | 23 | 0 | 0 | 0 | 0 |
| `ai/monsters/group_states/group_state_custom_inline.h` | X | M | 52 | 0 | 0 | 0 | 0 |
| `ai/monsters/group_states/group_state_eat.h` | X | M | 38 | 0 | 0 | 0 | 0 |
| `ai/monsters/group_states/group_state_eat_drag.h` | X | M | 27 | 0 | 0 | 0 | 0 |
| `ai/monsters/group_states/group_state_eat_drag_inline.h` | X | M | 209 | 0 | 0 | 0 | 0 |
| `ai/monsters/group_states/group_state_eat_eat.h` | X | M | 28 | 0 | 0 | 0 | 0 |
| `ai/monsters/group_states/group_state_eat_eat_inline.h` | X | M | 107 | 0 | 0 | 0 | 0 |
| `ai/monsters/group_states/group_state_eat_inline.h` | X | M | 350 | 0 | 0 | 0 | 0 |
| `ai/monsters/group_states/group_state_hear_danger_sound.h` | X | M | 27 | 0 | 0 | 0 | 0 |
| `ai/monsters/group_states/group_state_hear_danger_sound_inline.h` | X | M | 142 | 0 | 0 | 0 | 0 |
| `ai/monsters/group_states/group_state_home_point_attack.h` | X | M | 39 | 0 | 0 | 0 | 0 |
| `ai/monsters/group_states/group_state_home_point_attack_inline.h` | X | M | 241 | 0 | 0 | 0 | 0 |
| `ai/monsters/group_states/group_state_panic.h` | X | M | 23 | 0 | 0 | 0 | 0 |
| `ai/monsters/group_states/group_state_panic_inline.h` | X | M | 84 | 0 | 0 | 0 | 0 |
| `ai/monsters/group_states/group_state_panic_run.h` | X | M | 23 | 0 | 0 | 0 | 0 |
| `ai/monsters/group_states/group_state_panic_run_inline.h` | X | M | 48 | 0 | 0 | 0 | 0 |
| `ai/monsters/group_states/group_state_rest.h` | X | M | 28 | 0 | 0 | 0 | 0 |
| `ai/monsters/group_states/group_state_rest_idle.h` | X | M | 25 | 0 | 0 | 0 | 0 |
| `ai/monsters/group_states/group_state_rest_idle_inline.h` | X | M | 243 | 0 | 0 | 0 | 0 |
| `ai/monsters/group_states/group_state_rest_inline.h` | X | M | 200 | 0 | 0 | 0 | 0 |
| `ai/monsters/group_states/group_state_squad_move_to_radius.h` | X | M | 40 | 0 | 0 | 0 | 0 |
| `ai/monsters/group_states/group_state_squad_move_to_radius_inline.h` | X | M | 160 | 0 | 0 | 0 | 0 |
| `ai/monsters/group_states/state_adapter.h` | X | M | 52 | 0 | 0 | 0 | 0 |
| `ai/monsters/invisibility.cpp` | X | M | 110 | 0 | 0 | 0 | 3 |
| `ai/monsters/invisibility.h` | X | M | 44 | 0 | 0 | 0 | 0 |
| `ai/monsters/melee_checker.cpp` | X | M | 87 | 0 | 0 | 0 | 0 |
| `ai/monsters/melee_checker.h` | X | M | 52 | 0 | 0 | 0 | 0 |
| `ai/monsters/melee_checker_inline.h` | X | M | 25 | 0 | 0 | 0 | 4 |
| `ai/monsters/monster_aura.cpp` | X | M | 222 | 0 | 0 | 11 | 9 |
| `ai/monsters/monster_aura.h` | X | M | 46 | 0 | 0 | 0 | 0 |
| `ai/monsters/monster_corpse_manager.cpp` | X | M | 78 | 0 | 0 | 0 | 0 |
| `ai/monsters/monster_corpse_manager.h` | X | M | 35 | 0 | 0 | 0 | 0 |
| `ai/monsters/monster_corpse_memory.cpp` | X | M | 147 | 0 | 0 | 0 | 0 |
| `ai/monsters/monster_corpse_memory.h` | X | M | 36 | 0 | 0 | 0 | 0 |
| `ai/monsters/monster_cover_manager.cpp` | X | M | 231 | 0 | 0 | 0 | 0 |
| `ai/monsters/monster_cover_manager.h` | X | M | 27 | 0 | 0 | 0 | 0 |
| `ai/monsters/monster_enemy_manager.cpp` | X | M | 311 | 0 | 0 | 2 | 0 |
| `ai/monsters/monster_enemy_manager.h` | X | M | 88 | 0 | 0 | 0 | 0 |
| `ai/monsters/monster_enemy_memory.cpp` | X | X | 261 | 2 | 1 | 0 | 0 |
| `ai/monsters/monster_enemy_memory.h` | X | M | 37 | 0 | 0 | 0 | 0 |
| `ai/monsters/monster_event_manager.cpp` | X | M | 59 | 0 | 0 | 0 | 0 |
| `ai/monsters/monster_event_manager.h` | X | M | 34 | 0 | 0 | 0 | 0 |
| `ai/monsters/monster_event_manager_defs.h` | X | M | 19 | 0 | 0 | 0 | 0 |
| `ai/monsters/monster_hit_memory.cpp` | X | M | 160 | 0 | 0 | 0 | 0 |
| `ai/monsters/monster_hit_memory.h` | X | M | 35 | 0 | 0 | 0 | 0 |
| `ai/monsters/monster_home.cpp` | X | M | 531 | 0 | 0 | 0 | 0 |
| `ai/monsters/monster_home.h` | X | M | 46 | 0 | 0 | 0 | 0 |
| `ai/monsters/monster_morale.cpp` | X | M | 38 | 0 | 0 | 0 | 6 |
| `ai/monsters/monster_morale.h` | X | M | 54 | 0 | 0 | 0 | 0 |
| `ai/monsters/monster_morale_inline.h` | X | M | 14 | 0 | 0 | 0 | 0 |
| `ai/monsters/monster_sound_defs.h` | X | M | 47 | 0 | 0 | 0 | 0 |
| `ai/monsters/monster_sound_memory.cpp` | X | M | 229 | 0 | 0 | 0 | 0 |
| `ai/monsters/monster_sound_memory.h` | X | M | 121 | 0 | 0 | 0 | 0 |
| `ai/monsters/monster_state_manager.h` | X | M | 41 | 0 | 0 | 0 | 0 |
| `ai/monsters/monster_state_manager_inline.h` | X | M | 92 | 0 | 0 | 0 | 0 |
| `ai/monsters/monster_velocity_space.h` | X | M | 69 | 0 | 0 | 0 | 0 |
| `ai/monsters/poltergeist/poltergeist.cpp` | X | D | 528 | 0 | 1 | 12 | 19 |
| `ai/monsters/poltergeist/poltergeist.h` | X | D | 316 | 0 | 0 | 0 | 0 |
| `ai/monsters/poltergeist/poltergeist_ability.cpp` | X | X | 175 | 0 | 1 | 0 | 5 |
| `ai/monsters/poltergeist/poltergeist_flame_thrower.cpp` | X | X | 310 | 0 | 1 | 1 | 32 |
| `ai/monsters/poltergeist/poltergeist_movement.cpp` | X | X | 123 | 0 | 1 | 0 | 0 |
| `ai/monsters/poltergeist/poltergeist_movement.h` | X | M | 21 | 0 | 0 | 0 | 0 |
| `ai/monsters/poltergeist/poltergeist_script.cpp` | X | X | 15 | 0 | 1 | 0 | 0 |
| `ai/monsters/poltergeist/poltergeist_state_attack_hidden.h` | X | M | 31 | 0 | 0 | 0 | 0 |
| `ai/monsters/poltergeist/poltergeist_state_attack_hidden_inline.h` | X | M | 138 | 0 | 0 | 0 | 0 |
| `ai/monsters/poltergeist/poltergeist_state_manager.cpp` | X | X | 134 | 0 | 1 | 0 | 0 |
| `ai/monsters/poltergeist/poltergeist_state_manager.h` | X | M | 24 | 0 | 0 | 0 | 0 |
| `ai/monsters/poltergeist/poltergeist_state_rest.h` | X | M | 70 | 0 | 0 | 0 | 0 |
| `ai/monsters/poltergeist/poltergeist_telekinesis.cpp` | X | X | 321 | 0 | 1 | 9 | 16 |
| `ai/monsters/pseudodog/pseudodog.cpp` | X | D | 169 | 0 | 1 | 0 | 3 |
| `ai/monsters/pseudodog/pseudodog.h` | X | D | 52 | 0 | 0 | 0 | 0 |
| `ai/monsters/pseudodog/pseudodog_psi_effector.cpp` | X | M | 3 | 0 | 0 | 0 | 0 |
| `ai/monsters/pseudodog/pseudodog_psi_effector.h` | X | M | 2 | 0 | 0 | 0 | 0 |
| `ai/monsters/pseudodog/pseudodog_script.cpp` | X | X | 38 | 0 | 2 | 0 | 0 |
| `ai/monsters/pseudodog/pseudodog_state_manager.cpp` | X | X | 73 | 0 | 2 | 0 | 0 |
| `ai/monsters/pseudodog/pseudodog_state_manager.h` | X | M | 15 | 0 | 0 | 0 | 0 |
| `ai/monsters/pseudodog/psy_dog.cpp` | X | D | 350 | 3 | 2 | 3 | 4 |
| `ai/monsters/pseudodog/psy_dog.h` | X | D | 109 | 0 | 1 | 0 | 0 |
| `ai/monsters/pseudodog/psy_dog_aura.cpp` | X | X | 135 | 1 | 1 | 2 | 0 |
| `ai/monsters/pseudodog/psy_dog_aura.h` | X | M | 44 | 0 | 0 | 0 | 0 |
| `ai/monsters/pseudodog/psy_dog_state_manager.cpp` | X | X | 38 | 1 | 1 | 1 | 0 |
| `ai/monsters/pseudodog/psy_dog_state_manager.h` | X | M | 13 | 0 | 0 | 0 | 0 |
| `ai/monsters/pseudodog/psy_dog_state_psy_attack.h` | X | M | 21 | 0 | 0 | 0 | 0 |
| `ai/monsters/pseudodog/psy_dog_state_psy_attack_hide.h` | X | M | 30 | 0 | 0 | 0 | 0 |
| `ai/monsters/pseudodog/psy_dog_state_psy_attack_hide_inline.h` | X | M | 72 | 0 | 0 | 0 | 0 |
| `ai/monsters/pseudodog/psy_dog_state_psy_attack_inline.h` | X | M | 20 | 0 | 0 | 0 | 0 |
| `ai/monsters/pseudogigant/pseudo_gigant.cpp` | X | D | 316 | 0 | 1 | 6 | 26 |
| `ai/monsters/pseudogigant/pseudo_gigant.h` | X | D | 63 | 0 | 0 | 0 | 0 |
| `ai/monsters/pseudogigant/pseudo_gigant_step_effector.cpp` | X | M | 52 | 0 | 0 | 0 | 0 |
| `ai/monsters/pseudogigant/pseudo_gigant_step_effector.h` | X | M | 17 | 0 | 0 | 0 | 0 |
| `ai/monsters/pseudogigant/pseudogigant_script.cpp` | X | X | 15 | 0 | 1 | 0 | 0 |
| `ai/monsters/pseudogigant/pseudogigant_state_manager.cpp` | X | X | 84 | 0 | 1 | 0 | 0 |
| `ai/monsters/pseudogigant/pseudogigant_state_manager.h` | X | M | 15 | 0 | 0 | 0 | 0 |
| `ai/monsters/psy_aura.cpp` | X | M | 22 | 0 | 0 | 0 | 0 |
| `ai/monsters/psy_aura.h` | X | M | 30 | 0 | 0 | 0 | 0 |
| `ai/monsters/rats/ai_rat.cpp` | X | D | 683 | 1 | 2 | 0 | 36 |
| `ai/monsters/rats/ai_rat.h` | X | D | 450 | 0 | 0 | 0 | 0 |
| `ai/monsters/rats/ai_rat_animations.cpp` | X | X | 109 | 0 | 1 | 0 | 0 |
| `ai/monsters/rats/ai_rat_behaviour.cpp` | X | X | 53 | 1 | 1 | 0 | 0 |
| `ai/monsters/rats/ai_rat_feel.cpp` | X | X | 57 | 0 | 1 | 0 | 0 |
| `ai/monsters/rats/ai_rat_fire.cpp` | X | X | 174 | 0 | 1 | 0 | 0 |
| `ai/monsters/rats/ai_rat_fsm.cpp` | X | X | 728 | 0 | 1 | 0 | 0 |
| `ai/monsters/rats/ai_rat_impl.h` | X | M | 81 | 0 | 0 | 0 | 0 |
| `ai/monsters/rats/ai_rat_inline.h` | X | M | 53 | 0 | 0 | 0 | 0 |
| `ai/monsters/rats/ai_rat_space.h` | X | M | 34 | 0 | 0 | 0 | 0 |
| `ai/monsters/rats/ai_rat_templates.cpp` | X | X | 594 | 2 | 1 | 0 | 0 |
| `ai/monsters/rats/rat_state_activation.cpp` | X | X | 197 | 0 | 1 | 0 | 0 |
| `ai/monsters/rats/rat_state_base.cpp` | X | M | 17 | 0 | 0 | 0 | 0 |
| `ai/monsters/rats/rat_state_base.h` | X | M | 34 | 0 | 0 | 0 | 0 |
| `ai/monsters/rats/rat_state_base_inline.h` | X | M | 20 | 0 | 0 | 0 | 0 |
| `ai/monsters/rats/rat_state_initialize.cpp` | X | X | 55 | 0 | 1 | 0 | 0 |
| `ai/monsters/rats/rat_state_manager.cpp` | X | M | 72 | 0 | 0 | 0 | 0 |
| `ai/monsters/rats/rat_state_manager.h` | X | M | 48 | 0 | 0 | 0 | 0 |
| `ai/monsters/rats/rat_state_manager_inline.h` | X | M | 19 | 0 | 0 | 0 | 0 |
| `ai/monsters/rats/rat_state_switch.cpp` | X | X | 304 | 0 | 1 | 0 | 0 |
| `ai/monsters/rats/rat_states.cpp` | X | X | 468 | 0 | 1 | 0 | 0 |
| `ai/monsters/rats/rat_states.h` | X | M | 100 | 0 | 0 | 0 | 0 |
| `ai/monsters/scanning_ability.h` | X | M | 61 | 0 | 0 | 0 | 0 |
| `ai/monsters/scanning_ability_inline.h` | X | M | 175 | 0 | 0 | 3 | 20 |
| `ai/monsters/snork/snork.cpp` | X | D | 313 | 0 | 1 | 1 | 0 |
| `ai/monsters/snork/snork.h` | X | D | 46 | 0 | 0 | 0 | 0 |
| `ai/monsters/snork/snork_jump.cpp` | X | X | 178 | 0 | 1 | 0 | 0 |
| `ai/monsters/snork/snork_jump.h` | X | M | 33 | 0 | 0 | 0 | 0 |
| `ai/monsters/snork/snork_script.cpp` | X | X | 15 | 0 | 1 | 0 | 0 |
| `ai/monsters/snork/snork_state_manager.cpp` | X | X | 93 | 0 | 1 | 0 | 0 |
| `ai/monsters/snork/snork_state_manager.h` | X | M | 18 | 0 | 0 | 0 | 0 |
| `ai/monsters/state.cpp` | X | M | 119 | 0 | 0 | 0 | 0 |
| `ai/monsters/state.h` | X | M | 72 | 0 | 0 | 0 | 0 |
| `ai/monsters/state_defs.h` | X | M | 191 | 0 | 0 | 0 | 0 |
| `ai/monsters/state_inline.h` | X | M | 227 | 0 | 0 | 0 | 0 |
| `ai/monsters/state_manager.h` | X | M | 34 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_attack.h` | X | M | 38 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_attack_camp.h` | X | M | 32 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_attack_camp_inline.h` | X | M | 177 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_attack_camp_stealout.h` | X | M | 20 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_attack_camp_stealout_inline.h` | X | M | 61 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_attack_inline.h` | X | M | 248 | 0 | 0 | 1 | 0 |
| `ai/monsters/states/monster_state_attack_melee.h` | X | M | 22 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_attack_melee_inline.h` | X | M | 32 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_attack_on_run.h` | X | M | 87 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_attack_on_run_inline.h` | X | M | 643 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_attack_run.h` | X | M | 24 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_attack_run_attack.h` | X | M | 22 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_attack_run_attack_inline.h` | X | M | 65 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_attack_run_inline.h` | X | M | 99 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_controlled.h` | X | M | 17 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_controlled_attack.h` | X | M | 23 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_controlled_attack_inline.h` | X | M | 49 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_controlled_follow.h` | X | M | 26 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_controlled_follow_inline.h` | X | M | 85 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_controlled_inline.h` | X | M | 39 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_eat.h` | X | M | 38 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_eat_drag.h` | X | M | 27 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_eat_drag_inline.h` | X | M | 119 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_eat_eat.h` | X | M | 28 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_eat_eat_inline.h` | X | M | 92 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_eat_inline.h` | X | M | 290 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_find_enemy.h` | X | M | 20 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_find_enemy_angry.h` | X | M | 20 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_find_enemy_angry_inline.h` | X | M | 30 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_find_enemy_inline.h` | X | M | 44 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_find_enemy_look.h` | X | M | 37 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_find_enemy_look_inline.h` | X | M | 117 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_find_enemy_run.h` | X | M | 24 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_find_enemy_run_inline.h` | X | M | 68 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_find_enemy_walk.h` | X | M | 18 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_find_enemy_walk_inline.h` | X | M | 9 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_hear_danger_sound.h` | X | M | 21 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_hear_danger_sound_inline.h` | X | M | 106 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_hear_int_sound.h` | X | M | 23 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_hear_int_sound_inline.h` | X | M | 87 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_help_sound.h` | X | M | 25 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_help_sound_inline.h` | X | M | 88 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_hitted.h` | X | M | 21 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_hitted_hide.h` | X | M | 24 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_hitted_hide_inline.h` | X | M | 51 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_hitted_inline.h` | X | M | 48 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_hitted_moveout.h` | X | M | 33 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_hitted_moveout_inline.h` | X | M | 68 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_home_point_attack.h` | X | M | 33 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_home_point_attack_inline.h` | X | M | 177 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_home_point_danger.h` | X | M | 32 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_home_point_danger_inline.h` | X | M | 192 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_home_point_rest.h` | X | M | 24 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_home_point_rest_inline.h` | X | M | 47 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_move.h` | X | M | 20 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_panic.h` | X | M | 23 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_panic_inline.h` | X | M | 85 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_panic_run.h` | X | M | 21 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_panic_run_inline.h` | X | M | 42 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_rest.h` | X | M | 30 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_rest_fun.h` | X | M | 28 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_rest_fun_inline.h` | X | M | 86 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_rest_idle.h` | X | M | 24 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_rest_idle_inline.h` | X | M | 141 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_rest_inline.h` | X | M | 146 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_rest_sleep.h` | X | M | 23 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_rest_sleep_inline.h` | X | M | 42 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_rest_walk_graph.h` | X | M | 18 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_rest_walk_graph_inline.h` | X | M | 16 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_smart_terrain_task.h` | X | M | 27 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_smart_terrain_task_graph_walk.h` | X | M | 22 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_smart_terrain_task_graph_walk_inline.h` | X | M | 62 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_smart_terrain_task_inline.h` | X | X | 184 | 1 | 1 | 0 | 0 |
| `ai/monsters/states/monster_state_squad_rest.h` | X | M | 30 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_squad_rest_follow.h` | X | M | 32 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_squad_rest_follow_inline.h` | X | M | 96 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_squad_rest_inline.h` | X | M | 87 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_steal.h` | X | M | 28 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/monster_state_steal_inline.h` | X | M | 80 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/state_custom_action.h` | X | M | 22 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/state_custom_action_inline.h` | X | M | 42 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/state_custom_action_look.h` | X | M | 22 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/state_custom_action_look_inline.h` | X | M | 43 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/state_data.h` | X | M | 95 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/state_hide_from_point.h` | X | M | 22 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/state_hide_from_point_inline.h` | X | M | 57 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/state_hit_object.h` | X | M | 28 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/state_hit_object_inline.h` | X | M | 91 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/state_look_point.h` | X | M | 23 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/state_look_point_inline.h` | X | M | 46 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/state_look_unprotected_area.h` | X | M | 28 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/state_look_unprotected_area_inline.h` | X | M | 66 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/state_move_around_point.h` | X | M | 23 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/state_move_around_point_inline.h` | X | M | 43 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/state_move_to_point.h` | X | M | 39 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/state_move_to_point_inline.h` | X | M | 132 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/state_move_to_restrictor.h` | X | M | 21 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/state_move_to_restrictor_inline.h` | X | M | 44 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/state_test_look_actor.h` | X | M | 36 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/state_test_look_actor_inline.h` | X | M | 41 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/state_test_state.h` | X | M | 36 | 0 | 0 | 0 | 0 |
| `ai/monsters/states/state_test_state_inline.h` | X | M | 137 | 0 | 0 | 0 | 0 |
| `ai/monsters/steering/steering_behaviour.cpp` | X | M | 307 | 0 | 0 | 0 | 0 |
| `ai/monsters/steering/steering_behaviour.h` | X | M | 324 | 0 | 0 | 0 | 0 |
| `ai/monsters/steering/steering_behaviour_alignment.h` | X | M | 32 | 0 | 0 | 0 | 0 |
| `ai/monsters/steering/steering_behaviour_base.h` | X | M | 39 | 0 | 0 | 0 | 0 |
| `ai/monsters/steering/steering_behaviour_base_inline.h` | X | M | 19 | 0 | 0 | 0 | 0 |
| `ai/monsters/steering/steering_behaviour_cohesion.h` | X | M | 32 | 0 | 0 | 0 | 0 |
| `ai/monsters/steering/steering_behaviour_separation.h` | X | M | 32 | 0 | 0 | 0 | 0 |
| `ai/monsters/telekinesis.cpp` | X | M | 236 | 0 | 0 | 0 | 0 |
| `ai/monsters/telekinesis.h` | X | M | 76 | 0 | 0 | 0 | 0 |
| `ai/monsters/telekinesis_inline.h` | X | M | 157 | 0 | 0 | 0 | 0 |
| `ai/monsters/telekinetic_object.cpp` | X | M | 322 | 0 | 0 | 0 | 0 |
| `ai/monsters/telekinetic_object.h` | X | M | 82 | 0 | 0 | 0 | 0 |
| `ai/monsters/tushkano/tushkano.cpp` | X | D | 90 | 0 | 1 | 0 | 0 |
| `ai/monsters/tushkano/tushkano.h` | X | D | 21 | 0 | 0 | 0 | 0 |
| `ai/monsters/tushkano/tushkano_script.cpp` | X | X | 15 | 0 | 1 | 0 | 0 |
| `ai/monsters/tushkano/tushkano_state_manager.cpp` | X | X | 83 | 0 | 1 | 0 | 0 |
| `ai/monsters/tushkano/tushkano_state_manager.h` | X | M | 17 | 0 | 0 | 0 | 0 |
| `ai/monsters/zombie/zombie.cpp` | X | D | 232 | 0 | 1 | 0 | 2 |
| `ai/monsters/zombie/zombie.h` | X | D | 59 | 0 | 0 | 0 | 0 |
| `ai/monsters/zombie/zombie_script.cpp` | X | X | 15 | 0 | 1 | 0 | 0 |
| `ai/monsters/zombie/zombie_state_attack_run.h` | X | M | 28 | 0 | 0 | 0 | 0 |
| `ai/monsters/zombie/zombie_state_attack_run_inline.h` | X | M | 123 | 0 | 0 | 0 | 0 |
| `ai/monsters/zombie/zombie_state_manager.cpp` | X | X | 74 | 0 | 1 | 0 | 0 |
| `ai/monsters/zombie/zombie_state_manager.h` | X | M | 17 | 0 | 0 | 0 | 0 |
| `ai/movement/abstract_location_selector.h` | M | M | 58 | 0 | 0 | 0 | 0 |
| `ai/movement/abstract_location_selector_inline.h` | M | M | 117 | 0 | 0 | 0 | 0 |
| `ai/movement/abstract_path_manager.h` | M | M | 69 | 0 | 0 | 0 | 0 |
| `ai/movement/abstract_path_manager_inline.h` | M | M | 151 | 0 | 0 | 0 | 0 |
| `ai/movement/detail_path_builder.h` | M | M | 70 | 0 | 0 | 0 | 0 |
| `ai/movement/detail_path_manager.cpp` | M | M | 243 | 0 | 0 | 0 | 0 |
| `ai/movement/detail_path_manager.h` | M | M | 248 | 0 | 0 | 0 | 0 |
| `ai/movement/detail_path_manager_inline.h` | M | M | 166 | 0 | 0 | 0 | 0 |
| `ai/movement/detail_path_manager_smooth.cpp` | M | M | 883 | 0 | 0 | 0 | 0 |
| `ai/movement/detail_path_manager_space.h` | M | M | 32 | 0 | 0 | 0 | 0 |
| `ai/movement/game_location_selector.h` | M | M | 50 | 0 | 0 | 0 | 0 |
| `ai/movement/game_location_selector_inline.h` | M | M | 178 | 0 | 0 | 0 | 0 |
| `ai/movement/game_path_manager.h` | M | M | 33 | 0 | 0 | 0 | 0 |
| `ai/movement/game_path_manager_inline.h` | M | M | 55 | 0 | 0 | 0 | 0 |
| `ai/movement/level_location_selector.h` | M | M | 36 | 0 | 0 | 0 | 0 |
| `ai/movement/level_location_selector_inline.h` | M | M | 42 | 0 | 0 | 0 | 0 |
| `ai/movement/level_path_builder.h` | M | M | 116 | 0 | 0 | 0 | 0 |
| `ai/movement/level_path_manager.h` | M | M | 37 | 0 | 0 | 0 | 0 |
| `ai/movement/level_path_manager_inline.h` | M | M | 109 | 0 | 0 | 0 | 0 |
| `ai/movement/location_manager.cpp` | M | M | 35 | 0 | 0 | 0 | 2 |
| `ai/movement/location_manager.h` | M | M | 32 | 0 | 0 | 0 | 0 |
| `ai/movement/location_manager_inline.h` | M | M | 19 | 0 | 0 | 0 | 0 |
| `ai/movement/movement_manager.cpp` | M | M | 452 | 0 | 0 | 0 | 0 |
| `ai/movement/movement_manager.h` | M | M | 261 | 0 | 0 | 0 | 0 |
| `ai/movement/movement_manager_game.cpp` | M | M | 222 | 0 | 0 | 0 | 0 |
| `ai/movement/movement_manager_impl.h` | M | M | 10 | 0 | 0 | 0 | 0 |
| `ai/movement/movement_manager_inline.h` | M | M | 102 | 0 | 0 | 0 | 0 |
| `ai/movement/movement_manager_level.cpp` | M | M | 102 | 0 | 0 | 0 | 0 |
| `ai/movement/movement_manager_patrol.cpp` | M | M | 136 | 0 | 0 | 0 | 0 |
| `ai/movement/movement_manager_physic.cpp` | M | M | 399 | 0 | 0 | 0 | 0 |
| `ai/movement/movement_manager_space.h` | M | M | 22 | 0 | 0 | 0 | 0 |
| `ai/movement/patrol_path_manager.cpp` | M | M | 401 | 0 | 0 | 0 | 0 |
| `ai/movement/patrol_path_manager.h` | M | M | 86 | 0 | 0 | 0 | 0 |
| `ai/movement/patrol_path_manager_inline.h` | M | M | 93 | 0 | 0 | 0 | 0 |
| `ai/movement/restricted_object.cpp` | M | M | 428 | 0 | 0 | 0 | 0 |
| `ai/movement/restricted_object.h` | M | M | 86 | 0 | 0 | 0 | 0 |
| `ai/movement/restricted_object_inline.h` | M | M | 32 | 0 | 0 | 0 | 0 |
| `ai/movement/step_manager.cpp` | M | M | 505 | 0 | 0 | 0 | 6 |
| `ai/movement/step_manager.h` | M | M | 66 | 0 | 0 | 0 | 0 |
| `ai/movement/step_manager_defs.h` | M | M | 48 | 0 | 0 | 0 | 0 |
| `ai/moving_objects/moving_object.cpp` | M | M | 49 | 0 | 0 | 0 | 0 |
| `ai/moving_objects/moving_object.h` | M | M | 68 | 0 | 0 | 0 | 0 |
| `ai/moving_objects/moving_object_inline.h` | M | M | 63 | 0 | 0 | 0 | 0 |
| `ai/moving_objects/moving_objects.cpp` | M | M | 66 | 0 | 0 | 0 | 0 |
| `ai/moving_objects/moving_objects.h` | M | M | 125 | 0 | 0 | 0 | 0 |
| `ai/moving_objects/moving_objects_dynamic.cpp` | M | M | 551 | 0 | 0 | 0 | 0 |
| `ai/moving_objects/moving_objects_dynamic_collision.cpp` | M | M | 276 | 0 | 0 | 0 | 0 |
| `ai/moving_objects/moving_objects_impl.h` | M | M | 25 | 0 | 0 | 0 | 0 |
| `ai/moving_objects/moving_objects_inline.h` | M | M | 14 | 0 | 0 | 0 | 0 |
| `ai/moving_objects/moving_objects_static.cpp` | M | M | 159 | 0 | 0 | 0 | 0 |
| `ai/moving_objects/obstacles_query.cpp` | M | M | 153 | 0 | 0 | 0 | 0 |
| `ai/moving_objects/obstacles_query.h` | M | M | 66 | 0 | 0 | 0 | 0 |
| `ai/moving_objects/obstacles_query_inline.h` | M | M | 94 | 0 | 0 | 0 | 0 |
| `ai/mt_config.h` | M | M | 23 | 0 | 0 | 0 | 0 |
| `ai/object_handler/object_actions.cpp` | M | X | 894 | 4 | 3 | 0 | 0 |
| `ai/object_handler/object_actions.h` | M | M | 396 | 0 | 0 | 0 | 0 |
| `ai/object_handler/object_actions_inline.h` | M | M | 89 | 0 | 0 | 0 | 0 |
| `ai/object_handler/object_handler.cpp` | M | X | 361 | 2 | 3 | 0 | 3 |
| `ai/object_handler/object_handler.h` | M | M | 95 | 0 | 0 | 0 | 0 |
| `ai/object_handler/object_handler_inline.h` | M | M | 19 | 0 | 0 | 0 | 0 |
| `ai/object_handler/object_handler_planner.cpp` | M | X | 622 | 1 | 2 | 0 | 0 |
| `ai/object_handler/object_handler_planner.h` | M | X | 85 | 0 | 1 | 0 | 0 |
| `ai/object_handler/object_handler_planner_impl.h` | M | M | 35 | 0 | 0 | 0 | 0 |
| `ai/object_handler/object_handler_planner_inline.h` | M | M | 19 | 0 | 0 | 0 | 0 |
| `ai/object_handler/object_handler_planner_missile.cpp` | M | X | 101 | 0 | 1 | 0 | 0 |
| `ai/object_handler/object_handler_planner_weapon.cpp` | M | X | 393 | 0 | 1 | 0 | 0 |
| `ai/object_handler/object_handler_space.h` | M | M | 106 | 0 | 0 | 0 | 0 |
| `ai/object_handler/object_property_evaluators.cpp` | M | X | 211 | 1 | 3 | 0 | 0 |
| `ai/object_handler/object_property_evaluators.h` | M | M | 210 | 0 | 0 | 0 | 0 |
| `ai/object_handler/object_property_evaluators_inline.h` | M | M | 30 | 0 | 0 | 0 | 0 |
| `ai/phantom/phantom.cpp` | D | D | 424 | 1 | 2 | 0 | 12 |
| `ai/phantom/phantom.h` | D | D | 93 | 0 | 0 | 0 | 0 |
| `ai/position_prediction.h` | M | M | 52 | 0 | 0 | 0 | 0 |
| `ai/restrictions/space_restriction.cpp` | M | M | 337 | 0 | 0 | 0 | 0 |
| `ai/restrictions/space_restriction.h` | M | M | 91 | 0 | 0 | 0 | 0 |
| `ai/restrictions/space_restriction_abstract.h` | M | M | 42 | 0 | 0 | 0 | 0 |
| `ai/restrictions/space_restriction_abstract_inline.h` | M | M | 74 | 0 | 0 | 0 | 0 |
| `ai/restrictions/space_restriction_base.cpp` | M | M | 55 | 0 | 0 | 0 | 0 |
| `ai/restrictions/space_restriction_base.h` | M | M | 42 | 0 | 0 | 0 | 0 |
| `ai/restrictions/space_restriction_base_inline.h` | M | M | 14 | 0 | 0 | 0 | 0 |
| `ai/restrictions/space_restriction_bridge.cpp` | M | M | 115 | 0 | 0 | 0 | 0 |
| `ai/restrictions/space_restriction_bridge.h` | M | M | 47 | 0 | 0 | 0 | 0 |
| `ai/restrictions/space_restriction_bridge_inline.h` | M | M | 135 | 0 | 0 | 0 | 0 |
| `ai/restrictions/space_restriction_composition.cpp` | M | X | 211 | 1 | 1 | 0 | 0 |
| `ai/restrictions/space_restriction_composition.h` | M | M | 57 | 0 | 0 | 0 | 0 |
| `ai/restrictions/space_restriction_composition_inline.h` | M | M | 26 | 0 | 0 | 0 | 0 |
| `ai/restrictions/space_restriction_holder.cpp` | M | X | 223 | 0 | 1 | 0 | 0 |
| `ai/restrictions/space_restriction_holder.h` | M | M | 64 | 0 | 0 | 0 | 0 |
| `ai/restrictions/space_restriction_holder_inline.h` | M | M | 19 | 0 | 0 | 0 | 0 |
| `ai/restrictions/space_restriction_inline.h` | M | M | 62 | 0 | 0 | 0 | 0 |
| `ai/restrictions/space_restriction_manager.cpp` | M | M | 310 | 0 | 0 | 0 | 0 |
| `ai/restrictions/space_restriction_manager.h` | M | M | 82 | 0 | 0 | 0 | 0 |
| `ai/restrictions/space_restriction_manager_inline.h` | M | M | 25 | 0 | 0 | 0 | 0 |
| `ai/restrictions/space_restriction_shape.cpp` | M | X | 206 | 0 | 1 | 0 | 0 |
| `ai/restrictions/space_restriction_shape.h` | M | M | 48 | 0 | 0 | 0 | 0 |
| `ai/restrictions/space_restriction_shape_inline.h` | M | M | 53 | 0 | 0 | 0 | 0 |
| `ai/sight/aimers_base.cpp` | M | M | 205 | 0 | 0 | 0 | 0 |
| `ai/sight/aimers_base.h` | M | M | 53 | 0 | 0 | 0 | 0 |
| `ai/sight/aimers_base_inline.h` | M | M | 76 | 0 | 0 | 0 | 0 |
| `ai/sight/aimers_bone.h` | M | M | 45 | 0 | 0 | 0 | 0 |
| `ai/sight/aimers_bone_inline.h` | M | M | 98 | 0 | 0 | 0 | 0 |
| `ai/sight/aimers_weapon.cpp` | M | M | 115 | 0 | 0 | 0 | 3 |
| `ai/sight/aimers_weapon.h` | M | M | 54 | 0 | 0 | 0 | 0 |
| `ai/sight/aimers_weapon_inline.h` | M | M | 19 | 0 | 0 | 0 | 0 |
| `ai/sight/control_action.h` | M | M | 31 | 0 | 0 | 0 | 0 |
| `ai/sight/control_action_inline.h` | M | M | 29 | 0 | 0 | 0 | 0 |
| `ai/sight/sight_action.cpp` | M | X | 459 | 0 | 1 | 0 | 0 |
| `ai/sight/sight_action.h` | M | M | 100 | 0 | 0 | 0 | 0 |
| `ai/sight/sight_action_inline.h` | M | M | 94 | 0 | 0 | 0 | 0 |
| `ai/sight/sight_control_action.h` | M | M | 34 | 0 | 0 | 0 | 0 |
| `ai/sight/sight_control_action_inline.h` | M | M | 27 | 0 | 0 | 0 | 0 |
| `ai/sight/sight_manager.cpp` | M | X | 860 | 0 | 1 | 2 | 9 |
| `ai/sight/sight_manager.h` | M | M | 134 | 0 | 0 | 0 | 0 |
| `ai/sight/sight_manager_inline.h` | M | M | 57 | 0 | 0 | 0 | 0 |
| `ai/sight/sight_manager_space.h` | M | M | 30 | 0 | 0 | 0 | 0 |
| `ai/sight/sight_manager_target.cpp` | M | X | 249 | 0 | 1 | 0 | 0 |
| `ai/sound/ai_sounds.cpp` | M | M | 19 | 0 | 0 | 0 | 0 |
| `ai/sound/sound_collection_storage.cpp` | M | M | 43 | 0 | 0 | 0 | 0 |
| `ai/sound/sound_collection_storage.h` | M | M | 58 | 0 | 0 | 0 | 0 |
| `ai/sound/sound_collection_storage_inline.h` | M | M | 19 | 0 | 0 | 0 | 0 |
| `ai/sound/sound_player.cpp` | M | M | 583 | 0 | 0 | 0 | 0 |
| `ai/sound/sound_player.h` | M | M | 162 | 0 | 0 | 0 | 0 |
| `ai/sound/sound_player_inline.h` | M | M | 84 | 0 | 0 | 0 | 0 |
| `ai/stalker/ai_stalker.cpp` | X | D | 2076 | 1 | 2 | 0 | 67 |
| `ai/stalker/ai_stalker.h` | X | D | 868 | 0 | 0 | 0 | 0 |
| `ai/stalker/ai_stalker_alife.cpp` | X | X | 433 | 1 | 3 | 0 | 2 |
| `ai/stalker/ai_stalker_cover.cpp` | X | X | 346 | 0 | 1 | 0 | 0 |
| `ai/stalker/ai_stalker_debug.cpp` | X | X | 1807 | 1 | 2 | 6 | 7 |
| `ai/stalker/ai_stalker_events.cpp` | X | X | 167 | 0 | 2 | 0 | 0 |
| `ai/stalker/ai_stalker_feel.cpp` | X | X | 92 | 0 | 1 | 0 | 0 |
| `ai/stalker/ai_stalker_fire.cpp` | X | X | 1329 | 4 | 3 | 0 | 2 |
| `ai/stalker/ai_stalker_impl.h` | X | M | 42 | 0 | 0 | 0 | 0 |
| `ai/stalker/ai_stalker_inline.h` | X | M | 174 | 0 | 0 | 0 | 0 |
| `ai/stalker/ai_stalker_misc.cpp` | X | X | 226 | 2 | 2 | 0 | 0 |
| `ai/stalker/ai_stalker_script.cpp` | X | X | 173 | 0 | 1 | 0 | 0 |
| `ai/stalker/ai_stalker_script_entity.cpp` | X | X | 341 | 3 | 3 | 0 | 0 |
| `ai/stalker/ai_stalker_space.h` | X | M | 193 | 0 | 0 | 0 | 0 |
| `ai/stalker/cover_evaluators.cpp` | X | X | 375 | 1 | 1 | 0 | 0 |
| `ai/stalker/cover_evaluators.h` | X | M | 198 | 0 | 0 | 0 | 0 |
| `ai/stalker/cover_evaluators_inline.h` | X | M | 143 | 0 | 0 | 0 | 0 |
| `ai/stalker/dynamic_obstacles_avoider.cpp` | X | X | 49 | 0 | 1 | 0 | 0 |
| `ai/stalker/dynamic_obstacles_avoider.h` | X | M | 27 | 0 | 0 | 0 | 0 |
| `ai/stalker/dynamic_obstacles_avoider_inline.h` | X | M | 10 | 0 | 0 | 0 | 0 |
| `ai/stalker/refreshable_obstacles_query.h` | X | M | 30 | 0 | 0 | 0 | 0 |
| `ai/stalker/refreshable_obstacles_query_inline.h` | X | M | 24 | 0 | 0 | 0 | 0 |
| `ai/stalker/restricted_object_obstacle.cpp` | X | M | 104 | 0 | 0 | 0 | 0 |
| `ai/stalker/restricted_object_obstacle.h` | X | M | 50 | 0 | 0 | 0 | 0 |
| `ai/stalker/smart_cover_animation_planner.cpp` | X | X | 298 | 0 | 1 | 1 | 0 |
| `ai/stalker/smart_cover_animation_planner.h` | X | M | 91 | 0 | 0 | 0 | 0 |
| `ai/stalker/smart_cover_animation_planner_inline.h` | X | M | 47 | 0 | 0 | 0 | 0 |
| `ai/stalker/smart_cover_animation_selector.cpp` | X | X | 206 | 0 | 1 | 0 | 0 |
| `ai/stalker/smart_cover_animation_selector.h` | X | M | 74 | 0 | 0 | 0 | 0 |
| `ai/stalker/smart_cover_animation_selector_inline.h` | X | M | 18 | 0 | 0 | 0 | 0 |
| `ai/stalker/smart_cover_default_behaviour_planner.cpp` | X | X | 78 | 0 | 1 | 0 | 0 |
| `ai/stalker/smart_cover_default_behaviour_planner.hpp` | X | M | 50 | 0 | 0 | 0 | 0 |
| `ai/stalker/smart_cover_default_behaviour_planner_inline.hpp` | X | M | 20 | 0 | 0 | 0 | 0 |
| `ai/stalker/smart_cover_evaluators.cpp` | X | X | 317 | 0 | 1 | 0 | 0 |
| `ai/stalker/smart_cover_evaluators.h` | X | M | 232 | 0 | 0 | 0 | 0 |
| `ai/stalker/smart_cover_loophole_planner_actions.cpp` | X | X | 523 | 0 | 1 | 0 | 0 |
| `ai/stalker/smart_cover_loophole_planner_actions.h` | X | M | 206 | 0 | 0 | 0 | 0 |
| `ai/stalker/smart_cover_loophole_planner_actions_inline.h` | X | M | 16 | 0 | 0 | 0 | 0 |
| `ai/stalker/smart_cover_planner_actions.cpp` | X | X | 183 | 0 | 1 | 0 | 0 |
| `ai/stalker/smart_cover_planner_actions.h` | X | M | 101 | 0 | 0 | 0 | 0 |
| `ai/stalker/smart_cover_planner_actions_inline.h` | X | M | 16 | 0 | 0 | 0 | 0 |
| `ai/stalker/smart_cover_planner_target_provider.cpp` | X | X | 115 | 0 | 1 | 0 | 0 |
| `ai/stalker/smart_cover_planner_target_provider.h` | X | M | 89 | 0 | 0 | 0 | 0 |
| `ai/stalker/smart_cover_planner_target_selector.cpp` | X | X | 125 | 0 | 1 | 0 | 0 |
| `ai/stalker/smart_cover_planner_target_selector.h` | X | M | 49 | 0 | 0 | 0 | 0 |
| `ai/stalker/smart_cover_planner_target_selector_inline.h` | X | M | 17 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_alife_actions.cpp` | X | X | 183 | 0 | 2 | 0 | 0 |
| `ai/stalker/stalker_alife_actions.h` | X | M | 47 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_alife_planner.cpp` | X | X | 88 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_alife_planner.h` | X | M | 28 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_alife_task_actions.cpp` | X | X | 286 | 0 | 2 | 0 | 0 |
| `ai/stalker/stalker_alife_task_actions.h` | X | M | 49 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_animation_callbacks.cpp` | X | X | 238 | 0 | 1 | 0 | 9 |
| `ai/stalker/stalker_animation_data.cpp` | X | M | 18 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_animation_data.h` | X | M | 30 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_animation_data_storage.cpp` | X | M | 61 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_animation_data_storage.h` | X | M | 34 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_animation_data_storage_inline.h` | X | M | 19 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_animation_global.cpp` | X | X | 82 | 0 | 2 | 0 | 0 |
| `ai/stalker/stalker_animation_head.cpp` | X | X | 50 | 1 | 2 | 0 | 0 |
| `ai/stalker/stalker_animation_legs.cpp` | X | X | 282 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_animation_manager.cpp` | X | X | 120 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_animation_manager.h` | X | M | 254 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_animation_manager_debug.cpp` | X | X | 225 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_animation_manager_impl.h` | X | M | 56 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_animation_manager_inline.h` | X | M | 72 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_animation_manager_update.cpp` | X | X | 319 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_animation_names.cpp` | X | M | 69 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_animation_names.h` | X | M | 32 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_animation_offsets.cpp` | X | M | 37 | 0 | 0 | 0 | 1 |
| `ai/stalker/stalker_animation_offsets.hpp` | X | M | 38 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_animation_pair.cpp` | X | X | 316 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_animation_pair.h` | X | M | 116 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_animation_pair_inline.h` | X | M | 78 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_animation_script.cpp` | X | X | 96 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_animation_script.h` | X | M | 34 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_animation_script_inline.h` | X | M | 54 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_animation_state.cpp` | X | M | 29 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_animation_state.h` | X | M | 38 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_animation_state_inline.h` | X | M | 10 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_animation_torso.cpp` | X | X | 374 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_anomaly_actions.cpp` | X | X | 166 | 2 | 4 | 0 | 0 |
| `ai/stalker/stalker_anomaly_actions.h` | X | M | 48 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_anomaly_planner.cpp` | X | X | 65 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_anomaly_planner.h` | X | M | 28 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_base_action.cpp` | X | X | 34 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_base_action.h` | X | X | 36 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_combat_action_base.cpp` | X | X | 320 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_combat_action_base.h` | X | M | 42 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_combat_actions.cpp` | X | X | 1433 | 1 | 2 | 0 | 0 |
| `ai/stalker/stalker_combat_actions.h` | X | M | 336 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_combat_actions_inline.h` | X | M | 15 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_combat_planner.cpp` | X | X | 563 | 1 | 2 | 0 | 0 |
| `ai/stalker/stalker_combat_planner.h` | X | M | 49 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_danger_by_sound_actions.cpp` | X | X | 145 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_danger_by_sound_actions.h` | X | M | 92 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_danger_by_sound_planner.cpp` | X | X | 50 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_danger_by_sound_planner.h` | X | M | 31 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_danger_grenade_actions.cpp` | X | X | 273 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_danger_grenade_actions.h` | X | M | 95 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_danger_grenade_planner.cpp` | X | X | 105 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_danger_grenade_planner.h` | X | M | 35 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_danger_in_direction_actions.cpp` | X | X | 412 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_danger_in_direction_actions.h` | X | M | 98 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_danger_in_direction_planner.cpp` | X | X | 95 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_danger_in_direction_planner.h` | X | M | 31 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_danger_planner.cpp` | X | X | 110 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_danger_planner.h` | X | M | 33 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_danger_planner_inline.h` | X | M | 10 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_danger_property_evaluators.cpp` | X | X | 347 | 1 | 1 | 0 | 0 |
| `ai/stalker/stalker_danger_property_evaluators.h` | X | M | 162 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_danger_unknown_actions.cpp` | X | X | 158 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_danger_unknown_actions.h` | X | M | 63 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_danger_unknown_planner.cpp` | X | X | 93 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_danger_unknown_planner.h` | X | M | 36 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_death_actions.cpp` | X | X | 132 | 1 | 2 | 0 | 0 |
| `ai/stalker/stalker_death_actions.h` | X | M | 30 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_death_planner.cpp` | X | X | 54 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_death_planner.h` | X | M | 27 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_decision_space.h` | X | M | 229 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_get_distance_actions.cpp` | X | X | 142 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_get_distance_actions.h` | X | M | 44 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_get_distance_planner.cpp` | X | X | 66 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_get_distance_planner.h` | X | M | 29 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_kill_wounded_actions.cpp` | X | X | 374 | 1 | 2 | 0 | 0 |
| `ai/stalker/stalker_kill_wounded_actions.h` | X | M | 94 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_kill_wounded_planner.cpp` | X | X | 131 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_kill_wounded_planner.h` | X | M | 33 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_low_cover_actions.cpp` | X | X | 182 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_low_cover_actions.h` | X | M | 79 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_low_cover_planner.cpp` | X | X | 98 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_low_cover_planner.h` | X | M | 35 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_movement_manager_base.cpp` | X | X | 797 | 0 | 1 | 0 | 1 |
| `ai/stalker/stalker_movement_manager_base.h` | X | X | 144 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_movement_manager_base_inline.h` | X | M | 113 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_movement_manager_obstacles.cpp` | X | X | 283 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_movement_manager_obstacles.h` | X | M | 110 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_movement_manager_obstacles_inline.h` | X | M | 19 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_movement_manager_obstacles_path.cpp` | X | X | 183 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_movement_manager_smart_cover.cpp` | X | X | 586 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_movement_manager_smart_cover.h` | X | M | 193 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_movement_manager_smart_cover_fov_range.cpp` | X | X | 137 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_movement_manager_smart_cover_inline.h` | X | M | 62 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_movement_manager_smart_cover_loopholes.cpp` | X | X | 710 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_movement_manager_space.h` | X | M | 73 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_movement_params.cpp` | X | M | 260 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_movement_params.h` | X | M | 142 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_movement_params_inline.h` | X | M | 73 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_movement_restriction.h` | X | M | 33 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_movement_restriction_inline.h` | X | M | 35 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_planner.cpp` | X | X | 186 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_planner.h` | X | M | 52 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_planner_inline.h` | X | M | 13 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_property_evaluators.cpp` | X | X | 589 | 1 | 1 | 4 | 0 |
| `ai/stalker/stalker_property_evaluators.h` | X | X | 356 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_property_evaluators_inline.h` | X | M | 10 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_search_actions.cpp` | X | X | 265 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_search_actions.h` | X | M | 77 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_search_planner.cpp` | X | X | 82 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_search_planner.h` | X | M | 34 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_sound_data.cpp` | X | X | 24 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_sound_data.h` | X | M | 27 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_sound_data_inline.h` | X | M | 22 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_sound_data_visitor.cpp` | X | X | 59 | 0 | 1 | 0 | 0 |
| `ai/stalker/stalker_sound_data_visitor.h` | X | M | 29 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_sound_data_visitor_inline.h` | X | M | 22 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_velocity_collection.cpp` | X | M | 57 | 0 | 0 | 0 | 19 |
| `ai/stalker/stalker_velocity_collection.h` | X | M | 28 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_velocity_collection_inline.h` | X | M | 73 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_velocity_holder.cpp` | X | M | 27 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_velocity_holder.h` | X | M | 34 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_velocity_holder_inline.h` | X | M | 19 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_voice_warmup.cpp` | X | M | 83 | 0 | 0 | 0 | 0 |
| `ai/stalker/stalker_voice_warmup.h` | X | M | 42 | 0 | 0 | 0 | 0 |
| `ai/stalker/static_obstacles_avoider.cpp` | X | X | 120 | 0 | 1 | 0 | 0 |
| `ai/stalker/static_obstacles_avoider.h` | X | M | 60 | 0 | 0 | 0 | 0 |
| `ai/stalker/static_obstacles_avoider_inline.h` | X | M | 43 | 0 | 0 | 0 | 0 |
| `ai/trader/ai_trader.cpp` | D | D | 377 | 1 | 2 | 0 | 2 |
| `ai/trader/ai_trader.h` | D | D | 136 | 0 | 0 | 0 | 0 |
| `ai/trader/ai_trader_script.cpp` | D | X | 14 | 0 | 1 | 0 | 0 |
| `ai/trader/trader_animation.cpp` | D | X | 150 | 0 | 1 | 0 | 0 |
| `ai/trader/trader_animation.h` | D | M | 48 | 0 | 0 | 0 | 0 |
| `ai/weighted_random.cpp` | M | M | 126 | 0 | 0 | 0 | 0 |
| `ai/weighted_random.h` | M | M | 23 | 0 | 0 | 0 | 0 |
| `alife/alife_abstract_registry.h` | X | M | 39 | 0 | 0 | 0 | 0 |
| `alife/alife_abstract_registry_inline.h` | X | M | 65 | 0 | 0 | 0 | 0 |
| `alife/alife_combat_manager.cpp` | X | M | 514 | 0 | 0 | 0 | 0 |
| `alife/alife_combat_manager.h` | X | M | 56 | 0 | 0 | 0 | 0 |
| `alife/alife_combat_manager_inline.h` | X | M | 17 | 0 | 0 | 0 | 0 |
| `alife/alife_communication_manager.cpp` | X | M | 965 | 0 | 0 | 0 | 0 |
| `alife/alife_communication_manager.h` | X | M | 110 | 0 | 0 | 0 | 0 |
| `alife/alife_communication_manager_inline.h` | X | M | 10 | 0 | 0 | 0 | 0 |
| `alife/alife_communication_space.h` | X | M | 24 | 0 | 0 | 0 | 0 |
| `alife/alife_graph_registry.cpp` | X | X | 274 | 1 | 0 | 0 | 0 |
| `alife/alife_graph_registry.h` | X | M | 86 | 0 | 0 | 0 | 0 |
| `alife/alife_graph_registry_inline.h` | X | M | 63 | 0 | 0 | 0 | 0 |
| `alife/alife_group_registry.cpp` | X | X | 49 | 2 | 0 | 0 | 0 |
| `alife/alife_group_registry.h` | X | M | 35 | 0 | 0 | 0 | 0 |
| `alife/alife_group_registry_inline.h` | X | M | 12 | 0 | 0 | 0 | 0 |
| `alife/alife_host_notify.h` | X | M | 29 | 0 | 0 | 0 | 0 |
| `alife/alife_interaction_manager.cpp` | X | M | 224 | 0 | 0 | 0 | 0 |
| `alife/alife_interaction_manager.h` | X | M | 36 | 0 | 0 | 0 | 0 |
| `alife/alife_interaction_manager_inline.h` | X | M | 10 | 0 | 0 | 0 | 0 |
| `alife/alife_level_registry.h` | X | M | 40 | 0 | 0 | 0 | 0 |
| `alife/alife_level_registry_inline.h` | X | M | 66 | 0 | 0 | 0 | 0 |
| `alife/alife_object_registry.cpp` | X | M | 149 | 0 | 0 | 0 | 0 |
| `alife/alife_object_registry.h` | X | M | 41 | 0 | 0 | 0 | 0 |
| `alife/alife_object_registry_inline.h` | X | M | 57 | 0 | 0 | 0 | 0 |
| `alife/alife_online_prefetch.cpp` | X | M | 129 | 0 | 0 | 0 | 7 |
| `alife/alife_online_prefetch.h` | X | M | 22 | 0 | 0 | 0 | 0 |
| `alife/alife_registry_container.cpp` | X | M | 58 | 0 | 0 | 0 | 0 |
| `alife/alife_registry_container.h` | X | M | 35 | 0 | 0 | 0 | 0 |
| `alife/alife_registry_container_composition.h` | X | M | 93 | 0 | 0 | 0 | 0 |
| `alife/alife_registry_container_inline.h` | X | M | 26 | 0 | 0 | 0 | 0 |
| `alife/alife_registry_container_space.h` | X | M | 16 | 0 | 0 | 0 | 0 |
| `alife/alife_registry_wrapper.h` | X | M | 98 | 0 | 0 | 0 | 0 |
| `alife/alife_registry_wrappers.h` | X | M | 69 | 0 | 0 | 0 | 0 |
| `alife/alife_schedule_registry.cpp` | X | M | 33 | 0 | 0 | 0 | 0 |
| `alife/alife_schedule_registry.h` | X | M | 71 | 0 | 0 | 0 | 0 |
| `alife/alife_schedule_registry_inline.h` | X | M | 40 | 0 | 0 | 0 | 0 |
| `alife/alife_simulator.cpp` | X | M | 143 | 0 | 0 | 0 | 1 |
| `alife/alife_simulator.h` | X | M | 41 | 0 | 0 | 0 | 0 |
| `alife/alife_simulator_base.cpp` | X | X | 382 | 3 | 0 | 0 | 1 |
| `alife/alife_simulator_base.h` | X | M | 131 | 0 | 0 | 0 | 0 |
| `alife/alife_simulator_base2.cpp` | X | M | 103 | 0 | 0 | 0 | 0 |
| `alife/alife_simulator_base_inline.h` | X | M | 195 | 0 | 0 | 0 | 0 |
| `alife/alife_simulator_header.cpp` | X | M | 36 | 0 | 0 | 0 | 0 |
| `alife/alife_simulator_header.h` | X | M | 29 | 0 | 0 | 0 | 0 |
| `alife/alife_simulator_header_inline.h` | X | M | 13 | 0 | 0 | 0 | 0 |
| `alife/alife_simulator_script.cpp` | X | X | 616 | 4 | 0 | 0 | 0 |
| `alife/alife_smart_terrain_registry.cpp` | X | X | 34 | 2 | 0 | 0 | 0 |
| `alife/alife_smart_terrain_registry.h` | X | M | 33 | 0 | 0 | 0 | 0 |
| `alife/alife_smart_terrain_registry_inline.h` | X | M | 18 | 0 | 0 | 0 | 0 |
| `alife/alife_smart_terrain_task.cpp` | X | M | 128 | 0 | 0 | 0 | 0 |
| `alife/alife_smart_terrain_task.h` | X | M | 52 | 0 | 0 | 0 | 0 |
| `alife/alife_smart_terrain_task_inline.h` | X | M | 56 | 0 | 0 | 0 | 0 |
| `alife/alife_smart_terrain_task_script.cpp` | X | M | 28 | 0 | 0 | 0 | 0 |
| `alife/alife_spawn_registry.cpp` | X | M | 209 | 0 | 0 | 0 | 0 |
| `alife/alife_spawn_registry.h` | X | M | 84 | 0 | 0 | 0 | 0 |
| `alife/alife_spawn_registry_header.cpp` | X | M | 24 | 0 | 0 | 0 | 0 |
| `alife/alife_spawn_registry_header.h` | X | M | 33 | 0 | 0 | 0 | 0 |
| `alife/alife_spawn_registry_header_inline.h` | X | M | 16 | 0 | 0 | 0 | 0 |
| `alife/alife_spawn_registry_inline.h` | X | M | 45 | 0 | 0 | 0 | 0 |
| `alife/alife_spawn_registry_spawn.cpp` | X | M | 151 | 0 | 0 | 0 | 0 |
| `alife/alife_storage_manager.cpp` | X | M | 312 | 0 | 0 | 0 | 0 |
| `alife/alife_storage_manager.h` | X | M | 43 | 0 | 0 | 0 | 0 |
| `alife/alife_storage_manager_inline.h` | X | M | 16 | 0 | 0 | 0 | 0 |
| `alife/alife_story_registry.cpp` | X | M | 35 | 0 | 0 | 0 | 0 |
| `alife/alife_story_registry.h` | X | M | 32 | 0 | 0 | 0 | 0 |
| `alife/alife_story_registry_inline.h` | X | M | 47 | 0 | 0 | 0 | 0 |
| `alife/alife_surge_manager.cpp` | X | M | 70 | 0 | 0 | 0 | 0 |
| `alife/alife_surge_manager.h` | X | M | 38 | 0 | 0 | 0 | 0 |
| `alife/alife_surge_manager_inline.h` | X | M | 12 | 0 | 0 | 0 | 0 |
| `alife/alife_switch_manager.cpp` | X | X | 300 | 1 | 0 | 0 | 0 |
| `alife/alife_switch_manager.h` | X | M | 51 | 0 | 0 | 0 | 0 |
| `alife/alife_switch_manager_inline.h` | X | M | 34 | 0 | 0 | 0 | 2 |
| `alife/alife_time_manager.cpp` | X | M | 46 | 0 | 0 | 0 | 4 |
| `alife/alife_time_manager.h` | X | M | 41 | 0 | 0 | 0 | 0 |
| `alife/alife_time_manager_inline.h` | X | M | 34 | 0 | 0 | 0 | 0 |
| `alife/alife_update_manager.cpp` | X | X | 822 | 3 | 0 | 0 | 5 |
| `alife/alife_update_manager.h` | X | M | 71 | 0 | 0 | 0 | 0 |
| `alife/objects/alife_anomalous_zone.cpp` | X | X | 150 | 1 | 0 | 0 | 0 |
| `alife/objects/alife_creature_abstract.cpp` | X | M | 45 | 0 | 0 | 0 | 1 |
| `alife/objects/alife_dynamic_object.cpp` | X | M | 288 | 0 | 0 | 0 | 0 |
| `alife/objects/alife_group_abstract.cpp` | X | M | 214 | 0 | 0 | 0 | 0 |
| `alife/objects/alife_human_abstract.cpp` | X | M | 116 | 0 | 0 | 0 | 0 |
| `alife/objects/alife_human_brain_save.h` | X | M | 89 | 0 | 0 | 0 | 0 |
| `alife/objects/alife_human_brain_script.cpp` | X | M | 22 | 0 | 0 | 0 | 0 |
| `alife/objects/alife_human_object_handler.cpp` | X | M | 50 | 0 | 0 | 0 | 0 |
| `alife/objects/alife_human_object_handler.h` | X | M | 59 | 0 | 0 | 0 | 0 |
| `alife/objects/alife_human_object_handler_inline.h` | X | M | 22 | 0 | 0 | 0 | 0 |
| `alife/objects/alife_human_object_handler_save.h` | X | M | 651 | 0 | 0 | 0 | 0 |
| `alife/objects/alife_monster_abstract.cpp` | X | M | 317 | 0 | 0 | 0 | 0 |
| `alife/objects/alife_monster_base.cpp` | X | M | 48 | 0 | 0 | 0 | 3 |
| `alife/objects/alife_monster_brain_script.cpp` | X | M | 32 | 0 | 0 | 0 | 0 |
| `alife/objects/alife_monster_detail_path_manager.cpp` | X | M | 278 | 0 | 0 | 0 | 0 |
| `alife/objects/alife_monster_detail_path_manager.h` | X | M | 86 | 0 | 0 | 0 | 0 |
| `alife/objects/alife_monster_detail_path_manager_inline.h` | X | M | 35 | 0 | 0 | 0 | 0 |
| `alife/objects/alife_monster_detail_path_manager_script.cpp` | X | M | 36 | 0 | 0 | 0 | 0 |
| `alife/objects/alife_monster_movement_manager.cpp` | X | M | 61 | 0 | 0 | 0 | 0 |
| `alife/objects/alife_monster_movement_manager.h` | X | M | 59 | 0 | 0 | 0 | 0 |
| `alife/objects/alife_monster_movement_manager_inline.h` | X | M | 35 | 0 | 0 | 0 | 0 |
| `alife/objects/alife_monster_movement_manager_script.cpp` | X | M | 33 | 0 | 0 | 0 | 0 |
| `alife/objects/alife_monster_patrol_path_manager.cpp` | X | M | 208 | 0 | 0 | 0 | 0 |
| `alife/objects/alife_monster_patrol_path_manager.h` | X | M | 73 | 0 | 0 | 0 | 0 |
| `alife/objects/alife_monster_patrol_path_manager_inline.h` | X | M | 54 | 0 | 0 | 0 | 0 |
| `alife/objects/alife_monster_patrol_path_manager_script.cpp` | X | M | 42 | 0 | 0 | 0 | 0 |
| `alife/objects/alife_object.cpp` | X | X | 239 | 2 | 0 | 0 | 2 |
| `alife/objects/alife_online_offline_group.cpp` | X | M | 382 | 0 | 0 | 0 | 0 |
| `alife/objects/alife_online_offline_group_brain.cpp` | X | M | 58 | 0 | 0 | 0 | 0 |
| `alife/objects/alife_online_offline_group_brain.h` | X | M | 52 | 0 | 0 | 0 | 0 |
| `alife/objects/alife_online_offline_group_brain_inline.h` | X | M | 22 | 0 | 0 | 0 | 0 |
| `alife/objects/alife_smart_zone.cpp` | X | M | 32 | 0 | 0 | 0 | 0 |
| `alife/objects/alife_trader.cpp` | X | X | 49 | 1 | 0 | 0 | 0 |
| `alife/objects/alife_trader_abstract.cpp` | X | X | 278 | 1 | 0 | 0 | 0 |
| `alife/safe_map_iterator.h` | X | M | 49 | 0 | 0 | 0 | 0 |
| `alife/safe_map_iterator_inline.h` | X | M | 133 | 0 | 0 | 0 | 0 |
| `alife/saved_game_wrapper.cpp` | X | X | 195 | 1 | 0 | 0 | 0 |
| `alife/saved_game_wrapper.h` | X | M | 42 | 0 | 0 | 0 | 0 |
| `alife/saved_game_wrapper_inline.h` | X | M | 15 | 0 | 0 | 0 | 0 |
| `alife/saved_game_wrapper_script.cpp` | X | M | 34 | 0 | 0 | 0 | 0 |
| `alife/server_entity_wrapper.cpp` | X | M | 107 | 0 | 0 | 0 | 0 |
| `alife/server_entity_wrapper.h` | X | M | 31 | 0 | 0 | 0 | 0 |
| `alife/server_entity_wrapper_inline.h` | X | M | 17 | 0 | 0 | 0 | 0 |
| `console/console_commands.cpp` | M | X | 2968 | 6 | 4 | 14 | 0 |
| `console/console_commands_net.cpp` | M | M | 625 | 0 | 0 | 2 | 0 |
| `debug/ObjectDump.cpp` | M | M | 100 | 0 | 0 | 0 | 0 |
| `debug/ObjectDump.h` | M | M | 14 | 0 | 0 | 0 | 0 |
| `debug/PHDebug.cpp` | M | M | 1051 | 0 | 0 | 0 | 0 |
| `debug/PHDebug.h` | M | M | 118 | 0 | 0 | 0 | 0 |
| `debug/ai/LevelGraphDebugRender.cpp` | M | X | 884 | 6 | 4 | 0 | 0 |
| `debug/ai/LevelGraphDebugRender.hpp` | M | M | 44 | 0 | 0 | 0 | 0 |
| `debug/ai/ai_debug.h` | M | M | 50 | 0 | 0 | 0 | 0 |
| `debug/ai/ai_debug_variables.cpp` | M | M | 97 | 0 | 0 | 0 | 0 |
| `debug/ai/ai_debug_variables.h` | M | M | 15 | 0 | 0 | 0 | 0 |
| `debug/ai/ai_trace.cpp` | M | M | 113 | 0 | 0 | 0 | 0 |
| `debug/ai/ai_trace.h` | M | M | 30 | 0 | 0 | 0 | 0 |
| `debug/ai/dbg_draw_frustum.cpp` | M | M | 150 | 0 | 0 | 0 | 0 |
| `debug/ai/debug_text_tree.cpp` | M | M | 191 | 0 | 0 | 0 | 0 |
| `debug/ai/debug_text_tree.h` | M | M | 111 | 0 | 0 | 0 | 0 |
| `debug/ai/debug_text_tree_inline.h` | M | M | 126 | 0 | 0 | 0 | 0 |
| `debug/debug_renderer.cpp` | M | M | 123 | 0 | 0 | 0 | 0 |
| `debug/debug_renderer.h` | M | M | 36 | 0 | 0 | 0 | 0 |
| `debug/debug_renderer_inline.h` | M | M | 32 | 0 | 0 | 0 | 0 |
| `debug/level_debug.cpp` | M | M | 367 | 0 | 0 | 0 | 0 |
| `debug/level_debug.h` | M | M | 269 | 0 | 0 | 0 | 0 |
| `effects/ActorEffector.cpp` | M | M | 464 | 0 | 0 | 0 | 32 |
| `effects/ActorEffector.h` | M | M | 178 | 0 | 0 | 0 | 0 |
| `effects/ActorEffector_script.cpp` | M | M | 32 | 0 | 0 | 0 | 0 |
| `effects/AnselManager.cpp` | M | M | 219 | 0 | 0 | 4 | 0 |
| `effects/AnselManager.h` | M | M | 41 | 0 | 0 | 0 | 0 |
| `effects/CameraEffector.cpp` | M | M | 2 | 0 | 0 | 0 | 0 |
| `effects/CameraEffector.h` | M | M | 41 | 0 | 0 | 0 | 0 |
| `effects/CameraFirstEye.cpp` | M | M | 95 | 0 | 0 | 0 | 0 |
| `effects/CameraFirstEye.h` | M | M | 31 | 0 | 0 | 0 | 0 |
| `effects/CameraLook.cpp` | M | M | 231 | 0 | 0 | 3 | 4 |
| `effects/CameraLook.h` | M | M | 63 | 0 | 0 | 0 | 0 |
| `effects/DynamicHeightMap.cpp` | M | M | 228 | 0 | 0 | 0 | 0 |
| `effects/DynamicHeightMap.h` | M | M | 82 | 0 | 0 | 0 | 0 |
| `effects/EffectorBobbing.cpp` | M | M | 192 | 0 | 0 | 1 | 6 |
| `effects/EffectorBobbing.h` | M | M | 45 | 0 | 0 | 0 | 0 |
| `effects/EffectorFall.cpp` | M | M | 41 | 0 | 0 | 0 | 0 |
| `effects/EffectorFall.h` | M | M | 24 | 0 | 0 | 0 | 0 |
| `effects/EffectorShot.cpp` | M | M | 204 | 0 | 0 | 0 | 0 |
| `effects/EffectorShot.h` | M | M | 82 | 0 | 0 | 0 | 0 |
| `effects/EffectorShotX.cpp` | M | M | 73 | 0 | 0 | 0 | 0 |
| `effects/EffectorShotX.h` | M | M | 22 | 0 | 0 | 0 | 0 |
| `effects/EffectorZoomInertion.cpp` | M | M | 137 | 0 | 0 | 0 | 12 |
| `effects/EffectorZoomInertion.h` | M | X | 50 | 0 | 1 | 0 | 0 |
| `effects/ParticlesObject.cpp` | M | M | 393 | 0 | 0 | 0 | 0 |
| `effects/ParticlesObject.h` | M | M | 78 | 0 | 0 | 0 | 0 |
| `effects/PostprocessAnimator.cpp` | M | M | 117 | 0 | 0 | 0 | 0 |
| `effects/PostprocessAnimator.h` | M | M | 48 | 0 | 0 | 0 | 0 |
| `effects/SleepEffector.cpp` | M | M | 84 | 0 | 0 | 0 | 0 |
| `effects/SleepEffector.h` | M | M | 47 | 0 | 0 | 0 | 0 |
| `effects/event_particles.cpp` | M | X | 825 | 0 | 1 | 0 | 27 |
| `effects/event_particles.h` | M | M | 50 | 0 | 0 | 0 | 0 |
| `effects/pp_effector_custom.cpp` | M | M | 86 | 0 | 0 | 3 | 0 |
| `effects/pp_effector_custom.h` | M | M | 106 | 0 | 0 | 0 | 10 |
| `effects/pp_effector_distance.cpp` | M | M | 29 | 0 | 0 | 0 | 2 |
| `effects/pp_effector_distance.h` | M | M | 26 | 0 | 0 | 0 | 0 |
| `effects/world_fire.cpp` | M | X | 1231 | 4 | 1 | 0 | 59 |
| `effects/world_fire.h` | M | M | 31 | 0 | 0 | 0 | 0 |
| `effects/zone_effector.cpp` | M | M | 92 | 0 | 0 | 2 | 7 |
| `effects/zone_effector.h` | M | M | 29 | 0 | 0 | 0 | 0 |
| `entities/InfoPortionDefs.h` | X | M | 29 | 0 | 0 | 0 | 0 |
| `entities/ItemListTypes.h` | X | M | 60 | 0 | 0 | 0 | 0 |
| `entities/PHNetState.h` | X | M | 5 | 0 | 0 | 0 | 0 |
| `entities/PHSynchronize.h` | X | M | 5 | 0 | 0 | 0 | 0 |
| `entities/PropertiesListHelper.h` | X | M | 108 | 0 | 0 | 0 | 0 |
| `entities/PropertiesListTypes.h` | X | M | 838 | 0 | 0 | 0 | 0 |
| `entities/ShapeData.h` | X | M | 33 | 0 | 0 | 0 | 0 |
| `entities/ai_sounds.h` | X | M | 5 | 0 | 0 | 0 | 0 |
| `entities/alife_human_brain.cpp` | X | X | 104 | 0 | 1 | 0 | 0 |
| `entities/alife_human_brain.h` | X | M | 55 | 0 | 0 | 0 | 0 |
| `entities/alife_human_brain_inline.h` | X | M | 22 | 0 | 0 | 0 | 0 |
| `entities/alife_monster_brain.cpp` | X | X | 220 | 0 | 1 | 0 | 1 |
| `entities/alife_monster_brain.h` | X | M | 75 | 0 | 0 | 0 | 0 |
| `entities/alife_monster_brain_inline.h` | X | M | 25 | 0 | 0 | 0 | 0 |
| `entities/alife_movement_manager_holder.h` | X | M | 27 | 0 | 0 | 0 | 0 |
| `entities/alife_space.cpp` | X | M | 64 | 0 | 0 | 0 | 0 |
| `entities/alife_space.h` | X | M | 5 | 0 | 0 | 0 | 0 |
| `entities/character_info.cpp` | X | X | 158 | 0 | 1 | 0 | 1 |
| `entities/character_info.h` | X | M | 125 | 0 | 0 | 0 | 0 |
| `entities/character_info_defs.h` | X | M | 31 | 0 | 0 | 0 | 0 |
| `entities/clsid_game.h` | X | M | 223 | 0 | 0 | 0 | 0 |
| `entities/game_base_space.h` | X | M | 42 | 0 | 0 | 0 | 0 |
| `entities/gametype_chooser.cpp` | X | M | 77 | 0 | 0 | 0 | 0 |
| `entities/gametype_chooser.h` | X | M | 36 | 0 | 0 | 0 | 0 |
| `entities/inventory_space.h` | X | M | 91 | 0 | 0 | 0 | 0 |
| `entities/object_factory.cpp` | X | M | 28 | 0 | 0 | 0 | 0 |
| `entities/object_factory.h` | X | M | 109 | 0 | 0 | 0 | 0 |
| `entities/object_factory_impl.h` | X | M | 47 | 0 | 0 | 0 | 0 |
| `entities/object_factory_inline.h` | X | M | 156 | 0 | 0 | 0 | 0 |
| `entities/object_factory_register.cpp` | X | X | 397 | 0 | 108 | 0 | 0 |
| `entities/object_factory_script.cpp` | X | M | 96 | 0 | 0 | 0 | 0 |
| `entities/object_factory_space.h` | X | M | 19 | 0 | 0 | 0 | 0 |
| `entities/object_factory_spawner.cpp` | X | M | 580 | 0 | 0 | 0 | 6 |
| `entities/object_factory_spawner.h` | X | M | 446 | 0 | 0 | 0 | 0 |
| `entities/object_item_abstract.h` | X | M | 35 | 0 | 0 | 0 | 0 |
| `entities/object_item_abstract_inline.h` | X | M | 22 | 0 | 0 | 0 | 0 |
| `entities/object_item_client_server.h` | X | M | 35 | 0 | 0 | 0 | 0 |
| `entities/object_item_client_server_inline.h` | X | M | 41 | 0 | 0 | 0 | 0 |
| `entities/object_item_script.cpp` | X | M | 135 | 0 | 0 | 0 | 0 |
| `entities/object_item_script.h` | X | M | 48 | 0 | 0 | 0 | 0 |
| `entities/object_item_single.h` | X | M | 46 | 0 | 0 | 0 | 0 |
| `entities/object_item_single_inline.h` | X | M | 55 | 0 | 0 | 0 | 0 |
| `entities/pch_script.cpp` | X | M | 3 | 0 | 0 | 0 | 0 |
| `entities/pch_script.h` | X | M | 14 | 0 | 0 | 0 | 0 |
| `entities/restriction_space.h` | X | M | 39 | 0 | 0 | 0 | 0 |
| `entities/script_fcolor_script.cpp` | X | M | 31 | 0 | 0 | 0 | 0 |
| `entities/script_flags_script.cpp` | X | M | 126 | 0 | 0 | 0 | 0 |
| `entities/script_fmatrix_script.cpp` | X | M | 159 | 0 | 0 | 0 | 0 |
| `entities/script_fvector_script.cpp` | X | M | 141 | 0 | 0 | 0 | 0 |
| `entities/script_ini_file.cpp` | X | M | 174 | 0 | 0 | 0 | 0 |
| `entities/script_ini_file.h` | X | M | 56 | 0 | 0 | 0 | 0 |
| `entities/script_ini_file_script.cpp` | X | M | 155 | 0 | 0 | 0 | 1 |
| `entities/script_net_packet_script.cpp` | X | M | 104 | 0 | 0 | 0 | 0 |
| `entities/script_properties_list_helper.cpp` | X | M | 584 | 0 | 0 | 0 | 0 |
| `entities/script_properties_list_helper.h` | X | M | 175 | 0 | 0 | 0 | 0 |
| `entities/script_properties_list_helper_script.cpp` | X | M | 344 | 0 | 0 | 0 | 0 |
| `entities/script_reader_script.cpp` | X | M | 50 | 0 | 0 | 0 | 0 |
| `entities/script_rtoken_list.h` | X | M | 32 | 0 | 0 | 0 | 0 |
| `entities/script_rtoken_list_inline.h` | X | M | 29 | 0 | 0 | 0 | 0 |
| `entities/script_rtoken_list_script.cpp` | X | M | 28 | 0 | 0 | 0 | 0 |
| `entities/script_token_list.cpp` | X | M | 84 | 0 | 0 | 0 | 0 |
| `entities/script_token_list.h` | X | M | 57 | 0 | 0 | 0 | 0 |
| `entities/script_token_list_script.cpp` | X | M | 32 | 0 | 0 | 0 | 0 |
| `entities/script_value.h` | X | M | 26 | 0 | 0 | 0 | 0 |
| `entities/script_value_container.h` | X | M | 24 | 0 | 0 | 0 | 0 |
| `entities/script_value_container_impl.h` | X | M | 35 | 0 | 0 | 0 | 0 |
| `entities/script_value_inline.h` | X | M | 18 | 0 | 0 | 0 | 0 |
| `entities/script_value_wrapper.h` | X | M | 83 | 0 | 0 | 0 | 0 |
| `entities/script_value_wrapper_inline.h` | X | M | 34 | 0 | 0 | 0 | 0 |
| `entities/shared_data.h` | X | M | 174 | 0 | 0 | 0 | 0 |
| `entities/smart_cast.cpp` | X | X | 29 | 0 | 3 | 0 | 0 |
| `entities/smart_cast.h` | X | M | 339 | 0 | 0 | 0 | 0 |
| `entities/smart_cast_impl0.h` | X | M | 63 | 0 | 0 | 0 | 0 |
| `entities/smart_cast_impl1.h` | X | M | 583 | 0 | 0 | 0 | 0 |
| `entities/smart_cast_impl2.h` | X | M | 27 | 0 | 0 | 0 | 0 |
| `entities/smart_cast_stats.cpp` | X | M | 165 | 0 | 0 | 0 | 0 |
| `entities/specific_character.cpp` | X | M | 169 | 0 | 0 | 0 | 1 |
| `entities/specific_character.h` | X | M | 138 | 0 | 0 | 0 | 0 |
| `entities/xml_str_id_loader.h` | X | M | 194 | 0 | 0 | 0 | 0 |
| `entities/xrEProps.h` | X | M | 183 | 0 | 0 | 0 | 0 |
| `entities/xrMessages.h` | X | M | 329 | 0 | 0 | 0 | 0 |
| `entities/xrServer_Factory.cpp` | X | M | 21 | 0 | 0 | 0 | 2 |
| `entities/xrServer_Object_Base.cpp` | X | X | 413 | 0 | 1 | 0 | 5 |
| `entities/xrServer_Object_Base.h` | X | M | 196 | 0 | 0 | 0 | 0 |
| `entities/xrServer_Objects.cpp` | X | D | 255 | 0 | 1 | 0 | 0 |
| `entities/xrServer_Objects.h` | X | D | 285 | 0 | 0 | 0 | 0 |
| `entities/xrServer_Objects_ALife.cpp` | X | D | 1993 | 0 | 2 | 0 | 10 |
| `entities/xrServer_Objects_ALife.h` | X | D | 859 | 0 | 1 | 0 | 2 |
| `entities/xrServer_Objects_ALife_All.h` | X | X | 16 | 0 | 2 | 0 | 0 |
| `entities/xrServer_Objects_ALife_Items.cpp` | X | D | 1049 | 0 | 1 | 0 | 29 |
| `entities/xrServer_Objects_ALife_Items.h` | X | D | 512 | 0 | 1 | 0 | 0 |
| `entities/xrServer_Objects_ALife_Items_script.cpp` | X | X | 128 | 0 | 1 | 0 | 0 |
| `entities/xrServer_Objects_ALife_Items_script2.cpp` | X | X | 105 | 0 | 1 | 0 | 0 |
| `entities/xrServer_Objects_ALife_Monsters.cpp` | X | D | 1986 | 1 | 2 | 0 | 46 |
| `entities/xrServer_Objects_ALife_Monsters.h` | X | D | 824 | 0 | 2 | 0 | 0 |
| `entities/xrServer_Objects_ALife_Monsters_script.cpp` | X | X | 88 | 0 | 1 | 0 | 0 |
| `entities/xrServer_Objects_ALife_Monsters_script2.cpp` | X | X | 53 | 0 | 1 | 0 | 0 |
| `entities/xrServer_Objects_ALife_Monsters_script3.cpp` | X | X | 97 | 0 | 1 | 0 | 0 |
| `entities/xrServer_Objects_ALife_Monsters_script4.cpp` | X | X | 120 | 0 | 1 | 0 | 0 |
| `entities/xrServer_Objects_ALife_script.cpp` | X | X | 136 | 0 | 1 | 0 | 0 |
| `entities/xrServer_Objects_ALife_script2.cpp` | X | X | 90 | 0 | 1 | 0 | 0 |
| `entities/xrServer_Objects_ALife_script3.cpp` | X | X | 48 | 0 | 1 | 0 | 0 |
| `entities/xrServer_Objects_Abstract.cpp` | X | M | 114 | 0 | 0 | 0 | 0 |
| `entities/xrServer_Objects_Abstract.h` | X | M | 170 | 0 | 0 | 0 | 0 |
| `entities/xrServer_Objects_Alife_Smartcovers.cpp` | X | M | 473 | 0 | 0 | 0 | 3 |
| `entities/xrServer_Objects_Alife_Smartcovers.h` | X | X | 99 | 0 | 1 | 0 | 0 |
| `entities/xrServer_Objects_Alife_Smartcovers_script.cpp` | X | M | 28 | 0 | 0 | 0 | 0 |
| `entities/xrServer_Objects_script.cpp` | X | X | 156 | 0 | 1 | 0 | 0 |
| `entities/xrServer_Objects_script2.cpp` | X | X | 26 | 0 | 1 | 0 | 0 |
| `entities/xrServer_Space.h` | X | M | 5 | 0 | 0 | 0 | 0 |
| `entities/xrServer_script_macroses.h` | X | M | 500 | 0 | 0 | 0 | 0 |
| `game/game_base.cpp` | D | M | 279 | 0 | 0 | 0 | 0 |
| `game/game_base.h` | D | M | 221 | 0 | 0 | 0 | 0 |
| `game/game_base_kill_type.h` | D | M | 34 | 0 | 0 | 0 | 0 |
| `game/game_base_script.cpp` | D | M | 94 | 0 | 0 | 0 | 0 |
| `game/game_cl_base.cpp` | D | M | 503 | 0 | 0 | 0 | 0 |
| `game/game_cl_base.h` | D | X | 122 | 0 | 1 | 0 | 0 |
| `game/game_cl_base_script.cpp` | D | M | 33 | 0 | 0 | 0 | 0 |
| `game/game_cl_single.cpp` | D | D | 93 | 1 | 2 | 1 | 0 |
| `game/game_cl_single.h` | D | D | 38 | 0 | 0 | 0 | 0 |
| `game/game_sv_base.cpp` | D | X | 1269 | 1 | 0 | 0 | 0 |
| `game/game_sv_base.h` | D | M | 275 | 0 | 0 | 0 | 0 |
| `game/game_sv_base_console_vars.cpp` | D | M | 2 | 0 | 0 | 0 | 0 |
| `game/game_sv_base_console_vars.h` | D | M | 2 | 0 | 0 | 0 | 0 |
| `game/game_sv_base_script.cpp` | D | M | 93 | 0 | 0 | 0 | 0 |
| `game/game_sv_event_queue.cpp` | D | M | 203 | 0 | 0 | 0 | 0 |
| `game/game_sv_event_queue.h` | D | M | 39 | 0 | 0 | 0 | 0 |
| `game/game_sv_item_respawner.cpp` | D | X | 378 | 1 | 0 | 0 | 0 |
| `game/game_sv_item_respawner.h` | D | M | 69 | 0 | 0 | 0 | 0 |
| `game/game_sv_single.cpp` | D | D | 802 | 12 | 2 | 0 | 2 |
| `game/game_sv_single.h` | D | D | 122 | 0 | 0 | 0 | 0 |
| `game/game_type.cpp` | D | M | 19 | 0 | 0 | 0 | 0 |
| `game/game_type.h` | D | M | 6 | 0 | 0 | 0 | 0 |
| `game/player_account.cpp` | D | M | 15 | 0 | 0 | 0 | 0 |
| `game/player_account.h` | D | M | 22 | 0 | 0 | 0 | 0 |
| `gameplay/InfoPortion.cpp` | D | M | 119 | 0 | 0 | 0 | 1 |
| `gameplay/InfoPortion.h` | D | M | 89 | 0 | 0 | 0 | 0 |
| `gameplay/dialogs/AI_PhraseDialogManager.cpp` | D | X | 92 | 1 | 1 | 0 | 0 |
| `gameplay/dialogs/AI_PhraseDialogManager.h` | D | M | 38 | 0 | 0 | 0 | 0 |
| `gameplay/dialogs/Phrase.cpp` | D | M | 25 | 0 | 0 | 0 | 0 |
| `gameplay/dialogs/Phrase.h` | D | M | 45 | 0 | 0 | 0 | 0 |
| `gameplay/dialogs/PhraseDialog.cpp` | D | M | 335 | 0 | 0 | 1 | 1 |
| `gameplay/dialogs/PhraseDialog.h` | D | M | 146 | 0 | 0 | 0 | 0 |
| `gameplay/dialogs/PhraseDialogDefs.h` | D | M | 12 | 0 | 0 | 0 | 0 |
| `gameplay/dialogs/PhraseDialogManager.cpp` | D | M | 109 | 0 | 0 | 0 | 0 |
| `gameplay/dialogs/PhraseDialogManager.h` | D | M | 41 | 0 | 0 | 0 | 0 |
| `gameplay/dialogs/PhraseDialog_script.cpp` | D | M | 37 | 0 | 0 | 0 | 0 |
| `gameplay/dialogs/PhraseScript.cpp` | D | M | 192 | 0 | 0 | 4 | 0 |
| `gameplay/dialogs/PhraseScript.h` | D | M | 72 | 0 | 0 | 0 | 0 |
| `gameplay/encyclopedia/encyclopedia_article.cpp` | D | M | 150 | 0 | 0 | 0 | 4 |
| `gameplay/encyclopedia/encyclopedia_article.h` | D | M | 66 | 0 | 0 | 0 | 0 |
| `gameplay/encyclopedia/encyclopedia_article_defs.h` | D | M | 49 | 0 | 0 | 0 | 0 |
| `gameplay/map/map_location.cpp` | D | X | 956 | 1 | 2 | 8 | 0 |
| `gameplay/map/map_location.h` | D | M | 167 | 0 | 0 | 0 | 0 |
| `gameplay/map/map_location_defs.h` | D | M | 33 | 0 | 0 | 0 | 0 |
| `gameplay/map/map_manager.cpp` | D | M | 320 | 0 | 0 | 1 | 0 |
| `gameplay/map/map_manager.h` | D | M | 44 | 0 | 0 | 0 | 0 |
| `gameplay/news/game_news.cpp` | D | M | 64 | 0 | 0 | 0 | 0 |
| `gameplay/news/game_news.h` | D | M | 27 | 0 | 0 | 0 | 0 |
| `gameplay/relations/character_community.cpp` | D | M | 67 | 0 | 0 | 0 | 0 |
| `gameplay/relations/character_community.h` | D | M | 68 | 0 | 0 | 0 | 0 |
| `gameplay/relations/character_rank.cpp` | D | M | 70 | 0 | 0 | 0 | 0 |
| `gameplay/relations/character_rank.h` | D | M | 68 | 0 | 0 | 0 | 0 |
| `gameplay/relations/character_reputation.cpp` | D | M | 63 | 0 | 0 | 0 | 0 |
| `gameplay/relations/character_reputation.h` | D | M | 59 | 0 | 0 | 0 | 0 |
| `gameplay/relations/monster_community.cpp` | D | M | 53 | 0 | 0 | 0 | 0 |
| `gameplay/relations/monster_community.h` | D | M | 62 | 0 | 0 | 0 | 0 |
| `gameplay/relations/relation_registry.cpp` | D | M | 234 | 0 | 0 | 0 | 2 |
| `gameplay/relations/relation_registry.h` | D | M | 128 | 0 | 0 | 0 | 0 |
| `gameplay/relations/relation_registry_actions.cpp` | D | X | 362 | 4 | 1 | 1 | 21 |
| `gameplay/relations/relation_registry_defs.h` | D | M | 38 | 0 | 0 | 0 | 0 |
| `gameplay/relations/relation_registry_fights.cpp` | D | M | 84 | 0 | 0 | 0 | 1 |
| `gameplay/relations/relation_registry_inline.h` | D | M | 90 | 0 | 0 | 0 | 5 |
| `gameplay/statistics/actor_statistic_defs.h` | D | M | 32 | 0 | 0 | 0 | 0 |
| `gameplay/statistics/actor_statistic_mgr.cpp` | D | M | 162 | 0 | 0 | 0 | 0 |
| `gameplay/statistics/actor_statistic_mgr.h` | D | M | 21 | 0 | 0 | 0 | 0 |
| `gameplay/tasks/GameTask.cpp` | D | M | 711 | 0 | 0 | 5 | 0 |
| `gameplay/tasks/GameTask.h` | D | M | 219 | 0 | 0 | 0 | 0 |
| `gameplay/tasks/GameTaskDefs.h` | D | M | 67 | 0 | 0 | 0 | 0 |
| `gameplay/tasks/GameTask_script.cpp` | D | M | 105 | 0 | 0 | 0 | 0 |
| `gameplay/tasks/GametaskManager.cpp` | D | X | 431 | 0 | 1 | 0 | 0 |
| `gameplay/tasks/GametaskManager.h` | D | M | 63 | 0 | 0 | 0 | 0 |
| `ik/Dof7control.cpp` | M | M | 726 | 0 | 0 | 0 | 0 |
| `ik/Dof7control.h` | M | M | 206 | 0 | 0 | 0 | 0 |
| `ik/IKFoot.cpp` | M | M | 431 | 0 | 0 | 0 | 0 |
| `ik/IKFoot.h` | M | M | 85 | 0 | 0 | 0 | 0 |
| `ik/IKFoot_inl.h` | M | M | 44 | 0 | 0 | 0 | 0 |
| `ik/IKLimb.cpp` | M | M | 1265 | 0 | 0 | 0 | 0 |
| `ik/IKLimb.h` | M | M | 117 | 0 | 0 | 0 | 0 |
| `ik/IKLimbsController.cpp` | M | M | 383 | 0 | 0 | 0 | 0 |
| `ik/IKLimbsController.h` | M | M | 51 | 0 | 0 | 0 | 0 |
| `ik/aint.h` | M | M | 287 | 0 | 0 | 0 | 0 |
| `ik/eqn.h` | M | M | 136 | 0 | 0 | 0 | 0 |
| `ik/eulersolver.h` | M | M | 101 | 0 | 0 | 0 | 0 |
| `ik/ik_anim_state.cpp` | M | M | 110 | 0 | 0 | 0 | 0 |
| `ik/ik_anim_state.h` | M | M | 23 | 0 | 0 | 0 | 0 |
| `ik/ik_calculate_data.cpp` | M | M | 11 | 0 | 0 | 0 | 0 |
| `ik/ik_calculate_data.h` | M | M | 33 | 0 | 0 | 0 | 0 |
| `ik/ik_calculate_state.h` | M | M | 52 | 0 | 0 | 0 | 0 |
| `ik/ik_collide_data.h` | M | M | 49 | 0 | 0 | 0 | 0 |
| `ik/ik_dbg_matrix.cpp` | M | M | 62 | 0 | 0 | 0 | 0 |
| `ik/ik_dbg_matrix.h` | M | M | 54 | 0 | 0 | 0 | 0 |
| `ik/ik_foot_collider.cpp` | M | M | 398 | 0 | 0 | 0 | 0 |
| `ik/ik_foot_collider.h` | M | M | 67 | 0 | 0 | 0 | 0 |
| `ik/ik_limb_state.cpp` | M | M | 68 | 0 | 0 | 0 | 0 |
| `ik/ik_limb_state.h` | M | M | 84 | 0 | 0 | 0 | 0 |
| `ik/ik_limb_state_predict.h` | M | M | 10 | 0 | 0 | 0 | 0 |
| `ik/ik_object_shift.cpp` | M | M | 191 | 0 | 0 | 0 | 0 |
| `ik/ik_object_shift.h` | M | M | 32 | 0 | 0 | 0 | 0 |
| `ik/jtlimits.h` | M | M | 307 | 0 | 0 | 0 | 0 |
| `ik/limb.h` | M | M | 156 | 0 | 0 | 0 | 0 |
| `ik/math3d.cpp` | M | M | 1018 | 0 | 0 | 0 | 0 |
| `ik/math3d.h` | M | M | 236 | 0 | 0 | 0 | 0 |
| `ik/mathTrig.cpp` | M | M | 165 | 0 | 0 | 0 | 0 |
| `ik/mathTrig.h` | M | M | 87 | 0 | 0 | 0 | 0 |
| `ik/pose_extrapolation.cpp` | M | M | 95 | 0 | 0 | 0 | 0 |
| `ik/pose_extrapolation.h` | M | M | 62 | 0 | 0 | 0 | 0 |
| `inventory/Inventory.cpp` | M | X | 1513 | 1 | 0 | 6 | 3 |
| `inventory/Inventory.h` | M | M | 198 | 0 | 0 | 0 | 0 |
| `inventory/InventoryOwner.cpp` | M | X | 669 | 6 | 3 | 3 | 3 |
| `inventory/InventoryOwner.h` | M | X | 250 | 0 | 1 | 0 | 0 |
| `inventory/attachable_item.cpp` | M | M | 131 | 0 | 0 | 0 | 4 |
| `inventory/attachable_item.h` | M | M | 133 | 0 | 0 | 0 | 0 |
| `inventory/attachable_item_inline.h` | M | M | 58 | 0 | 0 | 0 | 0 |
| `inventory/attachment_owner.cpp` | M | M | 202 | 0 | 0 | 0 | 2 |
| `inventory/attachment_owner.h` | M | M | 43 | 0 | 0 | 0 | 0 |
| `inventory/eatable_item.cpp` | M | M | 198 | 0 | 0 | 1 | 4 |
| `inventory/eatable_item.h` | M | M | 47 | 0 | 0 | 0 | 0 |
| `inventory/eatable_item_object.cpp` | M | M | 163 | 0 | 0 | 0 | 0 |
| `inventory/eatable_item_object.h` | M | M | 79 | 0 | 0 | 0 | 0 |
| `inventory/inventory_item.cpp` | M | M | 1479 | 0 | 0 | 0 | 32 |
| `inventory/inventory_item.h` | M | M | 336 | 0 | 0 | 0 | 0 |
| `inventory/inventory_item_impl.h` | M | M | 19 | 0 | 0 | 0 | 0 |
| `inventory/inventory_item_inline.h` | M | M | 54 | 0 | 0 | 0 | 4 |
| `inventory/inventory_item_object.cpp` | M | D | 154 | 0 | 1 | 0 | 0 |
| `inventory/inventory_item_object.h` | M | D | 84 | 0 | 0 | 0 | 0 |
| `inventory/inventory_item_object_inline.h` | M | M | 10 | 0 | 0 | 0 | 0 |
| `inventory/inventory_owner_info.cpp` | M | M | 165 | 0 | 0 | 0 | 0 |
| `inventory/inventory_owner_inline.h` | M | M | 8 | 0 | 0 | 0 | 0 |
| `inventory/inventory_quickswitch.cpp` | M | M | 303 | 0 | 0 | 0 | 1 |
| `inventory/physic_item.cpp` | M | M | 163 | 0 | 0 | 0 | 0 |
| `inventory/physic_item.h` | M | M | 39 | 0 | 0 | 0 | 0 |
| `inventory/physic_item_inline.h` | M | M | 10 | 0 | 0 | 0 | 0 |
| `inventory/upgrades/inventory_item_upgrade.cpp` | M | X | 293 | 2 | 1 | 0 | 0 |
| `inventory/upgrades/inventory_upgrade.cpp` | M | M | 233 | 0 | 0 | 0 | 14 |
| `inventory/upgrades/inventory_upgrade.h` | M | M | 153 | 0 | 0 | 0 | 0 |
| `inventory/upgrades/inventory_upgrade_base.cpp` | M | M | 121 | 0 | 0 | 0 | 0 |
| `inventory/upgrades/inventory_upgrade_base.h` | M | M | 89 | 0 | 0 | 0 | 0 |
| `inventory/upgrades/inventory_upgrade_base_inline.h` | M | M | 23 | 0 | 0 | 0 | 0 |
| `inventory/upgrades/inventory_upgrade_group.cpp` | M | M | 158 | 0 | 0 | 0 | 1 |
| `inventory/upgrades/inventory_upgrade_group.h` | M | M | 57 | 0 | 0 | 0 | 0 |
| `inventory/upgrades/inventory_upgrade_group_inline.h` | M | M | 22 | 0 | 0 | 0 | 0 |
| `inventory/upgrades/inventory_upgrade_inline.h` | M | M | 36 | 0 | 0 | 0 | 0 |
| `inventory/upgrades/inventory_upgrade_manager.cpp` | M | M | 537 | 0 | 0 | 0 | 10 |
| `inventory/upgrades/inventory_upgrade_manager.h` | M | X | 127 | 0 | 1 | 0 | 0 |
| `inventory/upgrades/inventory_upgrade_manager_inline.h` | M | M | 20 | 0 | 0 | 0 | 0 |
| `inventory/upgrades/inventory_upgrade_property.cpp` | M | M | 66 | 0 | 0 | 0 | 5 |
| `inventory/upgrades/inventory_upgrade_property.h` | M | M | 60 | 0 | 0 | 0 | 0 |
| `inventory/upgrades/inventory_upgrade_property_inline.h` | M | M | 26 | 0 | 0 | 0 | 0 |
| `inventory/upgrades/inventory_upgrade_root.cpp` | M | M | 170 | 0 | 0 | 0 | 3 |
| `inventory/upgrades/inventory_upgrade_root.h` | M | M | 60 | 0 | 0 | 0 | 0 |
| `inventory/upgrades/inventory_upgrade_root_inline.h` | M | M | 21 | 0 | 0 | 0 | 0 |
| `items/artefacts/Artefact.cpp` | D | M | 614 | 0 | 0 | 0 | 18 |
| `items/artefacts/Artefact.h` | D | M | 155 | 0 | 0 | 0 | 0 |
| `items/artefacts/BastArtifact.cpp` | D | D | 275 | 2 | 1 | 0 | 6 |
| `items/artefacts/BastArtifact.h` | D | D | 77 | 0 | 0 | 0 | 0 |
| `items/artefacts/BlackDrops.cpp` | D | D | 13 | 0 | 1 | 0 | 0 |
| `items/artefacts/BlackDrops.h` | D | D | 22 | 0 | 0 | 0 | 0 |
| `items/artefacts/BlackGraviArtifact.cpp` | D | D | 228 | 0 | 1 | 0 | 4 |
| `items/artefacts/BlackGraviArtifact.h` | D | D | 59 | 0 | 1 | 0 | 0 |
| `items/artefacts/DummyArtifact.cpp` | D | D | 13 | 0 | 1 | 0 | 0 |
| `items/artefacts/DummyArtifact.h` | D | D | 22 | 0 | 0 | 0 | 0 |
| `items/artefacts/ElectricBall.cpp` | D | D | 20 | 0 | 1 | 0 | 0 |
| `items/artefacts/ElectricBall.h` | D | D | 23 | 0 | 0 | 0 | 0 |
| `items/artefacts/FadedBall.cpp` | D | D | 13 | 0 | 1 | 0 | 0 |
| `items/artefacts/FadedBall.h` | D | D | 22 | 0 | 0 | 0 | 0 |
| `items/artefacts/GalantineArtifact.cpp` | D | D | 12 | 0 | 1 | 0 | 0 |
| `items/artefacts/GalantineArtifact.h` | D | D | 22 | 0 | 0 | 0 | 0 |
| `items/artefacts/GraviArtifact.cpp` | D | D | 93 | 0 | 1 | 0 | 2 |
| `items/artefacts/GraviArtifact.h` | D | D | 27 | 0 | 0 | 0 | 0 |
| `items/artefacts/MercuryBall.cpp` | D | D | 50 | 0 | 1 | 0 | 3 |
| `items/artefacts/MercuryBall.h` | D | D | 59 | 0 | 0 | 0 | 0 |
| `items/artefacts/Needles.cpp` | D | M | 17 | 0 | 0 | 0 | 0 |
| `items/artefacts/Needles.h` | D | M | 18 | 0 | 0 | 0 | 0 |
| `items/artefacts/RustyHairArtifact.cpp` | D | D | 12 | 0 | 1 | 0 | 0 |
| `items/artefacts/RustyHairArtifact.h` | D | D | 22 | 0 | 0 | 0 | 0 |
| `items/artefacts/ThornArtifact.cpp` | D | D | 13 | 0 | 1 | 0 | 0 |
| `items/artefacts/ThornArtifact.h` | D | D | 22 | 0 | 0 | 0 | 0 |
| `items/artefacts/ZudaArtifact.cpp` | D | D | 13 | 0 | 1 | 0 | 0 |
| `items/artefacts/ZudaArtifact.h` | D | D | 22 | 0 | 0 | 0 | 0 |
| `items/artefacts/artefact_activation.cpp` | D | X | 241 | 1 | 0 | 0 | 3 |
| `items/artefacts/artefact_activation.h` | D | M | 66 | 0 | 0 | 0 | 0 |
| `items/artefacts/artefact_script.cpp` | D | X | 55 | 0 | 12 | 0 | 0 |
| `items/consumables/BottleItem.cpp` | D | D | 73 | 0 | 1 | 0 | 4 |
| `items/consumables/BottleItem.h` | D | D | 32 | 0 | 1 | 0 | 0 |
| `items/consumables/FoodItem.cpp` | D | D | 6 | 0 | 1 | 0 | 0 |
| `items/consumables/FoodItem.h` | D | D | 11 | 0 | 0 | 0 | 0 |
| `items/consumables/antirad.cpp` | D | D | 13 | 0 | 1 | 0 | 0 |
| `items/consumables/antirad.h` | D | D | 16 | 0 | 0 | 0 | 0 |
| `items/consumables/medkit.cpp` | D | D | 13 | 0 | 1 | 0 | 0 |
| `items/consumables/medkit.h` | D | D | 16 | 0 | 0 | 0 | 0 |
| `items/devices/AdvancedDetector.cpp` | D | D | 184 | 0 | 1 | 0 | 0 |
| `items/devices/AdvancedDetector.h` | D | D | 22 | 0 | 0 | 0 | 0 |
| `items/devices/CustomDetector.cpp` | D | M | 350 | 0 | 0 | 2 | 1 |
| `items/devices/CustomDetector.h` | D | X | 182 | 0 | 2 | 0 | 3 |
| `items/devices/EliteDetector.cpp` | D | D | 270 | 0 | 1 | 0 | 2 |
| `items/devices/EliteDetector.h` | D | D | 38 | 0 | 0 | 0 | 0 |
| `items/devices/SimpleDetector.cpp` | D | D | 171 | 0 | 1 | 0 | 2 |
| `items/devices/SimpleDetector.h` | D | D | 20 | 0 | 0 | 0 | 0 |
| `items/devices/Torch.cpp` | D | D | 588 | 2 | 2 | 6 | 5 |
| `items/devices/Torch.h` | D | D | 108 | 0 | 1 | 0 | 0 |
| `items/devices/flare.cpp` | D | D | 211 | 0 | 1 | 0 | 2 |
| `items/devices/flare.h` | D | D | 45 | 0 | 0 | 0 | 0 |
| `items/devices/torch_script.cpp` | D | X | 29 | 0 | 5 | 0 | 0 |
| `items/explosives/Explosive.cpp` | D | M | 843 | 0 | 0 | 1 | 0 |
| `items/explosives/Explosive.h` | D | M | 176 | 0 | 0 | 0 | 0 |
| `items/explosives/ExplosiveItem.cpp` | D | D | 91 | 0 | 1 | 0 | 5 |
| `items/explosives/ExplosiveItem.h` | D | D | 41 | 0 | 1 | 0 | 0 |
| `items/explosives/ExplosiveScript.cpp` | D | M | 15 | 0 | 0 | 0 | 0 |
| `items/explosives/wallmark_manager.cpp` | D | M | 447 | 0 | 0 | 0 | 4 |
| `items/explosives/wallmark_manager.h` | D | M | 26 | 0 | 0 | 0 | 0 |
| `items/hud/HudItem.cpp` | M | M | 536 | 0 | 0 | 6 | 1 |
| `items/hud/HudItem.h` | M | M | 191 | 0 | 0 | 0 | 0 |
| `items/hud/HudSound.cpp` | M | M | 305 | 0 | 0 | 0 | 6 |
| `items/hud/HudSound.h` | M | M | 98 | 0 | 0 | 0 | 0 |
| `items/hud/hud_item_object.cpp` | M | M | 85 | 0 | 0 | 0 | 0 |
| `items/hud/hud_item_object.h` | M | X | 41 | 0 | 1 | 0 | 0 |
| `items/hud/player_hud.cpp` | M | X | 1116 | 1 | 1 | 1 | 56 |
| `items/hud/player_hud.h` | M | M | 190 | 0 | 0 | 0 | 0 |
| `items/hud/player_hud_tune.cpp` | M | M | 321 | 0 | 0 | 0 | 0 |
| `items/hud/player_hud_tune.h` | M | M | 74 | 0 | 0 | 0 | 0 |
| `items/misc/InfoDocument.cpp` | D | D | 55 | 1 | 2 | 0 | 0 |
| `items/misc/InfoDocument.h` | D | D | 32 | 0 | 1 | 0 | 0 |
| `items/outfit/ActorBackpack.cpp` | D | D | 49 | 0 | 1 | 0 | 2 |
| `items/outfit/ActorBackpack.h` | D | D | 28 | 0 | 1 | 0 | 0 |
| `items/outfit/ActorHelmet.cpp` | D | D | 377 | 2 | 2 | 2 | 23 |
| `items/outfit/ActorHelmet.h` | D | D | 58 | 0 | 1 | 0 | 0 |
| `items/outfit/BoneProtections.cpp` | D | M | 138 | 0 | 0 | 0 | 6 |
| `items/outfit/BoneProtections.h` | D | M | 47 | 0 | 0 | 0 | 0 |
| `items/outfit/CustomOutfit.cpp` | D | X | 475 | 2 | 2 | 2 | 34 |
| `items/outfit/CustomOutfit.h` | D | X | 83 | 0 | 1 | 0 | 0 |
| `items/outfit/CustomOutfit_script.cpp` | D | X | 64 | 0 | 1 | 0 | 0 |
| `items/outfit/ExoOutfit.cpp` | D | D | 11 | 0 | 1 | 0 | 0 |
| `items/outfit/ExoOutfit.h` | D | D | 19 | 0 | 0 | 0 | 0 |
| `items/outfit/MilitaryOutfit.cpp` | D | D | 11 | 0 | 1 | 0 | 0 |
| `items/outfit/MilitaryOutfit.h` | D | D | 19 | 0 | 0 | 0 | 0 |
| `items/outfit/ScientificOutfit.cpp` | D | D | 11 | 0 | 1 | 0 | 0 |
| `items/outfit/ScientificOutfit.h` | D | D | 19 | 0 | 0 | 0 | 0 |
| `items/outfit/StalkerOutfit.cpp` | D | D | 15 | 0 | 1 | 0 | 0 |
| `items/outfit/StalkerOutfit.h` | D | D | 18 | 0 | 0 | 0 | 0 |
| `items/pda/PDA.cpp` | D | D | 222 | 1 | 1 | 0 | 2 |
| `items/pda/PDA.h` | D | D | 75 | 0 | 1 | 0 | 0 |
| `items/pda/PdaMsg.h` | D | M | 47 | 0 | 0 | 0 | 0 |
| `items/pda/pda_space.h` | D | M | 10 | 0 | 0 | 0 | 0 |
| `items/weapons/Bolt.cpp` | X | D | 62 | 0 | 1 | 0 | 0 |
| `items/weapons/Bolt.h` | X | D | 26 | 0 | 0 | 0 | 0 |
| `items/weapons/CameraRecoil.h` | X | M | 53 | 0 | 0 | 0 | 0 |
| `items/weapons/CustomRocket.cpp` | X | M | 679 | 0 | 0 | 0 | 14 |
| `items/weapons/CustomRocket.h` | X | M | 163 | 0 | 0 | 0 | 0 |
| `items/weapons/ExplosiveRocket.cpp` | X | D | 140 | 0 | 1 | 0 | 0 |
| `items/weapons/ExplosiveRocket.h` | X | D | 75 | 0 | 0 | 0 | 0 |
| `items/weapons/F1.h` | X | D | 16 | 0 | 0 | 0 | 0 |
| `items/weapons/Grenade.cpp` | X | M | 379 | 0 | 0 | 3 | 3 |
| `items/weapons/Grenade.h` | X | M | 75 | 0 | 0 | 0 | 0 |
| `items/weapons/GrenadeLauncher.cpp` | X | D | 26 | 0 | 1 | 0 | 1 |
| `items/weapons/GrenadeLauncher.h` | X | D | 32 | 0 | 1 | 0 | 0 |
| `items/weapons/Missile.cpp` | X | M | 872 | 0 | 0 | 6 | 11 |
| `items/weapons/Missile.h` | X | M | 121 | 0 | 0 | 0 | 0 |
| `items/weapons/RGD5.h` | X | D | 16 | 0 | 0 | 0 | 0 |
| `items/weapons/RocketLauncher.cpp` | X | X | 104 | 1 | 0 | 0 | 1 |
| `items/weapons/RocketLauncher.h` | X | M | 30 | 0 | 0 | 0 | 0 |
| `items/weapons/Scope.cpp` | X | D | 22 | 0 | 3 | 0 | 0 |
| `items/weapons/Scope.h` | X | D | 18 | 0 | 1 | 0 | 0 |
| `items/weapons/ShootingObject.cpp` | X | X | 525 | 0 | 2 | 2 | 29 |
| `items/weapons/ShootingObject.h` | X | M | 193 | 0 | 0 | 0 | 0 |
| `items/weapons/Silencer.cpp` | X | D | 18 | 0 | 1 | 0 | 0 |
| `items/weapons/Silencer.h` | X | D | 27 | 0 | 1 | 0 | 0 |
| `items/weapons/Weapon.cpp` | X | X | 2072 | 7 | 2 | 7 | 105 |
| `items/weapons/Weapon.h` | X | X | 542 | 0 | 2 | 0 | 3 |
| `items/weapons/WeaponAK74.cpp` | X | D | 6 | 0 | 1 | 0 | 0 |
| `items/weapons/WeaponAK74.h` | X | D | 17 | 0 | 1 | 0 | 0 |
| `items/weapons/WeaponAmmo.cpp` | X | D | 257 | 1 | 1 | 0 | 42 |
| `items/weapons/WeaponAmmo.h` | X | D | 82 | 0 | 1 | 0 | 0 |
| `items/weapons/WeaponAutomaticShotgun.cpp` | X | X | 268 | 1 | 0 | 0 | 2 |
| `items/weapons/WeaponAutomaticShotgun.h` | X | X | 46 | 0 | 2 | 0 | 0 |
| `items/weapons/WeaponBinoculars.cpp` | X | D | 172 | 0 | 1 | 0 | 1 |
| `items/weapons/WeaponBinoculars.h` | X | D | 48 | 0 | 0 | 0 | 0 |
| `items/weapons/WeaponBinocularsVision.cpp` | X | X | 321 | 0 | 1 | 4 | 2 |
| `items/weapons/WeaponBinocularsVision.h` | X | M | 57 | 0 | 0 | 0 | 0 |
| `items/weapons/WeaponCustomPistol.cpp` | X | M | 23 | 0 | 0 | 0 | 0 |
| `items/weapons/WeaponCustomPistol.h` | X | X | 17 | 0 | 1 | 0 | 0 |
| `items/weapons/WeaponDispersion.cpp` | X | M | 76 | 0 | 0 | 0 | 0 |
| `items/weapons/WeaponFN2000.cpp` | X | D | 6 | 0 | 1 | 0 | 0 |
| `items/weapons/WeaponFN2000.h` | X | D | 22 | 0 | 1 | 0 | 0 |
| `items/weapons/WeaponFORT.h` | X | D | 18 | 0 | 0 | 0 | 0 |
| `items/weapons/WeaponFire.cpp` | X | M | 158 | 0 | 0 | 2 | 0 |
| `items/weapons/WeaponGroza.cpp` | X | D | 6 | 0 | 1 | 0 | 0 |
| `items/weapons/WeaponGroza.h` | X | D | 16 | 0 | 1 | 0 | 0 |
| `items/weapons/WeaponHPSA.cpp` | X | D | 6 | 0 | 1 | 0 | 0 |
| `items/weapons/WeaponHPSA.h` | X | D | 23 | 0 | 0 | 0 | 0 |
| `items/weapons/WeaponHUD.h` | X | M | 129 | 0 | 0 | 0 | 0 |
| `items/weapons/WeaponKnife.cpp` | X | D | 1023 | 0 | 2 | 1 | 11 |
| `items/weapons/WeaponKnife.h` | X | D | 187 | 0 | 0 | 0 | 0 |
| `items/weapons/WeaponLR300.cpp` | X | D | 6 | 0 | 1 | 0 | 0 |
| `items/weapons/WeaponLR300.h` | X | D | 29 | 0 | 1 | 0 | 0 |
| `items/weapons/WeaponMagazined.cpp` | X | D | 1553 | 14 | 5 | 9 | 29 |
| `items/weapons/WeaponMagazined.h` | X | D | 194 | 0 | 0 | 0 | 0 |
| `items/weapons/WeaponMagazinedWGrenade.cpp` | X | D | 1029 | 4 | 3 | 2 | 9 |
| `items/weapons/WeaponMagazinedWGrenade.h` | X | D | 98 | 0 | 1 | 0 | 0 |
| `items/weapons/WeaponPM.cpp` | X | D | 6 | 0 | 1 | 0 | 0 |
| `items/weapons/WeaponPM.h` | X | D | 23 | 0 | 0 | 0 | 0 |
| `items/weapons/WeaponPistol.cpp` | X | M | 120 | 0 | 0 | 0 | 0 |
| `items/weapons/WeaponPistol.h` | X | M | 36 | 0 | 0 | 0 | 0 |
| `items/weapons/WeaponRG6.cpp` | X | D | 171 | 1 | 2 | 1 | 2 |
| `items/weapons/WeaponRG6.h` | X | D | 24 | 0 | 1 | 0 | 0 |
| `items/weapons/WeaponRPG7.cpp` | X | D | 180 | 1 | 2 | 0 | 2 |
| `items/weapons/WeaponRPG7.h` | X | D | 40 | 0 | 0 | 0 | 0 |
| `items/weapons/WeaponRevolver.cpp` | X | M | 146 | 0 | 0 | 0 | 0 |
| `items/weapons/WeaponRevolver.h` | X | M | 41 | 0 | 0 | 0 | 0 |
| `items/weapons/WeaponSVD.cpp` | X | D | 25 | 0 | 1 | 0 | 0 |
| `items/weapons/WeaponSVD.h` | X | D | 20 | 0 | 0 | 0 | 0 |
| `items/weapons/WeaponSVU.h` | X | D | 16 | 0 | 0 | 0 | 0 |
| `items/weapons/WeaponScript.cpp` | X | X | 326 | 0 | 30 | 0 | 0 |
| `items/weapons/WeaponShotgun.cpp` | X | D | 276 | 1 | 1 | 0 | 2 |
| `items/weapons/WeaponShotgun.h` | X | D | 48 | 0 | 0 | 0 | 0 |
| `items/weapons/WeaponStatMgun.cpp` | X | D | 314 | 0 | 2 | 0 | 3 |
| `items/weapons/WeaponStatMgun.h` | X | D | 120 | 0 | 0 | 0 | 0 |
| `items/weapons/WeaponStatMgunFire.cpp` | X | X | 156 | 0 | 1 | 0 | 0 |
| `items/weapons/WeaponStatMgunIR.cpp` | X | X | 111 | 0 | 1 | 0 | 0 |
| `items/weapons/WeaponUSP45.h` | X | D | 16 | 0 | 0 | 0 | 0 |
| `items/weapons/WeaponUpgrade.cpp` | X | M | 305 | 0 | 0 | 0 | 11 |
| `items/weapons/WeaponVal.cpp` | X | D | 6 | 0 | 1 | 0 | 0 |
| `items/weapons/WeaponVal.h` | X | D | 16 | 0 | 1 | 0 | 0 |
| `items/weapons/WeaponVintorez.cpp` | X | D | 6 | 0 | 1 | 0 | 0 |
| `items/weapons/WeaponVintorez.h` | X | D | 16 | 0 | 1 | 0 | 0 |
| `items/weapons/WeaponWalther.h` | X | D | 15 | 0 | 0 | 0 | 0 |
| `items/weapons/ballistics/Level_Bullet_Manager.cpp` | X | M | 1002 | 0 | 0 | 0 | 13 |
| `items/weapons/ballistics/Level_Bullet_Manager.h` | X | X | 232 | 0 | 1 | 0 | 0 |
| `items/weapons/ballistics/Level_bullet_manager_firetrace.cpp` | X | X | 547 | 3 | 1 | 2 | 0 |
| `items/weapons/ballistics/Tracer.cpp` | X | M | 139 | 0 | 0 | 0 | 4 |
| `items/weapons/ballistics/Tracer.h` | X | M | 21 | 0 | 0 | 0 | 0 |
| `items/weapons/firedeps.h` | X | M | 20 | 0 | 0 | 0 | 0 |
| `items/weapons/first_bullet_controller.cpp` | X | M | 35 | 0 | 0 | 0 | 3 |
| `items/weapons/first_bullet_controller.h` | X | M | 22 | 0 | 0 | 0 | 0 |
| `items/weapons/weaponBM16.cpp` | X | D | 127 | 0 | 1 | 0 | 0 |
| `items/weapons/weaponBM16.h` | X | D | 27 | 0 | 1 | 0 | 0 |
| `level/GamePersistent.cpp` | M | X | 890 | 2 | 1 | 18 | 0 |
| `level/GamePersistent.h` | M | M | 115 | 0 | 0 | 0 | 0 |
| `level/GlobalFeelTouch.cpp` | M | M | 45 | 0 | 0 | 0 | 0 |
| `level/GlobalFeelTouch.hpp` | M | M | 20 | 0 | 0 | 0 | 0 |
| `level/Level.cpp` | M | X | 1537 | 9 | 6 | 2 | 0 |
| `level/Level.h` | M | M | 501 | 0 | 0 | 0 | 0 |
| `level/LevelFogOfWar.cpp` | M | M | 269 | 0 | 0 | 0 | 0 |
| `level/LevelFogOfWar.h` | M | M | 55 | 0 | 0 | 0 | 0 |
| `level/Level_input.cpp` | M | X | 737 | 0 | 1 | 3 | 0 |
| `level/client_spawn_manager.cpp` | M | M | 205 | 0 | 0 | 0 | 0 |
| `level/client_spawn_manager.h` | M | M | 66 | 0 | 0 | 0 | 0 |
| `level/client_spawn_manager_inline.h` | M | M | 15 | 0 | 0 | 0 | 0 |
| `level/client_spawn_manager_script.cpp` | M | M | 29 | 0 | 0 | 0 | 0 |
| `level/level_map_locations.cpp` | M | M | 2 | 0 | 0 | 0 | 0 |
| `level/level_script.cpp` | M | X | 1356 | 2 | 2 | 19 | 2 |
| `level/level_script_view.h` | M | M | 24 | 0 | 0 | 0 | 0 |
| `level/level_sounds.cpp` | M | M | 293 | 0 | 0 | 0 | 0 |
| `level/level_sounds.h` | M | M | 62 | 0 | 0 | 0 | 0 |
| `level/network/Level_load.cpp` | M | M | 331 | 0 | 0 | 0 | 1 |
| `level/network/Level_network.cpp` | M | X | 722 | 0 | 1 | 0 | 0 |
| `level/network/Level_network_compressed_updates.cpp` | M | M | 84 | 0 | 0 | 0 | 0 |
| `level/network/Level_network_map_sync.cpp` | M | M | 155 | 0 | 0 | 0 | 0 |
| `level/network/Level_network_map_sync.h` | M | M | 38 | 0 | 0 | 0 | 0 |
| `level/network/Level_network_messages.cpp` | M | M | 498 | 0 | 0 | 1 | 0 |
| `level/network/Level_network_spawn.cpp` | M | X | 261 | 1 | 0 | 0 | 0 |
| `level/network/Level_network_start_client.cpp` | M | M | 305 | 0 | 0 | 0 | 0 |
| `level/network/Level_secure_messaging.cpp` | M | M | 40 | 0 | 0 | 0 | 0 |
| `level/network/Level_start.cpp` | M | M | 317 | 0 | 0 | 0 | 0 |
| `level/renderer_switch_holder.cpp` | M | M | 609 | 0 | 0 | 2 | 0 |
| `level/renderer_switch_holder.h` | M | M | 66 | 0 | 0 | 0 | 0 |
| `level/save/Level_SLS_Default.cpp` | M | M | 21 | 0 | 0 | 0 | 0 |
| `level/save/Level_SLS_Load.cpp` | M | M | 7 | 0 | 0 | 0 | 0 |
| `level/save/Level_SLS_Save.cpp` | M | M | 30 | 0 | 0 | 0 | 0 |
| `level/save/autosave_manager.cpp` | M | M | 84 | 0 | 0 | 1 | 2 |
| `level/save/autosave_manager.h` | M | M | 44 | 0 | 0 | 0 | 0 |
| `level/save/autosave_manager_inline.h` | M | M | 24 | 0 | 0 | 0 | 0 |
| `level/spawn_census.h` | M | M | 54 | 0 | 0 | 0 | 0 |
| `mp/client/intents.cpp` | D | M | 48 | 0 | 0 | 0 | 0 |
| `mp/client/intents.h` | D | M | 29 | 0 | 0 | 0 | 0 |
| `mp/client/pda.cpp` | D | M | 333 | 0 | 0 | 0 | 0 |
| `mp/client/pda.h` | D | M | 31 | 0 | 0 | 0 | 0 |
| `mp/client/present.cpp` | D | M | 49 | 0 | 0 | 0 | 0 |
| `mp/client/present.h` | D | M | 15 | 0 | 0 | 0 | 0 |
| `mp/client/talk.cpp` | D | X | 61 | 1 | 1 | 0 | 0 |
| `mp/client/talk.h` | D | M | 21 | 0 | 0 | 0 | 0 |
| `mp/client/upgrade.cpp` | D | M | 137 | 0 | 0 | 1 | 0 |
| `mp/client/upgrade.h` | D | M | 54 | 0 | 0 | 0 | 0 |
| `mp/client/views.cpp` | D | M | 87 | 0 | 0 | 0 | 0 |
| `mp/client/views.h` | D | M | 15 | 0 | 0 | 0 | 0 |
| `mp/client/world_sound.cpp` | D | M | 194 | 0 | 0 | 0 | 0 |
| `mp/client/world_sound.h` | D | M | 33 | 0 | 0 | 0 | 0 |
| `mp/core/expect.h` | D | M | 46 | 0 | 0 | 0 | 0 |
| `mp/core/ids.h` | D | M | 39 | 0 | 0 | 0 | 0 |
| `mp/core/player_context.h` | D | M | 45 | 0 | 0 | 0 | 0 |
| `mp/core/role.cpp` | D | M | 30 | 0 | 0 | 0 | 0 |
| `mp/core/role.h` | D | M | 52 | 0 | 0 | 0 | 0 |
| `mp/core/session.cpp` | D | M | 28 | 0 | 0 | 0 | 0 |
| `mp/core/session.h` | D | M | 38 | 0 | 0 | 0 | 0 |
| `mp/diag/census.cpp` | D | X | 246 | 1 | 1 | 2 | 0 |
| `mp/diag/census.h` | D | M | 63 | 0 | 0 | 0 | 0 |
| `mp/diag/diag.cpp` | D | M | 67 | 0 | 0 | 0 | 0 |
| `mp/diag/diag.h` | D | M | 131 | 0 | 0 | 0 | 0 |
| `mp/diag/hang_watchdog.cpp` | D | M | 189 | 0 | 0 | 0 | 0 |
| `mp/diag/hang_watchdog.h` | D | M | 22 | 0 | 0 | 0 | 0 |
| `mp/protocol/codec.h` | D | M | 583 | 0 | 0 | 0 | 0 |
| `mp/protocol/condition.h` | D | M | 69 | 0 | 0 | 0 | 0 |
| `mp/protocol/item_effect.h` | D | M | 28 | 0 | 0 | 0 | 0 |
| `mp/protocol/messages.h` | D | M | 389 | 0 | 0 | 0 | 0 |
| `mp/protocol/pda.h` | D | M | 414 | 0 | 0 | 0 | 0 |
| `mp/protocol/present.h` | D | M | 117 | 0 | 0 | 0 | 0 |
| `mp/protocol/talk.h` | D | M | 100 | 0 | 0 | 0 | 0 |
| `mp/protocol/trade.h` | D | M | 52 | 0 | 0 | 0 | 0 |
| `mp/protocol/tutorial.h` | D | M | 50 | 0 | 0 | 0 | 0 |
| `mp/protocol/upgrade.h` | D | M | 114 | 0 | 0 | 0 | 0 |
| `mp/protocol/use.h` | D | M | 22 | 0 | 0 | 0 | 0 |
| `mp/protocol/vehicle.h` | D | M | 55 | 0 | 0 | 0 | 0 |
| `mp/protocol/world_fire.h` | D | M | 161 | 0 | 0 | 0 | 0 |
| `mp/protocol/world_sound.h` | D | M | 112 | 0 | 0 | 0 | 0 |
| `mp/protocol/world_wind.h` | D | M | 25 | 0 | 0 | 0 | 0 |
| `mp/server/intent_guard.cpp` | D | M | 75 | 0 | 0 | 0 | 0 |
| `mp/server/intent_guard.h` | D | M | 49 | 0 | 0 | 0 | 0 |
| `mp/server/intents.cpp` | D | M | 120 | 0 | 0 | 0 | 0 |
| `mp/server/intents.h` | D | M | 23 | 0 | 0 | 0 | 0 |
| `mp/server/pda.cpp` | D | M | 365 | 0 | 0 | 1 | 3 |
| `mp/server/pda.h` | D | M | 24 | 0 | 0 | 0 | 0 |
| `mp/server/present.cpp` | D | M | 167 | 0 | 0 | 2 | 0 |
| `mp/server/present.h` | D | M | 38 | 0 | 0 | 0 | 0 |
| `mp/server/rules.h` | D | M | 54 | 0 | 0 | 0 | 0 |
| `mp/server/talk.cpp` | D | M | 266 | 0 | 0 | 0 | 0 |
| `mp/server/talk.h` | D | M | 35 | 0 | 0 | 0 | 0 |
| `mp/server/trade.cpp` | D | M | 70 | 0 | 0 | 0 | 0 |
| `mp/server/upgrade.cpp` | D | M | 182 | 0 | 0 | 0 | 1 |
| `mp/server/upgrade.h` | D | M | 23 | 0 | 0 | 0 | 0 |
| `mp/server/use.cpp` | D | X | 39 | 1 | 1 | 0 | 0 |
| `mp/server/vehicle.cpp` | D | X | 57 | 1 | 1 | 0 | 0 |
| `mp/server/world_sound.cpp` | D | M | 194 | 0 | 0 | 1 | 0 |
| `mp/server/world_sound.h` | D | M | 35 | 0 | 0 | 0 | 0 |
| `net/NET_Queue.h` | M | M | 138 | 0 | 0 | 0 | 0 |
| `net/secure_messaging.cpp` | M | M | 107 | 0 | 0 | 0 | 0 |
| `net/secure_messaging.h` | M | M | 39 | 0 | 0 | 0 | 0 |
| `net/traffic_optimization.cpp` | M | M | 74 | 0 | 0 | 0 | 0 |
| `net/traffic_optimization.h` | M | M | 35 | 0 | 0 | 0 | 0 |
| `objects/DelayedActionFuse.cpp` | D | M | 82 | 0 | 0 | 0 | 0 |
| `objects/DelayedActionFuse.h` | D | M | 38 | 0 | 0 | 0 | 0 |
| `objects/HangingLamp.cpp` | D | D | 424 | 2 | 1 | 0 | 0 |
| `objects/HangingLamp.h` | D | D | 74 | 0 | 0 | 0 | 0 |
| `objects/InventoryBox.cpp` | D | D | 182 | 2 | 2 | 1 | 0 |
| `objects/InventoryBox.h` | D | D | 44 | 0 | 0 | 0 | 0 |
| `objects/base/Entity.h` | M | M | 137 | 0 | 0 | 0 | 0 |
| `objects/base/EntityCondition.cpp` | M | X | 653 | 0 | 1 | 0 | 45 |
| `objects/base/EntityCondition.h` | M | M | 280 | 0 | 0 | 0 | 0 |
| `objects/base/GameObject.cpp` | M | X | 1539 | 2 | 4 | 0 | 5 |
| `objects/base/GameObject.h` | M | M | 417 | 0 | 0 | 0 | 0 |
| `objects/base/HolderEntityObject.cpp` | M | D | 236 | 0 | 1 | 2 | 7 |
| `objects/base/HolderEntityObject.h` | M | D | 80 | 0 | 0 | 0 | 0 |
| `objects/base/ParticlesPlayer.cpp` | M | M | 339 | 0 | 0 | 0 | 0 |
| `objects/base/ParticlesPlayer.h` | M | M | 105 | 0 | 0 | 0 | 0 |
| `objects/base/Wound.cpp` | M | M | 85 | 0 | 0 | 0 | 0 |
| `objects/base/Wound.h` | M | M | 55 | 0 | 0 | 0 | 0 |
| `objects/base/ai_obstacle.cpp` | M | M | 251 | 0 | 0 | 0 | 0 |
| `objects/base/ai_obstacle.h` | M | M | 69 | 0 | 0 | 0 | 0 |
| `objects/base/ai_obstacle_inline.h` | M | M | 55 | 0 | 0 | 0 | 0 |
| `objects/base/entity.cpp` | M | X | 438 | 4 | 0 | 4 | 6 |
| `objects/base/entity_alive.cpp` | M | M | 959 | 0 | 0 | 0 | 20 |
| `objects/base/entity_alive.h` | M | M | 210 | 0 | 0 | 0 | 0 |
| `objects/base/entity_alive_inline.h` | M | M | 13 | 0 | 0 | 0 | 0 |
| `objects/base/game_object_space.h` | M | M | 5 | 0 | 0 | 0 | 0 |
| `objects/base/hit_immunity.cpp` | M | M | 62 | 0 | 0 | 0 | 0 |
| `objects/base/hit_immunity.h` | M | M | 29 | 0 | 0 | 0 | 0 |
| `objects/base/hit_immunity_space.h` | M | M | 9 | 0 | 0 | 0 | 0 |
| `objects/base/holder_custom.cpp` | M | M | 18 | 0 | 0 | 1 | 0 |
| `objects/base/holder_custom.h` | M | M | 72 | 0 | 0 | 0 | 0 |
| `objects/base/holder_custom_script.cpp` | M | M | 20 | 0 | 0 | 0 | 0 |
| `objects/base/magic_box3.cpp` | M | M | 174 | 0 | 0 | 0 | 0 |
| `objects/base/magic_box3.h` | M | M | 33 | 0 | 0 | 0 | 0 |
| `objects/base/magic_box3_inline.h` | M | M | 57 | 0 | 0 | 0 | 0 |
| `objects/base/magic_minimize_1d.cpp` | M | M | 261 | 0 | 0 | 0 | 0 |
| `objects/base/magic_minimize_1d.h` | M | M | 30 | 0 | 0 | 0 | 0 |
| `objects/base/magic_minimize_1d_inline.h` | M | M | 6 | 0 | 0 | 0 | 0 |
| `objects/base/magic_minimize_nd.h` | M | M | 41 | 0 | 0 | 0 | 0 |
| `objects/base/magic_minimize_nd_inline.h` | M | M | 158 | 0 | 0 | 0 | 0 |
| `objects/base/min_obb.cpp` | M | M | 187 | 0 | 0 | 0 | 0 |
| `objects/base/visual_rebind.h` | M | M | 18 | 0 | 0 | 0 | 0 |
| `objects/physics/BreakableObject.cpp` | D | D | 318 | 1 | 1 | 0 | 4 |
| `objects/physics/BreakableObject.h` | D | D | 75 | 0 | 0 | 0 | 0 |
| `objects/physics/ClimableObject.cpp` | D | D | 370 | 1 | 1 | 0 | 0 |
| `objects/physics/ClimableObject.h` | D | D | 81 | 0 | 0 | 0 | 0 |
| `objects/physics/DestroyablePhysicsObject.cpp` | D | D | 169 | 1 | 2 | 0 | 0 |
| `objects/physics/DestroyablePhysicsObject.h` | D | D | 40 | 0 | 0 | 0 | 0 |
| `objects/physics/PHCollisionDamageReceiver.cpp` | D | M | 100 | 0 | 0 | 0 | 0 |
| `objects/physics/PHCollisionDamageReceiver.h` | D | M | 39 | 0 | 0 | 0 | 0 |
| `objects/physics/PHDestroyable.cpp` | D | M | 390 | 0 | 0 | 0 | 4 |
| `objects/physics/PHDestroyable.h` | D | M | 85 | 0 | 0 | 0 | 0 |
| `objects/physics/PHDestroyableNotificate.cpp` | D | M | 24 | 0 | 0 | 0 | 0 |
| `objects/physics/PHDestroyableNotificate.h` | D | M | 17 | 0 | 0 | 0 | 0 |
| `objects/physics/PHSkeleton.cpp` | D | X | 441 | 1 | 0 | 0 | 1 |
| `objects/physics/PHSkeleton.h` | D | M | 63 | 0 | 0 | 0 | 0 |
| `objects/physics/PhysicObject.cpp` | D | D | 1120 | 3 | 1 | 0 | 1 |
| `objects/physics/PhysicObject.h` | D | D | 168 | 0 | 1 | 0 | 0 |
| `objects/physics/PhysicObject_script.cpp` | D | X | 32 | 0 | 2 | 0 | 0 |
| `objects/physics/PhysicsShellHolder.cpp` | D | M | 734 | 0 | 0 | 0 | 0 |
| `objects/physics/PhysicsShellHolder.h` | D | M | 149 | 0 | 0 | 0 | 0 |
| `objects/physics/PhysicsSkeletonObject.cpp` | D | D | 94 | 0 | 1 | 0 | 0 |
| `objects/physics/PhysicsSkeletonObject.h` | D | D | 34 | 0 | 0 | 0 | 0 |
| `objects/physics/animation_script_callback.cpp` | D | M | 97 | 0 | 0 | 0 | 0 |
| `objects/physics/animation_script_callback.h` | D | M | 20 | 0 | 0 | 0 | 0 |
| `objects/searchlight.cpp` | D | D | 224 | 1 | 1 | 0 | 0 |
| `objects/searchlight.h` | D | D | 60 | 0 | 1 | 0 | 0 |
| `physics/DamagableItem.cpp` | M | M | 60 | 0 | 0 | 0 | 0 |
| `physics/DamagableItem.h` | M | M | 35 | 0 | 0 | 0 | 0 |
| `physics/Hit.cpp` | M | M | 152 | 0 | 0 | 0 | 0 |
| `physics/Hit.h` | M | M | 79 | 0 | 0 | 0 | 0 |
| `physics/PHShellCreator.cpp` | M | M | 35 | 0 | 0 | 0 | 0 |
| `physics/PHShellCreator.h` | M | M | 15 | 0 | 0 | 0 | 0 |
| `physics/PHSoundPlayer.cpp` | M | M | 27 | 0 | 0 | 0 | 0 |
| `physics/PHSoundPlayer.h` | M | M | 18 | 0 | 0 | 0 | 0 |
| `physics/PhysicsGamePars.cpp` | M | M | 26 | 0 | 0 | 0 | 2 |
| `physics/PhysicsGamePars.h` | M | M | 23 | 0 | 0 | 0 | 0 |
| `physics/character/ActivatingCharCollisionDelay.cpp` | M | M | 66 | 0 | 0 | 0 | 0 |
| `physics/character/ActivatingCharCollisionDelay.h` | M | M | 20 | 0 | 0 | 0 | 0 |
| `physics/character/CaptureBoneCallback.h` | M | M | 10 | 0 | 0 | 0 | 0 |
| `physics/character/CharacterPhysicsSupport.cpp` | M | X | 2133 | 2 | 2 | 1 | 7 |
| `physics/character/CharacterPhysicsSupport.h` | M | M | 280 | 0 | 0 | 0 | 0 |
| `physics/character/PHMovementControl.cpp` | M | M | 1788 | 0 | 0 | 1 | 10 |
| `physics/character/PHMovementControl.h` | M | M | 321 | 0 | 0 | 0 | 0 |
| `physics/character/PHMovementDynamicActivate.cpp` | M | M | 129 | 0 | 0 | 0 | 0 |
| `physics/character/animation_movement_controller.cpp` | M | M | 429 | 0 | 0 | 0 | 0 |
| `physics/character/animation_movement_controller.h` | M | M | 57 | 0 | 0 | 0 | 0 |
| `physics/character/animation_utils.cpp` | M | M | 82 | 0 | 0 | 0 | 0 |
| `physics/character/animation_utils.h` | M | M | 20 | 0 | 0 | 0 | 0 |
| `physics/character/character_hit_animations.cpp` | M | M | 181 | 0 | 0 | 0 | 0 |
| `physics/character/character_hit_animations.h` | M | M | 34 | 0 | 0 | 0 | 0 |
| `physics/character/character_hit_animations_params.h` | M | M | 17 | 0 | 0 | 0 | 0 |
| `physics/character/character_shell_control.cpp` | M | X | 185 | 1 | 1 | 0 | 15 |
| `physics/character/character_shell_control.h` | M | M | 54 | 0 | 0 | 0 | 0 |
| `physics/character/death_anims.cpp` | M | M | 168 | 0 | 0 | 0 | 0 |
| `physics/character/death_anims.h` | M | M | 78 | 0 | 0 | 0 | 0 |
| `physics/character/death_anims_predicates.cpp` | M | X | 337 | 2 | 3 | 0 | 0 |
| `physics/character/imotion_position.cpp` | M | M | 735 | 0 | 0 | 0 | 0 |
| `physics/character/imotion_position.h` | M | M | 48 | 0 | 0 | 0 | 0 |
| `physics/character/imotion_velocity.cpp` | M | M | 38 | 0 | 0 | 0 | 0 |
| `physics/character/imotion_velocity.h` | M | M | 13 | 0 | 0 | 0 | 0 |
| `physics/character/interactive_animation.cpp` | M | M | 76 | 0 | 0 | 0 | 0 |
| `physics/character/interactive_animation.h` | M | M | 28 | 0 | 0 | 0 | 0 |
| `physics/character/interactive_motion.cpp` | M | M | 144 | 0 | 0 | 0 | 0 |
| `physics/character/interactive_motion.h` | M | M | 69 | 0 | 0 | 0 | 0 |
| `physics/character/physics_shell_animated.cpp` | M | M | 36 | 0 | 0 | 0 | 0 |
| `physics/character/physics_shell_animated.h` | M | M | 22 | 0 | 0 | 0 | 0 |
| `physics/character/poses_blending.cpp` | M | M | 29 | 0 | 0 | 0 | 0 |
| `physics/character/poses_blending.h` | M | M | 26 | 0 | 0 | 0 | 0 |
| `physics/moving_bones_snd_player.cpp` | M | M | 145 | 0 | 0 | 0 | 0 |
| `physics/moving_bones_snd_player.h` | M | M | 32 | 0 | 0 | 0 | 0 |
| `physics/ph_shell_interface.h` | M | M | 8 | 0 | 0 | 0 | 0 |
| `physics/physics_game.cpp` | M | M | 378 | 0 | 0 | 0 | 0 |
| `physics/physics_game.h` | M | M | 7 | 0 | 0 | 0 | 0 |
| `script/actions/particle_params.h` | M | M | 26 | 0 | 0 | 0 | 0 |
| `script/actions/particle_params_script.cpp` | M | M | 26 | 0 | 0 | 0 | 0 |
| `script/actions/script_abstract_action.h` | M | M | 23 | 0 | 0 | 0 | 0 |
| `script/actions/script_action_condition.h` | M | M | 43 | 0 | 0 | 0 | 0 |
| `script/actions/script_action_condition_inline.h` | M | M | 19 | 0 | 0 | 0 | 0 |
| `script/actions/script_action_condition_script.cpp` | M | M | 35 | 0 | 0 | 0 | 0 |
| `script/actions/script_animation_action.h` | M | M | 48 | 0 | 0 | 0 | 0 |
| `script/actions/script_animation_action_inline.h` | M | M | 52 | 0 | 0 | 0 | 0 |
| `script/actions/script_animation_action_script.cpp` | M | M | 53 | 0 | 0 | 0 | 0 |
| `script/actions/script_entity_action.cpp` | M | M | 11 | 0 | 0 | 0 | 0 |
| `script/actions/script_entity_action.h` | M | M | 75 | 0 | 0 | 0 | 0 |
| `script/actions/script_entity_action_inline.h` | M | M | 125 | 0 | 0 | 0 | 0 |
| `script/actions/script_entity_action_script.cpp` | M | M | 41 | 0 | 0 | 0 | 0 |
| `script/actions/script_monster_action.cpp` | M | M | 14 | 0 | 0 | 0 | 0 |
| `script/actions/script_monster_action.h` | M | M | 33 | 0 | 0 | 0 | 0 |
| `script/actions/script_monster_action_inline.h` | M | M | 23 | 0 | 0 | 0 | 0 |
| `script/actions/script_monster_action_script.cpp` | M | M | 34 | 0 | 0 | 0 | 0 |
| `script/actions/script_movement_action.cpp` | M | M | 117 | 0 | 0 | 0 | 0 |
| `script/actions/script_movement_action.h` | M | M | 131 | 0 | 0 | 0 | 0 |
| `script/actions/script_movement_action_inline.h` | M | M | 126 | 0 | 0 | 0 | 0 |
| `script/actions/script_movement_action_script.cpp` | M | M | 121 | 0 | 0 | 0 | 0 |
| `script/actions/script_object_action.cpp` | M | M | 18 | 0 | 0 | 0 | 0 |
| `script/actions/script_object_action.h` | M | M | 42 | 0 | 0 | 0 | 0 |
| `script/actions/script_object_action_inline.h` | M | M | 49 | 0 | 0 | 0 | 0 |
| `script/actions/script_object_action_script.cpp` | M | M | 57 | 0 | 0 | 0 | 0 |
| `script/actions/script_particle_action.cpp` | M | M | 26 | 0 | 0 | 0 | 0 |
| `script/actions/script_particle_action.h` | M | M | 56 | 0 | 0 | 0 | 0 |
| `script/actions/script_particle_action_inline.h` | M | M | 60 | 0 | 0 | 0 | 0 |
| `script/actions/script_particle_action_script.cpp` | M | M | 34 | 0 | 0 | 0 | 0 |
| `script/actions/script_sound_action.cpp` | M | M | 34 | 0 | 0 | 0 | 0 |
| `script/actions/script_sound_action.h` | M | M | 76 | 0 | 0 | 0 | 0 |
| `script/actions/script_sound_action_inline.h` | M | M | 120 | 0 | 0 | 0 | 0 |
| `script/actions/script_sound_action_script.cpp` | M | M | 116 | 0 | 0 | 0 | 0 |
| `script/actions/script_watch_action.cpp` | M | M | 19 | 0 | 0 | 0 | 0 |
| `script/actions/script_watch_action.h` | M | M | 65 | 0 | 0 | 0 | 0 |
| `script/actions/script_watch_action_inline.h` | M | M | 69 | 0 | 0 | 0 | 0 |
| `script/actions/script_watch_action_script.cpp` | M | M | 49 | 0 | 0 | 0 | 0 |
| `script/base_client_classes_script.cpp` | M | X | 66 | 0 | 1 | 0 | 0 |
| `script/base_client_classes_wrappers.h` | M | M | 193 | 0 | 0 | 0 | 0 |
| `script/entities/script_binder.cpp` | M | M | 385 | 0 | 0 | 2 | 3 |
| `script/entities/script_binder.h` | M | M | 53 | 0 | 0 | 0 | 0 |
| `script/entities/script_binder_inline.h` | M | M | 12 | 0 | 0 | 0 | 0 |
| `script/entities/script_entity.cpp` | M | M | 695 | 0 | 0 | 0 | 0 |
| `script/entities/script_entity.h` | M | M | 120 | 0 | 0 | 0 | 0 |
| `script/entities/script_entity_inline.h` | M | M | 16 | 0 | 0 | 0 | 0 |
| `script/entities/script_entity_space.h` | M | M | 25 | 0 | 0 | 0 | 0 |
| `script/entities/script_object.cpp` | M | D | 46 | 0 | 1 | 0 | 0 |
| `script/entities/script_object.h` | M | D | 28 | 0 | 0 | 0 | 0 |
| `script/fs_registrator_script.cpp` | M | M | 289 | 0 | 0 | 0 | 0 |
| `script/game_object/script_game_object.cpp` | M | X | 796 | 6 | 6 | 5 | 0 |
| `script/game_object/script_game_object.h` | M | M | 962 | 0 | 0 | 0 | 0 |
| `script/game_object/script_game_object2.cpp` | M | X | 631 | 20 | 4 | 6 | 0 |
| `script/game_object/script_game_object3.cpp` | M | X | 1643 | 62 | 4 | 3 | 0 |
| `script/game_object/script_game_object4.cpp` | M | X | 432 | 12 | 12 | 0 | 0 |
| `script/game_object/script_game_object_impl.h` | M | M | 35 | 0 | 0 | 0 | 0 |
| `script/game_object/script_game_object_inventory_owner.cpp` | M | X | 2276 | 42 | 8 | 22 | 0 |
| `script/game_object/script_game_object_script.cpp` | M | M | 140 | 0 | 0 | 0 | 0 |
| `script/game_object/script_game_object_script2.cpp` | M | X | 434 | 0 | 2 | 0 | 0 |
| `script/game_object/script_game_object_script3.cpp` | M | X | 604 | 5 | 7 | 0 | 0 |
| `script/game_object/script_game_object_script_trader.cpp` | M | M | 21 | 0 | 0 | 0 | 0 |
| `script/game_object/script_game_object_smart_covers.cpp` | M | X | 509 | 35 | 1 | 0 | 0 |
| `script/game_object/script_game_object_trader.cpp` | M | X | 64 | 5 | 1 | 0 | 0 |
| `script/game_object/script_game_object_use.cpp` | M | X | 219 | 2 | 2 | 0 | 0 |
| `script/game_object/script_game_object_use2.cpp` | M | X | 394 | 17 | 4 | 0 | 0 |
| `script/script_bind_macroses.h` | M | M | 106 | 0 | 0 | 0 | 0 |
| `script/script_binder_object.cpp` | M | M | 33 | 0 | 0 | 0 | 0 |
| `script/script_binder_object.h` | M | M | 39 | 0 | 0 | 0 | 0 |
| `script/script_binder_object_script.cpp` | M | M | 37 | 0 | 0 | 0 | 0 |
| `script/script_binder_object_wrapper.cpp` | M | M | 128 | 0 | 0 | 0 | 0 |
| `script/script_binder_object_wrapper.h` | M | M | 50 | 0 | 0 | 0 | 0 |
| `script/script_effector.cpp` | M | M | 26 | 0 | 0 | 2 | 0 |
| `script/script_effector.h` | M | M | 32 | 0 | 0 | 0 | 0 |
| `script/script_effector_inline.h` | M | M | 15 | 0 | 0 | 0 | 0 |
| `script/script_effector_script.cpp` | M | M | 62 | 0 | 0 | 0 | 0 |
| `script/script_effector_wrapper.cpp` | M | M | 18 | 0 | 0 | 0 | 0 |
| `script/script_effector_wrapper.h` | M | M | 23 | 0 | 0 | 0 | 0 |
| `script/script_effector_wrapper_inline.h` | M | M | 12 | 0 | 0 | 0 | 0 |
| `script/script_hit.cpp` | M | M | 13 | 0 | 0 | 0 | 0 |
| `script/script_hit.h` | M | M | 36 | 0 | 0 | 0 | 0 |
| `script/script_hit_inline.h` | M | M | 23 | 0 | 0 | 0 | 0 |
| `script/script_hit_script.cpp` | M | M | 46 | 0 | 0 | 0 | 0 |
| `script/script_monster_hit_info.h` | M | M | 29 | 0 | 0 | 0 | 0 |
| `script/script_monster_hit_info_script.cpp` | M | M | 38 | 0 | 0 | 0 | 0 |
| `script/script_particles.cpp` | M | M | 193 | 0 | 0 | 0 | 0 |
| `script/script_particles.h` | M | M | 69 | 0 | 0 | 0 | 0 |
| `script/script_particles_inline.h` | M | M | 10 | 0 | 0 | 0 | 0 |
| `script/script_particles_script.cpp` | M | M | 42 | 0 | 0 | 0 | 0 |
| `script/script_sound.cpp` | M | M | 145 | 0 | 0 | 0 | 0 |
| `script/script_sound.h` | M | M | 58 | 0 | 0 | 0 | 0 |
| `script/script_sound_info.h` | M | M | 35 | 0 | 0 | 0 | 0 |
| `script/script_sound_info_script.cpp` | M | M | 20 | 0 | 0 | 0 | 0 |
| `script/script_sound_inline.h` | M | M | 87 | 0 | 0 | 0 | 0 |
| `script/script_sound_script.cpp` | M | M | 59 | 0 | 0 | 0 | 0 |
| `script/ui/ScriptXMLInit.cpp` | M | M | 276 | 0 | 0 | 0 | 0 |
| `script/ui/ScriptXMLInit.h` | M | M | 68 | 0 | 0 | 0 | 0 |
| `script/ui/UIGame_custom_script.cpp` | M | M | 31 | 0 | 0 | 0 | 0 |
| `script/ui/UIGame_custom_script.h` | M | M | 19 | 0 | 0 | 0 | 0 |
| `script/ui/ui_export_script.cpp` | M | M | 103 | 0 | 0 | 0 | 0 |
| `server/filetransfer/file_transfer.cpp` | M | M | 618 | 0 | 0 | 0 | 0 |
| `server/filetransfer/file_transfer.h` | M | M | 95 | 0 | 0 | 0 | 0 |
| `server/filetransfer/filereceiver_node.cpp` | M | M | 74 | 0 | 0 | 0 | 0 |
| `server/filetransfer/filereceiver_node.h` | M | M | 45 | 0 | 0 | 0 | 0 |
| `server/filetransfer/filetransfer_common.h` | M | M | 44 | 0 | 0 | 0 | 0 |
| `server/filetransfer/filetransfer_node.cpp` | M | M | 277 | 0 | 0 | 0 | 0 |
| `server/filetransfer/filetransfer_node.h` | M | M | 133 | 0 | 0 | 0 | 0 |
| `server/id_generator.h` | M | M | 114 | 0 | 0 | 0 | 0 |
| `server/xrClientsPool.cpp` | M | M | 78 | 0 | 0 | 0 | 0 |
| `server/xrClientsPool.h` | M | M | 44 | 0 | 0 | 0 | 0 |
| `server/xrServer.cpp` | M | M | 1174 | 0 | 0 | 0 | 0 |
| `server/xrServer.h` | M | M | 322 | 0 | 0 | 0 | 0 |
| `server/xrServerMapSync.cpp` | M | M | 57 | 0 | 0 | 0 | 0 |
| `server/xrServerMapSync.h` | M | M | 13 | 0 | 0 | 0 | 0 |
| `server/xrServer_CL_connect.cpp` | M | X | 272 | 1 | 1 | 0 | 0 |
| `server/xrServer_CL_disconnect.cpp` | M | X | 56 | 0 | 1 | 0 | 0 |
| `server/xrServer_Connect.cpp` | M | X | 134 | 0 | 2 | 0 | 0 |
| `server/xrServer_Disconnect.cpp` | M | M | 13 | 0 | 0 | 0 | 0 |
| `server/xrServer_balance.cpp` | M | M | 25 | 0 | 0 | 0 | 0 |
| `server/xrServer_info.cpp` | M | M | 159 | 0 | 0 | 0 | 0 |
| `server/xrServer_info.h` | M | M | 42 | 0 | 0 | 0 | 0 |
| `server/xrServer_perform_GameExport.cpp` | M | M | 41 | 0 | 0 | 0 | 0 |
| `server/xrServer_perform_RPgen.cpp` | M | M | 35 | 0 | 0 | 0 | 0 |
| `server/xrServer_perform_migration.cpp` | M | M | 29 | 0 | 0 | 0 | 0 |
| `server/xrServer_perform_sls_default.cpp` | M | X | 82 | 2 | 0 | 0 | 0 |
| `server/xrServer_perform_sls_load.cpp` | M | M | 32 | 0 | 0 | 0 | 0 |
| `server/xrServer_perform_sls_save.cpp` | M | M | 36 | 0 | 0 | 0 | 0 |
| `server/xrServer_perform_transfer.cpp` | M | M | 58 | 0 | 0 | 0 | 0 |
| `server/xrServer_process_event.cpp` | M | X | 412 | 1 | 1 | 0 | 0 |
| `server/xrServer_process_event_activate.cpp` | M | M | 45 | 0 | 0 | 0 | 0 |
| `server/xrServer_process_event_destroy.cpp` | M | X | 132 | 1 | 1 | 0 | 0 |
| `server/xrServer_process_event_ownership.cpp` | M | M | 119 | 0 | 0 | 0 | 0 |
| `server/xrServer_process_event_reject.cpp` | M | M | 87 | 0 | 0 | 0 | 0 |
| `server/xrServer_process_spawn.cpp` | M | M | 187 | 0 | 0 | 0 | 0 |
| `server/xrServer_process_update.cpp` | M | M | 93 | 0 | 0 | 0 | 0 |
| `server/xrServer_secure_messaging.cpp` | M | M | 62 | 0 | 0 | 0 | 0 |
| `server/xrServer_sls_clear.cpp` | M | X | 95 | 0 | 1 | 0 | 0 |
| `server/xrServer_svclient_validation.cpp` | M | M | 24 | 0 | 0 | 0 | 0 |
| `server/xrServer_svclient_validation.h` | M | M | 7 | 0 | 0 | 0 | 0 |
| `server/xrServer_updates_compressor.cpp` | M | M | 298 | 0 | 0 | 0 | 0 |
| `server/xrServer_updates_compressor.h` | M | M | 82 | 0 | 0 | 0 | 0 |
| `trade/purchase_list.cpp` | D | M | 71 | 0 | 0 | 0 | 0 |
| `trade/purchase_list.h` | D | M | 37 | 0 | 0 | 0 | 0 |
| `trade/purchase_list_inline.h` | D | M | 32 | 0 | 0 | 0 | 0 |
| `trade/trade.cpp` | D | X | 189 | 7 | 2 | 3 | 0 |
| `trade/trade.h` | D | M | 72 | 0 | 0 | 0 | 0 |
| `trade/trade2.cpp` | D | X | 296 | 2 | 2 | 2 | 0 |
| `trade/trade_action_parameters.h` | D | M | 34 | 0 | 0 | 0 | 0 |
| `trade/trade_action_parameters_inline.h` | D | M | 33 | 0 | 0 | 0 | 0 |
| `trade/trade_bool_parameters.h` | D | M | 27 | 0 | 0 | 0 | 0 |
| `trade/trade_bool_parameters_inline.h` | D | M | 24 | 0 | 0 | 0 | 0 |
| `trade/trade_factor_parameters.h` | D | M | 31 | 0 | 0 | 0 | 0 |
| `trade/trade_factor_parameters_inline.h` | D | M | 31 | 0 | 0 | 0 | 0 |
| `trade/trade_factors.h` | D | M | 24 | 0 | 0 | 0 | 0 |
| `trade/trade_factors_inline.h` | D | M | 31 | 0 | 0 | 0 | 0 |
| `trade/trade_parameters.cpp` | D | M | 25 | 0 | 0 | 0 | 0 |
| `trade/trade_parameters.h` | D | M | 78 | 0 | 0 | 0 | 0 |
| `trade/trade_parameters_inline.h` | D | M | 103 | 0 | 0 | 0 | 4 |
| `ui/ArtefactDetectorUI.cpp` | X | M | 29 | 0 | 0 | 0 | 0 |
| `ui/ArtefactDetectorUI.h` | X | M | 116 | 0 | 0 | 0 | 0 |
| `ui/CExtraContentFilter.cpp` | X | M | 71 | 0 | 0 | 0 | 2 |
| `ui/CExtraContentFilter.h` | X | M | 22 | 0 | 0 | 0 | 0 |
| `ui/ContextMenu.cpp` | X | M | 52 | 0 | 0 | 0 | 0 |
| `ui/ContextMenu.h` | X | M | 28 | 0 | 0 | 0 | 0 |
| `ui/FactionState.cpp` | X | M | 113 | 0 | 0 | 1 | 0 |
| `ui/FactionState.h` | X | M | 104 | 0 | 0 | 0 | 0 |
| `ui/FactionState_inline.h` | X | M | 119 | 0 | 0 | 0 | 0 |
| `ui/FractionState.cpp` | X | M | 82 | 0 | 0 | 1 | 0 |
| `ui/FractionState.h` | X | M | 71 | 0 | 0 | 0 | 0 |
| `ui/FractionState_inline.h` | X | M | 82 | 0 | 0 | 0 | 0 |
| `ui/HUDCrosshair.cpp` | X | M | 163 | 0 | 0 | 0 | 4 |
| `ui/HUDCrosshair.h` | X | M | 45 | 0 | 0 | 0 | 0 |
| `ui/HUDTarget.cpp` | X | X | 384 | 1 | 1 | 0 | 0 |
| `ui/HUDTarget.h` | X | M | 41 | 0 | 0 | 0 | 0 |
| `ui/KillMessageStruct.h` | X | M | 31 | 0 | 0 | 0 | 0 |
| `ui/MMSound.cpp` | X | M | 106 | 0 | 0 | 0 | 0 |
| `ui/MMSound.h` | X | M | 33 | 0 | 0 | 0 | 0 |
| `ui/MainMenu.cpp` | X | M | 723 | 0 | 0 | 0 | 0 |
| `ui/MainMenu.h` | X | M | 141 | 0 | 0 | 0 | 0 |
| `ui/Restrictions.cpp` | X | M | 255 | 0 | 0 | 0 | 5 |
| `ui/Restrictions.h` | X | M | 57 | 0 | 0 | 0 | 0 |
| `ui/UIAchievements.cpp` | X | M | 126 | 0 | 0 | 0 | 0 |
| `ui/UIAchievements.h` | X | M | 51 | 0 | 0 | 0 | 0 |
| `ui/UIActorInfo.cpp` | X | M | 379 | 0 | 0 | 13 | 0 |
| `ui/UIActorInfo.h` | X | M | 81 | 0 | 0 | 0 | 0 |
| `ui/UIActorMenu.cpp` | X | X | 1260 | 14 | 9 | 0 | 1 |
| `ui/UIActorMenu.h` | X | M | 443 | 0 | 0 | 0 | 0 |
| `ui/UIActorMenuDeadBodySearch.cpp` | X | X | 282 | 0 | 1 | 0 | 0 |
| `ui/UIActorMenuInitialize.cpp` | X | M | 641 | 0 | 0 | 0 | 0 |
| `ui/UIActorMenuInventory.cpp` | X | X | 1608 | 17 | 9 | 0 | 9 |
| `ui/UIActorMenuTrade.cpp` | X | X | 572 | 1 | 2 | 1 | 0 |
| `ui/UIActorMenuUpgrade.cpp` | X | X | 175 | 1 | 1 | 0 | 0 |
| `ui/UIActorMenu_action.cpp` | X | X | 502 | 0 | 2 | 0 | 0 |
| `ui/UIActorMenu_script.cpp` | X | M | 188 | 0 | 0 | 0 | 1 |
| `ui/UIActorStateInfo.cpp` | X | X | 461 | 1 | 1 | 1 | 0 |
| `ui/UIActorStateInfo.h` | X | M | 99 | 0 | 0 | 0 | 0 |
| `ui/UIArtefactPanel.cpp` | X | M | 74 | 0 | 0 | 0 | 0 |
| `ui/UIArtefactPanel.h` | X | M | 28 | 0 | 0 | 0 | 0 |
| `ui/UIBoosterInfo.cpp` | X | M | 258 | 0 | 0 | 1 | 6 |
| `ui/UIBoosterInfo.h` | X | M | 52 | 0 | 0 | 0 | 0 |
| `ui/UICarPanel.cpp` | X | M | 2 | 0 | 0 | 0 | 0 |
| `ui/UICarPanel.h` | X | M | 2 | 0 | 0 | 0 | 0 |
| `ui/UICellCustomItems.cpp` | X | M | 632 | 0 | 0 | 0 | 12 |
| `ui/UICellCustomItems.h` | X | M | 112 | 0 | 0 | 0 | 0 |
| `ui/UICellItem.cpp` | X | X | 423 | 0 | 1 | 0 | 0 |
| `ui/UICellItem.h` | X | M | 123 | 0 | 0 | 0 | 0 |
| `ui/UICellItemFactory.cpp` | X | X | 26 | 1 | 0 | 0 | 0 |
| `ui/UICellItemFactory.h` | X | M | 7 | 0 | 0 | 0 | 0 |
| `ui/UICharacterInfo.cpp` | X | X | 445 | 0 | 1 | 5 | 2 |
| `ui/UICharacterInfo.h` | X | M | 110 | 0 | 0 | 0 | 0 |
| `ui/UIChatWnd.cpp` | X | M | 102 | 0 | 0 | 0 | 0 |
| `ui/UIChatWnd.h` | X | M | 42 | 0 | 0 | 0 | 0 |
| `ui/UIColorAnimatorWrapper.cpp` | X | M | 152 | 0 | 0 | 0 | 0 |
| `ui/UIColorAnimatorWrapper.h` | X | M | 75 | 0 | 0 | 0 | 0 |
| `ui/UIDebugFonts.cpp` | X | M | 75 | 0 | 0 | 0 | 0 |
| `ui/UIDebugFonts.h` | X | M | 30 | 0 | 0 | 0 | 0 |
| `ui/UIDialogHolder.cpp` | X | M | 774 | 0 | 0 | 1 | 0 |
| `ui/UIDialogHolder.h` | X | M | 91 | 0 | 0 | 0 | 0 |
| `ui/UIDialogWnd.cpp` | X | M | 86 | 0 | 0 | 0 | 0 |
| `ui/UIDialogWnd.h` | X | M | 44 | 0 | 0 | 0 | 0 |
| `ui/UIDiaryWnd.h` | X | M | 73 | 0 | 0 | 0 | 0 |
| `ui/UIDragDropListEx.cpp` | X | M | 1203 | 0 | 0 | 0 | 4 |
| `ui/UIDragDropListEx.h` | X | M | 270 | 0 | 0 | 0 | 0 |
| `ui/UIDragDropReferenceList.cpp` | X | M | 246 | 0 | 0 | 2 | 4 |
| `ui/UIDragDropReferenceList.h` | X | M | 35 | 0 | 0 | 0 | 0 |
| `ui/UIEditKeyBind.cpp` | X | M | 298 | 0 | 0 | 0 | 0 |
| `ui/UIEditKeyBind.h` | X | M | 52 | 0 | 0 | 0 | 0 |
| `ui/UIFactionWarWnd.cpp` | X | X | 418 | 0 | 1 | 0 | 0 |
| `ui/UIFactionWarWnd.h` | X | M | 118 | 0 | 0 | 0 | 0 |
| `ui/UIFrameLine.cpp` | X | M | 144 | 0 | 0 | 0 | 0 |
| `ui/UIFrameLine.h` | X | M | 61 | 0 | 0 | 0 | 0 |
| `ui/UIFrameRect.cpp` | X | M | 197 | 0 | 0 | 0 | 0 |
| `ui/UIFrameRect.h` | X | M | 51 | 0 | 0 | 0 | 0 |
| `ui/UIGameLog.cpp` | X | M | 127 | 0 | 0 | 0 | 0 |
| `ui/UIGameLog.h` | X | M | 40 | 0 | 0 | 0 | 0 |
| `ui/UIGameTutorial.cpp` | X | M | 548 | 0 | 0 | 2 | 0 |
| `ui/UIGameTutorial.h` | X | M | 226 | 0 | 0 | 0 | 0 |
| `ui/UIGameTutorialSimpleItem.cpp` | X | X | 395 | 3 | 1 | 0 | 0 |
| `ui/UIGameTutorialVideoItem.cpp` | X | M | 251 | 0 | 0 | 0 | 0 |
| `ui/UIHelper.cpp` | X | M | 302 | 0 | 0 | 0 | 0 |
| `ui/UIHelper.h` | X | M | 55 | 0 | 0 | 0 | 0 |
| `ui/UIHudStatesWnd.cpp` | X | X | 980 | 4 | 4 | 4 | 4 |
| `ui/UIHudStatesWnd.h` | X | M | 117 | 0 | 0 | 0 | 0 |
| `ui/UIInvUpgrade.cpp` | X | M | 486 | 0 | 0 | 0 | 0 |
| `ui/UIInvUpgrade.h` | X | M | 155 | 0 | 0 | 0 | 0 |
| `ui/UIInvUpgradeInfo.cpp` | X | M | 241 | 0 | 0 | 0 | 0 |
| `ui/UIInvUpgradeInfo.h` | X | M | 59 | 0 | 0 | 0 | 0 |
| `ui/UIInvUpgradeProperty.cpp` | X | M | 221 | 0 | 0 | 0 | 4 |
| `ui/UIInvUpgradeProperty.h` | X | M | 86 | 0 | 0 | 0 | 0 |
| `ui/UIInventoryUpgradeWnd.cpp` | X | X | 416 | 2 | 2 | 0 | 0 |
| `ui/UIInventoryUpgradeWnd.h` | X | M | 126 | 0 | 0 | 0 | 0 |
| `ui/UIInventoryUpgradeWnd_add.cpp` | X | M | 191 | 0 | 0 | 0 | 0 |
| `ui/UIInventoryUtilities.cpp` | X | X | 609 | 0 | 1 | 1 | 1 |
| `ui/UIInventoryUtilities.h` | X | M | 92 | 0 | 0 | 0 | 0 |
| `ui/UIItemInfo.cpp` | X | X | 438 | 3 | 1 | 0 | 0 |
| `ui/UIItemInfo.h` | X | M | 74 | 0 | 0 | 0 | 0 |
| `ui/UIKeyBinding.cpp` | X | M | 203 | 0 | 0 | 0 | 0 |
| `ui/UIKeyBinding.h` | X | M | 36 | 0 | 0 | 0 | 0 |
| `ui/UILabel.cpp` | X | M | 64 | 0 | 0 | 0 | 0 |
| `ui/UILabel.h` | X | M | 30 | 0 | 0 | 0 | 0 |
| `ui/UIListItemAdv.cpp` | X | M | 47 | 0 | 0 | 0 | 0 |
| `ui/UIListItemAdv.h` | X | M | 19 | 0 | 0 | 0 | 0 |
| `ui/UILoadingScreen.cpp` | X | M | 230 | 0 | 0 | 0 | 0 |
| `ui/UILoadingScreen.h` | X | M | 79 | 0 | 0 | 0 | 0 |
| `ui/UILoadingScreenHardcoded.h` | X | M | 220 | 0 | 0 | 0 | 0 |
| `ui/UILogsWnd.cpp` | X | M | 409 | 0 | 0 | 3 | 0 |
| `ui/UILogsWnd.h` | X | M | 102 | 0 | 0 | 0 | 0 |
| `ui/UIMMShniaga.cpp` | X | M | 573 | 0 | 0 | 3 | 0 |
| `ui/UIMMShniaga.h` | X | M | 99 | 0 | 0 | 0 | 0 |
| `ui/UIMainIngameWnd.cpp` | X | X | 1089 | 1 | 6 | 7 | 9 |
| `ui/UIMainIngameWnd.h` | X | M | 176 | 0 | 0 | 0 | 0 |
| `ui/UIMap.cpp` | X | M | 705 | 0 | 0 | 0 | 0 |
| `ui/UIMap.h` | X | M | 157 | 0 | 0 | 0 | 0 |
| `ui/UIMapFilters.cpp` | X | M | 188 | 0 | 0 | 0 | 0 |
| `ui/UIMapFilters.h` | X | M | 50 | 0 | 0 | 0 | 0 |
| `ui/UIMapLegend.cpp` | X | M | 109 | 0 | 0 | 0 | 0 |
| `ui/UIMapLegend.h` | X | M | 69 | 0 | 0 | 0 | 0 |
| `ui/UIMapWnd.cpp` | X | M | 853 | 0 | 0 | 0 | 0 |
| `ui/UIMapWnd.h` | X | M | 175 | 0 | 0 | 0 | 0 |
| `ui/UIMapWnd2.cpp` | X | M | 105 | 0 | 0 | 0 | 0 |
| `ui/UIMapWndActions.cpp` | X | M | 303 | 0 | 0 | 0 | 0 |
| `ui/UIMapWndActions.h` | X | M | 20 | 0 | 0 | 0 | 0 |
| `ui/UIMapWndActionsSpace.h` | X | M | 24 | 0 | 0 | 0 | 0 |
| `ui/UIMessageBoxEx.cpp` | X | M | 124 | 0 | 0 | 0 | 0 |
| `ui/UIMessageBoxEx.h` | X | M | 38 | 0 | 0 | 0 | 0 |
| `ui/UIMessagesWindow.cpp` | X | M | 142 | 0 | 0 | 0 | 0 |
| `ui/UIMessagesWindow.h` | X | M | 45 | 0 | 0 | 0 | 0 |
| `ui/UIMoneyIndicator.cpp` | X | M | 43 | 0 | 0 | 0 | 0 |
| `ui/UIMoneyIndicator.h` | X | M | 25 | 0 | 0 | 0 | 0 |
| `ui/UIMotionIcon.cpp` | X | M | 280 | 0 | 0 | 0 | 0 |
| `ui/UIMotionIcon.h` | X | M | 58 | 0 | 0 | 0 | 0 |
| `ui/UINewsItemWnd.cpp` | X | M | 64 | 0 | 0 | 0 | 0 |
| `ui/UINewsItemWnd.h` | X | M | 26 | 0 | 0 | 0 | 0 |
| `ui/UIOptConCom.cpp` | X | M | 35 | 0 | 0 | 0 | 0 |
| `ui/UIOptConCom.h` | X | M | 18 | 0 | 0 | 0 | 0 |
| `ui/UIOutfitInfo.cpp` | X | X | 299 | 0 | 1 | 2 | 0 |
| `ui/UIOutfitInfo.h` | X | M | 48 | 0 | 0 | 0 | 0 |
| `ui/UIOutfitSlot.cpp` | X | M | 125 | 0 | 0 | 1 | 0 |
| `ui/UIOutfitSlot.h` | X | M | 27 | 0 | 0 | 0 | 0 |
| `ui/UIPdaKillMessage.cpp` | X | M | 103 | 0 | 0 | 0 | 0 |
| `ui/UIPdaKillMessage.h` | X | M | 34 | 0 | 0 | 0 | 0 |
| `ui/UIPdaMsgListItem.cpp` | X | M | 38 | 0 | 0 | 0 | 0 |
| `ui/UIPdaMsgListItem.h` | X | M | 26 | 0 | 0 | 0 | 0 |
| `ui/UIPdaWnd.cpp` | X | X | 511 | 0 | 1 | 0 | 0 |
| `ui/UIPdaWnd.h` | X | M | 97 | 0 | 0 | 0 | 0 |
| `ui/UIRankFaction.cpp` | X | M | 204 | 0 | 0 | 0 | 0 |
| `ui/UIRankFaction.h` | X | M | 58 | 0 | 0 | 0 | 0 |
| `ui/UIRankingWnd.cpp` | X | M | 514 | 0 | 0 | 2 | 13 |
| `ui/UIRankingWnd.h` | X | M | 80 | 0 | 0 | 0 | 0 |
| `ui/UIRankingsCoC.cpp` | X | M | 156 | 0 | 0 | 0 | 0 |
| `ui/UIRankingsCoC.h` | X | M | 41 | 0 | 0 | 0 | 0 |
| `ui/UIScriptWnd.cpp` | X | M | 51 | 0 | 0 | 0 | 0 |
| `ui/UIScriptWnd.h` | X | M | 38 | 0 | 0 | 0 | 0 |
| `ui/UIScriptWnd_script.cpp` | X | M | 253 | 0 | 0 | 0 | 0 |
| `ui/UISecondTaskWnd.cpp` | X | M | 421 | 0 | 0 | 0 | 0 |
| `ui/UISecondTaskWnd.h` | X | M | 118 | 0 | 0 | 0 | 0 |
| `ui/UISleepStatic.cpp` | X | M | 67 | 0 | 0 | 0 | 0 |
| `ui/UISleepStatic.h` | X | M | 22 | 0 | 0 | 0 | 0 |
| `ui/UIStatix.cpp` | X | M | 83 | 0 | 0 | 0 | 0 |
| `ui/UIStatix.h` | X | M | 25 | 0 | 0 | 0 | 0 |
| `ui/UITalkDialogWnd.cpp` | X | M | 608 | 0 | 0 | 3 | 0 |
| `ui/UITalkDialogWnd.h` | X | M | 160 | 0 | 0 | 0 | 0 |
| `ui/UITalkWnd.cpp` | X | X | 624 | 5 | 2 | 6 | 0 |
| `ui/UITalkWnd.h` | X | M | 122 | 0 | 0 | 0 | 0 |
| `ui/UITaskWnd.cpp` | X | M | 508 | 0 | 0 | 0 | 0 |
| `ui/UITaskWnd.h` | X | M | 125 | 0 | 0 | 0 | 0 |
| `ui/UITextBanner.cpp` | X | M | 178 | 0 | 0 | 0 | 0 |
| `ui/UITextBanner.h` | X | M | 98 | 0 | 0 | 0 | 0 |
| `ui/UITimeDilator.cpp` | X | M | 78 | 0 | 0 | 0 | 0 |
| `ui/UITimeDilator.h` | X | M | 33 | 0 | 0 | 0 | 0 |
| `ui/UITradeBar.cpp` | X | M | 55 | 0 | 0 | 0 | 0 |
| `ui/UITradeBar.h` | X | M | 15 | 0 | 0 | 0 | 0 |
| `ui/UITradeWnd.cpp` | X | M | 2 | 0 | 0 | 0 | 0 |
| `ui/UITradeWnd.h` | X | M | 2 | 0 | 0 | 0 | 0 |
| `ui/UIWarState.cpp` | X | M | 95 | 0 | 0 | 0 | 0 |
| `ui/UIWarState.h` | X | M | 32 | 0 | 0 | 0 | 0 |
| `ui/UIWeightBar.cpp` | X | M | 67 | 0 | 0 | 0 | 0 |
| `ui/UIWeightBar.h` | X | M | 21 | 0 | 0 | 0 | 0 |
| `ui/UIWheelMenu.cpp` | X | M | 13 | 0 | 0 | 0 | 0 |
| `ui/UIWheelMenu.h` | X | M | 8 | 0 | 0 | 0 | 0 |
| `ui/UIWpnParams.cpp` | X | X | 295 | 0 | 1 | 0 | 13 |
| `ui/UIWpnParams.h` | X | M | 62 | 0 | 0 | 0 | 0 |
| `ui/UIXmlInit.cpp` | X | M | 107 | 0 | 0 | 0 | 0 |
| `ui/UIXmlInit.h` | X | M | 17 | 0 | 0 | 0 | 0 |
| `ui/UIZoneMap.cpp` | X | X | 242 | 0 | 1 | 1 | 0 |
| `ui/UIZoneMap.h` | X | M | 46 | 0 | 0 | 0 | 0 |
| `ui/game/UIGameCustom.cpp` | X | M | 524 | 0 | 0 | 1 | 0 |
| `ui/game/UIGameCustom.h` | X | M | 143 | 0 | 0 | 0 | 0 |
| `ui/game/UIGameCustom_script.cpp` | X | M | 43 | 0 | 0 | 0 | 0 |
| `ui/game/UIGameSP.cpp` | X | D | 494 | 1 | 2 | 2 | 0 |
| `ui/game/UIGameSP.h` | X | D | 95 | 0 | 0 | 0 | 0 |
| `ui/hud/HUDManager.cpp` | X | X | 312 | 1 | 1 | 3 | 0 |
| `ui/hud/HUDManager.h` | X | M | 63 | 0 | 0 | 0 | 0 |
| `ui/hud/HitMarker.cpp` | X | M | 216 | 0 | 0 | 0 | 2 |
| `ui/hud/HitMarker.h` | X | M | 75 | 0 | 0 | 0 | 0 |
| `ui/map_hint.cpp` | X | M | 197 | 0 | 0 | 0 | 0 |
| `ui/map_hint.h` | X | M | 37 | 0 | 0 | 0 | 0 |
| `ui/map_script.cpp` | X | M | 54 | 0 | 0 | 0 | 0 |
| `ui/map_spot.cpp` | X | M | 351 | 0 | 0 | 0 | 0 |
| `ui/map_spot.h` | X | M | 132 | 0 | 0 | 0 | 0 |
| `ui/multiplayer/player_name_modifyer.cpp` | X | M | 18 | 0 | 0 | 0 | 0 |
| `ui/multiplayer/player_name_modifyer.h` | X | M | 7 | 0 | 0 | 0 | 0 |
| `ui/rml_game.cpp` | X | X | 2243 | 2 | 3 | 0 | 9 |
| `ui/rml_game.h` | X | M | 83 | 0 | 0 | 0 | 0 |
| `ui/ui_af_params.cpp` | X | M | 310 | 0 | 0 | 1 | 5 |
| `ui/ui_af_params.h` | X | M | 60 | 0 | 0 | 0 | 0 |
| `utils/BlockAllocator.h` | M | M | 92 | 0 | 0 | 0 | 0 |
| `utils/CycleConstStorage.h` | M | M | 22 | 0 | 0 | 0 | 0 |
| `utils/Random.cpp` | M | M | 5 | 0 | 0 | 0 | 0 |
| `utils/Random.hpp` | M | M | 5 | 0 | 0 | 0 | 0 |
| `utils/RegistryFuncs.cpp` | M | M | 244 | 0 | 0 | 0 | 0 |
| `utils/RegistryFuncs.h` | M | M | 17 | 0 | 0 | 0 | 0 |
| `utils/configs_common.cpp` | M | M | 40 | 0 | 0 | 0 | 0 |
| `utils/configs_common.h` | M | M | 16 | 0 | 0 | 0 | 0 |
| `utils/date_time.cpp` | M | M | 201 | 0 | 0 | 0 | 0 |
| `utils/date_time.h` | M | M | 16 | 0 | 0 | 0 | 0 |
| `utils/gsc_dsigned_ltx.cpp` | M | M | 86 | 0 | 0 | 0 | 0 |
| `utils/gsc_dsigned_ltx.h` | M | M | 38 | 0 | 0 | 0 | 0 |
| `utils/ini_id_loader.h` | M | M | 148 | 0 | 0 | 0 | 1 |
| `utils/ini_table_loader.h` | M | M | 124 | 0 | 0 | 0 | 1 |
| `utils/matrix_utils.h` | M | M | 100 | 0 | 0 | 0 | 0 |
| `utils/mixed_delegate.h` | M | M | 115 | 0 | 0 | 0 | 0 |
| `utils/mixed_delegate_unique_tags.h` | M | M | 16 | 0 | 0 | 0 | 0 |
| `utils/quadtree.h` | M | M | 110 | 0 | 0 | 0 | 0 |
| `utils/quadtree_inline.h` | M | M | 331 | 0 | 0 | 0 | 0 |
| `utils/raypick.cpp` | M | M | 36 | 0 | 0 | 0 | 0 |
| `utils/raypick.h` | M | M | 62 | 0 | 0 | 0 | 0 |
| `utils/static_cast_checked.hpp` | M | M | 80 | 0 | 0 | 0 | 0 |
| `utils/static_cast_checked_test.cpp` | M | M | 50 | 0 | 0 | 0 | 0 |
| `utils/xr_time.cpp` | M | M | 65 | 0 | 0 | 0 | 0 |
| `utils/xr_time.h` | M | M | 38 | 0 | 0 | 0 | 0 |
| `vehicles/car/Car.cpp` | D | D | 2643 | 2 | 1 | 0 | 7 |
| `vehicles/car/Car.h` | D | D | 744 | 0 | 0 | 0 | 0 |
| `vehicles/car/CarCameras.cpp` | D | X | 66 | 0 | 1 | 0 | 0 |
| `vehicles/car/CarDamageParticles.cpp` | D | X | 99 | 0 | 1 | 0 | 0 |
| `vehicles/car/CarDamageParticles.h` | D | M | 29 | 0 | 0 | 0 | 0 |
| `vehicles/car/CarDoors.cpp` | D | X | 851 | 0 | 1 | 0 | 0 |
| `vehicles/car/CarExhaust.cpp` | D | X | 67 | 0 | 1 | 0 | 0 |
| `vehicles/car/CarInput.cpp` | D | X | 479 | 0 | 1 | 0 | 0 |
| `vehicles/car/CarLights.cpp` | D | X | 203 | 0 | 1 | 0 | 0 |
| `vehicles/car/CarLights.h` | D | M | 66 | 0 | 0 | 0 | 0 |
| `vehicles/car/CarScript.cpp` | D | X | 66 | 0 | 1 | 0 | 0 |
| `vehicles/car/CarSound.cpp` | D | X | 191 | 0 | 1 | 0 | 3 |
| `vehicles/car/CarWeapon.cpp` | D | X | 286 | 0 | 1 | 0 | 1 |
| `vehicles/car/CarWeapon.h` | D | M | 72 | 0 | 0 | 0 | 0 |
| `vehicles/car/CarWheels.cpp` | D | X | 404 | 0 | 1 | 0 | 6 |
| `vehicles/car/DBG_Car.cpp` | D | X | 194 | 0 | 1 | 0 | 0 |
| `vehicles/car/car_memory.cpp` | D | X | 55 | 0 | 1 | 1 | 3 |
| `vehicles/car/car_memory.h` | D | M | 42 | 0 | 0 | 0 | 0 |
| `vehicles/heli/Helicopter.cpp` | D | X | 503 | 1 | 1 | 0 | 20 |
| `vehicles/heli/Helicopter2.cpp` | D | X | 439 | 4 | 3 | 1 | 9 |
| `vehicles/heli/HelicopterMovementManager.cpp` | D | X | 480 | 0 | 1 | 0 | 12 |
| `vehicles/heli/HelicopterWeapon.cpp` | D | X | 350 | 1 | 2 | 0 | 5 |
| `vehicles/heli/helicopter.h` | D | D | 376 | 0 | 1 | 0 | 0 |
| `vehicles/heli/helicopter_script.cpp` | D | X | 104 | 0 | 1 | 0 | 0 |
| `xrGame.cpp` | M | X | 3870 | 6 | 2 | 3 | 4 |
| `xrGame.h` | M | M | 239 | 0 | 0 | 0 | 0 |
| `xrgame_dll_detach.cpp` | M | M | 110 | 0 | 0 | 0 | 0 |
| `zones/AmebaZone.cpp` | D | D | 100 | 0 | 2 | 0 | 1 |
| `zones/AmebaZone.h` | D | D | 28 | 0 | 1 | 0 | 0 |
| `zones/CustomZone.cpp` | D | D | 1675 | 4 | 3 | 0 | 87 |
| `zones/CustomZone.h` | D | D | 355 | 0 | 1 | 0 | 0 |
| `zones/FryupZone.cpp` | D | M | 9 | 0 | 0 | 0 | 0 |
| `zones/FryupZone.h` | D | X | 17 | 0 | 1 | 0 | 0 |
| `zones/GraviZone.cpp` | D | M | 272 | 0 | 0 | 0 | 11 |
| `zones/GraviZone.h` | D | X | 80 | 0 | 1 | 0 | 0 |
| `zones/HairsZone.cpp` | D | D | 77 | 0 | 1 | 0 | 1 |
| `zones/HairsZone.h` | D | D | 23 | 0 | 1 | 0 | 0 |
| `zones/HairsZone_script.cpp` | D | X | 21 | 0 | 3 | 0 | 0 |
| `zones/Mincer.cpp` | D | D | 147 | 0 | 2 | 2 | 5 |
| `zones/Mincer.h` | D | D | 49 | 0 | 0 | 0 | 0 |
| `zones/MosquitoBald.cpp` | D | D | 114 | 0 | 1 | 0 | 0 |
| `zones/MosquitoBald.h` | D | D | 28 | 0 | 1 | 0 | 0 |
| `zones/MosquitoBald_script.cpp` | D | X | 24 | 0 | 3 | 0 | 0 |
| `zones/NoGravityZone.cpp` | D | D | 64 | 0 | 1 | 0 | 0 |
| `zones/NoGravityZone.h` | D | D | 17 | 0 | 1 | 0 | 0 |
| `zones/RadioactiveZone.cpp` | D | D | 146 | 0 | 1 | 3 | 0 |
| `zones/RadioactiveZone.h` | D | D | 23 | 0 | 1 | 0 | 0 |
| `zones/TorridZone.cpp` | D | D | 68 | 1 | 1 | 0 | 0 |
| `zones/TorridZone.h` | D | D | 27 | 0 | 1 | 0 | 0 |
| `zones/ZoneCampfire.cpp` | D | D | 226 | 0 | 1 | 0 | 3 |
| `zones/ZoneCampfire.h` | D | D | 34 | 0 | 1 | 0 | 0 |
| `zones/ZoneVisual.cpp` | D | X | 61 | 1 | 1 | 0 | 2 |
| `zones/ZoneVisual.h` | D | M | 22 | 0 | 0 | 0 | 0 |
| `zones/level_changer.cpp` | D | D | 223 | 3 | 2 | 4 | 0 |
| `zones/level_changer.h` | D | D | 54 | 0 | 0 | 0 | 0 |
| `zones/mincer_script.cpp` | D | X | 18 | 0 | 2 | 0 | 0 |
| `zones/script_zone.cpp` | D | D | 126 | 0 | 1 | 0 | 0 |
| `zones/script_zone.h` | D | D | 42 | 0 | 1 | 0 | 0 |
| `zones/script_zone_script.cpp` | D | X | 35 | 0 | 2 | 0 | 0 |
| `zones/smart_zone.h` | D | D | 21 | 0 | 1 | 0 | 0 |
| `zones/space_restrictor.cpp` | D | D | 322 | 6 | 4 | 0 | 0 |
| `zones/space_restrictor.h` | D | D | 77 | 0 | 0 | 0 | 0 |
| `zones/space_restrictor_inline.h` | D | M | 18 | 0 | 0 | 0 | 0 |
| `zones/space_restrictor_script.cpp` | D | X | 15 | 0 | 1 | 0 | 0 |
| `zones/team_base_zone.cpp` | D | D | 173 | 1 | 1 | 3 | 0 |
| `zones/team_base_zone.h` | D | D | 41 | 0 | 0 | 0 | 0 |
