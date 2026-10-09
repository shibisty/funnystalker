#pragma once
// net248 (P4.1, doc/physics_plan.md §2.7): правила движения персонажа как в Source/CS -
// трение и разгон на земле, разгон в воздухе с потолком проекции (банни-хоп), прыжок без
// прибавки скорости. Скорость считаем здесь, двигает капсулу ph::ICharacter (скольжение,
// ступеньки, прижатие к полу). Чистая математика на Fvector - её же гоняют тесты на
// статике Затона (xrTests), и она же работает в игре (CPHActorCharacter).
//
// Порядок шага: move_begin (прыжок, трение/разгон, гравитация) -> ICharacter::update ->
// move_end (стены и потолки срезают скорость, приземление). Как в Source: прыжок в шаг
// приземления идёт до трения, поэтому вовремя нажатый прыжок скорость не теряет; сверх
// того первые landing_grace шагов на земле трения нет (кадр игры длиннее шага физики).
#include "JoltWorld.h"

#include <algorithm>
#include <cmath>

namespace ph
{
struct MoveParams
{
    // земля (1/с и м/с): разгон до желаемой за ~0.4 с, трение гасит бег за ~0.3 с
    float accelerate{5.5f}; // sv_accelerate
    float friction{5.2f}; // sv_friction
    float stop_speed{1.5f}; // sv_stopspeed: ниже неё трение гасит, как если бы скорость была такой
    // воздух: потолок проекции на желаемое направление (sv_airaccelerate, 30 u/s в CS)
    float air_accelerate{12.f};
    float air_cap{0.76f};
    float gravity{19.62f};
    float max_slope_cos{0.70710678f}; // круче - не земля
    float ramp_slope_cos{0.34202014f}; // net274: на пандусе актёра (set_ramp_filter) - до 70°
    float step_up{0.45f}; // ступенька (18 u/s в CS - 0.457 м)
    float stick_down{0.35f}; // прижатие к полу при сходе с опоры
    float max_speed{15.f}; // предел по горизонтали (м/с)
    float max_fall{60.f};
    unsigned landing_grace{3}; // шагов без трения после приземления
};

struct MoveInput
{
    Fvector wish_dir{0.f, 0.f, 0.f}; // по горизонтали, единичный или ноль
    float wish_speed{}; // м/с
    bool jump{};
    float jump_speed{6.f};
    float surface_friction{1.f}; // материал под ногами (множит трение и разгон)
};

struct MoveState
{
    Fvector velocity{0.f, 0.f, 0.f};
    bool on_ground{};
    unsigned grace{};
    Fvector ground_normal{0.f, 1.f, 0.f};
    Fvector ground_velocity{0.f, 0.f, 0.f};
};

struct MoveOutcome
{
    bool jumped{};
    bool landed{}; // из воздуха на землю
    float impact{}; // скорость удара по нормали (земля, стена, потолок), м/с
    Fvector impact_normal{0.f, 1.f, 0.f};
    Fvector impact_position{};
    u16 impact_material{};
    u32 impact_triangle{u32(-1)};
    BodyId impact_body;
    bool impact_static{};
};

// net395: «как если бы скорость была stop_speed» - только когда клавиш нет (остановка). С желаемым
// направлением трение - от самой скорости: иначе шаг медленнее stop_speed * friction / accelerate
// (1.5 * 5.2 / 5.5 = 1.42 м/с) не набирался вовсе - назад в прицеле и в приседе (0.95 м/с) актёр стоял
// на 0.05 м/с (прогон 01.10). В Source так же, но его скорости шага выше порога.
inline void move_friction(Fvector& vh, float friction, float stop_speed, float dt, bool wishing = false)
{
    const float speed = _sqrt(vh.x * vh.x + vh.z * vh.z);
    if (speed < 0.01f)
    {
        vh.set(0.f, 0.f, 0.f);
        return;
    }
    const float control = wishing ? speed : std::max(speed, stop_speed);
    const float next = std::max(speed - control * friction * dt, 0.f);
    vh.mul(next / speed);
}

inline void move_accelerate(Fvector& vh, const Fvector& dir, float wish_speed, float accel, float dt)
{
    if (wish_speed <= 0.f)
        return;
    const float current = vh.x * dir.x + vh.z * dir.z;
    const float add = wish_speed - current;
    if (add <= 0.f)
        return;
    const float step = std::min(accel * dt * wish_speed, add);
    vh.x += dir.x * step;
    vh.z += dir.z * step;
}

// Воздух: добавка ограничена потолком проекции (air_cap), а не скоростью - поворот
// с «боковым» нажатием разгоняет (банни-хоп, стрейф), прямо вперёд - нет
inline void move_air_accelerate(Fvector& vh, const Fvector& dir, float wish_speed, float accel, float cap, float dt)
{
    if (wish_speed <= 0.f)
        return;
    const float current = vh.x * dir.x + vh.z * dir.z;
    const float add = std::min(wish_speed, cap) - current;
    if (add <= 0.f)
        return;
    const float step = std::min(accel * wish_speed * dt, add);
    vh.x += dir.x * step;
    vh.z += dir.z * step;
}

// До ICharacter::update: возвращает скорость хода на этот шаг
inline Fvector move_begin(MoveState& st, const MoveInput& in, const MoveParams& p, float dt, MoveOutcome& out)
{
    out = MoveOutcome{};
    if (st.on_ground && in.jump)
    {
        st.velocity.y = in.jump_speed; // горизонталь не трогаем: прыжок сам не разгоняет
        st.on_ground = false;
        st.grace = 0;
        out.jumped = true;
    }
    Fvector vh{st.velocity.x, 0.f, st.velocity.z};
    const bool has_wish = in.wish_dir.square_magnitude() > 1.0e-6f;
    Fvector move;
    if (st.on_ground)
    {
        if (st.grace > 0)
            --st.grace;
        else
            move_friction(vh, p.friction * in.surface_friction, p.stop_speed, dt, has_wish); // net395
        if (has_wish)
            move_accelerate(vh, in.wish_dir, in.wish_speed, p.accelerate * in.surface_friction, dt);
        const float h = _sqrt(vh.x * vh.x + vh.z * vh.z);
        if (h > p.max_speed)
            vh.mul(p.max_speed / h);
        st.velocity.set(vh.x, 0.f, vh.z);
        // по склону - вдоль земли той же скоростью: вверх не медленнее, вниз не «слетает»
        move = vh;
        const Fvector& n = st.ground_normal;
        move.mad(n, -vh.dotproduct(n));
        const float m = move.magnitude();
        if (m > 1.0e-5f)
            move.mul(h / m);
        move.add(st.ground_velocity);
    }
    else
    {
        if (has_wish)
            move_air_accelerate(vh, in.wish_dir, in.wish_speed, p.air_accelerate, p.air_cap, dt);
        const float h = _sqrt(vh.x * vh.x + vh.z * vh.z);
        if (h > p.max_speed)
            vh.mul(p.max_speed / h);
        st.velocity.x = vh.x;
        st.velocity.z = vh.z;
        st.velocity.y = std::max(st.velocity.y - p.gravity * dt, -p.max_fall);
        move = st.velocity;
    }
    return move;
}

// После ICharacter::update: упоры срезают скорость (стена - только горизонталь на земле,
// в воздухе - по нормали целиком: скольжение по крутому склону и потолку), приземление
// гасит вертикаль. Возвращает сильнейший удар шага.
inline void move_end(MoveState& st, const CharacterResult& r, const MoveParams& p, MoveOutcome& out)
{
    const bool rising = st.velocity.y > 0.1f;
    const bool ground_now = r.ground == GroundState::on_ground && !out.jumped && !rising;
    const bool was_ground = st.on_ground;
    Fvector& v = st.velocity;
    const auto note_impact = [&](float speed, const Fvector& n, const CharacterHit* h) {
        if (speed <= out.impact)
            return;
        out.impact = speed;
        out.impact_normal = n;
        if (h)
        {
            out.impact_position = h->position;
            out.impact_material = h->material;
            out.impact_triangle = h->triangle;
            out.impact_body = h->body;
            out.impact_static = h->is_static;
        }
    };
    for (u32 i = 0; i < r.hit_count; ++i)
    {
        const CharacterHit& h = r.hits[i];
        const Fvector& n = h.normal;
        const bool walkable = n.y >= (r.on_ramp ? p.ramp_slope_cos : p.max_slope_cos);
        Fvector rel;
        rel.sub(v, h.body_velocity);
        const float d = rel.dotproduct(n);
        if (d >= 0.f)
            continue;
        if (ground_now && walkable)
        {
            if (!was_ground)
                note_impact(-d, n, &h); // приземление
            continue;
        }
        // низкий упор на земле (ниже ступеньки) - не стена: его берёт подъём, скорость
        // не срезаем (иначе бордюр гасит бег, пока капсула взбирается)
        if (was_ground && !out.jumped && h.position.y - r.position.y < p.step_up)
            continue;
        note_impact(-d, n, &h);
        if (was_ground && !out.jumped)
        {
            // на земле стена срезает только горизонталь - вдоль стены бежим дальше
            Fvector nh{n.x, 0.f, n.z};
            const float len = nh.magnitude();
            if (len < 1.0e-4f)
                continue;
            nh.mul(1.f / len);
            const float dh = v.x * nh.x + v.z * nh.z;
            if (dh < 0.f)
            {
                v.x -= nh.x * dh;
                v.z -= nh.z * dh;
            }
        }
        else
            v.mad(n, -d);
    }
    if (ground_now)
    {
        if (!was_ground)
        {
            out.landed = true;
            if (-v.y > out.impact) // удар о землю - вертикаль до приземления
            {
                out.impact = -v.y;
                out.impact_normal = r.ground_normal;
                out.impact_position = r.ground_position;
                out.impact_material = r.ground_material;
                out.impact_triangle = r.ground_triangle;
                out.impact_body = r.ground_body;
                out.impact_static = r.ground_triangle != u32(-1);
            }
            st.grace = p.landing_grace;
        }
        v.y = 0.f;
        st.ground_normal = r.ground_normal;
        st.ground_velocity = r.ground_velocity;
    }
    else
    {
        st.ground_normal.set(0.f, 1.f, 0.f);
        st.ground_velocity.set(0.f, 0.f, 0.f);
    }
    st.on_ground = ground_now;
}

// Чужая поправка положения (толчок ODE: ящик, НПС) - скорость навстречу ей гасится
// net273: рост цилиндра персонажа Jolt - как у персонажа ODE (CPHSimpleCharacter::SetBox):
// внизу колесо-сфера радиуса r, наверху «шапка» - сфера r/1.2, её верх на r*(1 - 1/1.2) ниже
// 2r + цилиндр. На склоне плоское дно цилиндра стоит на кромке и поднято над склоном на r*tg,
// сфера ODE - на r*(1/cos - 1): на эту разницу цилиндр делается ниже сверху, иначе на лестнице
// с пандусом упирается головой (Скадовск, Затон: пандус 38°, над ним перекрытие в 1.84 м)
inline float character_top_cut(float radius) { return radius * (1.f - 1.f / 1.2f); }
inline float character_slope_cut(const Fvector& ground_normal, float radius)
{
    const float c = std::min(std::max(ground_normal.y, 0.5f), 1.f);
    const float s = std::sqrt(std::max(1.f - c * c, 0.f));
    return std::max(0.f, radius * (s / c - (1.f / c - 1.f)));
}

// Головой в перекрытие на ходу (касание сверху, нормаль вниз) - у ODE круглая «шапка»
// соскальзывает под кромку, плоский верх цилиндра заклинивает между пандусом и перекрытием:
// рост понемногу убавляется (до 0.25 м), без касания - возвращается. Камеры не касается
struct CharacterHeight
{
    float extra{0.f};
    // net669: упор в кромку ниже ступеньки, а подняться не пускает перемычка (порог в низкой двери) - как касание
    // головой: капсула ниже, и шаг на кромку проходит (выставляет актёр после шага, сбрасывается здесь)
    bool squeeze{false};
    // net679: срез держится 0,6 с после касания (шагов по 0,01 с): раньше гас сразу, как голова освободилась, - под
    // перемычкой на спуске касание/свобода чередовались каждый шаг, срез стоял на 0,03 м и не пускал (лог 07.10 16:16)
    int hold{0};
    // сколько срезать сверху с полного роста (2r + цилиндр) на следующий шаг
    float cut(const MoveState& st, const CharacterResult& r, float radius)
    {
        bool head = false;
        for (u32 k = 0; k < r.hit_count; ++k)
            head |= r.hits[k].normal.y < -0.3f;
        const bool squeezed = squeeze; // net684
        head |= squeeze;
        squeeze = false;
        // net658: до 0,6 м (было 0,25) - под перемычкой проёма над крутым трапом (баржа, лог 07.10 07:09: упор при
        // срезе 0,45 м) пригибается сам, как присед; всего срез не больше 0,7 м (рост ~1,2 м - чуть ниже приседа)
        // net660: на невидимом пандусе (materials\fake над крутым трапом) - до 1,0 м: трап на баржу уходит в люк,
        // перекрытие над пандусом в 1,19 м (лог 07.10 07:27) - вертикальный цилиндр проходит люк только низким
        const float base = character_top_cut(radius) + (st.on_ground ? character_slope_cut(st.ground_normal, radius) : 0.f);
        const float total = r.on_ramp ? 1.0f : 0.7f;
        if (st.on_ground && head)
        {
            // net684: упор (squeeze: перемычка на спуске, порог) - быстрее, 0,1 м за шаг: «стак доли секунды» на спуске
            extra = std::min(extra + (squeezed ? 0.1f : 0.03f), std::max(std::min(total - 0.1f, total - base), 0.f));
            hold = 60;
        }
        else if (hold > 0)
            --hold;
        else
            extra = std::max(extra - 0.01f, 0.f);
        return base + extra;
    }
};

inline void move_correct(MoveState& st, const Fvector& delta)
{
    const float len = delta.magnitude();
    if (len < 1.0e-5f)
        return;
    const Fvector n = Fvector().mul(delta, 1.f / len);
    const float d = st.velocity.dotproduct(n);
    if (d < 0.f)
        st.velocity.mad(n, -d);
}
} // namespace ph
