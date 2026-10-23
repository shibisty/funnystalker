#define main harness_main
#include "harness.cpp"
#undef main
#include <map>
#include <string>
// консоль-заглушка: значения и типы как в игре
static std::map<std::string, std::pair<std::string, std::string>> g_cv = {
  {"fov", {"55.", R"x({"type":"float","min":5,"max":180})x"}},
  {"hud_fov", {"0.45", R"x({"type":"float","min":0.1,"max":1})x"}},
  {"rs_fps_limit", {"501", R"x({"type":"int","min":10,"max":501})x"}},
  {"rs_v_sync", {"off", R"x({"type":"bool"})x"}},
  {"mouse_invert", {"off", R"x({"type":"bool"})x"}},
  {"hud_crosshair", {"on", R"x({"type":"bool"})x"}},
  {"vid_mode", {"2456x1382 (60Hz)", R"x({"type":"token","tokens":["1280x720 (60Hz)","2456x1382 (60Hz)"]})x"}},
  {"r__tf_aniso", {"16", R"x({"type":"int","min":1,"max":16})x"}},
  {"dg_dlss_mode", {"2", R"x({"type":"int","min":0,"max":4})x"}},
  {"mouse_sens", {"0.12", R"x({"type":"float","min":0.001,"max":0.6})x"}},
};
static std::string g_cmds;
static const char* cget(const char* n) { auto it = g_cv.find(n); return it == g_cv.end() ? nullptr : it->second.first.c_str(); }
static const char* cinfo(const char* n) { auto it = g_cv.find(n); return it == g_cv.end() ? nullptr : it->second.second.c_str(); }
static const char* tr(const char* s) { return s; }
static const char* kbjson() { return R"({"capture":"","actions":[{"name":"forward","k0":"W","k1":""}]})"; }
static bool kbact(const char*, const char*) { return true; }
namespace xray::ui::js { void set_cvar_handlers(CvarGet, CvarInfo); void set_translator(Translator); }
int main() {
  NullRender r; Sys s; Files f;
  Rml::SetRenderInterface(&r); Rml::SetSystemInterface(&s); Rml::SetFileInterface(&f);
  Rml::Initialise(); Rml::LoadFontFace("PT_Sans-Web-Regular.ttf", true);
  Rml::Factory::RegisterElementInstancer("body", xray::ui::js::document_instancer());
  struct Inst : Rml::EventListenerInstancer { Rml::EventListener* InstanceEventListener(const Rml::String& v, Rml::Element* e) override { return xray::ui::js::inline_listener(v, e); } } inst;
  Rml::Factory::RegisterEventListenerInstancer(&inst);
  xray::ui::js::init(); g_ctx = Rml::CreateContext("main", {1920, 1080}); xray::ui::js::set_context(g_ctx);
  xray::ui::js::set_cvar_handlers(cget, cinfo); xray::ui::js::set_translator(tr);
  xray::ui::js::game_register_model("keybinds", kbjson); xray::ui::js::game_register_actions("keybinds", kbact);
  CHECK(xray::ui::ToggleDocument("menu/options.rml")); auto* doc = g_docs.back().second;
  for (int i = 0; i < 20; ++i) frames(1);
  auto ctl = [&](const char* sel) { Rml::ElementList l; doc->QuerySelectorAll(l, sel); return l; };
  std::printf("rows video: %zu, ranges %zu, checks %zu, selects %zu\n", ctl("#rows .row").size(), ctl("input.range").size(), ctl("input.checkbox").size(), ctl("select").size());
  for (auto* e : ctl("input.range")) std::printf("range %s value=%s\n", e->GetId().c_str(), e->GetAttribute<Rml::String>("value", "?").c_str());
  for (auto* e : ctl(".num")) std::printf("num %s\n", e->GetInnerRML().c_str());
  for (auto* e : ctl("select")) std::printf("select %s value=%s\n", e->GetId().c_str(), static_cast<Rml::ElementFormControl*>(e)->GetValue().c_str());
  std::printf("dirty: %s\n", eval_str("JSON.stringify([opt.dirty])").c_str());
  // применить без ввода - не должно быть команд
  Rml::ElementList btn = ctl("button"); for (auto* b : btn) if (b->GetInnerRML().find("Применить") != std::string::npos) b->Click();
  frames(2);
  // все вкладки
  for (const char* t : {"quality", "distance", "sound", "game", "controls"}) {
    eval_str((std::string("opt.show(null,'") + t + "')").c_str()); for (int i = 0; i < 6; ++i) frames(1);
    std::printf("tab %s rows %zu checks %zu\n", t, ctl("#rows .row").size(), ctl("input.checkbox").size());
  }
  for (auto* b : btn) if (b->GetInnerRML().find("Применить") != std::string::npos) b->Click();
  frames(2);
  // ввод игрока: ползунок fov на вкладке video
  eval_str("opt.show(null,'video')"); for (int i = 0; i < 6; ++i) frames(1);
  g_ctx->ProcessMouseMove(5, 5, 0); g_ctx->ProcessMouseButtonDown(0, 0); g_ctx->ProcessMouseButtonUp(0, 0);
  for (auto* e : ctl("input.range")) if (e->GetId() == "c" + std::string("0") || true) { }
  Rml::ElementList rs = ctl("input.range");
  // найти fov: строка с меткой
  for (auto* e : rs) { auto* row = e->GetParentNode()->GetParentNode(); if (row->GetInnerRML().find(">fov<") != std::string::npos) static_cast<Rml::ElementFormControl*>(e)->SetValue("90"); }
  frames(3);
  std::printf("dirty after fov: %s\n", eval_str("JSON.stringify([opt.dirty])").c_str());
  btn = ctl("button"); for (auto* b : btn) if (b->GetInnerRML().find("Применить") != std::string::npos) b->Click();
  frames(2);
  std::printf("status: %s\n", eval_str("opt.status").c_str());
  Rml::RemoveContext("main"); xray::ui::js::shutdown(); Rml::Shutdown();
  std::printf(g_fail ? "FAILED %d\n" : "ALL OK\n", g_fail); return g_fail;
}
