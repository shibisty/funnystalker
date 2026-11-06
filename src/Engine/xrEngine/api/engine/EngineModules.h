// EngineModules.h: the contracts between the engine and its pluggable modules.
//
// Pure interfaces only - no ENGINE_API, no engine internals. Lives below
// xrEngine so that renderer / game modules can implement these without
// depending on the engine project (architecture step 2a).
#pragma once

#include <array>
#include <utility>

#include "Core/xrCore/clsid.h"
#include "Core/xrCore/common/xr_vector.h"

class IGame_Persistent;

class XR_NOVTABLE IFactoryObject
{
public:
    virtual ~IFactoryObject() = 0;
    virtual CLASS_ID& GetClassId() = 0;
    virtual IFactoryObject* _construct() = 0;
};

inline IFactoryObject::~IFactoryObject() = default;
inline IFactoryObject* IFactoryObject::_construct() { return this; }

// Class creation/destroying interface
extern "C" {
using Factory_Create = IFactoryObject* __cdecl(CLASS_ID CLS_ID);
using Factory_Destroy = void __cdecl(IFactoryObject* O);
}

class XR_NOVTABLE GameModule
{
public:
    virtual ~GameModule() = default;
    virtual void initialize(Factory_Create*& pCreate, Factory_Destroy*& pDestroy) = 0;
    virtual void finalize() = 0;
    virtual IGame_Persistent* create_persistent() = 0;
    virtual void destroy_persistent(IGame_Persistent*& persistent) = 0;
};

class XR_NOVTABLE RendererModule
{
public:
    virtual ~RendererModule() = default;
    virtual const xr_vector<std::pair<pcstr, int>>& ObtainSupportedModes() = 0;
    virtual bool CheckGameRequirements() = 0;
    virtual void SetupEnv(pcstr mode) = 0;
    virtual void ClearEnv() = 0;
    // net359 (B2.5): рендер без устройства (xrRender_Null) - только для сервера по -rnull,
    // клиенту в список режимов не попадает. Новые методы - в конец (правило 17).
    virtual bool IsNull() const { return false; }
    // net782 (A3.3): смена режима внутри того же модуля без пересоздания устройства (DG: renderer_r4 <-> renderer_dg
    // - конвейер «классика»/«новый» на лету). true - сделано, своп модуля не нужен
    virtual bool SwitchModeInPlace(pcstr /*mode*/) { return false; }
};

// Модули рендера, которые знает исполняемый файл: R4 и DG (Windows), GL, null; пустые - nullptr.
// net418: 3 -> 4 (DG)
using RendererModuleList = std::array<RendererModule*, 4>;
