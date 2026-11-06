// HUDCrosshair.h:  крестик прицела, отображающий текущую дисперсию
//
//////////////////////////////////////////////////////////////////////

#pragma once

#define HUD_CURSOR_SECTION "hud_cursor"

#include "Engine/UI/xrUI/ui_defs.h"

class CHUDCrosshair
{
private:
    float cross_length_perc;
    float min_radius_perc;
    float max_radius_perc;

    //текущий радиус прицела
    float radius;
    float target_radius;
#ifdef DEBUG
    float fb_radius;
#endif
    // ref_geom 		hGeomLine;
    ui_shader hShader;

public:
    u32 cross_color;

    CHUDCrosshair();
    ~CHUDCrosshair();

    void OnRender();
    void SetDispersion(float disp);
#ifdef DEBUG
    void SetFirstBulletDispertion(float fbdisp);
    void OnRenderFirstBulletDispertion();
#endif

    void Load();

    // net988 (U6.2): прицел рисует новый интерфейс - отступ от центра и длина штриха (пиксели экрана), как в OnRender
    void RmlMeasure(float& gap, float& length);
};
