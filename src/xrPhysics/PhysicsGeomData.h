#pragma once
// net238 (P1.2, doc/physics_plan.md §2.5): данные геометрии X-Ray - объект, колбэки,
// материал, прошлая позиция и треугольник антипроваливания. Висят на геометрии
// решателя (у ODE - dGeomSetData). Заголовок без типов ODE: его включает игра.
// Имя dxGeomUserData осталось внутри xrPhysics; игра пишет ph::GeomData.
#include "xrPhysics/PhysicsExternalCommon.h" // ObjectContactCallbackFun, ContactCallbackFun
#include "xrCore/_vector3d.h"
#include "xrCommon/xr_vector.h"

#include <limits>

class CPHObject;
class IPhysicsShellHolder;
class IPHCharacter;
class CObjectContactCallback
{
    CObjectContactCallback* next;
    ObjectContactCallbackFun* callback;

public:
    CObjectContactCallback(ObjectContactCallbackFun* c) : callback(c)
    {
        next = NULL;
        VERIFY(c);
    }
    ~CObjectContactCallback() { xr_delete(next); }
    void Add(ObjectContactCallbackFun* c)
    {
        VERIFY(c);
        VERIFY(callback != c);

        if (next)
        {
            next->Add(c);
        }
        else
        {
            next = xr_new<CObjectContactCallback>(c);
        }
    }
    bool HasCallback(ObjectContactCallbackFun* c)
    {
        for (CObjectContactCallback* i = this; i; i = i->next)
        {
            VERIFY(i->callback);
            if (c == i->callback)
                return true;
        }
        return false;
    }

    static void RemoveCallback(CObjectContactCallback*& callbacks, ObjectContactCallbackFun* c)
    {
        if (!callbacks)
            return;
        VERIFY(c);
        VERIFY(callbacks->callback);

        if (c == callbacks->callback)
        {
            CObjectContactCallback* del = callbacks;
            callbacks = callbacks->next;
            del->next = NULL;
            xr_delete(del);
            VERIFY(!callbacks || !callbacks->HasCallback(c));
        }
        else
        {
            for (CObjectContactCallback *i = callbacks->next, *p = callbacks; i;)
            {
                VERIFY(p->callback);
                VERIFY(i->callback);
                VERIFY(i);
                VERIFY(p);
                if (c == i->callback)
                {
                    CObjectContactCallback* del = i;
                    p->next = i->next;
                    del->next = NULL;
                    xr_delete(del);
                    VERIFY(!callbacks->HasCallback(c));
                    break;
                }
                i = i->next;
                p = p->next;
                VERIFY(p->next == i);
            }
        }
    }

    // net238: контакт оборачивает вызывающий (Physics.cpp) - здесь типов ODE нет
    void Call(bool& do_colide, bool bo1, ph::Contact& contact, SGameMtl* material_1, SGameMtl* material_2)
    {
        for (CObjectContactCallback* i = this; i; i = i->next)
        {
            VERIFY(i->callback);
            i->callback(do_colide, bo1, contact, material_1, material_2);
        }
    }
};

class CGameObject;
struct dxGeomUserData
{
    float last_pos[4]; // net238: было dVector3 (dReal[4], ODE собран с dSINGLE) - та же раскладка
    // -бесконечность в last_pos[0] - прошлой позиции нет (dGeomCreateUserData, dGeomUserDataResetLastPos)
    [[nodiscard]] bool has_last_pos() const { return last_pos[0] != -std::numeric_limits<float>::infinity(); }
    [[nodiscard]] const Fvector& last_position() const { return *reinterpret_cast<const Fvector*>(last_pos); }
    // геометрия персонажа (ph_object - CPHObject::tpCharacter); CPHObject игре не виден
    [[nodiscard]] XRPHYSICS_API bool is_character() const;
    // net240: персонаж этой геометрии (nullptr - не персонаж)
    [[nodiscard]] XRPHYSICS_API IPHCharacter* character() const;
    bool pushing_neg, pushing_b_neg, b_static_colide;
    CDB::TRI *neg_tri, *b_neg_tri;
    CPHObject* ph_object;
    IPhysicsShellHolder* ph_ref_object;
    u16 material;
    u16 tri_material;
    ContactCallbackFun* callback;
    void* callback_data;
    //	ObjectContactCallbackFun	*object_callback								;
    CObjectContactCallback* object_callbacks;
    u16 element_position;
    u16 bone_id;
    xr_vector<int> cashed_tries;
    Fvector last_aabb_size;
    Fvector last_aabb_pos;
    bool ragdoll{false}; // net289: элемент рэгдолла Jolt - трение о статику x ph_rd_friction

    //	struct ContactsParameters
    //	{
    //	dReal damping;
    //	dReal spring;
    //	dReal bonce;
    //	dReal bonce_vel;
    //	dReal mu;
    //	unsigned int maxc;
    //	};
};

namespace ph
{
using GeomData = dxGeomUserData;
} // namespace ph
