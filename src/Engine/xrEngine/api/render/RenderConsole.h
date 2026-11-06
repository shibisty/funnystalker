#pragma once

// Renderer-published console variables (architecture step 2b).
//
// The renderer does not see CConsole / IConsole_Command. Instead it fills a
// table of RenderCVar entries (plain data + optional hooks) and hands it to
// the host through IRenderHost::BindConsoleVars(); the engine, which owns the
// console, creates the real commands on top of that table. The table must
// outlive the commands (keep it in static storage).

#include "Core/xrCore/xr_token.h"

struct RenderCVar
{
    enum Kind : u8
    {
        Float,   // value: float*
        Integer, // value: int*
        Mask,    // value: Flags32*, mask
        Token,   // value: u32*, tokens
        Vector3, // value: Fvector*, vmin/vmax
        Action,  // no value; action(args)
    };

    pcstr name{};
    Kind kind{Float};
    void* value{};
    float fmin{0.f}, fmax{1.f};
    int imin{0}, imax{999};
    u32 mask{0};
    const xr_token* tokens{};
    Fvector vmin{}, vmax{};
    bool no_save{false};       // never written to the user config
    bool empty_args_ok{false}; // command may be executed without arguments

    // Hooks (all optional). pre_execute returns true when it consumed the
    // arguments itself - the default parsing/assignment is then skipped and
    // on_change is not called.
    bool (*pre_execute)(const RenderCVar&, pcstr args){};
    void (*on_change)(const RenderCVar&){};
    void (*on_status)(const RenderCVar&){};
    void (*action)(pcstr args){};

    // --- builders ---
    static RenderCVar F(pcstr n, float* v, float lo, float hi)
    {
        RenderCVar c; c.name = n; c.kind = Float; c.value = v; c.fmin = lo; c.fmax = hi; return c;
    }
    static RenderCVar I(pcstr n, int* v, int lo, int hi)
    {
        RenderCVar c; c.name = n; c.kind = Integer; c.value = v; c.imin = lo; c.imax = hi; return c;
    }
    static RenderCVar M(pcstr n, Flags32* v, u32 m)
    {
        RenderCVar c; c.name = n; c.kind = Mask; c.value = v; c.mask = m; return c;
    }
    static RenderCVar T(pcstr n, u32* v, const xr_token* t)
    {
        RenderCVar c; c.name = n; c.kind = Token; c.value = v; c.tokens = t; return c;
    }
    static RenderCVar V3(pcstr n, Fvector* v, const Fvector& lo, const Fvector& hi)
    {
        RenderCVar c; c.name = n; c.kind = Vector3; c.value = v; c.vmin = lo; c.vmax = hi; return c;
    }
    static RenderCVar A(pcstr n, void (*fn)(pcstr), bool emptyArgsOk = true)
    {
        RenderCVar c; c.name = n; c.kind = Action; c.action = fn; c.empty_args_ok = emptyArgsOk; return c;
    }

    RenderCVar& Pre(bool (*fn)(const RenderCVar&, pcstr)) { pre_execute = fn; return *this; }
    RenderCVar& Changed(void (*fn)(const RenderCVar&)) { on_change = fn; return *this; }
    RenderCVar& Status(void (*fn)(const RenderCVar&)) { on_status = fn; return *this; }
    RenderCVar& NoSave() { no_save = true; return *this; }
};
