#pragma once

enum
{
    AF_GODMODE = (1 << 0),
    AF_NO_CLIP = (1 << 1),
    AF_UNLIMITEDAMMO = (1 << 3),
    AF_RUN_BACKWARD = (1 << 4),
    AF_AUTOPICKUP = (1 << 5),
    AF_PSP = (1 << 6),
    AF_DYNAMIC_MUSIC = (1 << 7),
    AF_GODMODE_RT = (1 << 8),
    AF_IMPORTANT_SAVE = (1 << 9),
    AF_CROUCH_TOGGLE = (1 << 10),
    AF_MULTI_ITEM_PICKUP = (1 << 11),
    AF_LOADING_STAGES = (1 << 12),
    AF_ALWAYS_USE_ATTITUDE_SENSORS = (1 << 13), // or only when zooming if false
    AF_USE_TRACERS = (1 << 14),
    AF_FIRST_PERSON_BODY = (1 << 15), // net451: ноги и тело от первого лица (g_actor_body)
};

extern Flags32 psActorFlags;
extern float g_actor_body_shift; // net451: тело от первого лица - сдвиг модели назад, м
extern int g_actor_body_show; // net462: сколько тела видно снизу вверх, % (0 - нет, 100 - всё, с головой)
extern int g_actor_body_cut; // net464: 1 - ровный срез (скрытое не рисуется), 0 - сведение в точку (net451)
extern float g_actor_body_upright; // net462: корпус прямо (0 - как в анимации, 1 - без наклона при ходьбе и беге)
extern BOOL GodMode();

extern float psLookIntensityMin;
extern float psLookIntensityMax;
extern float psLookIntensityStep;

extern float psCursorIntensityMin;
extern float psCursorIntensityMax;
extern float psCursorIntensityStep;

extern int psActorSleepTime;
