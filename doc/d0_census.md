# D0 — опись для плана разрушений

Скрипт: `tools/destruction/d0_census.py`. Площади — м², по `level.cform` (физическая статика уровня).

## 1. Материалы статики уровней

### zaton — 1875581 треугольников, 1096233 вершин

| материал | класс | флаги | треуг. | площадь | из неё вертикальная | стены с толщиной 3–80 см (площадь стены) | панелей > 2 м² |
|---|---|---|---|---|---|---|---|
| materials\earth | земля | NoRicoshet Transparent | 120322 | 1 854 928 | 9 833 | 0 | 0 |
| default | прочее | NoRicoshet Transparent | 1364 | 387 139 | 66 900 | 0 | 0 |
| materials\bush | дерево | Passable NoRicoshet Shootable | 48945 | 314 592 | 127 653 | 855 | 18 |
| materials\bush_sux | дерево | Passable NoRicoshet Shootable | 59536 | 270 024 | 132 392 | 350 | 16 |
| materials\water | земля | Passable Liquid NoRicoshet Shootable | 6486 | 211 891 | 0 | 0 | 0 |
| materials\concrete | бетон | Transparent | 236901 | 158 652 | 62 594 | 6 616 | 552 |
| materials\fake | прочее | Passable ActorObstacle NoRicoshet Shootable | 1056 | 142 480 | 141 156 | 0 | 0 |
| materials\earth_slide | земля | NoRicoshet Transparent | 14419 | 112 854 | 66 | 0 | 0 |
| materials\asphalt | бетон | Transparent | 6509 | 93 591 | 1 770 | 5 | 1 |
| materials\metal_plate | металл | Bounceable Transparent | 638882 | 62 190 | 29 395 | 4 282 | 525 |
| materials\setka_rabica | металл | Bounceable NoRicoshet Shootable | 43999 | 37 160 | 23 581 | 204 | 34 |
| materials\tree_trunk | дерево | Bounceable NoRicoshet Transparent | 188383 | 27 517 | 22 089 | 23 | 4 |
| materials\metal | металл | Bounceable Transparent | 182784 | 20 668 | 7 686 | 807 | 111 |
| materials\wooden_board | дерево | Bounceable NoRicoshet Transparent | 136298 | 19 384 | 6 649 | 659 | 84 |
| materials\stucco | прочее | Transparent | 10504 | 14 155 | 9 618 | 1 078 | 68 |
| materials\bricks | кирпич | Bounceable Transparent | 22204 | 13 336 | 12 792 | 894 | 48 |
| materials\metal_pipe | металл | Bounceable Transparent | 47009 | 12 287 | 2 474 | 28 | 4 |
| materials\flooring_tile | бетон | Bounceable Liquid Transparent | 19465 | 11 445 | 4 642 | 246 | 14 |
| materials\shifer | прочее | Bounceable Transparent | 3160 | 6 736 | 53 | 0 | 0 |
| materials\gravel | земля | Bounceable NoRicoshet Transparent | 22622 | 6 681 | 39 | 0 | 0 |
| materials\glass | стекло | Transparent | 2458 | 2 001 | 1 998 | 211 | 4 |
| materials\cloth | ткань/прочее | NoRicoshet Transparent | 58283 | 752 | 331 | 0 | 0 |
| materials\wood | дерево | Bounceable NoRicoshet Transparent | 656 | 516 | 21 | 0 | 0 |
| materials\tin | металл | Bounceable Transparent | 3336 | 88 | 47 | 0 | 0 |

### jupiter — 1790889 треугольников, 1058157 вершин

| материал | класс | флаги | треуг. | площадь | из неё вертикальная | стены с толщиной 3–80 см (площадь стены) | панелей > 2 м² |
|---|---|---|---|---|---|---|---|
| materials\grass | земля | NoRicoshet Transparent | 58525 | 1 448 006 | 4 | 0 | 0 |
| default | прочее | NoRicoshet Transparent | 244 | 324 491 | 324 225 | 0 | 0 |
| materials\bush | дерево | Passable NoRicoshet Shootable | 47918 | 207 948 | 67 651 | 517 | 78 |
| materials\concrete | бетон | Transparent | 166806 | 207 011 | 82 185 | 8 613 | 590 |
| materials\earth | земля | NoRicoshet Transparent | 30685 | 165 191 | 1 440 | 0 | 0 |
| materials\asphalt | бетон | Transparent | 12889 | 141 176 | 1 368 | 36 | 4 |
| materials\bush_sux | дерево | Passable NoRicoshet Shootable | 40338 | 121 772 | 61 922 | 228 | 66 |
| materials\water | земля | Passable Liquid NoRicoshet Shootable | 416 | 115 708 | 0 | 0 | 0 |
| materials\metal_plate | металл | Bounceable Transparent | 620356 | 67 969 | 34 744 | 4 456 | 508 |
| materials\setka_rabica | металл | Bounceable NoRicoshet Shootable | 33204 | 50 517 | 39 685 | 727 | 76 |
| materials\fake | прочее | Passable ActorObstacle NoRicoshet Shootable | 9611 | 37 334 | 34 079 | 0 | 0 |
| materials\flooring_tile | бетон | Bounceable Liquid Transparent | 16257 | 26 240 | 23 428 | 291 | 30 |
| materials\gravel | земля | Bounceable NoRicoshet Transparent | 20788 | 22 003 | 84 | 0 | 0 |
| materials\metal | металл | Bounceable Transparent | 244465 | 19 114 | 9 885 | 1 487 | 186 |
| materials\tree_trunk | дерево | Bounceable NoRicoshet Transparent | 212945 | 18 199 | 14 788 | 1 | 0 |
| materials\wooden_board | дерево | Bounceable NoRicoshet Transparent | 136025 | 15 011 | 7 597 | 786 | 106 |
| materials\glass | стекло | Transparent | 4528 | 11 379 | 11 368 | 121 | 7 |
| materials\bricks | кирпич | Bounceable Transparent | 26953 | 11 065 | 10 283 | 868 | 74 |
| materials\shifer | прочее | Bounceable Transparent | 6288 | 3 860 | 324 | 41 | 8 |
| materials\cloth | ткань/прочее | NoRicoshet Transparent | 75784 | 3 538 | 741 | 2 | 0 |
| materials\metal_pipe | металл | Bounceable Transparent | 21961 | 2 787 | 405 | 26 | 4 |
| materials\fake_slide | прочее | NoRicoshet Shootable | 816 | 931 | 5 | 0 | 0 |
| materials\dirt | земля | NoRicoshet Transparent | 644 | 211 | 0 | 0 | 0 |
| materials\wood | дерево | Bounceable NoRicoshet Transparent | 657 | 85 | 46 | 0 | 0 |
| materials\tin | металл | Bounceable Transparent | 1786 | 50 | 23 | 0 | 0 |

### pripyat — 1900756 треугольников, 1104402 вершин

| материал | класс | флаги | треуг. | площадь | из неё вертикальная | стены с толщиной 3–80 см (площадь стены) | панелей > 2 м² |
|---|---|---|---|---|---|---|---|
| materials\grass | земля | NoRicoshet Transparent | 44289 | 1 589 631 | 0 | 0 | 0 |
| materials\asphalt | бетон | Transparent | 38820 | 264 659 | 229 | 0 | 0 |
| materials\bush_sux | дерево | Passable NoRicoshet Shootable | 29378 | 179 597 | 107 485 | 388 | 120 |
| materials\flooring_tile | бетон | Bounceable Liquid Transparent | 179543 | 178 123 | 152 078 | 8 778 | 584 |
| materials\concrete | бетон | Transparent | 245938 | 166 498 | 77 420 | 10 053 | 644 |
| materials\bush | дерево | Passable NoRicoshet Shootable | 23929 | 130 850 | 64 992 | 243 | 60 |
| materials\earth | земля | NoRicoshet Transparent | 21092 | 94 410 | 0 | 0 | 0 |
| materials\water | земля | Passable Liquid NoRicoshet Shootable | 142 | 78 879 | 0 | 0 | 0 |
| materials\metal_plate | металл | Bounceable Transparent | 405505 | 27 573 | 15 132 | 2 496 | 312 |
| materials\tree_trunk | дерево | Bounceable NoRicoshet Transparent | 228522 | 21 332 | 15 849 | 1 | 0 |
| materials\wooden_board | дерево | Bounceable NoRicoshet Transparent | 181045 | 20 118 | 9 446 | 988 | 146 |
| materials\glass | стекло | Transparent | 71165 | 19 071 | 18 872 | 444 | 28 |
| materials\setka_rabica | металл | Bounceable NoRicoshet Shootable | 27010 | 18 800 | 16 027 | 92 | 8 |
| materials\fake | прочее | Passable ActorObstacle NoRicoshet Shootable | 1614 | 18 448 | 15 667 | 0 | 0 |
| materials\gravel | земля | Bounceable NoRicoshet Transparent | 39106 | 9 020 | 4 | 0 | 0 |
| materials\tin | металл | Bounceable Transparent | 103523 | 8 625 | 5 319 | 232 | 20 |
| materials\bricks | кирпич | Bounceable Transparent | 14055 | 6 765 | 6 571 | 379 | 25 |
| materials\metal | металл | Bounceable Transparent | 148264 | 3 476 | 2 330 | 108 | 16 |
| materials\shifer | прочее | Bounceable Transparent | 1652 | 2 550 | 36 | 0 | 0 |
| default | прочее | NoRicoshet Transparent | 80 | 1 753 | 443 | 0 | 0 |
| materials\metal_pipe | металл | Bounceable Transparent | 39319 | 1 397 | 381 | 3 | 0 |
| materials\sand | земля | NoRicoshet Transparent | 4063 | 1 331 | 42 | 0 | 0 |
| materials\cloth | ткань/прочее | NoRicoshet Transparent | 38945 | 899 | 317 | 3 | 0 |
| materials\wood | дерево | Bounceable NoRicoshet Transparent | 13715 | 635 | 104 | 0 | 0 |
| materials\dirt | земля | NoRicoshet Transparent | 42 | 3 | 0 | 0 | 0 |

### jupiter_underground — 555130 треугольников, 324363 вершин

| материал | класс | флаги | треуг. | площадь | из неё вертикальная | стены с толщиной 3–80 см (площадь стены) | панелей > 2 м² |
|---|---|---|---|---|---|---|---|
| materials\metal | металл | Bounceable Transparent | 133399 | 137 721 | 45 568 | 699 | 129 |
| materials\concrete | бетон | Transparent | 55737 | 100 202 | 40 131 | 953 | 43 |
| materials\metal_plate | металл | Bounceable Transparent | 245695 | 17 815 | 7 260 | 725 | 80 |
| materials\gravel | земля | Bounceable NoRicoshet Transparent | 23180 | 12 456 | 468 | 0 | 0 |
| materials\metal_pipe | металл | Bounceable Transparent | 26770 | 9 637 | 2 262 | 57 | 6 |
| materials\bush_sux | дерево | Passable NoRicoshet Shootable | 260 | 2 002 | 853 | 0 | 0 |
| materials\water | земля | Passable Liquid NoRicoshet Shootable | 146 | 1 727 | 0 | 0 | 0 |
| materials\fake | прочее | Passable ActorObstacle NoRicoshet Shootable | 1696 | 1 533 | 421 | 0 | 0 |
| materials\setka_rabica | металл | Bounceable NoRicoshet Shootable | 776 | 1 501 | 408 | 0 | 0 |
| materials\cloth | ткань/прочее | NoRicoshet Transparent | 46864 | 1 278 | 700 | 7 | 1 |
| materials\wooden_board | дерево | Bounceable NoRicoshet Transparent | 11724 | 750 | 406 | 10 | 2 |
| materials\flooring_tile | бетон | Bounceable Liquid Transparent | 1843 | 646 | 113 | 0 | 0 |
| materials\dirt | земля | NoRicoshet Transparent | 252 | 214 | 0 | 0 | 0 |
| materials\tree_trunk | дерево | Bounceable NoRicoshet Transparent | 2093 | 177 | 143 | 0 | 0 |
| materials\bush | дерево | Passable NoRicoshet Shootable | 124 | 143 | 58 | 0 | 0 |
| materials\tin | металл | Bounceable Transparent | 3844 | 85 | 63 | 0 | 0 |
| materials\wood | дерево | Bounceable NoRicoshet Transparent | 12 | 55 | 0 | 0 | 0 |
| materials\glass | стекло | Transparent | 336 | 38 | 37 | 14 | 1 |
| default | прочее | NoRicoshet Transparent | 178 | 31 | 29 | 0 | 0 |
| materials\bricks | кирпич | Bounceable Transparent | 114 | 2 | 1 | 0 | 0 |
| materials\earth | земля | NoRicoshet Transparent | 87 | 1 | 0 | 0 | 0 |

### labx8 — 172429 треугольников, 105511 вершин

| материал | класс | флаги | треуг. | площадь | из неё вертикальная | стены с толщиной 3–80 см (площадь стены) | панелей > 2 м² |
|---|---|---|---|---|---|---|---|
| materials\metal_plate | металл | Bounceable Transparent | 93427 | 36 266 | 18 531 | 465 | 60 |
| materials\concrete | бетон | Transparent | 14018 | 16 890 | 10 572 | 1 313 | 90 |
| materials\flooring_tile | бетон | Bounceable Liquid Transparent | 5928 | 4 802 | 719 | 0 | 0 |
| materials\gravel | земля | Bounceable NoRicoshet Transparent | 7986 | 1 883 | 0 | 0 | 0 |
| materials\setka_rabica | металл | Bounceable NoRicoshet Shootable | 960 | 776 | 15 | 0 | 0 |
| materials\metal | металл | Bounceable Transparent | 30211 | 687 | 352 | 32 | 1 |
| materials\water | земля | Passable Liquid NoRicoshet Shootable | 23 | 656 | 0 | 0 | 0 |
| materials\wooden_board | дерево | Bounceable NoRicoshet Transparent | 2082 | 438 | 332 | 95 | 4 |
| materials\metal_pipe | металл | Bounceable Transparent | 9249 | 419 | 95 | 4 | 1 |
| materials\fake | прочее | Passable ActorObstacle NoRicoshet Shootable | 745 | 195 | 0 | 0 | 0 |
| materials\tin | металл | Bounceable Transparent | 4244 | 45 | 20 | 0 | 0 |
| materials\cloth | ткань/прочее | NoRicoshet Transparent | 2676 | 36 | 31 | 0 | 0 |
| materials\glass | стекло | Transparent | 256 | 19 | 18 | 0 | 0 |
| materials\wood | дерево | Bounceable NoRicoshet Transparent | 416 | 4 | 1 | 0 | 0 |
| default | прочее | NoRicoshet Transparent | 208 | 0 | 0 | 0 | 0 |

### Итог по классам (все уровни выше)

| класс | вертикальная площадь | стены с толщиной | панелей > 2 м² |
|---|---|---|---|
| дерево | 640 477 | 5 143 | 704 |
| прочее | 592 954 | 1 119 | 76 |
| бетон | 457 250 | 36 905 | 2552 |
| металл | 261 686 | 16 929 | 2080 |
| стекло | 32 294 | 790 | 39 |
| кирпич | 29 647 | 2 140 | 148 |
| земля | 11 981 | 0 | 0 |
| ткань/прочее | 2 120 | 12 | 1 |

Толщина стен по классам (площадь, м²):

- бетон: 0–10 см 4 919, 10–20 см 6 146, 20–30 см 10 282, 30–40 см 3 337, 40–50 см 5 213, 50–60 см 4 189, 60–70 см 1 106, 70–80 см 1 713
- металл: 0–10 см 8 737, 10–20 см 4 058, 20–30 см 1 590, 30–40 см 403, 40–50 см 838, 50–60 см 497, 60–70 см 434, 70–80 см 371
- стекло: 0–10 см 132, 10–20 см 280, 20–30 см 304, 30–40 см 14, 40–50 см 57, 70–80 см 4
- кирпич: 0–10 см 25, 10–20 см 46, 20–30 см 315, 30–40 см 517, 40–50 см 467, 50–60 см 279, 60–70 см 98, 70–80 см 394
- дерево: 0–10 см 1 444, 10–20 см 982, 20–30 см 789, 30–40 см 205, 40–50 см 375, 50–60 см 820, 60–70 см 213, 70–80 см 315
- прочее: 0–10 см 44, 10–20 см 119, 20–30 см 252, 30–40 см 260, 40–50 см 352, 50–60 см 61, 60–70 см 9, 70–80 см 22
- ткань/прочее: 0–10 см 6, 10–20 см 2, 20–30 см 2, 40–50 см 2, 50–60 см 1

Толщина стен, все (площадь): 0–10 см: 15 306, 10–20 см: 11 633, 20–30 см: 13 534, 30–40 см: 4 736, 40–50 см: 7 304, 50–60 см: 5 847, 60–70 см: 1 860, 70–80 см: 2 818

## 2. Взрывчатка (конфиги, с наследованием)

| секция | класс | blast | blast_r | frags | frags_r | frag_hit | файл |
|---|---|---|---|---|---|---|---|
| explosive_barrel | S_EXPLO | 1.50 | 8 | 5 | 15 | 0.75 | configs/weapons/weapons.ltx |
| explosive_barrel_low | S_EXPLO | 1.50 | 8 | 5 | 15 | 0.75 | configs/weapons/weapons.ltx |
| explosive_dinamit | S_EXPLO | 3.00 | 10 | 100 | 10 | 100 | configs/weapons/weapons.ltx |
| explosive_fuelcan | S_EXPLO | 1.50 | 8 | 5 | 15 | 0.75 | configs/weapons/weapons.ltx |
| explosive_gaz_balon | S_EXPLO | 1.50 | 8 | 5 | 15 | 0.75 | configs/weapons/weapons.ltx |
| explosive_grenade | S_EXPLO | 2.50 | 3 | 15 | 5 | 0.75 | configs/weapons/weapons.ltx |
| explosive_hide | S_EXPLO | 1.00 | 30 | 15 | 20 | 0.05 | configs/weapons/weapons.ltx |
| explosive_mobiltank | S_EXPLO | 1.50 | 8 | 5 | 15 | 0.75 | configs/weapons/weapons.ltx |
| explosive_particle | S_EXPLO | 0.25 | 3 | 5 | 15 | 0.75 | configs/weapons/weapons.ltx |
| explosive_tank | S_EXPLO | 1.50 | 8 | 5 | 15 | 0.75 | configs/weapons/weapons.ltx |
| grenade_f1 | G_F1_S | 3 | 5 | 12 | 20 | 0.30 | configs/weapons/w_f1.ltx |
| grenade_gd-05 | G_F1_S | 0 | 0 | 0 | 0 | 0 | configs/weapons/w_gd5.ltx |
| grenade_rgd5 | G_RGD5_S | 1.5 | 5 | 10 | 10 | 0.3 | configs/weapons/w_rgd5.ltx |
| helicopter_missile | G_RPG7 | 5 | 10 | 0 | 15 | 100 | configs/creatures/helicopter.ltx |
| pri_a25_antenna_grenade | S_EXPLO | 2.50 | 3 | 15 | 5 | 0.75 | configs/weapons/weapons.ltx |
| pri_a25_enter_door_explosive_grenade | S_EXPLO | 2.50 | 3 | 15 | 5 | 0.75 | configs/weapons/weapons.ltx |
| wpn_fake_missile | G_FAKE | 3.0 | 4 | 10 | 10 | 0.50 | configs/weapons/weapons.ltx |
| wpn_fake_missile1 | G_FAKE | 2.00 | 4 | 15 | 10 | 0.50 | configs/weapons/weapons.ltx |
| wpn_fake_missile2 | G_FAKE | 3.0 | 4 | 10 | 10 | 0.50 | configs/weapons/weapons.ltx |
| wpn_rpg7_missile | G_RPG7 | 5.00 | 10 | 8 | 25 | 1.50 | configs/weapons/w_rpg7.ltx |

## 3. Объекты в all.spawn (по секциям интересных классов)

| класс | что | экземпляров | по префиксу уровня |
|---|---|---|---|
| O_DSTR_S | разрушаемый физобъект | 806 | jup 368, pripyat 125, labx8 122, zaton 73, pri 57, zat 36, shkaf 9, cabinet 7 |
| O_BRKBL | ломкий (стекло) | 96 | ? 96 |
| O_PHYS_S | физобъект | 141 | jup 52, zat 23, labx8 18, pas 17, pri 16, shop 5, zaton 2, transiver 2 |

**O_DSTR_S** — модели (top 25): `dynamics\box\box_wood_01` 88; `dynamics\box\box_paper` 54; `dynamics\kitchen_room\kitchen_krujka` 31; `dynamics\workshop_room\banka_kraski_1` 28; `dynamics\workshop_room\vedro_01` 27; `dynamics\box\box_metall_01` 25; `dynamics\balon\bochka_close_4` 24; `dynamics\firestation\ognetushitel` 22; `dynamics\balon\bochka_close_2` 20; `dynamics\box\box_bottle_1` 19; `dynamics\stul\stul_wood_01` 18; `dynamics\balon\bochka_close_1` 16; `dynamics\fence\wooden_board_01_2m` 15; `dynamics\kitchen_room\bottle_3l` 14; `dynamics\el_tehnika\komp_monitor` 13; `dynamics\workshop_room\kanistra_02` 12; `dynamics\box\box_wood_02` 12; `dynamics\workshop_room\hammer` 11; `dynamics\kitchen_room\teapot_1` 11; `dynamics\balon\balon_02` 11; `dynamics\balon\balon_02a` 11; `dynamics\el_tehnika\komp_klava` 11; `dynamics\el_tehnika\komp_blok` 10; `dynamics\stul\stul_child_01` 10; `dynamics\workshop_room\keyga` 9

**O_BRKBL** — модели (top 25): `meshes\brkbl#0.ogf` 4; `meshes\brkbl#1.ogf` 4; `meshes\brkbl#2.ogf` 4; `meshes\brkbl#3.ogf` 3; `meshes\brkbl#4.ogf` 3; `meshes\brkbl#5.ogf` 3; `meshes\brkbl#6.ogf` 3; `meshes\brkbl#7.ogf` 3; `meshes\brkbl#8.ogf` 2; `meshes\brkbl#9.ogf` 2; `meshes\brkbl#10.ogf` 2; `meshes\brkbl#11.ogf` 2; `meshes\brkbl#12.ogf` 2; `meshes\brkbl#13.ogf` 2; `meshes\brkbl#14.ogf` 2; `meshes\brkbl#15.ogf` 2; `meshes\brkbl#16.ogf` 2; `meshes\brkbl#17.ogf` 2; `meshes\brkbl#18.ogf` 2; `meshes\brkbl#19.ogf` 2; `meshes\brkbl#20.ogf` 1; `meshes\brkbl#21.ogf` 1; `meshes\brkbl#22.ogf` 1; `meshes\brkbl#23.ogf` 1; `meshes\brkbl#24.ogf` 1

**O_PHYS_S** — модели (top 30): `dynamics\balon\bochka_close_1` 11; `dynamics\el_tehnika\ventilator_02` 9; `dynamics\equipments\quest\notes_document_case_3` 8; `dynamics\box\expl_dinamit` 6; `dynamics\fence\wooden_board_01` 6; `dynamics\door\door_katakomb_big_2` 5; `dynamics\box\box_1a` 4; `cfg = scripts\door_metal_large.ltx` 4; `cfg = scripts\pripyat\pri_b306_ph_elevator_door.ltx` 4; `dynamics\workshop_room\kanistra_02` 3; `dynamics\balon\balon_02` 3; `dynamics\wood_doski\wood_stolb1` 3; `dynamics\wood_doski\wood_stolb_fixed` 3; `dynamics\workshop_room\banka_kraski_1` 2; `dynamics\balon\bochka_close_2` 2; `dynamics\balon\bochka_close_4` 2; `dynamics\balon\balon_02a` 2; `cfg = scripts\jupiter\jup_a6_ph_rupor.ltx` 2; `cfg = scripts\pripyat\pri_a16_ph_rupor.ltx` 2; `cfg = scripts\pripyat\pri_a28_center_radio.ltx` 2; `dynamics\scene_objects\labx8\dummy_rainbow_sign` 2; `dynamics\el_tehnika\ventilator_03` 2; `ю\rаг2` 1; `dynamics\workshop_room\vedro_01` 1; `dynamics\el_tehnika\transiver` 1; `cfg = scripts\zaton\zat_a2_ph_rupor.ltx` 1; `cfg = scripts\zaton\zat_b57_ph_vintil.ltx` 1; `cfg = scripts\zaton\zat_b57_ph_balon_use.ltx` 1; `в\#в` 1; `cfg = scripts\zaton\zat_b38_control_panel.ltx` 1

**Модели с ломкими костями (net276) среди спавна:** нет

## 4. Материалы gamemtl.xr

| id | имя | класс | флаги | стрельба (пробитие) | видимость | звук | плотность |
|---|---|---|---|---|---|---|---|
| 0 | default | прочее | NoRicoshet,Transparent | 1.00 | 0.00 | 0.05 | 100 |
| 1 | creatures\human | прочее | Dynamic,NoRicoshet,Transparent | 0.75 | 0.00 | 0.00 | 100 |
| 2 | materials\wood | дерево | Bounceable,NoRicoshet,Transparent | 0.30 | 0.00 | 0.30 | 100 |
| 3 | materials\concrete | бетон | Transparent | 1.00 | 0.00 | 0.60 | 100 |
| 4 | materials\asphalt | бетон | Transparent | 1.00 | 0.00 | 0.00 | 100 |
| 5 | materials\metal | металл | Bounceable,Transparent | 1.00 | 0.00 | 0.00 | 100 |
| 6 | materials\glass | стекло | Transparent | 0.10 | 0.00 | 0.50 | 0 |
| 7 | materials\earth | земля | NoRicoshet,Transparent | 1.00 | 0.00 | 0.00 | 100 |
| 8 | materials\gravel | земля | Bounceable,NoRicoshet,Transparent | 1.00 | 0.00 | 0.00 | 100 |
| 10 | materials\dirt | земля | NoRicoshet,Transparent | 1.00 | 0.00 | 0.00 | 100 |
| 11 | materials\water | земля | Passable,Liquid,NoRicoshet,Shootable | 0.00 | 0.80 | 0.50 | 100 |
| 12 | materials\flooring_tile | бетон | Bounceable,Liquid,Transparent | 1.00 | 0.00 | 0.00 | 100 |
| 13 | materials\metal_plate | металл | Bounceable,Transparent | 0.70 | 0.00 | 0.00 | 100 |
| 15 | materials\grass | земля | NoRicoshet,Transparent | 1.00 | 0.00 | 0.00 | 100 |
| 16 | materials\sand | земля | NoRicoshet,Transparent | 1.00 | 0.00 | 0.00 | 100 |
| 18 | materials\bricks | кирпич | Bounceable,Transparent | 1.00 | 0.00 | 0.45 | 100 |
| 19 | materials\wooden_board | дерево | Bounceable,NoRicoshet,Transparent | 0.30 | 0.00 | 0.30 | 100 |
| 22 | objects\large_weapon | прочее | Dynamic,Transparent | 1.00 | 0.00 | 0.00 | 100 |
| 24 | objects\tin_can | металл | Dynamic,Transparent | 0.10 | 0.00 | 0.00 | 100 |
| 34 | materials\metal_pipe | металл | Bounceable,Transparent | 0.80 | 0.00 | 0.00 | 100 |
| 37 | materials\bush | дерево | Passable,NoRicoshet,Shootable | 0.00 | 0.70 | 0.90 | 0 |
| 38 | objects\bullet | прочее | Dynamic,Transparent | 1.00 | 0.00 | 0.00 | 0 |
| 39 | materials\tree_trunk | дерево | Bounceable,NoRicoshet,Transparent | 0.50 | 0.00 | 0.30 | 300 |
| 48 | materials\setka_rabica | металл | Bounceable,NoRicoshet,Shootable | 0.00 | 0.95 | 1.00 | 100 |
| 49 | materials\shifer | прочее | Bounceable,Transparent | 0.20 | 0.00 | 0.30 | 100 |
| 53 | materials\stucco | прочее | Transparent | 1.00 | 0.00 | 0.75 | 100 |
| 58 | creatures\large | прочее | Dynamic,NoRicoshet,Transparent | 0.75 | 0.00 | 0.00 | 100 |
| 60 | materials\tin | металл | Bounceable,Transparent | 0.10 | 0.00 | 0.30 | 100 |
| 61 | objects\car_cabine | прочее | Dynamic,Transparent | 0.10 | 0.00 | 0.00 | 100 |
| 63 | creatures\medium | прочее | Dynamic,NoRicoshet,Transparent | 0.75 | 0.00 | 0.00 | 100 |
| 64 | creatures\small | прочее | Dynamic,NoRicoshet,Transparent | 0.75 | 0.00 | 0.00 | 100 |
| 65 | objects\clothes | ткань/прочее | Dynamic,Transparent | 0.25 | 0.00 | 0.00 | 100 |
| 66 | objects\small_box | прочее | Breakable,Bounceable,Dynamic,Transparent | 0.30 | 0.00 | 0.00 | 100 |
| 67 | objects\small_weapon | прочее | Dynamic,Transparent | 1.00 | 0.00 | 0.00 | 100 |
| 69 | objects\dead_body | прочее | Dynamic,Transparent | 0.75 | 0.00 | 0.00 | 100 |
| 70 | objects\bottle | прочее | Bounceable,Dynamic,Transparent | 0.10 | 0.00 | 0.00 | 100 |
| 71 | objects\barrel | прочее | Dynamic,Transparent | 0.40 | 0.00 | 0.00 | 100 |
| 72 | objects\metal_box | металл | Bounceable,Dynamic,Transparent | 0.30 | 0.00 | 0.00 | 100 |
| 73 | objects\small_metal_trash | металл | Bounceable,Dynamic,Transparent | 0.80 | 0.00 | 0.00 | 100 |
| 74 | objects\large_metal_trash | металл | Bounceable,Dynamic,Transparent | 1.00 | 0.00 | 0.00 | 100 |
| 75 | objects\car_wheel | прочее | Dynamic,Transparent | 0.10 | 0.00 | 0.00 | 100 |
| 76 | objects\large_furniture | прочее | Breakable,Dynamic,NoRicoshet,Transparent | 0.30 | 0.00 | 0.00 | 100 |
| 77 | objects\fuel_can | прочее | Breakable,Bounceable,Dynamic,Transparent | 0.10 | 0.00 | 0.00 | 100 |
| 78 | objects\concrete_box | бетон | Breakable,Bounceable,Dynamic,Transparent | 1.00 | 0.00 | 0.00 | 100 |
| 79 | objects\knife | прочее | Dynamic,Transparent | 1.00 | 0.00 | 0.00 | 100 |
| 80 | materials\fake | прочее | Passable,ActorObstacle,NoRicoshet,Shootable | 0.00 | 1.00 | 1.00 | 0 |
| 81 | materials\cloth | ткань/прочее | NoRicoshet,Transparent | 0.10 | 0.00 | 0.80 | 100 |
| 82 | materials\fake_ladders | прочее | NoRicoshet,Shootable | 0.00 | 1.00 | 1.00 | 0 |
| 83 | default_object | прочее | Bounceable,Dynamic,NoRicoshet,Transparent | 1.00 | 0.00 | 0.00 | 100 |
| 84 | objects\monster_body | прочее | Dynamic,Transparent | 0.75 | 0.00 | 0.00 | 100 |
| 85 | creatures\hoof | прочее | Dynamic,NoRicoshet,Transparent | 0.75 | 0.00 | 0.00 | 100 |
| 86 | objects\glass | стекло | Breakable,Dynamic | 0.02 | 1.00 | 0.30 | 0 |
| 88 | materials\death | прочее | Passable,NoRicoshet,Shootable | 0.00 | 1.00 | 1.00 | 0 |
| 90 | creatures\actor | прочее | Dynamic,NoRicoshet,Transparent | 0.75 | 0.00 | 0.00 | 100 |
| 91 | creatures\human_head | прочее | Dynamic,NoRicoshet,Transparent | 0.75 | 0.00 | 0.00 | 100 |
| 92 | creatures\phantom | прочее | Dynamic,NoRicoshet,Shootable | 0.00 | 1.00 | 0.00 | 100 |
| 93 | materials\earth_death | земля | NoRicoshet,Transparent | 1.00 | 0.00 | 0.00 | 100 |
| 94 | materials\earth_slide | земля | NoRicoshet,Transparent | 1.00 | 0.00 | 0.00 | 100 |
| 95 | materials\bush_sux | дерево | Passable,NoRicoshet,Shootable | 0.00 | 0.35 | 0.95 | 0 |
| 96 | materials\water_radiation | земля | Passable,NoRicoshet,Shootable | 0.00 | 1.00 | 1.00 | 0 |
| 97 | materials\occ | прочее | Passable,ActorObstacle,NoRicoshet,Shootable | 0.00 | 1.00 | 1.00 | 0 |
| 98 | materials\fake_ladders_woods | дерево | NoRicoshet,Shootable | 0.00 | 1.00 | 1.00 | 0 |
| 99 | materials\fake_slide | прочее | NoRicoshet,Shootable | 0.00 | 1.00 | 1.00 | 150 |
