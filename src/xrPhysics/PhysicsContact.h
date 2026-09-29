#pragma once
// net237 (P1.1, doc/physics_plan.md §2.1): контакт двух геометрий для колбэков
// ObjectContactCallbackFun - без типов ODE. Это вид над контактом решателя без
// копирования: чтение и правка идут прямо в контакт, который затем решает ODE, -
// поведение прежнее. Для Jolt это будет вид над контактом из ContactListener.
//
// net238 (P1.2): данные геометрии X-Ray - dxGeomUserData (ph::GeomData,
// PhysicsGeomData.h), тоже без ODE; ph::ContactGeom - точка контакта со статикой
// для ContactCallbackFun (следы, частицы, звук удара).
#include "xrPhysics/xrPhysics.h"
#include "xrCore/_vector3d.h"

struct dxGeomUserData;

namespace ph
{
// net246 (P2.3c): контакт мира Jolt в тех же видах, что у ODE, - для колбэков игры
// (ObjectContactCallbackFun, ContactCallbackFun). Нормаль - как у ODE: от второго тела к
// первому. vel_cret - как считает ContactShotMarkGetEffectPars (|v·n|·√m первого тела).
struct JoltContact
{
    dxGeomUserData* data1{nullptr};
    dxGeomUserData* data2{nullptr};
    Fvector position{};
    Fvector normal{};
    float depth{};
    float friction{}; // mu - колбэк может поменять
    float vel_cret{};
    // net300: скорости и массы тел пары (статика - 0) - энергия удара для колбэков урона
    // (BreakableObjectCollisionCallback: как E_NlS у ODE)
    Fvector velocity1{}, velocity2{};
    float mass1{}, mass2{};
};

class XRPHYSICS_API Contact
{
    void* m_native; // dContact у ODE или JoltContact
    bool m_jolt{false};

public:
    explicit Contact(void* native) noexcept : m_native(native) {}
    explicit Contact(JoltContact* jolt) noexcept : m_native(jolt), m_jolt(true) {}
    [[nodiscard]] void* native() const noexcept { return m_native; }
    [[nodiscard]] JoltContact* jolt() const noexcept { return m_jolt ? static_cast<JoltContact*>(m_native) : nullptr; }

    // Данные геометрий X-Ray (объект, колбэки, материал) - как
    // PHRetrieveGeomUserData(geom.g1 / geom.g2); nullptr - у геометрии их нет
    [[nodiscard]] dxGeomUserData* data1() const;
    [[nodiscard]] dxGeomUserData* data2() const;
    [[nodiscard]] dxGeomUserData* data(bool first) const { return first ? data1() : data2(); }

    // net238: антипроваливание X-Ray - треугольник статики, под который ушла геометрия
    // (first - первая или вторая; её pushing_neg / neg_tri): нормаль треугольника и
    // расстояние до него от центра геометрии. false - геометрия не проваливалась.
    bool neg_triangle(bool first, const Fvector* static_verts, Fvector& norm, float& dist) const;

    [[nodiscard]] Fvector position() const;
    [[nodiscard]] Fvector normal() const; // как dContactGeom::normal
    [[nodiscard]] float depth() const;

    // Поверхность контакта - колбэк может её менять до решателя
    [[nodiscard]] float friction() const; // mu
    void set_friction(float mu);
    [[nodiscard]] float softness_cfm() const;
    void set_softness_cfm(float cfm);
    [[nodiscard]] float softness_erp() const;
    void set_softness_erp(float erp);
};

// net238: точка контакта геометрии со статикой уровня - колбэк ContactCallbackFun
class XRPHYSICS_API ContactGeom
{
    void* m_native; // dContactGeom у ODE или JoltContact
    bool m_jolt{false};

public:
    explicit ContactGeom(void* native) noexcept : m_native(native) {}
    explicit ContactGeom(JoltContact* jolt) noexcept : m_native(jolt), m_jolt(true) {}
    [[nodiscard]] void* native() const noexcept { return m_native; }
    [[nodiscard]] const JoltContact* jolt() const noexcept
    {
        return m_jolt ? static_cast<const JoltContact*>(m_native) : nullptr;
    }

    [[nodiscard]] Fvector position() const;
    [[nodiscard]] Fvector normal() const; // как dContactGeom::normal
    [[nodiscard]] float depth() const;
};
} // namespace ph

#ifdef DEBUG
XRPHYSICS_API bool IsCyliderContact(const ph::Contact& contact); // отладочная отрисовка игры
#endif
