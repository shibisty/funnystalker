////////////////////////////////////////////////////////////////////////////
//  Created     : 19.06.2018
//  Authors     : Xottab_DUTY (OpenXRay project)
//                FozeSt
//                Unfainthful
//
//  Copyright (C) GSC Game World - 2018
////////////////////////////////////////////////////////////////////////////
#pragma once

class XR_NOVTABLE ILoadingScreen
{
public:
    virtual ~ILoadingScreen() = 0;

    virtual void Initialize() = 0;

    [[nodiscard]]
    virtual bool IsShown() const = 0;
    virtual void Show(bool show) = 0;

    virtual void Update(int stagesCompleted, int stagesTotal) = 0;
    virtual void Draw() = 0;

    virtual void SetLevelLogo(const char* name) = 0;
    virtual void SetStageTitle(const char* title) = 0;
    virtual void SetStageTip(const char* header, const char* tipNumber, const char* tip) = 0;

    // Новые методы - только в конец класса (правило 17).
    //
    // Минимальный режим: остаётся строка стадии, всё остальное - заставка,
    // логотип уровня, полоса и советы - скрыто. Нужен смене рендера на лету:
    // она гоняет тот же путь загрузки уровня, но закрывать при этом экран
    // полноэкранной картинкой незачем - смысл операции в том, чтобы видеть,
    // как меняется картинка.
    virtual void SetMinimalMode(bool /*minimal*/) {}

    // Подложка минимального режима: имя текстуры (без пути и расширения),
    // которую надо растянуть на весь экран вместо очистки в чёрный. Пустое имя
    // возвращает очистку.
    //
    // Смена рендера снимает кадр перед сносом устройства и кладёт dds в
    // $game_saves$ - загрузчик текстур ищет и там. Шейдер, которым он рисуется,
    // - dxUIShader, а тот умеет пересобирать себя после свопа сам, так что
    // подложка переживает пересоздание устройства без нашего участия.
    virtual void SetBackdrop(pcstr /*texture_name*/) {}
};

inline ILoadingScreen::~ILoadingScreen() = default;
