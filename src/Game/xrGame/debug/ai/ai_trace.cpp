#include "StdAfx.h"
#include "Game/xrGame/objects/base/gameplay_api.h" // net1257

#include "ai_trace.h"
#include "objects/base/GameObject.h"

#include "Core/xrCore/Threading/Lock.hpp"
#include "Core/xrCore/Threading/ScopeLock.hpp"

#include <cstdarg>

namespace ai_trace
{
namespace
{
bool s_enabled = false;
IWriter* s_writer = nullptr;
Lock s_lock;
u32 s_lines = 0;

void open_if_needed()
{
    if (s_writer)
        return;

    string_path fn;
    FS.update_path(fn, "$logs$", "xray_ai_trace.txt");

    // Прошлая трасса уезжает в .prev, как движок делает с логом (.bkp).
    // Сравнение "до/после" - это два процесса подряд, и первая версия
    // затирала первый из них на старте второго: сравнивать было нечего,
    // пока копию не делали руками.
    if (FS.exist(fn))
    {
        string_path prev;
        FS.update_path(prev, "$logs$", "xray_ai_trace.prev.txt");
        FS.file_delete(prev);
        FS.file_rename(fn, prev, true);
    }

    s_writer = FS.w_open(fn);
    if (!s_writer)
    {
        Msg("! ai_trace: cannot open %s", fn);
        s_enabled = false;
        return;
    }
    Msg("* ai_trace: writing to %s", fn);
    s_lines = 0;
}
} // namespace

XRGAMEPLAY_API bool enabled() { return s_enabled; }

XRGAMEPLAY_API void set_enabled(bool on)
{
    ScopeLock guard(&s_lock);

    if (on == s_enabled)
        return;

    s_enabled = on;
    if (on)
        open_if_needed();
    else if (s_writer)
    {
        Msg("* ai_trace: %u lines", s_lines);
        FS.w_close(s_writer);
        s_writer = nullptr;
    }
}

void note(const CGameObject* who, pcstr what, pcstr format, ...)
{
    if (!s_enabled)
        return;

    string1024 body;
    va_list args;
    va_start(args, format);
    vsnprintf(body, sizeof(body), format, args);
    va_end(args);

    // The frame number leads the line so a diff can tell "decided differently"
    // from "decided at a different time" - the second is expected when the
    // decision moves between phases, the first is not.
    string2048 line;
    xr_sprintf(line, "%u;%s;%s;%s\n", Device.dwFrame,
        who ? who->cName().c_str() : "<none>", what, body);

    ScopeLock guard(&s_lock);
    if (!s_writer)
        return;
    s_writer->w(line, xr_strlen(line));
    ++s_lines;
    // Flush every line, not every 256. The engine runs as a DLL inside the SDK
    // host, so a clean game shutdown does not end the process and the CRT never
    // flushes the stream - a batched tail simply never reaches disk. This is a
    // diagnostic trace that is off by default; throughput is not a concern, and
    // an empty file that should not be empty costs a whole play session.
    s_writer->flush();
}

void flush()
{
    ScopeLock guard(&s_lock);
    if (s_writer)
        s_writer->flush();
}

void close() { set_enabled(false); }

} // namespace ai_trace
