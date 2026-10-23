#define main harness_main
#include "harness.cpp"
#undef main
#include <string>
static std::string g_json = R"x({"present":true,"id":1,"count":1,"style":"direct_ip","text":"Подключиться к серверу\nвторая строка","buttons":[{"id":0,"label":"Да"},{"id":1,"label":"Нет"}],"fields":[{"id":0,"caption":"Адрес","value":"127.0.0.1","password":false},{"id":1,"caption":"Пароль","value":"","password":true}]})x";
static std::string g_last;
static const char* mb() { return g_json.c_str(); }
static bool act(const char* a, const char* args) { g_last = std::string(a) + " " + args; return true; }
int main() {
  NullRender r; Sys s; Files f;
  Rml::SetRenderInterface(&r); Rml::SetSystemInterface(&s); Rml::SetFileInterface(&f);
  Rml::Initialise(); Rml::LoadFontFace("PT_Sans-Web-Regular.ttf", true);
  Rml::Factory::RegisterElementInstancer("body", xray::ui::js::document_instancer());
  struct Inst : Rml::EventListenerInstancer { Rml::EventListener* InstanceEventListener(const Rml::String& v, Rml::Element* e) override { return xray::ui::js::inline_listener(v, e); } } inst;
  Rml::Factory::RegisterEventListenerInstancer(&inst);
  xray::ui::js::init(); g_ctx = Rml::CreateContext("main", {1920, 1080}); xray::ui::js::set_context(g_ctx);
  xray::ui::js::game_register_model("msgbox", mb); xray::ui::js::game_register_actions("msgbox", act);
  CHECK(xray::ui::ToggleDocument("dialogs/message_box.rml")); auto* doc = g_docs.back().second; frames(5);
  auto q = [&](const char* sel) { Rml::ElementList l, o; doc->QuerySelectorAll(l, sel); for (auto* e : l) if (!e->HasAttribute("data-for")) o.push_back(e); return o; };
  std::printf("text: %s\n", q(".text")[0]->GetInnerRML().c_str());
  auto bs = q(".buttons button"); std::printf("buttons %zu: %s %s\n", bs.size(), bs[0]->GetInnerRML().c_str(), bs.size() > 1 ? bs[1]->GetInnerRML().c_str() : "");
  auto in = q(".field input"); std::printf("inputs %zu id=%s value=%s type=%s\n", in.size(), in[0]->GetId().c_str(), static_cast<Rml::ElementFormControl*>(in[0])->GetValue().c_str(), in[1]->GetAttribute<Rml::String>("type", "?").c_str());
  auto* fo = g_ctx->GetFocusElement(); std::printf("focus: %s\n", fo ? fo->GetTagName().c_str() : "-");
  static_cast<Rml::ElementFormControl*>(in[1])->SetValue("секрет\"1");
  bs[0]->Click(); frames(1); std::printf("last: %s\n", g_last.c_str());
  CHECK(g_last.find("\"button\":0") != std::string::npos && g_last.find("\"f1\":\"секрет\\\"1\"") != std::string::npos);
  eval_str("msgboxEscape()"); frames(1); std::printf("esc: %s\n", g_last.c_str()); CHECK(g_last.find("\"button\":1") != std::string::npos);
  g_json = R"x({"present":true,"id":2,"count":2,"style":"ok","text":"Готово","buttons":[{"id":0,"label":"ОК"}],"fields":[]})x";
  std::this_thread::sleep_for(std::chrono::milliseconds(120)); frames(3);
  std::printf("2nd: %s, buttons %zu inputs %zu\n", q(".text")[0]->GetInnerRML().c_str(), q(".buttons button").size(), q(".field input").size());
  eval_str("msgboxEscape()"); frames(1); std::printf("esc2: %s\n", g_last.c_str()); CHECK(g_last.find("\"id\":2,\"button\":0") != std::string::npos);
  Rml::RemoveContext("main"); xray::ui::js::shutdown(); Rml::Shutdown();
  std::printf(g_fail ? "FAILED %d\n" : "ALL OK\n", g_fail); return g_fail;
}
