// net989 (U7.1): зеркало старых окон HUD (модель statics) - надписи, картинки, прицел оптики
#define main harness_main
#include "harness.cpp"
#undef main
#include <string>
static std::string g_hud = R"x({"present":false,"visible":false,"health":0,"power":0,"radiation":0,"bleeding":0,"satiety":1,"psy":1,"cant_sprint":false,"armor":-1,"helmet":-1,"weight":0,"max_weight":0,"weapon":{"present":false,"name":"","cur":"","total":"","ammo_name":"","fire_mode":"","grenade":"","ammo_icon":"","condition":1},"quick":[],"noise":0,"belt":[],"target":{"cross":false,"gap":0,"len":0,"color":"rgba(255,255,255,128)","dist":0,"show_dist":false,"lines":[]},"boosters":[],"hint":"","news":[]})x";
static const char* hb() { return g_hud.c_str(); }
static std::string g_mm = R"x({"present":false,"level":"","level_name":"","texture":"","bx1":-1,"by1":-1,"bx2":1,"by2":1,"actor_x":0,"actor_z":0,"actor_heading":0,"spots":[]})x";
static const char* mmb() { return g_mm.c_str(); }
static std::string g_st = R"x({"items":[]})x";
static const char* sb() { return g_st.c_str(); }
static std::string full = R"x({"items":[
 {"x":100,"y":730,"w":800,"h":30,"src":"","rect":"","trect":"","tcolor":"rgba(255,255,255,255)","rot":0,"text":"Игра сохранена","color":"rgba(200,30,30,255)","fs":22,"align":"c","valign":"t","tx":0,"ty":0},
 {"x":0,"y":0,"w":1024,"h":768,"src":"/textures/wpn/wpn_crosshair.dds","rect":"0 0 1024 1024","trect":"0 0 1024 1024","tcolor":"rgba(255,255,255,255)","rot":0,"text":"","color":"rgba(0,0,0,0)","fs":16,"align":"l","valign":"t","tx":0,"ty":0},
 {"x":512,"y":384,"w":512,"h":512,"src":"/textures/controller/controller_blood_01.dds","rect":"","trect":"","tcolor":"rgba(255,255,255,90)","rot":1.5,"text":"","color":"rgba(0,0,0,0)","fs":16,"align":"l","valign":"t","tx":0,"ty":0}
]})x";
int main() {
  NullRender r; Sys s; Files f;
  Rml::SetRenderInterface(&r); Rml::SetSystemInterface(&s); Rml::SetFileInterface(&f);
  Rml::Initialise(); Rml::LoadFontFace("PT_Sans-Web-Regular.ttf", true);
  Rml::Factory::RegisterElementInstancer("body", xray::ui::js::document_instancer());
  struct Inst : Rml::EventListenerInstancer { Rml::EventListener* InstanceEventListener(const Rml::String& v, Rml::Element* e) override { return xray::ui::js::inline_listener(v, e); } } inst;
  Rml::Factory::RegisterEventListenerInstancer(&inst);
  xray::ui::js::init(); g_ctx = Rml::CreateContext("main", {1920, 1080}); xray::ui::js::set_context(g_ctx);
  xray::ui::js::game_register_model("hud", hb); xray::ui::js::game_register_model("minimap", mmb); xray::ui::js::game_register_model("statics", sb);
  CHECK(xray::ui::ToggleDocument("hud/hud.rml")); auto* doc = g_docs.back().second; frames(3);
  auto q = [&](const char* sel) { Rml::ElementList l, o; doc->QuerySelectorAll(l, sel); for (auto* e : l) if (!e->HasAttribute("data-for")) o.push_back(e); return o; };
  std::printf("empty: st=%zu\n", q(".st").size()); CHECK(q(".st").empty());
  g_st = full; xray::ui::js::game_touch("statics"); frames(3);
  auto st = q(".st"); std::printf("items: %zu\n", st.size()); CHECK(st.size() == 3);
  if (st.size() == 3) {
    for (auto* e : st) std::printf(" box %.0f,%.0f %.0fx%.0f imgs=%zu txt=%zu tr=%s\n", e->GetAbsoluteLeft(), e->GetAbsoluteTop(), e->GetClientWidth(), e->GetClientHeight(),
      [&]{ Rml::ElementList l; e->GetElementsByTagName(l, "img"); size_t n=0; for (auto* i:l) if(!i->HasAttribute("data-if")||i->IsVisible(true)) n++; return n; }(),
      [&]{ Rml::ElementList l; e->QuerySelectorAll(l, ".stxt"); return l.size(); }(), e->GetProperty("transform") ? e->GetProperty("transform")->ToString().c_str() : "-");
    CHECK(std::abs(st[0]->GetAbsoluteLeft() - 187.5f) < 1 && std::abs(st[0]->GetAbsoluteTop() - 1026.6f) < 1.5f);
    Rml::ElementList t; for (auto* e : q(".stxt")) if (e->IsVisible(true)) t.push_back(e); CHECK(t.size() == 1);
    if (t.size()) { std::printf(" text '%s' size %s align %s color %s\n", t[0]->GetInnerRML().c_str(), t[0]->GetProperty("font-size")->ToString().c_str(), t[0]->GetProperty("text-align")->ToString().c_str(), t[0]->GetProperty("color")->ToString().c_str());
      CHECK(t[0]->GetInnerRML().find("Игра сохранена") != std::string::npos); }
    Rml::ElementList im; st[1]->GetElementsByTagName(im, "img");
    for (auto* i : im) if (i->IsVisible(true)) std::printf(" scope img src=%s rect=%s w=%.0f\n", i->GetAttribute<Rml::String>("src","?").c_str(), i->GetAttribute<Rml::String>("rect","-").c_str(), i->GetClientWidth());
    CHECK(std::abs(st[1]->GetClientWidth() - 1920) < 1);
    Rml::ElementList im2; st[2]->GetElementsByTagName(im2, "img");
    for (auto* i : im2) if (i->IsVisible(true)) std::printf(" claws img rect=%s color=%s\n", i->GetAttribute<Rml::String>("rect","-").c_str(), i->GetProperty("image-color")->ToString().c_str());
  }
  g_st = R"x({"items":[]})x"; xray::ui::js::game_touch("statics"); frames(2);
  std::printf("cleared: %zu\n", q(".st").size()); CHECK(q(".st").empty());
  Rml::RemoveContext("main"); xray::ui::js::shutdown(); Rml::Shutdown();
  std::printf(g_fail ? "FAILED %d\n" : "ALL OK\n", g_fail); return g_fail;
}
