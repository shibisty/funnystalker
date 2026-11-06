#include "stdafx.h"

// IRenderHost console binding: the renderer publishes a RenderCVar table,
// this file turns it into real console commands. See Include/xrRender/RenderConsole.h.

#include "device.h"
#include "XR_IOConsole.h"
#include "xr_ioc_cmd.h"
#include "Engine/xrEngine/api/render/RenderConsole.h"

namespace
{
template <class Base>
class CCC_RenderVar final : public Base
{
    const RenderCVar& v;

public:
    template <class... Args>
    CCC_RenderVar(const RenderCVar& var, Args&&... args) : Base(var.name, std::forward<Args>(args)...), v(var)
    {
        this->bEmptyArgsHandled = var.empty_args_ok;
    }

    void Execute(pcstr args) override
    {
        if (v.pre_execute && v.pre_execute(v, args))
            return;
        Base::Execute(args);
        if (v.on_change)
            v.on_change(v);
    }

    void GetStatus(IConsole_Command::TStatus& S) override
    {
        Base::GetStatus(S);
        if (v.on_status)
            v.on_status(v);
    }

    void Save(IWriter* F) override
    {
        if (!v.no_save)
            Base::Save(F);
    }
};

class CCC_RenderAction final : public IConsole_Command
{
    const RenderCVar& v;

public:
    CCC_RenderAction(const RenderCVar& var) : IConsole_Command(var.name), v(var)
    {
        bEmptyArgsHandled = var.empty_args_ok;
    }

    void Execute(pcstr args) override
    {
        if (v.action)
            v.action(args);
    }
};

// Commands created here (owned by the engine, replaced on re-bind).
xr_vector<IConsole_Command*> s_boundRenderCommands;

IConsole_Command* MakeCommand(const RenderCVar& v)
{
    switch (v.kind)
    {
    case RenderCVar::Float:
        return xr_new<CCC_RenderVar<CCC_Float>>(v, static_cast<float*>(v.value), v.fmin, v.fmax);
    case RenderCVar::Integer:
        return xr_new<CCC_RenderVar<CCC_Integer>>(v, static_cast<int*>(v.value), v.imin, v.imax);
    case RenderCVar::Mask:
        return xr_new<CCC_RenderVar<CCC_Mask>>(v, static_cast<Flags32*>(v.value), v.mask);
    case RenderCVar::Token:
        return xr_new<CCC_RenderVar<CCC_Token>>(v, static_cast<u32*>(v.value), v.tokens);
    case RenderCVar::Vector3:
        return xr_new<CCC_RenderVar<CCC_Vector3>>(v, static_cast<Fvector*>(v.value), v.vmin, v.vmax);
    case RenderCVar::Action:
        return xr_new<CCC_RenderAction>(v);
    }
    return nullptr;
}
} // namespace

void CRenderDevice::BindConsoleVars(const RenderCVar* vars, size_t count)
{
    if (!Console)
        return;

    for (size_t i = 0; i < count; ++i)
    {
        const RenderCVar& v = vars[i];
        if (!v.name)
            continue;

        // A previous binding of the same name (renderer hot-swap): drop it.
        if (IConsole_Command* old = Console->GetCommand(v.name))
        {
            const auto it = std::find(s_boundRenderCommands.begin(), s_boundRenderCommands.end(), old);
            if (it != s_boundRenderCommands.end())
            {
                Console->RemoveCommand(old);
                s_boundRenderCommands.erase(it);
                xr_delete(old);
            }
        }

        IConsole_Command* cc = MakeCommand(v);
        if (!cc)
            continue;
        s_boundRenderCommands.push_back(cc);
        Console->AddCommand(cc);
    }
}

void CRenderDevice::ConsoleExecute(pcstr cmd)
{
    if (Console)
        Console->Execute(cmd);
}
