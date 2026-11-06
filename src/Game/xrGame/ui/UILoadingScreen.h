////////////////////////////////////////////////////////////////////////////
//  Created     : 19.06.2018
//  Authors     : Xottab_DUTY (OpenXRay project)
//                FozeSt
//                Unfainthful
//
//  Copyright (C) GSC Game World - 2018
////////////////////////////////////////////////////////////////////////////
#pragma once

#include "Engine/xrEngine/ILoadingScreen.h"
#include "Engine/UI/xrUI/Static/UIStatic.h"
#include "Engine/UI/xrUI/Windows/UIWindow.h"

class CApplication;

class UILoadingScreen final : public ILoadingScreen, public CUIWindow
{
    Lock loadingLock;
    bool alwaysShowStage;

    // Минимальный режим смены рендера: рисуется только строка стадии.
    bool minimalMode{ false };

    // Подложка минимального режима - снятый перед свопом кадр. Создаётся по
    // требованию, чтобы обычная загрузка уровня за неё не платила.
    CUIStatic* backdrop{ nullptr };
    shared_str backdropTexture;

    CUIProgressBar* loadingProgress;
    CUIStatic* loadingProgressPercent;
    CUIStatic* loadingLogo;

    CUIStatic* loadingStage;
    CUIStatic* loadingHeader;
    CUIStatic* loadingTipNumber;
    CUIStatic* loadingTip;

public:
    UILoadingScreen();

    void Initialize() override;

    void Show(bool show) override;

    [[nodiscard]]
    bool IsShown() const override;

    void Update(const int stagesCompleted, const int stagesTotal) override;
    void Draw() override;

    void SetLevelLogo(const char* name) override;
    void SetStageTitle(const char* title) override;
    void SetStageTip(const char* header, const char* tipNumber, const char* tip) override;
    void SetMinimalMode(bool minimal) override;
    void SetBackdrop(pcstr texture_name) override;

    pcstr GetDebugType() override { return "UILoadingScreen"; }
};

class NullLoadingScreen : public ILoadingScreen
{
public:
    void Initialize() override {}

    [[nodiscard]]
    bool IsShown() const override { return false; }
    void Show(bool /*status*/) override {}

    void Update(int /*stagesCompleted*/, int /*stagesTotal*/) override {}
    void Draw() override {}

    void SetLevelLogo(cpcstr /*name*/) override {}
    void SetStageTitle(cpcstr /*title*/) override {}
    void SetStageTip(cpcstr /*header*/, cpcstr /*tipNumber*/, cpcstr /*tip*/) override {}
    void SetMinimalMode(bool /*minimal*/) override {}
    void SetBackdrop(pcstr /*texture_name*/) override {}
};
