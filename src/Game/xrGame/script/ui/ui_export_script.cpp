#include "pch_script.h"

#include "ui/MainMenu.h"

#include "Engine/UI/xrUI/ComboBox/UIComboBox.h"

// Including CScriptXmlInit to prevent it being optimized out by the linker
#include "ScriptXMLInit.h" // don't remove!

#include "ui/UIMessageBoxEx.h"
#include "ui/UIMMShniaga.h"
#include "ui/UISleepStatic.h"

IMPLEMENT_SCRIPT_REGISTER_NODE(CDialogHolder) // net1257
void CDialogHolder::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CDialogHolder>("CDialogHolder")
            .def("TopInputReceiver", &CDialogHolder::TopInputReceiver)
            .def("MainInputReceiver", &CDialogHolder::TopInputReceiver)
            .def("SetTopInputReceiver", &CDialogHolder::SetMainInputReceiver)
            .def("SetMainInputReceiver", &CDialogHolder::SetMainInputReceiver)
            .def("start_stop_menu", &CDialogHolder::StartStopMenu)
            .def("AddDialogToRender", &CDialogHolder::AddDialogToRender)
            .def("RemoveDialogToRender", &CDialogHolder::RemoveDialogToRender)
    ];
}

IMPLEMENT_SCRIPT_REGISTER_NODE(CUIDialogWnd, CUIWindow, CDialogHolder) // net1257
void CUIDialogWnd::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CUIDialogWnd, CUIWindow>("CUIDialogWnd")
            .def("ShowDialog", &CUIDialogWnd::ShowDialog)
            .def("HideDialog", &CUIDialogWnd::HideDialog)
            .def("GetHolder", &CUIDialogWnd::GetHolder)
            .def("SetHolder", &CUIDialogWnd::SetHolder),

        class_<CUIMessageBoxEx, CUIDialogWnd>("CUIMessageBoxEx")
            .def(constructor<>())
            .def("Init", &CUIMessageBoxEx::InitMessageBox)
            .def("InitMessageBox", &CUIMessageBoxEx::InitMessageBox)
            .def("SetText", &CUIMessageBoxEx::SetText)
            .def("GetHost", &CUIMessageBoxEx::GetHost)
            .def("GetPassword", &CUIMessageBoxEx::GetPassword)
    ];
}

IMPLEMENT_SCRIPT_REGISTER_NODE(CMainMenu, CDialogHolder, CUIDialogWnd, CUIWindow) // net1257
void CMainMenu::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CGameFont>("CGameFont")
            .enum_("EAligment")
            [
                value("alLeft", int(CGameFont::alLeft)),
                value("alRight", int(CGameFont::alRight)),
                value("alCenter", int(CGameFont::alCenter))
            ],

        // net181: GameSpy (патчи, CD-key, логин/аккаунт/профиль), демо MP, список серверов
        // и карт удалены. GetGSVer оставлен как имя для стоковых ui_main_menu.script.
        class_<CMainMenu, CDialogHolder>("CMainMenu")
            .def("GetGameVersion", &CMainMenu::GetGameVersion)
            .def("GetGSVer", &CMainMenu::GetGameVersion)
            .def("GetPlayerName", &CMainMenu::GetPlayerName),

        class_<CUIMMShniaga, CUIWindow>("CUIMMShniaga")
            .enum_("enum_page_id")
            [
                value("epi_main", CUIMMShniaga::epi_main),
                value("epi_new_game", CUIMMShniaga::epi_new_game),
                value("epi_new_network_game", CUIMMShniaga::epi_new_network_game)
            ]
            .def("SetVisibleMagnifier", &CUIMMShniaga::SetVisibleMagnifier)
            .def("SetPage", &CUIMMShniaga::SetPage)
            .def("ShowPage", &CUIMMShniaga::ShowPage)
    ];

    module(luaState, "main_menu")
    [
        def("get_main_menu", &MainMenu)
    ];
}

IMPLEMENT_SCRIPT_REGISTER_NODE(CUISleepStatic, CUIStatic) // net1257
void CUISleepStatic::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CUISleepStatic, CUIStatic>("CUISleepStatic")
            .def(constructor<>())
    ];
}
