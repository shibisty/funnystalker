////////////////////////////////////////////////////////////////////////////
//  Created     : 19.06.2018
//  Authors     : Xottab_DUTY (OpenXRay project)
//                FozeSt
//                Unfainthful
//
//  Copyright (C) GSC Game World - 2018
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "UILoadingScreen.h"
#include "rml_game.h" // net983: экран загрузки на новом интерфейсе
#include "UILoadingScreenHardcoded.h"

#include "UIHelper.h"
#include "Engine/UI/xrUI/XML/UITextureMaster.h"

UILoadingScreen::UILoadingScreen()
    : CUIWindow("UILoadingScreen"),
      loadingProgress(nullptr), loadingProgressPercent(nullptr),
      loadingLogo(nullptr),     loadingStage(nullptr),
      loadingHeader(nullptr),   loadingTipNumber(nullptr), loadingTip(nullptr)
{
    alwaysShowStage = false;
    UILoadingScreen::Initialize();
}

void UILoadingScreen::Initialize()
{
    CUIXml uiXml;
    const bool loaded = uiXml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "ui_mm_loading_screen.xml", false);

    // It was hardcoded even harder anyway. (search in history for deleted dxApplicationRender class)
    // Hardcoded XML is more flexible, so:
    if (!loaded) // then just use preset we have
    {
        // First, process textures description for loading screen (just in case)
        uiXml.Set(GetLoadingScreenTexturesDescr());
        CUITextureMaster::ParseShTexInfo(uiXml, false);
        uiXml.ClearInternal(); // cleanup

        // And then, set loading screen itself
        uiXml.Set(GetLoadingScreenXML());
    }

    pcstr xmlNode = "background";

    string64 temp;
    strconcat(temp, "background_", StringTable().GetCurrentLanguage().c_str());
    if (uiXml.NavigateToNode(temp))
        xmlNode = temp;

    if (uiXml.ReadAttribInt("loading_progress", 0, "under_background", 1))
    {
        loadingProgress = UIHelper::CreateProgressBar(uiXml, "loading_progress", this);
        CUIXmlInit::InitWindow(uiXml, xmlNode, 0, this);
    }
    else
    {
        CUIXmlInit::InitWindow(uiXml, xmlNode, 0, this);
        loadingProgress = UIHelper::CreateProgressBar(uiXml, "loading_progress", this);
    }

    alwaysShowStage = uiXml.ReadAttribInt("loading_stage", 0, "always_show");

    xmlNode = "loading_logo";
    strconcat(temp, "loading_logo_", StringTable().GetCurrentLanguage().c_str());
    if (uiXml.NavigateToNode(temp))
        xmlNode = temp;

    loadingLogo = UIHelper::CreateStatic(uiXml, xmlNode, this);

    loadingProgressPercent = UIHelper::CreateStatic(uiXml, "loading_progress_percent", this, false);
    loadingStage = UIHelper::CreateStatic(uiXml, "loading_stage", this, false);
    loadingHeader = UIHelper::CreateStatic(uiXml, "loading_header", this, false);
    loadingTipNumber = UIHelper::CreateStatic(uiXml, "loading_tip_number", this, false);
    loadingTip = UIHelper::CreateStatic(uiXml, "loading_tip", this, false);
}

void UILoadingScreen::Update(const int stagesCompleted, const int stagesTotal)
{
    ScopeLock scope(&loadingLock);

    const float progress = float(stagesCompleted) / stagesTotal * loadingProgress->GetRange_max();
    loadingProgress->ForceSetProgressPos(progress); // XXX: use SetProgressPos() when CApplication rendering will be integrated into the normal rendering cycle

    rml_game::loading_progress(stagesCompleted, stagesTotal); // net983
    if (loadingProgressPercent)
    {
        string16 buf;
        xr_sprintf(buf, "%.0f%%", loadingProgress->GetProgressPos());
        loadingProgressPercent->SetText(buf);
    }

    CUIWindow::Update();
}

void UILoadingScreen::Draw()
{
    ScopeLock scope(&loadingLock);

    // В минимальном режиме рисуем ОДНУ строку стадии, а не прячем остальное по
    // одному. Первая попытка была именно такой - скрыть поля по именам, - и она
    // не сработала: заставка это безымянный auto_static внутри узла
    // <background>, указателя на него здесь нет вовсе. Да и Show(true) на каждой
    // стадии сбрасывал бы видимость обратно.
    if (minimalMode)
    {
        // Подложка вместо чистки.
        //
        // Кадровый буфер RenderBegin() не трогает, а заставка в минимальном
        // режиме не рисуется - без затирания текст каждой стадии ложился бы
        // поверх предыдущего и сливался в кашу. Затирать чёрным - значит
        // потерять ровно то, ради чего своп и делался на лету: видеть сцену,
        // пока меняется рендер. Поэтому если подложка есть - растягиваем на
        // весь экран снятый перед свопом кадр, и только если её нет, чистим.
        if (backdrop)
            backdrop->Draw();
        else
            GEnv.Render->ClearTarget();

        if (loadingStage)
            loadingStage->Draw();
        return;
    }

    if (rml_game::loading_draw()) // net983: новый интерфейс нарисовал экран сам
        return;
    CUIWindow::Draw();
}

void UILoadingScreen::SetMinimalMode(bool minimal)
{
    ScopeLock scope(&loadingLock);
    minimalMode = minimal;
}

void UILoadingScreen::SetBackdrop(pcstr texture_name)
{
    ScopeLock scope(&loadingLock);

    if (!texture_name || !texture_name[0])
    {
        // Пустое имя - снять подложку. Сам объект держим: следующий своп
        // случится с тем же именем файла, а пересоздавать окно каждый раз
        // незачем.
        backdropTexture = nullptr;
        if (backdrop)
            backdrop->Show(false);
        return;
    }

    if (!backdrop)
    {
        backdrop = xr_new<CUIStatic>("loading backdrop");
        backdrop->SetStretchTexture(true);
        // Ребёнком - ради времени жизни: окно удалит его само. Рисуем мы его
        // руками, а в обычном режиме он скрыт, так что CUIWindow::Draw() его не
        // трогает.
        AttachChild(backdrop);
        backdrop->SetAutoDelete(true);
    }

    Frect screen;
    screen.set(0.0f, 0.0f, UI_BASE_WIDTH, UI_BASE_HEIGHT);
    backdrop->SetWndRect(screen);

    // Имя одно и то же от свопа к свопу, а файл под ним каждый раз новый.
    // Ресурсный менеджер к этому моменту уже пересоздан вместе с рендером, то
    // есть его кэш пуст, и InitTexture честно перечитает файл с диска.
    backdropTexture = texture_name;
    backdrop->InitTexture(texture_name);
    backdrop->Show(true);
}

void UILoadingScreen::SetLevelLogo(const char* name)
{
    ScopeLock scope(&loadingLock);

    loadingLogo->InitTexture(name);
    rml_game::loading_logo(name); // net983
}

void UILoadingScreen::SetStageTitle(const char* title)
{
    // Only if enabled by user or forced to be displayed by XML
    // And if exist at all.
    // В минимальном режиме строка стадии - единственное, что вообще рисуется,
    // так что настройка игрока её здесь не выключает.
    if ((psActorFlags.test(AF_LOADING_STAGES) || alwaysShowStage || minimalMode) && loadingStage)
    {
        ScopeLock scope(&loadingLock);

        loadingStage->SetText(title);
    }
    rml_game::loading_stage(title); // net983
}

void UILoadingScreen::SetStageTip(const char* header, const char* tipNumber, const char* tip)
{
    ScopeLock scope(&loadingLock);

    if (loadingHeader)
        loadingHeader->SetText(header);
    if (loadingTipNumber)
        loadingTipNumber->SetText(tipNumber);
    if (loadingTip)
        loadingTip->SetText(tip);
    rml_game::loading_tip(header, tipNumber, tip); // net983
}

void UILoadingScreen::Show(bool show)
{
    CUIWindow::Show(show);
    if (!show)
        rml_game::loading_hide(); // net983
    if (!show)
    {
        loadingLogo->GetStaticItem()->GetShader()->destroy();
        if (loadingStage)
            loadingStage->SetText(nullptr);
        SetStageTip(nullptr, nullptr, nullptr);
    }
}

bool UILoadingScreen::IsShown() const
{
    return CUIWindow::IsShown();
}
