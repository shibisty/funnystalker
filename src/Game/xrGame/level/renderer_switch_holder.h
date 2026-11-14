#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1255: экспорт механизмов (xrGameplay)

#include "Engine/xrEngine/IRenderResettable.h"

#include "Core/xrCore/common/xr_unordered_map.h"
#include "Engine/xrEngine/api/render/Kinematics.h" // UpdateCallback

class IGameObject;
class CPS_Instance;

// Держатели объектов рендера на стороне игры.
//
// Смена рендера на лету сносит ресурсный менеджер и пул моделей вместе со старой
// реализацией. Всё, что игра получила от рендера, после этого - освобождённая
// память; первый доживший до конца своп умер на следующем же кадре по адресу 0.
//
// Механизм IRenderResettable для этого и написан, но реализаторов у него до сих
// пор не было. Это первый: он отпускает то, что держит игра, до сноса и
// пересоздаёт после подъёма.
//
// Семейства и то, чем их чинят:
//   визуалы объектов   - имя визуала и cNameVisual_set();
//   партиклы           - имя эффекта из IParticleCustom и model_CreateParticles;
//   HUD игрока         - пересоздание g_player_hud (CHudItem ищет своё крепление
//                        через g_player_hud каждый раз, ничего не кэшируя, так
//                        что висячих указателей это не оставляет);
//   окружение          - готовая пара CEnvironment::OnDeviceDestroy/Create.
//
// Не закрыто: массивы следов (IWallMarkArray) и динамический свет. И то и другое
// стреляет только при использовании, а не каждый кадр, поэтому ждёт замера.
class XRGAMEPLAY_API CRendererSwitchHolder : public IRenderResettable
{
    // Визуал заменяется НАПРЯМУЮ, минуя cNameVisual_set(): та при пустом имени
    // зовёт OnChangeVisual(), а `CPhysicsShellHolder` на визуал == 0 УДАЛЯЕТ
    // физическую оболочку. Объект не должен видеть «визуал пропал» - для него
    // это замена, а не снятие. Имя остаётся на объекте и переживает своп само;
    // сохранять нужно только то, что живёт в самом скелете.
    struct saved_visual
    {
        UpdateCallback callback;
        void* callback_param;
    };

    // Ключ - указатель на объект: между отпусканием и возвратом список объектов
    // может измениться, и оба прохода идут ОБХОДОМ ТЕКУЩЕГО СПИСКА.
    using saved_visuals = xr_unordered_map<IGameObject*, saved_visual>;

    struct saved_particle
    {
        CPS_Instance* instance;
        shared_str name;
        Fmatrix parent;   // где эффект стоит НА САМОМ ДЕЛЕ
        BOOL parent_xform; // как эту матрицу применяли
        bool playing;
        bool hud;
    };

    saved_visuals m_objects;
    xr_vector<saved_particle> m_particles;
    bool m_had_player_hud{ false };

public:
    void OnRendererDetach() override;
    void OnRendererAttach() override;
};
