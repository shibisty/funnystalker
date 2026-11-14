#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1255: экспорт механизмов (xrGameplay)

#include "Core/xrCore/common/object_interfaces.h"
#include "inventory_space.h"
#include "gametype_chooser.h"
#include "ui/UIDialogHolder.h"
#include "Engine/xrEngine/CustomHUD.h"
#include "script/game_object/script_game_object.h"
#include "Core/xrCore/common/xr_string.h"

// fwd. decl.
class CTeamBaseZone;
class game_cl_GameState;
class CUIDialogWnd;
class CUICaption;
class CUIStatic;
class CUIWindow;
class CUIXml;
class CUIActorMenu;
class CUIPdaWnd;
struct KillMessageStruct;
class CUIMainIngameWnd;
class CUIMessagesWindow;

class XRGAMEPLAY_API StaticDrawableWrapper : public IPureDestroyableObject
{
public:
    CUIStatic* m_static;
    float m_endTime;
    shared_str m_name;

    StaticDrawableWrapper();
    virtual void destroy();
    void Draw();
    void Update();
    CUIStatic* wnd() { return m_static; }
    bool IsActual() const;
    void SetText(const char* text);
};

struct MPLevelDesc
{
    shared_str map_name;
    shared_str map_ver;
    bool operator==(const MPLevelDesc& rhs) { return map_name == rhs.map_name && map_ver == rhs.map_ver; }
};

struct SGameTypeMaps
{
    shared_str m_game_type_name;
    EGameIDs m_game_type_id;
    xr_vector<MPLevelDesc> m_map_names;
};

struct MPWeatherDesc
{
    shared_str Name;
    shared_str StartTime;
};

class CMapListHelper
{
private:
    xr_vector<SGameTypeMaps> m_storage;
    xr_vector<MPWeatherDesc> m_weathers;

public:
    const SGameTypeMaps& GetMapListFor(const shared_str& gameType);
    const SGameTypeMaps& GetMapListFor(const EGameIDs gameId);
    const xr_vector<MPWeatherDesc>& GetGameWeathers();

private:
    void Load();
    void LoadMapInfo(const char* cfgName, const xr_string& levelName, const char* levelVer = "1.0");
    SGameTypeMaps* GetMapListInt(const shared_str& gameType);
};

extern CMapListHelper gMapListHelper;

class CUIGameCustom : public FactoryObjectBase, public CDialogHolder, public CUIResetNotifier
{
protected:
    CUIWindow* Window;
    CUIXml* MsgConfig;
    xr_vector<StaticDrawableWrapper*> CustomStatics;
    CUIActorMenu* ActorMenu;
    CUIPdaWnd* PdaMenu;
    bool showGameIndicators;

public:
    // XXX nitrocaster: make not public
    CUIMainIngameWnd* UIMainIngameWnd;
    CUIMessagesWindow* m_pMessagesWnd;
    const xr_vector<StaticDrawableWrapper*>& GetCustomStatics() const { return CustomStatics; } // net989

    CUIGameCustom();
    virtual ~CUIGameCustom();
    XRGAMEPLAY_API virtual void SetClGame(game_cl_GameState* gameState);
    virtual void OnInventoryAction(PIItem item, u16 actionType);
    virtual void Init(int stage) {}
    virtual void Render();
    virtual void OnFrame() override;
    virtual void OnUIReset() override;
    IC CUIActorMenu& GetActorMenu() const { return *ActorMenu; }
    IC CUIPdaWnd& GetPdaMenu() const { return *PdaMenu; }
    bool ShowActorMenu();
    void HideActorMenu();
    void UpdateActorMenu(); //Alundaio
    CScriptGameObject* CurrentItemAtCell(); //Alundaio
    bool ShowPdaMenu();
    void HidePdaMenu();
    void ShowMessagesWindow();
    void HideMessagesWindow();
    void ShowGameIndicators(bool show) { showGameIndicators = show; }
    bool GameIndicatorsShown() { return showGameIndicators; }
    void ShowCrosshair(bool show) { psHUD_Flags.set(HUD_CROSSHAIR_RT, show); }
    bool CrosshairShown() { return !!psHUD_Flags.test(HUD_CROSSHAIR_RT); }
    virtual void HideShownDialogs() {}
    virtual void ReinitDialogs() {}
    XRGAMEPLAY_API StaticDrawableWrapper* AddCustomStatic(const char* id, bool singleInstance, float ttlDefault = -1.0f);
    StaticDrawableWrapper* GetCustomStatic(const char* id);
    void RemoveCustomStatic(const char* id);
    XRGAMEPLAY_API void CommonMessageOut(const char* text);
    virtual void ChangeTotalMoneyIndicator(const char* newMoneyString) {}
    virtual void DisplayMoneyChange(const char* deltaMoney) {}
    virtual void DisplayMoneyBonus(KillMessageStruct* bonus) {}
    virtual void UnLoad();
    void Load();
    XRGAMEPLAY_API void OnConnected();
    // net1249 (G1b.17): тела - домен, механизм зовёт через ui_game_custom_hooks (указатели на члены)
public:
    StaticDrawableWrapper* AddCustomStatic_domain(const char* id, bool singleInstance, float ttlDefault);
    void CommonMessageOut_domain(const char* text);
    void OnConnected_domain();

    void UpdatePda();
    void update_fake_indicators(u8 type, float power);
    void enable_fake_indicators(bool enable);

    pcstr GetDebugType() override { return "CUIGameCustom"; }
    bool FillDebugTree(const CUIDebugState& debugState) override;
    void FillDebugInfo() override;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CDialogHolder); // net1257: узел - в .cpp с script_register (домен)
};

extern XRGAMEPLAY_API CUIGameCustom* CurrentGameUI();

// net1249 (G1b.17): таблица тел CUIGameCustom в домене (экземпляр - objects/base/domain_hooks.cpp)
struct ui_game_custom_hooks_t
{
    StaticDrawableWrapper* (CUIGameCustom::*AddCustomStatic)(const char* id, bool singleInstance, float ttlDefault){};
    void (CUIGameCustom::*CommonMessageOut)(const char* text){};
    void (CUIGameCustom::*OnConnected)(){};
};
extern XRGAMEPLAY_DATA ui_game_custom_hooks_t ui_game_custom_hooks;
