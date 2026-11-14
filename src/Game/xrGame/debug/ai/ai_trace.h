#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_API

// ai_trace: a decision trace for refactoring AI, written to its own file.
//
// The point is comparison, not logging. Before changing how a decision is made,
// record what it decides for a minute on a fixed save; change it; record again;
// diff. A refactor that is meant to preserve behaviour has to prove it, and the
// engine log is far too noisy for that - hence a separate file with one line per
// decision and nothing else in it.
//
// Off by default, one line per decision when on: console `ai_trace 1` / `0`,
// output goes next to the engine log as xray_ai_trace.txt.

class CGameObject;

namespace ai_trace
{
// Console-controlled. Read it before formatting anything: when tracing is off
// this is the only cost.
XRGAMEPLAY_API bool enabled();
XRGAMEPLAY_API void set_enabled(bool on);

// One decision. 'what' names the decision site (a string literal), the rest is
// free-form and is what gets diffed.
void note(const CGameObject* who, pcstr what, pcstr format, ...);

void flush();
void close();
} // namespace ai_trace
