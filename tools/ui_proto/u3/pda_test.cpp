#define main harness_main
#include "harness.cpp"
#undef main
#include <string>
static std::string g_json = R"x({"present":true,"time":"12.10.2012 14:05","tasks":[
{"id":"zat_b29","title":"Артефакт Кристалл","text":"Найти Кристалл.\nОтдать Бороде.","state":"progress","type":0,"active":true,"received":"10.10 12:00","finished":"","hint":"Затон","icon":"/textures/ui/ui_iconstotal.dds","icon_rect":"0 0 83 47","steps":[{"title":"Найти","state":"done"},{"title":"Отдать","state":"progress"}]},
{"id":"zat_b30","title":"Наёмники","text":"Разобраться.","state":"progress","type":1,"active":false,"received":"11.10 09:00","finished":"","hint":"","icon":"","icon_rect":"","steps":[]},
{"id":"zat_b01","title":"Старое","text":"Готово.","state":"done","type":1,"active":false,"received":"09.10 10:00","finished":"09.10 18:00","hint":"","icon":"","icon_rect":"","steps":[]}],
"news":[{"n":1,"caption":"Борода","text":"Заходи.","time":"10.10 12:00","icon":"","icon_rect":""}],
"actor":{"name":"Дегтярёв","community":"Одиночки","rank":"Опытный","reputation":"Хорошая","icon":"","icon_rect":"","in_zone":"2 дня","money":5000,"stats":[{"value":"3"},{"value":"12"},{"value":"40"},{"value":"7"},{"value":"9"},{"value":"4"}],"monster":"/textures/ui/ui_ingame2_krovosos.dds","monster_rect":"0 0 300 200","weapon":"АКМ-74/2"},"achievements":[{"name":"Первооткрыватель","desc":"Нашёл всё.","hint":"Найдите все тайники.","icon":"/textures/ui/ui_ingame2.dds","icon_rect":"0 0 64 64","done":false},{"name":"Охотник","desc":"Убил много мутантов.","hint":"Убейте мутантов.","icon":"/textures/ui/ui_ingame2.dds","icon_rect":"64 0 64 64","done":true}]})x";
static std::string g_map = R"x({"present":true,"level":"zaton","level_name":"Затон","texture":"/textures/map/map_zaton.dds","bx1":-500,"by1":-500,"bx2":500,"by2":500,"actor_x":0,"actor_z":250,"actor_heading":1.5708,"spots":[{"type":"primary_object","x":-250,"z":0,"icon":"/textures/ui/ui_pda2_spots.dds","icon_rect":"0 0 32 32","w":20,"h":20,"hint":"Скадовск","user":false}]})x";
static const char* mb() { return g_map.c_str(); }
static std::string g_last;
static const char* pb() { return g_json.c_str(); }
static bool act(const char* a, const char* args) { g_last = std::string(a) + " " + args; return true; }
int main() {
  NullRender r; Sys s; Files f;
  Rml::SetRenderInterface(&r); Rml::SetSystemInterface(&s); Rml::SetFileInterface(&f);
  Rml::Initialise(); Rml::LoadFontFace("PT_Sans-Web-Regular.ttf", true);
  Rml::Factory::RegisterElementInstancer("body", xray::ui::js::document_instancer());
  struct Inst : Rml::EventListenerInstancer { Rml::EventListener* InstanceEventListener(const Rml::String& v, Rml::Element* e) override { return xray::ui::js::inline_listener(v, e); } } inst;
  Rml::Factory::RegisterEventListenerInstancer(&inst);
  xray::ui::js::init(); g_ctx = Rml::CreateContext("main", {2456, 1382}); g_ctx->SetDensityIndependentPixelRatio(1.28f); xray::ui::js::set_context(g_ctx);
  xray::ui::js::game_register_model("pda", pb); xray::ui::js::game_register_actions("pda", act); xray::ui::js::game_register_model("map", mb);
  CHECK(xray::ui::ToggleDocument("pda/pda.rml")); auto* doc = g_docs.back().second; frames(4);
  auto q = [&](const char* sel) { Rml::ElementList l, o; doc->QuerySelectorAll(l, sel); for (auto* e : l) if (!e->HasAttribute("data-for")) o.push_back(e); return o; };
  auto vis = [&](Rml::Element* e) { return e->IsVisible(true); };
  int nt = 0; for (auto* e : q(".task")) if (vis(e)) ++nt; std::printf("tasks shown %d\n", nt); CHECK(nt == 2);
  for (auto* e : q(".filter")) std::printf("filter: %s\n", e->GetInnerRML().c_str());
  std::printf("detail: %s | steps %zu\n", q(".detail h2")[0]->GetInnerRML().c_str(), q(".step").size());
  auto ab = q(".actions button"); for (auto* b : ab) std::printf("btn %s vis=%d\n", b->GetInnerRML().c_str(), vis(b));
  q(".task")[1]->Click(); frames(2);
  std::printf("after pick: %s\n", q(".detail h2")[0]->GetInnerRML().c_str());
  ab = q(".actions button"); for (auto* b : ab) if (vis(b) && b->GetInnerRML() == "Сделать активным") b->Click(); frames(1);
  std::printf("act: %s\n", g_last.c_str()); CHECK(g_last == "set_active {\"id\":\"zat_b30\"}");
  q(".filter")[1]->Click(); frames(2); nt = 0; for (auto* e : q(".task")) if (vis(e)) ++nt;
  std::printf("done tasks %d, detail %s meta %s\n", nt, q(".detail h2")[0]->GetInnerRML().c_str(), q(".detail .meta")[0]->GetInnerRML().c_str());
  q(".tab")[2]->Click(); frames(2); std::printf("log msgs %zu visible=%d\n", q(".msg").size(), q(".msg").size() && vis(q(".msg")[0]));
  q(".tab")[3]->Click(); frames(2); std::printf("actor %s\n", q(".facts h2")[0]->GetInnerRML().c_str()); for (auto* e : q(".facts .fact")) std::printf(" fact: %s\n", e->GetInnerRML().c_str()); std::printf("trophy img %zu\n", q(".trophy img").size());
  q(".tab")[1]->Click(); for (int i = 0; i < 4; ++i) { frames(1); std::this_thread::sleep_for(std::chrono::milliseconds(40)); }
  { auto mp = q("#mappage"); std::printf("mappage display=%s\n", mp[0]->GetProperty("display")->ToString().c_str());
    { auto v = q("#mapview")[0]; auto im = q(".mapimg")[0]; auto me = q(".me")[0];
      std::printf("ABS view %.0f,%.0f %.0fx%.0f | img %.0f,%.0f | me %.0f,%.0f\n", v->GetAbsoluteOffset().x, v->GetAbsoluteOffset().y, v->GetClientWidth(), v->GetClientHeight(), im->GetAbsoluteOffset().x, im->GetAbsoluteOffset().y, me->GetAbsoluteOffset().x, me->GetAbsoluteOffset().y); }
    auto img = q(".mapimg")[0]; std::printf("mapimg %s x %s at %s,%s\n", img->GetProperty("width")->ToString().c_str(), img->GetProperty("height")->ToString().c_str(), img->GetProperty("left")->ToString().c_str(), img->GetProperty("top")->ToString().c_str());
    auto sp = q(".spot"); for (auto* e : sp) std::printf(" spot %s %s\n", e->GetProperty("left")->ToString().c_str(), e->GetProperty("top")->ToString().c_str());
    auto me = q(".me")[0]; std::printf(" me %s %s %s\n", me->GetProperty("left")->ToString().c_str(), me->GetProperty("top")->ToString().c_str(), me->GetProperty("transform")->ToString().c_str());
    eval_str("mapView.zoomIn()"); frames(1); std::printf("zoom: %s\n", q(".mapimg")[0]->GetProperty("width")->ToString().c_str());
    eval_str("mapView.grab({mouse_x:100,mouse_y:100}); mapView.move({mouse_x:150,mouse_y:80})"); frames(1); std::printf("pan left=%s top=%s\n", q(".mapimg")[0]->GetProperty("left")->ToString().c_str(), q(".mapimg")[0]->GetProperty("top")->ToString().c_str());
    sp[0]->DispatchEvent("mouseover", Rml::Dictionary()); frames(1); std::printf("hint: %s\n", q(".mhint")[0]->GetInnerRML().c_str()); }
  // net991: перехода в старый ПДА нет; пятая вкладка - достижения (полученные первыми)
  { auto tabs = q(".tab"); std::printf("tabs %zu\n", tabs.size()); CHECK(tabs.size() == 5); for (auto* t : tabs) CHECK(t->GetInnerRML().find("Старый") == std::string::npos);
    tabs[4]->Click(); frames(2); std::printf("ach sum: %s\n", q(".achsum")[0]->GetInnerRML().c_str()); CHECK(q(".achsum")[0]->GetInnerRML() == "Получено 1 из 2");
    auto ach = q(".ach"); std::printf("ach n=%zu\n", ach.size()); CHECK(ach.size() == 2); if (ach.size() == 2) { CHECK(ach[0]->IsClassSet("done") && !ach[1]->IsClassSet("done"));
      for (auto* e : q(".ach .aname")) std::printf(" ach: %s\n", e->GetInnerRML().c_str());
      for (auto* e : q(".ach .ahint")) if (e->IsVisible(true)) std::printf(" hint: %s\n", e->GetInnerRML().c_str()); } }
  std::printf("data-on-active_jobs=%s\n", doc->GetAttribute<Rml::String>("data-on-active_jobs", "-").c_str());
  Rml::RemoveContext("main"); xray::ui::js::shutdown(); Rml::Shutdown();
  std::printf(g_fail ? "FAILED %d\n" : "ALL OK\n", g_fail); return g_fail;
}
