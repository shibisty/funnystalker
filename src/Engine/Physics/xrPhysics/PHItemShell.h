#pragma once
// net245 (P2.3b): оболочка предмета - Jolt (ph_backend jolt и модель без суставов, см.
// PHJoltShell.h) или ODE (P_create_Shell). Зовёт CPHShellSimpleCreator (xrGame), дальше -
// как обычно: build_FromKinematics, Activate. Заголовок без типов ODE и Jolt.
#include "Engine/Physics/xrPhysics/xrPhysics.h"

class CPhysicsShell;
class IKinematics;

XRPHYSICS_API CPhysicsShell* P_create_ItemShell(IKinematics* K);
// net304: оболочка Jolt из одного элемента без модели - формы игра добавляет сама в
// get_ElementByStoreOrder(0) (add_Box/add_Sphere/add_Cylinder), как в элемент P_create_Element
// у ODE; nullptr - мира Jolt нет (-ph_ode), тогда ODE, как было
XRPHYSICS_API CPhysicsShell* P_create_SimpleJoltShell();
// net264 (P3.2): оболочка рэгдолла (труп) - Jolt, если включён ph_ragdoll_jolt, есть мир Jolt
// и модель годится (суставы jtJoint/jtCloth/jtRigid, без разлома); иначе ODE (P_create_Shell)
XRPHYSICS_API CPhysicsShell* P_create_RagdollShell(IKinematics* K);

// net267 (P3.3): оболочка физобъекта уровня - как P_build_Shell с неподвижными костями, но
// Jolt, если включён ph_objects_jolt, есть мир Jolt и модель годится (суставы любых типов,
// кроме разлома; не анимированный объект - секция animated_object в модели или spawn ini)
class CInifile;
class IPhysicsShellHolder;
XRPHYSICS_API CPhysicsShell* P_build_ObjectShell(
    IPhysicsShellHolder* obj, bool not_active_state, const char* fixed_bones, const CInifile* spawn_ini);
// net309 (§2.12, шаг 4): то же с неподвижными костями по номерам (станковый пулемёт,
// HolderEntityObject - корень неподвижен); модель не годится или -ph_ode - ODE, как P_build_Shell
XRPHYSICS_API CPhysicsShell* P_build_ObjectShellFixed(
    IPhysicsShellHolder* obj, bool not_active_state, xr_vector<u16>& fixed_bones);
// Jolt-оболочка для физобъекта или nullptr (решение - как у P_build_ObjectShell)
XRPHYSICS_API CPhysicsShell* P_create_ObjectShell(IKinematics* K, const CInifile* spawn_ini);
// net323 (§2.12): осколки разбитого стекла (CBreakableObject) - Jolt, если мир Jolt есть и модель
// годится; иначе ODE (P_create_splited_Shell). Осколки Jolt, как у ODE (CPHSplitedShell -
// только статика), не сталкиваются ни с подвижными телами, ни друг с другом, ни с персонажами -
// это ставит P_shards_shell_built после Build
XRPHYSICS_API CPhysicsShell* P_create_ShardsShell(IKinematics* K);
XRPHYSICS_API void P_shards_shell_built(CPhysicsShell* shell);
XRPHYSICS_API bool P_is_jolt_shell(const CPhysicsShell* shell);
// net738 (P9.1): коллизия по анимации персонажа - кинематическая оболочка Jolt из костей (не активна,
// без колбэков костей); без мира Jolt или модель не годится - ODE (P_build_Shell), как было
XRPHYSICS_API CPhysicsShell* P_build_AnimatedShell(IPhysicsShellHolder* obj);

// net275: оружие в руке трупа на Jolt - своя оболочка суставом к элементу кисти (hand - элемент
// оболочки Jolt, иначе false); снять - поза и скорости корню оболочки предмета
class CPhysicsElement;
// net288: mass - масса предмета (ph_mass из конфига), <= 0 - масса из модели
XRPHYSICS_API bool P_attach_item_jolt(
    CPhysicsElement* hand, IPhysicsShellHolder* item, IPhysicsShellHolder* ref, float mass = -1.f);
XRPHYSICS_API bool P_detach_item_jolt(CPhysicsElement* hand, CPhysicsElement* item_root);
