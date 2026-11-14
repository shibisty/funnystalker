#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_API

class CGameObject;

// Пересобрать всё, что привязано к СКЕЛЕТУ, после подмены визуала.
//
// `cNameVisual_set()` создаёт новый визуал и зовёт виртуальный `OnChangeVisual()`,
// который чинит физподдержку и актёра. Но менеджер анимаций сталкера и монстра
// он не трогает: их привязка к скелету живёт в `reload()`, и без него
// `CStalkerAnimationManager` продолжает показывать на СТАРЫЙ `IKinematicsAnimated`
// со своими `CBlend*`. При смене визуала персонаж оставался в позе привязки;
// при смене рендера на лету, где старый скелет ещё и освобождён, это
// access violation в `CStalkerAnimationManager::update_impl`.
//
// Последовательность разобрана и выверена в `xrGameNpcSetVisual` (xrGame.cpp);
// здесь она вынесена, чтобы у неё был один владелец на оба вызова.
XRGAMEPLAY_API void rebind_after_visual_change(CGameObject* object);
