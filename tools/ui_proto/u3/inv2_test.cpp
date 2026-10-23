#define main harness_main
#include "harness.cpp"
#undef main
#include <string>
static std::string item(int id, const char* name, const char* place, int slot, int w, int h, const char* kind, bool usable, bool can_slot, bool can_belt) {
  char b[700]; std::snprintf(b, sizeof b, R"({"id":%d,"section":"s%d","name":"%s","icon":"0 0 %d %d","icon_w":%d,"icon_h":%d,"weight":1.5,"cost":300,"condition":0.8,"place":"%s","slot":%d,"base_slot":%d,"count":%d,"usable":%s,"desc":"Описание %s, длинное длинное длинное длинное длинное длинное длинное длинное длинное длинное.","kind":"%s","can_slot":%s,"can_belt":%s})",
    id, id, name, w*50, h*50, w, h, place, slot, slot ? slot : 2, kind[0]=='a'&&kind[1]=='m' ? 30 : 1, usable?"true":"false", name, kind, can_slot?"true":"false", can_belt?"true":"false"); return b; }
static std::string g_inv;
static const char* ib() {
  g_inv = std::string(R"({"present":true,"money":1500,"weight":12.5,"max_weight":50,"belt_size":3,"items":[)") +
    item(1, "ПМ", "slot", 2, 2, 1, "weapon", false, true, false) + "," + item(2, "АКМ", "slot", 3, 5, 2, "weapon", false, true, false) + "," +
    item(3, "Аптечка", "ruck", 0, 1, 1, "eatable", true, false, false) + "," + item(4, "Медуза", "belt", 0, 1, 1, "artefact", false, false, false) + "," +
    item(5, "Патроны 9x18", "ruck", 0, 1, 1, "ammo", false, false, false) + "," + item(6, "Куртка", "ruck", 0, 2, 3, "outfit", false, true, false) + "]}";
  return g_inv.c_str(); }
static const char* ab() { return R"({"present":true,"name":"Дегтярёв","health":0.8,"power":0.5,"radiation":0.1,"bleeding":0,"satiety":0.7,"psy":1,"money":1500,"weight":12.5,"max_weight":50,"active_slot":2})"; }
static std::string g_last;
static bool act(const char* a, const char* args) { g_last = std::string(a) + " " + args; return true; }
int main() {
  NullRender r; Sys s; Files f;
  Rml::SetRenderInterface(&r); Rml::SetSystemInterface(&s); Rml::SetFileInterface(&f);
  Rml::Initialise(); Rml::LoadFontFace("PT_Sans-Web-Regular.ttf", true);
  Rml::Factory::RegisterElementInstancer("body", xray::ui::js::document_instancer());
  struct Inst : Rml::EventListenerInstancer { Rml::EventListener* InstanceEventListener(const Rml::String& v, Rml::Element* e) override { return xray::ui::js::inline_listener(v, e); } } inst;
  Rml::Factory::RegisterEventListenerInstancer(&inst);
  xray::ui::js::init(); g_ctx = Rml::CreateContext("main", {1920, 1080}); xray::ui::js::set_context(g_ctx);
  xray::ui::js::game_register_model("inventory", ib); xray::ui::js::game_register_model("actor", ab); xray::ui::js::game_register_actions("inventory", act);
  CHECK(xray::ui::ToggleDocument("inventory/inventory.rml")); auto* doc = g_docs.back().second; frames(4);
  auto q = [&](const char* sel) { Rml::ElementList l, o; doc->QuerySelectorAll(l, sel); for (auto* e : l) if (!e->HasAttribute("data-for")) o.push_back(e); return o; };
  auto vis = [&](const char* sel) { int n = 0; for (auto* e : q(sel)) if (e->IsVisible(true)) ++n; return n; };
  std::printf("slots %zu (filled %d), belt cells %zu (filled %d), ruck %zu\n", q(".slot").size(), vis(".slot .item"), q(".bcell").size(), vis(".bcell .item"), q(".ritem").size());
  auto rs = q(".ritem"); for (auto* e : rs) std::printf("ruck item w=%.0f h=%.0f\n", e->GetBox().GetSize().x, e->GetBox().GetSize().y);
  rs[2]->Click(); frames(2); std::printf("sel: %s | btns:", q(".info h2")[0]->GetInnerRML().c_str()); for (auto* b : q(".btns button")) if (b->IsVisible(true)) std::printf(" [%s]", b->GetInnerRML().c_str()); std::printf("\n");
  rs[2]->DispatchEvent("dblclick", Rml::Dictionary()); frames(1); std::printf("dbl: %s\n", g_last.c_str());
  rs[0]->DispatchEvent("dragstart", Rml::Dictionary()); q(".slot")[3]->DispatchEvent("dragdrop", Rml::Dictionary()); frames(1); std::printf("drag->slot: %s\n", g_last.c_str());
  rs[1]->DispatchEvent("dragstart", Rml::Dictionary()); q(".ground")[0]->DispatchEvent("dragdrop", Rml::Dictionary()); frames(1); std::printf("drag->ground: %s\n", g_last.c_str());
  q(".bcell .item")[0]->DispatchEvent("dragstart", Rml::Dictionary()); q(".ruck")[0]->DispatchEvent("dragdrop", Rml::Dictionary()); frames(1); std::printf("belt->ruck: %s\n", g_last.c_str());
  eval_str("inv.close()"); frames(1); std::printf("close: %s\n", g_last.c_str());
  auto d = q(".desc"); if (d.size()) std::printf("desc box w=%.0f\n", d[0]->GetBox().GetSize().x);
  Rml::RemoveContext("main"); xray::ui::js::shutdown(); Rml::Shutdown();
  std::printf(g_fail ? "FAILED %d\n" : "ALL OK\n", g_fail); return g_fail;
}
