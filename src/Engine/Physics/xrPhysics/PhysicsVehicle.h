#pragma once
// net302 (§2.9, doc/physics_plan.md): машина на Jolt для игры (CCar при ph_car_jolt) - без типов
// Jolt и ODE. Оболочка кузова - CJoltShell без костей колёс (P_create_VehicleShell): колёса -
// не тела, а колёса VehicleConstraint Jolt (подвеска, дифференциалы, автомат); позу костей колёс
// игра считает сама по состоянию колеса (поворот руля, угол вращения, подъём подвески) - и у
// хоста, и у клиента по сети.
#include "Engine/Physics/xrPhysics/xrPhysics.h"
#include "Engine/Physics/xrPhysics/jolt/VehicleTuning.h"

class CPhysicsShell;
class IKinematics;

struct PhysicsVehicleWheel
{
    u16 bone{u16(-1)};
    Fvector center{}; // центр колеса в системе модели, поза привязки
    float radius{0.35f};
    float width{0.2f};
    bool steer{};
    bool hand_brake{};
};

struct PhysicsVehicleSetup
{
    xr_vector<PhysicsVehicleWheel> wheels;
    xr_vector<std::pair<int, int>> axles; // пары колёс (левое, правое) - дифференциалы и стабилизаторы
    xr_vector<bool> axle_driven; // ведущая ли ось (по driving_wheels)
    Fmatrix root_bind{}; // корневая кость в системе модели (поза привязки) = система тела кузова
    ph::XrCarSpec spec;
    float max_steer{0.55f}; // рад
    float suspension_travel{0.3f}; // м, полный ход; покой - под своим весом
    float frequency{1.5f}; // Гц
    float damping{0.5f};
    float anti_roll{4000.f}; // Н/м
};

struct PhysicsVehicleWheelState
{
    float steer{}; // рад, + вправо (к +X модели, как Fmatrix::rotateY)
    float angle{}; // угол вращения колеса, рад (как Fmatrix::rotateX вокруг оси X модели)
    float spin{}; // скорость вращения, рад/с
    float lift{}; // на сколько колесо выше позы привязки, м (сжатие подвески от покоя)
    bool contact{};
};

class XR_NOVTABLE IPhysicsVehicle
{
public:
    virtual ~IPhysicsVehicle() = default;
    // forward -1..1 (автомат: назад - задняя с места), right -1..1 (+ вправо), brake и hand_brake 0..1
    virtual void SetInput(float forward, float right, float brake, float hand_brake) = 0;
    [[nodiscard]] virtual float Speed() const = 0; // м/с вперёд
    [[nodiscard]] virtual float EngineRPM() const = 0; // об/мин
    [[nodiscard]] virtual int Gear() const = 0; // -1 задняя, 0 нейтраль
    [[nodiscard]] virtual u32 WheelCount() const = 0;
    [[nodiscard]] virtual PhysicsVehicleWheelState Wheel(u32 i) const = 0;
    [[nodiscard]] virtual const ph::CarTuning& Tuning() const = 0;
};

// Оболочка кузова на Jolt: кости wheel_bones - не элементы (их форм в кузове нет). nullptr - мира
// Jolt нет или модель не годится (тогда - как было, ODE)
XRPHYSICS_API CPhysicsShell* P_create_VehicleShell(IKinematics* K, const xr_vector<u16>& wheel_bones);
// Машина на активной оболочке P_create_VehicleShell; nullptr - не вышло. Разрушить до оболочки
XRPHYSICS_API IPhysicsVehicle* P_create_Vehicle(CPhysicsShell* shell, const PhysicsVehicleSetup& setup);
XRPHYSICS_API void P_destroy_Vehicle(IPhysicsVehicle*& vehicle);
