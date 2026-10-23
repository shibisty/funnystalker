#define main harness_main
#include "harness.cpp"
#undef main
#include <string>
static std::string empty_hud = R"x({"present":false,"visible":false,"health":0,"power":0,"radiation":0,"bleeding":0,"satiety":1,"psy":1,"cant_sprint":false,"armor":-1,"helmet":-1,"weight":0,"max_weight":0,"weapon":{"present":false,"name":"","cur":"","total":"","ammo_name":"","fire_mode":"","grenade":"","ammo_icon":"","condition":1},"quick":[{"key":"F1","section":"","count":0,"icon":""},{"key":"F2","section":"","count":0,"icon":""},{"key":"F3","section":"","count":0,"icon":""},{"key":"F4","section":"","count":0,"icon":""}],"noise":0,"belt":[],"target":{"cross":false,"gap":0,"len":0,"color":"rgba(255,255,255,128)","dist":0,"show_dist":false,"lines":[]},"boosters":[],"hint":"","news":[]})x";
static std::string full_hud = R"x({"present":true,"visible":true,"health":0.75,"power":0.4,"radiation":0.6,"bleeding":0.2,"satiety":0.5,"psy":1,"cant_sprint":false,"armor":0.9,"helmet":-1,"weight":30,"max_weight":50,"weapon":{"present":true,"name":"АКМ-74/2","cur":"23","total":"90","ammo_name":"5.45x39 ПС","fire_mode":"A","grenade":"","ammo_icon":"0 200 50 25","condition":0.8},"quick":[{"key":"F1","section":"medkit","count":3,"icon":"0 0 50 50"},{"key":"F2","section":"bandage","count":0,"icon":"50 0 50 50"},{"key":"F3","section":"","count":0,"icon":""},{"key":"F4","section":"","count":0,"icon":""}],"noise":0.4,"belt":[{"icon":"0 0 50 50"},{"icon":"50 0 50 50"}],"target":{"cross":true,"gap":12.5,"len":18,"color":"rgba(255,0,0,128)","dist":23.4,"show_dist":true,"lines":[{"text":"Бандит","color":"rgba(255,0,0,200)"},{"text":"Бандиты","color":"rgba(255,0,0,200)"}]},"boosters":[{"type":5,"time":42.3},{"type":0,"time":3}],"hint":"Говорить","news":[{"id":1,"caption":"Сидорович","text":"Есть дело, заходи.","icon":"/textures/ui/ui_iconstotal.dds","icon_rect":"0 0 64 64","show_ms":5000}]})x";
static std::string g_json = empty_hud;
static const char* hb() { return g_json.c_str(); }
static std::string g_mm = R"x({"present":true,"level":"zaton","level_name":"Затон","texture":"/textures/map/map_zaton.dds","bx1":-500,"by1":-500,"bx2":500,"by2":500,"actor_x":0,"actor_z":0,"actor_heading":0,"spots":[{"type":"q","x":20,"z":0,"icon":"/textures/a.dds","icon_rect":"0 0 8 8","w":8,"h":8,"mini":"/textures/b.dds","mini_rect":"0 0 8 8","mw":10,"mh":10,"hint":"","user":false}]})x";
static const char* mmb() { return g_mm.c_str(); }
int main() {
  NullRender r; Sys s; Files f;
  Rml::SetRenderInterface(&r); Rml::SetSystemInterface(&s); Rml::SetFileInterface(&f);
  Rml::Initialise(); Rml::LoadFontFace("PT_Sans-Web-Regular.ttf", true);
  Rml::Factory::RegisterElementInstancer("body", xray::ui::js::document_instancer());
  struct Inst : Rml::EventListenerInstancer { Rml::EventListener* InstanceEventListener(const Rml::String& v, Rml::Element* e) override { return xray::ui::js::inline_listener(v, e); } } inst;
  Rml::Factory::RegisterEventListenerInstancer(&inst);
  xray::ui::js::init(); g_ctx = Rml::CreateContext("main", {1920, 1080}); xray::ui::js::set_context(g_ctx);
  xray::ui::js::game_register_model("hud", hb); xray::ui::js::game_register_model("minimap", mmb);
  CHECK(xray::ui::ToggleDocument("hud/hud.rml")); auto* doc = g_docs.back().second; frames(3);
  CHECK(doc->HasAttribute("data-passive"));
  auto q = [&](const char* sel) { Rml::ElementList l, o; doc->QuerySelectorAll(l, sel); for (auto* e : l) if (!e->HasAttribute("data-for")) o.push_back(e); return o; };
  auto shown = [&](const char* sel) { auto l = q(sel); return !l.empty() && l[0]->IsVisible(true); };
  std::printf("hidden: hud visible=%d\n", shown(".hud"));
  g_json = full_hud; xray::ui::js::game_touch("hud"); frames(3);
  std::printf("visible: hud=%d weapon=%d\n", shown(".hud"), shown(".weapon"));
  std::printf("ammo: %s\n", q(".ammo")[0]->GetInnerRML().c_str());
  for (auto* e : q(".fill")) std::printf("fill width=%s\n", e->GetProperty("width")->ToString().c_str());
  for (auto* e : q(".warn")) std::printf("warn: %s hot=%d\n", e->GetInnerRML().c_str(), e->IsClassSet("hot"));
  for (auto* e : q(".slot")) std::printf("slot empty=%d\n", e->IsClassSet("empty"));
  std::printf("hint: %s\n", q(".hint")[0]->GetInnerRML().c_str());
  for (auto* e : q(".msg .cap")) std::printf("news: %s\n", e->GetInnerRML().c_str());
  auto imgs = q(".msg .face"); std::printf("face src=%s rect=%s\n", imgs.size() ? imgs[0]->GetAttribute<Rml::String>("src","?").c_str() : "-", imgs.size() ? imgs[0]->GetAttribute<Rml::String>("rect","?").c_str() : "-");
  auto b = q(".bar"); std::printf("bars %zu, shown helmet bar=%d\n", b.size(), b.size() > 3 && b[3]->IsVisible(true));
  { auto ln = q(".cross .ln"); std::printf("cross lines %zu vis=%d\n", ln.size(), q(".cross").size() && q(".cross")[0]->IsVisible(true));
    for (auto* e : ln) std::printf(" ln %s gap %s/%s\n", e->GetClassNames().c_str(), e->GetProperty("height")->ToString().c_str(), e->GetProperty("margin-bottom")->ToString().c_str());
    for (auto* e : q(".tinfo div")) if (e->IsVisible(true)) std::printf(" tinfo: %s\n", e->GetInnerRML().c_str());
    std::printf("belt imgs %zu, noise %s\n", q(".belt img").size(), q(".noise .fill")[0]->GetProperty("width")->ToString().c_str());
    auto mm = q("#minimap")[0]; auto mi = q(".mimg")[0];
    std::printf("minimap display=%s w=%.0f mimg %s %s at %s,%s spots %zu\n", mm->GetProperty("display")->ToString().c_str(), mm->GetClientWidth(), mi->GetProperty("width")->ToString().c_str(), mi->GetProperty("height")->ToString().c_str(), mi->GetProperty("left")->ToString().c_str(), mi->GetProperty("top")->ToString().c_str(), q(".ms").size()); }
  g_json = empty_hud; xray::ui::js::game_touch("hud"); frames(2);
  std::printf("minimap hidden display=%s\n", q("#minimap")[0]->GetProperty("display")->ToString().c_str());
  std::printf("after: hud=%d msgs=%zu\n", shown(".hud"), q(".msg").size());
  Rml::RemoveContext("main"); xray::ui::js::shutdown(); Rml::Shutdown();
  std::printf(g_fail ? "FAILED %d\n" : "ALL OK\n", g_fail); return g_fail;
}
