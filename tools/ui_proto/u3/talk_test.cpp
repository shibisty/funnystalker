#define main harness_main
#include "harness.cpp"
#undef main
#include <string>
static std::string g_json = R"x({"present":true,"our_name":"Дегтярёв","others_name":"Борода","our_icon":"","our_icon_rect":"","others_icon":"/textures/ui/ui_npc_unique_1.dds","others_icon_rect":"0 0 165 108","osoznanie":false,"trade":true,"mechanic":false,"can_exit":true,
"questions":[{"value":"zat_b29_q","text":"Есть работа?","finalizer":false,"num":1},{"value":"zat_b30_q","text":"Расскажи о Затоне","finalizer":false,"num":2},{"value":"bye","text":"Пока.","finalizer":true,"num":3}],
"answers":[{"n":0,"name":"Борода","text":"Есть кое-что. Несколько сталкеров видели ночью свечение на земснаряде, даже для здешних мест странное. Сходил бы, проверил, а я в долгу не останусь.","actor":false,"iconed":false,"icon":"","icon_rect":""},{"n":1,"name":"","text":"Получено: Аптечка","actor":false,"iconed":true,"icon":"/textures/ui/ui_icon_equipment.dds","icon_rect":"0 0 50 50"}]})x";
static std::string g_last;
static const char* tb() { return g_json.c_str(); }
static bool act(const char* a, const char* args) { g_last = std::string(a) + " " + args; return true; }
int main() {
  NullRender r; Sys s; Files f;
  Rml::SetRenderInterface(&r); Rml::SetSystemInterface(&s); Rml::SetFileInterface(&f);
  Rml::Initialise(); Rml::LoadFontFace("PT_Sans-Web-Regular.ttf", true);
  Rml::Factory::RegisterElementInstancer("body", xray::ui::js::document_instancer());
  struct Inst : Rml::EventListenerInstancer { Rml::EventListener* InstanceEventListener(const Rml::String& v, Rml::Element* e) override { return xray::ui::js::inline_listener(v, e); } } inst;
  Rml::Factory::RegisterEventListenerInstancer(&inst);
  xray::ui::js::init(); g_ctx = Rml::CreateContext("main", {1920, 1080}); xray::ui::js::set_context(g_ctx);
  xray::ui::js::game_register_model("talk", tb); xray::ui::js::game_register_actions("talk", act);
  CHECK(xray::ui::ToggleDocument("talk/talk.rml")); auto* doc = g_docs.back().second; frames(4);
  auto q = [&](const char* sel) { Rml::ElementList l, o; doc->QuerySelectorAll(l, sel); for (auto* e : l) if (!e->HasAttribute("data-for")) o.push_back(e); return o; };
  std::printf("questions %zu, answers %zu, buttons:", q(".q").size(), q(".line").size()); for (auto* b : q(".bar button")) std::printf(" [%s]", b->GetInnerRML().c_str()); std::printf("\n");
  std::printf("q0: %s\n", q(".q")[0]->GetInnerRML().c_str());
  q(".q")[1]->Click(); frames(1); std::printf("click: %s\n", g_last.c_str()); CHECK(g_last == "say {\"value\":\"zat_b30_q\"}");
  g_ctx->ProcessKeyDown(Rml::Input::KI_1, 0); frames(1); std::printf("key1: %s\n", g_last.c_str()); CHECK(g_last == "say {\"value\":\"zat_b29_q\"}");
  eval_str("talkBack()"); frames(1); std::printf("back: %s\n", g_last.c_str()); CHECK(g_last == "say {\"value\":\"bye\"}");
  eval_str("talk.toTrade()"); frames(1); std::printf("trade: %s\n", g_last.c_str());
  std::printf("ico: %zu\n", q(".line .ico").size()); for (auto* e : q(".ltext")) std::printf("ltext w=%.0f h=%.0f\n", e->GetBox().GetSize().x, e->GetBox().GetSize().y); std::printf("log w=%.0f\n", q(".log")[0]->GetBox().GetSize().x);
  Rml::RemoveContext("main"); xray::ui::js::shutdown(); Rml::Shutdown();
  std::printf(g_fail ? "FAILED %d\n" : "ALL OK\n", g_fail); return g_fail;
}
