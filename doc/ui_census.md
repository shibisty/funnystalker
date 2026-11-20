# Опись интерфейса (UI0)

*Создаётся `tools/deps/ui_census.py --write`; руками не править. План - `doc/ui_split_plan.md`.*

Группы: **NEW** - показ на RmlUi + QuickJS и модели показа игры; **WIDGET** - старые окна-механизмы (`xrUI`: дерево окон,
кнопки, списки, разбор XML); **SCREEN** - старые экраны игры на этих окнах (`xrGame/ui`).

| Группа | Единиц (.h+.cpp) | Строк | Из них рисуют сами | Читают UI-XML | Экспорт в Lua |
|---|---:|---:|---:|---:|---:|
| NEW | 4 | 5707 | 2 | 1 | 1 |
| WIDGET | 63 | 18071 | 38 | 20 | 1 |
| SCREEN | 114 | 40161 | 60 | 60 | 27 |

Данные: документов RmlUi (`res/gamedata/ui/**/*.rml`) - 14, скриптов JS - 4, старых разметок (`configs/ui/*.xml`) - 160.

Документы: `dialogs/message_box.rml`, `hud/hud.rml`, `inventory/inventory.rml`, `loading/loading.rml`, `menu/main.rml`, `menu/options.rml`, `menu/saves.rml`, `numpad/numpad.rml`, `pda/pda.rml`, `sleep/sleep.rml`, `talk/talk.rml`, `test/test.rml`, `trade/trade.rml`, `upgrade/upgrade.rml`

## Старые окна-механизмы (WIDGET) по каталогам

| Каталог | Единиц | Строк | Вхождений старой отрисовки | Экспорт в Lua |
|---|---:|---:|---:|---:|
| `Engine/UI/xrUI` | 9 | 2703 | 38 | 1 |
| `Engine/UI/xrUI/arrow` | 1 | 90 | 0 | 0 |
| `Engine/UI/xrUI/Buttons` | 5 | 919 | 10 | 0 |
| `Engine/UI/xrUI/Callbacks` | 2 | 110 | 0 | 0 |
| `Engine/UI/xrUI/ComboBox` | 1 | 562 | 4 | 0 |
| `Engine/UI/xrUI/Cursor` | 1 | 200 | 25 | 0 |
| `Engine/UI/xrUI/EditBox` | 3 | 549 | 4 | 0 |
| `Engine/UI/xrUI/FontManager` | 1 | 146 | 19 | 0 |
| `Engine/UI/xrUI/Hint` | 1 | 234 | 3 | 0 |
| `Engine/UI/xrUI/InteractiveBackground` | 2 | 187 | 3 | 0 |
| `Engine/UI/xrUI/Lines` | 3 | 747 | 17 | 0 |
| `Engine/UI/xrUI/ListBox` | 3 | 559 | 12 | 0 |
| `Engine/UI/xrUI/ListWnd` | 4 | 1098 | 11 | 0 |
| `Engine/UI/xrUI/MessageBox` | 1 | 631 | 0 | 0 |
| `Engine/UI/xrUI/Options` | 2 | 343 | 0 | 0 |
| `Engine/UI/xrUI/ProgressBar` | 3 | 598 | 16 | 0 |
| `Engine/UI/xrUI/PropertiesBox` | 1 | 307 | 3 | 0 |
| `Engine/UI/xrUI/ScrollBar` | 3 | 1098 | 13 | 0 |
| `Engine/UI/xrUI/ScrollView` | 1 | 626 | 9 | 0 |
| `Engine/UI/xrUI/SpinBox` | 3 | 634 | 4 | 0 |
| `Engine/UI/xrUI/Static` | 4 | 1037 | 46 | 0 |
| `Engine/UI/xrUI/TabControl` | 2 | 470 | 0 | 0 |
| `Engine/UI/xrUI/TrackBar` | 1 | 542 | 10 | 0 |
| `Engine/UI/xrUI/Windows` | 3 | 1824 | 39 | 0 |
| `Engine/UI/xrUI/XML` | 3 | 1857 | 22 | 0 |

## Старые экраны игры (SCREEN)

«Знает RmlUi» - единица сама обращается к показу RmlUi или её класс упомянут в `rml_*.cpp` (экран уже питает документ
или служит ему источником данных). «Нет» - экран виден только старой отрисовкой.

| Единица | Строк | Классы (база) | Старая отрисовка | UI-XML | Lua | Знает RmlUi |
|---|---:|---|---:|---:|---:|---|
| `UIActorMenu` | 1700 | CUIActorMenu (CUIDialogWnd) | 7 | 5 | 3 | да |
| `UIActorMenuInventory` | 1582 | - | 6 | 0 | 8 | нет |
| `UIDragDropListEx` | 1473 | CUIDragDropListEx (CUIWindow), CUICellContainer (CUIWindow) | 22 | 0 | 0 | да |
| `UIMainIngameWnd` | 1265 | CUIMainIngameWnd (CUIWindow) | 15 | 16 | 0 | да |
| `UIHudStatesWnd` | 1097 | CUIHudStatesWnd (CUIWindow) | 5 | 5 | 0 | нет |
| `UIMapWnd` | 1028 | CUIMapWnd (CUIWindow) | 12 | 5 | 2 | нет |
| `MainMenu` | 865 | CMainMenu (IMainMenu) | 9 | 0 | 1 | да |
| `UIMap` | 862 | CUICustomMap (CUIStatic), CUIGlobalMap (CUICustomMap), CUILevelMap (CUICustomMap) | 17 | 0 | 0 | да |
| `UIDialogHolder` | 861 | CDialogHolder (pureFrame) | 26 | 0 | 1 | нет |
| `UIGameTutorial` | 774 | CUISequencer (pureFrame), CUISequenceSimpleItem (CUISequenceItem), CUISequenceVideoItem (CUISequenceItem) | 1 | 12 | 3 | нет |
| `UITalkDialogWnd` | 768 | CUITalkDialogWnd (CUIWindow), CUIQuestionItem (CUIWindow), CUIAnswerItem (CUIWindow) | 6 | 21 | 0 | да |
| `UITalkWnd` | 746 | CUITalkWnd (CUIDialogWnd) | 3 | 0 | 0 | нет |
| `UICellCustomItems` | 744 | CUIInventoryCellItem (CUICellItem), CUIAmmoCellItem (CUIInventoryCellItem), CUIWeaponCellItem (CUIInventoryCellItem) | 7 | 0 | 0 | нет |
| `UIInventoryUtilities` | 701 | - | 20 | 0 | 2 | нет |
| `UIMMShniaga` | 673 | CUIMMMagnifer (CUIStatic), CUIMMShniaga (CUIWindow) | 7 | 14 | 0 | нет |
| `UIActorMenuInitialize` | 641 | - | 0 | 13 | 0 | да |
| `UIInvUpgrade` | 641 | UIUpgrade (CUIWindow), CUIUpgradePoint (CUIStatic) | 3 | 6 | 0 | да |
| `UITaskWnd` | 633 | CUITaskWnd (CUIWindow), CUITaskItem (CUIWindow) | 4 | 8 | 0 | нет |
| `UIPdaWnd` | 608 | CUIPdaWnd (CUIDialogWnd) | 5 | 9 | 1 | да |
| `UIRankingWnd` | 598 | CUIRankingWnd (CUIWindow) | 0 | 9 | 4 | да |
| `game/UIGameSP` | 590 | CUIGameSP (CUIGameCustom), CChangeLevelWnd (CUIDialogWnd) | 3 | 0 | 0 | да |
| `UIActorMenuTrade` | 572 | - | 0 | 0 | 0 | нет |
| `UIActorStateInfo` | 560 | ui_actor_state_wnd (CUIWindow), ui_actor_state_item (UIHintWindow) | 4 | 14 | 0 | нет |
| `UICharacterInfo` | 555 | CUICharacterInfo (CUIWindow) | 0 | 11 | 0 | нет |
| `UICellItem` | 546 | CUICellItem (CUIStatic), CUIDragItem (CUIWindow) | 16 | 6 | 0 | да |
| `UIInventoryUpgradeWnd` | 543 | CUIInventoryUpgradeWnd (CUIWindow) | 4 | 5 | 1 | да |
| `UISecondTaskWnd` | 539 | UITaskListWnd (CUIWindow), UITaskListWndItem (CUIWindow) | 2 | 12 | 0 | нет |
| `UIFactionWarWnd` | 536 | CUIFactionWarWnd (CUIWindow) | 0 | 4 | 3 | нет |
| `UIItemInfo` | 512 | CUIItemInfo (CUIWindow) | 4 | 7 | 0 | нет |
| `UILogsWnd` | 512 | CUILogsWnd (CUIWindow) | 0 | 6 | 0 | нет |
| `UIActorMenu_action` | 502 | - | 2 | 0 | 3 | нет |
| `map_spot` | 483 | CMapSpot (CUIStatic), CMapSpotPointer (CMapSpot), CMiniMapSpot (CMapSpot) | 4 | 13 | 0 | да |
| `UIActorInfo` | 460 | CUIActorInfoWnd (CUIWindow), CUIActorStaticticHeader (CUIWindow), CUIActorStaticticDetail (CUIWindow) | 0 | 43 | 0 | нет |
| `HUDTarget` | 425 | - | 26 | 0 | 0 | да |
| `UIGameTutorialSimpleItem` | 395 | - | 5 | 3 | 1 | нет |
| `hud/HUDManager` | 375 | CHUDManager (CCustomHUD) | 3 | 0 | 0 | нет |
| `ui_af_params` | 370 | CUIArtefactParams (CUIWindow), UIArtefactParamItem (CUIStatic) | 0 | 16 | 0 | нет |
| `game/UIGameCustom_windows` | 369 | - | 4 | 3 | 0 | да |
| `UIHelper` | 357 | - | 0 | 53 | 0 | нет |
| `UIWpnParams` | 357 | CUIWpnParams (CUIWindow), CUIConditionParams (CUIWindow) | 0 | 21 | 5 | нет |
| `game/UIGameCustom` | 357 | StaticDrawableWrapper (IPureDestroyableObject), CUIGameCustom (FactoryObjectBase) | 3 | 2 | 1 | да |
| `UIEditKeyBind` | 350 | CUIEditKeyBind (CUIStatic) | 1 | 0 | 0 | нет |
| `UIOutfitInfo` | 347 | CUIOutfitImmunity (CUIStatic), CUIOutfitInfo (CUIWindow) | 0 | 12 | 0 | нет |
| `UIMotionIcon` | 338 | CUIMotionIcon (CUIStatic) | 3 | 5 | 0 | нет |
| `UIMapWndActions` | 323 | CMapActionPlanner (CActionPlanner) | 0 | 0 | 0 | нет |
| `Restrictions` | 312 | - | 0 | 0 | 0 | нет |
| `UIBoosterInfo` | 310 | CUIBoosterInfo (CUIWindow), UIBoosterInfoItem (CUIWindow) | 0 | 9 | 0 | нет |
| `UILoadingScreen` | 309 | UILoadingScreen (ILoadingScreen), NullLoadingScreen (ILoadingScreen) | 7 | 5 | 0 | да |
| `UIInvUpgradeProperty` | 307 | UIProperty (CUIWindow), UIInvUpgPropertiesWnd (CUIWindow) | 0 | 7 | 0 | нет |
| `UIInvUpgradeInfo` | 300 | UIInvUpgradeInfo (CUIWindow) | 3 | 3 | 1 | нет |
| `hud/HitMarker` | 291 | CHitMarker (Noncopyable) | 12 | 0 | 0 | нет |
| `UIZoneMap` | 288 | - | 2 | 13 | 0 | нет |
| `UIActorMenuDeadBodySearch` | 282 | - | 0 | 0 | 0 | нет |
| `UIDragDropReferenceList` | 281 | CUIDragDropReferenceList (CUIDragDropListEx) | 2 | 2 | 0 | нет |
| `UITextBanner` | 276 | - | 6 | 0 | 0 | нет |
| `UIRankFaction` | 262 | CUIRankFaction (CUIWindow) | 0 | 5 | 0 | нет |
| `UIScriptWnd_script` | 254 | - | 0 | 0 | 33 | нет |
| `UIGameTutorialVideoItem` | 251 | - | 5 | 5 | 0 | нет |
| `UIFrameRect` | 248 | CUIFrameRect (CUISimpleWindow) | 4 | 0 | 0 | нет |
| `UIKeyBinding` | 239 | CUIKeyBinding (CUIWindow) | 0 | 21 | 0 | нет |
| `UIMapFilters` | 238 | CUIMapFilters (CUIWindow) | 0 | 4 | 0 | нет |
| `map_hint` | 234 | CUIMapLocationHint (CUIFrameWindow) | 0 | 7 | 0 | нет |
| `UIColorAnimatorWrapper` | 227 | - | 0 | 0 | 0 | нет |
| `UILoadingScreenHardcoded` | 220 | - | 0 | 0 | 0 | нет |
| `FactionState` | 218 | - | 0 | 0 | 3 | нет |
| `HUDCrosshair` | 208 | - | 29 | 0 | 0 | нет |
| `UIFrameLine` | 205 | CUIFrameLine (CUICustomItem) | 3 | 0 | 0 | нет |
| `UIRankingsCoC` | 197 | CUIRankingsCoC (CUIWindow) | 2 | 5 | 6 | нет |
| `UIInventoryUpgradeWnd_add` | 191 | - | 0 | 3 | 0 | нет |
| `UIActorMenu_script` | 189 | - | 0 | 0 | 6 | нет |
| `UIMessagesWindow` | 187 | CUIMessagesWindow (CUIWindow) | 1 | 6 | 0 | нет |
| `UIAchievements` | 181 | CUIAchievements (CUIWindow) | 3 | 5 | 1 | да |
| `UIMapLegend` | 178 | UIMapLegend (CUIWindow), UIMapLegendItem (CUIWindow) | 0 | 10 | 0 | нет |
| `UIActorMenuUpgrade` | 175 | - | 0 | 0 | 0 | нет |
| `UIGameLog` | 167 | CUIGameLog (CUIScrollView) | 3 | 1 | 0 | нет |
| `UIMessageBoxEx` | 162 | CUIMessageBoxEx (CUIDialogWnd) | 0 | 0 | 0 | да |
| `FractionState` | 154 | - | 0 | 0 | 3 | нет |
| `UIOutfitSlot` | 152 | CUIOutfitDragDropList (CUIDragDropListEx) | 4 | 0 | 0 | нет |
| `UIChatWnd` | 144 | CUIChatWnd (CUIDialogWnd) | 0 | 6 | 0 | нет |
| `ArtefactDetectorUI` | 143 | CUIDetectorWave (CUIFrameLineWnd), CUIArtefactDetectorSimple (CUIArtefactDetectorBase), CUIArtefactDetectorElite (CUIArtefactDetectorBase) | 1 | 4 | 0 | нет |
| `MMSound` | 139 | - | 0 | 3 | 0 | нет |
| `UIPdaKillMessage` | 137 | CUIPdaKillMessage (CUIColorAnimConrollerContainer) | 3 | 0 | 0 | нет |
| `UIDialogWnd` | 130 | CUIDialogWnd (CUIWindow) | 0 | 0 | 1 | нет |
| `UIWarState` | 127 | UIWarState (UIHintWindow) | 5 | 5 | 0 | нет |
| `UIXmlInit` | 124 | CUIXmlInit (CUIXmlInitBase) | 0 | 20 | 0 | нет |
| `FactionState_inline` | 119 | - | 0 | 0 | 0 | нет |
| `UITimeDilator` | 111 | - | 0 | 0 | 0 | нет |
| `UIStatix` | 108 | CUIStatix (CUIStatic) | 0 | 0 | 0 | нет |
| `UIDebugFonts` | 105 | CUIDebugFonts (CUIDialogWnd) | 2 | 0 | 0 | нет |
| `UIMapWnd2` | 105 | - | 0 | 1 | 0 | нет |
| `UIArtefactPanel` | 102 | CUIArtefactPanel (CUIWindow) | 5 | 5 | 0 | нет |
| `UILabel` | 94 | CUILabel (CUIFrameLineWnd) | 5 | 0 | 0 | нет |
| `CExtraContentFilter` | 93 | - | 0 | 0 | 0 | нет |
| `UINewsItemWnd` | 90 | CUINewsItemWnd (CUIWindow) | 0 | 4 | 0 | нет |
| `UIScriptWnd` | 89 | CUIDialogWndEx (CUIDialogWnd) | 0 | 0 | 7 | нет |
| `UISleepStatic` | 89 | CUISleepStatic (CUIStatic) | 5 | 0 | 1 | нет |
| `UIWeightBar` | 88 | CUIWeightBar (CUIWindow) | 0 | 2 | 0 | нет |
| `FractionState_inline` | 82 | - | 0 | 0 | 0 | нет |
| `ContextMenu` | 80 | - | 4 | 0 | 0 | нет |
| `UIDiaryWnd` | 73 | CUIDiaryWnd (CUIWindow) | 3 | 0 | 0 | нет |
| `UITradeBar` | 70 | CUITradeBar (CUIStatic) | 0 | 4 | 0 | нет |
| `UIMoneyIndicator` | 68 | CUIMoneyIndicator (CUIWindow) | 1 | 13 | 0 | нет |
| `UIListItemAdv` | 66 | CUIListItemAdv (CUIListItem) | 0 | 0 | 0 | нет |
| `UIPdaMsgListItem` | 64 | CUIPdaMsgListItem (CUIColorAnimConrollerContainer) | 2 | 11 | 0 | нет |
| `map_script` | 56 | - | 0 | 0 | 2 | нет |
| `UIOptConCom` | 53 | - | 0 | 0 | 0 | нет |
| `game/UIGameCustom_script` | 44 | - | 0 | 0 | 1 | нет |
| `UICellItemFactory` | 33 | - | 0 | 0 | 0 | нет |
| `KillMessageStruct` | 31 | - | 1 | 0 | 0 | нет |
| `multiplayer/player_name_modifyer` | 25 | - | 0 | 0 | 0 | нет |
| `UIMapWndActionsSpace` | 24 | - | 0 | 0 | 0 | нет |
| `UIWheelMenu` | 21 | CUIWheelMenu (CUIDialogWnd) | 0 | 1 | 0 | нет |
| `UICarPanel` | 4 | - | 0 | 0 | 0 | нет |
| `UITradeWnd` | 4 | - | 0 | 0 | 0 | нет |

Итог по экранам: знают RmlUi - 20 единиц (13386 строк), не знают - 94 единиц (26775 строк).

