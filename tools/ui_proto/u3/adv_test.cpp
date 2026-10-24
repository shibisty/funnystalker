// net994: «Графика: все» - строки по списку переменных консоли, группы, поиск, флажок для целого 0/1, перечень из документации
#define main harness_main
#include "harness.cpp"
#undef main
#include <map>
#include <RmlUi/Core/Elements/ElementFormControlSelect.h>
#include <string>
static std::map<std::string, std::pair<std::string, std::string>> g_cv = {
  {"fov", {"55.", R"x({"type":"float","min":5,"max":180})x"}},
  {"dg_dlss_mode", {"2", R"x({"type":"int","min":0,"max":4})x"}},
  {"dg_ssr", {"1", R"x({"type":"float","min":0,"max":4})x"}},
  {"dg_ssr_dist", {"40", R"x({"type":"float","min":1,"max":300})x"}},
  {"dg_ssr_debug", {"0", R"x({"type":"int","min":0,"max":3})x"}},
  {"dg_taa", {"1", R"x({"type":"int","min":0,"max":1})x"}},
  {"dg_tonemap", {"1", R"x({"type":"int","min":0,"max":1})x"}},
  {"dg_fog_density", {"0.004", R"x({"type":"float","min":0,"max":0.1})x"}},
  {"r2_sun_far", {"100", R"x({"type":"int","min":51,"max":180})x"}},
  {"r2_ssao", {"st_opt_medium", R"x({"type":"token","tokens":["st_opt_off","st_opt_low","st_opt_medium"]})x"}},
  {"dg_interior_depth", {"4.5", R"x({"type":"float","min":0.5,"max":20})x"}},
  {"dg_newthing", {"3", R"x({"type":"int","min":0,"max":10})x"}},
  {"r__step_pair", {"", R"x({"type":"action"})x"}},
  {"snd_volume_eff", {"1", R"x({"type":"float","min":0,"max":1})x"}},
};
static std::string g_list;
static const char* cget(const char* n) { auto it = g_cv.find(n); return it == g_cv.end() ? nullptr : it->second.first.c_str(); }
static const char* cinfo(const char* n) { auto it = g_cv.find(n); return it == g_cv.end() ? nullptr : it->second.second.c_str(); }
static const char* clist(const char* pre) {
  std::vector<std::string> ps; std::string p = pre, cur; for (char c : p) { if (c == ',') { ps.push_back(cur); cur.clear(); } else cur += c; } if (!cur.empty()) ps.push_back(cur);
  g_list = "["; bool first = true;
  for (auto& [k, v] : g_cv) { bool ok = false; for (auto& x : ps) ok = ok || k.rfind(x, 0) == 0; if (!ok) continue; if (!first) g_list += ","; first = false; g_list += "\"" + k + "\""; }
  g_list += "]"; return g_list.c_str();
}
static const char* tr(const char* s) { return s; }
static const char* kbjson() { return R"({"capture":"","actions":[]})"; }
static bool kbact(const char*, const char*) { return true; }
namespace xray::ui::js { void set_cvar_handlers(CvarGet, CvarInfo); void set_cvar_list(CvarList); void set_translator(Translator); }
int main() {
  NullRender r; Sys s; Files f;
  Rml::SetRenderInterface(&r); Rml::SetSystemInterface(&s); Rml::SetFileInterface(&f);
  Rml::Initialise(); Rml::LoadFontFace("PT_Sans-Web-Regular.ttf", true);
  Rml::Factory::RegisterElementInstancer("body", xray::ui::js::document_instancer());
  struct Inst : Rml::EventListenerInstancer { Rml::EventListener* InstanceEventListener(const Rml::String& v, Rml::Element* e) override { return xray::ui::js::inline_listener(v, e); } } inst;
  Rml::Factory::RegisterEventListenerInstancer(&inst);
  xray::ui::js::init(); g_ctx = Rml::CreateContext("main", {1920, 1080}); xray::ui::js::set_context(g_ctx);
  xray::ui::js::set_cvar_handlers(cget, cinfo); xray::ui::js::set_cvar_list(clist); xray::ui::js::set_translator(tr);
  xray::ui::js::game_register_model("keybinds", kbjson); xray::ui::js::game_register_actions("keybinds", kbact);
  CHECK(xray::ui::ToggleDocument("menu/options.rml")); auto* doc = g_docs.back().second;
  for (int i = 0; i < 10; ++i) frames(1);
  auto ctl = [&](const char* sel) { Rml::ElementList l; doc->QuerySelectorAll(l, sel); return l; };
  std::printf("tabs: %s\n", eval_str("JSON.stringify(opt.tabs.map(t=>t.id))").c_str());
  CHECK(ctl("#advbar")[0]->GetProperty("display")->ToString() == "none");
  eval_str("opt.show(null,'advanced')"); for (int i = 0; i < 6; ++i) frames(1);
  std::printf("advbar display=%s cnt='%s'\n", ctl("#advbar")[0]->GetProperty("display")->ToString().c_str(), ctl("#advcnt")[0]->GetInnerRML().c_str());
  auto secs = ctl(".sec"); for (auto* e : secs) std::printf(" sec %s\n", e->GetInnerRML().c_str());
  std::printf("rows collapsed: %zu\n", ctl("#rows .row").size()); CHECK(ctl("#rows .row").empty());
  // в списке: не отладка, не служебное, не из других вкладок (dg_dlss_mode, fov), не звук
  std::printf("adv rows: %s\n", eval_str("JSON.stringify(window.opt && 0 || null)").c_str());
  eval_str("opt.expandAll()"); for (int i = 0; i < 4; ++i) frames(1);
  auto rows = ctl("#rows .row"); std::printf("rows expanded: %zu\n", rows.size());
  std::string all; for (auto* e : rows) all += e->GetInnerRML();
  for (const char* must : {"dg_ssr_dist", "dg_taa", "dg_tonemap", "dg_fog_density", "r2_sun_far", "r2_ssao", "dg_interior_depth", "dg_newthing", "dg_ssr"})
    { bool ok = all.find(std::string(">") + must + "<") != std::string::npos; std::printf(" has %s: %d\n", must, ok); CHECK(ok); }
  for (const char* no : {">dg_ssr_debug<", ">r__step_pair<", ">fov<", ">snd_volume_eff<"})
    { bool bad = all.find(no) != std::string::npos; if (bad) std::printf(" UNEXPECTED %s\n", no); CHECK(!bad); }
  // dg_taa - флажок (целое 0/1), dg_tonemap - список из документации (Кривая R4 / AgX)
  for (auto* row : rows) {
    std::string h = row->GetInnerRML();
    if (h.find(">dg_taa<") != std::string::npos) { Rml::ElementList l; row->QuerySelectorAll(l, "input.checkbox"); std::printf(" dg_taa checkbox=%zu checked=%d\n", l.size(), l.size() && l[0]->HasAttribute("checked")); CHECK(l.size() == 1); }
    if (h.find(">dg_tonemap<") != std::string::npos) { Rml::ElementList l; row->QuerySelectorAll(l, "select"); auto* sel = l.size() ? static_cast<Rml::ElementFormControlSelect*>(l[0]) : nullptr;
      int n = sel ? sel->GetNumOptions() : 0; std::printf(" dg_tonemap options=%d [1]=%s value=%s\n", n, n > 1 ? sel->GetOption(1)->GetInnerRML().c_str() : "", sel ? sel->GetValue().c_str() : ""); CHECK(n == 2); }
    if (h.find(">dg_ssr_dist<") != std::string::npos) { Rml::ElementList l; row->QuerySelectorAll(l, ".desc"); std::printf(" dg_ssr_dist label/desc: %s\n", h.substr(h.find("label\">") + 7, 60).c_str()); }
  }
  // поиск
  eval_str("opt.collapseAll()"); frames(2);
  auto* q = static_cast<Rml::ElementFormControl*>(ctl("#q")[0]); q->SetValue("туман"); { Rml::Dictionary d; d["value"] = Rml::String("туман"); ctl("#q")[0]->DispatchEvent("change", d); }
  for (int i = 0; i < 4; ++i) { frames(1); std::this_thread::sleep_for(std::chrono::milliseconds(80)); }
  frames(2);
  rows = ctl("#rows .row"); std::printf("search 'туман': rows %zu cnt '%s'\n", rows.size(), ctl("#advcnt")[0]->GetInnerRML().c_str());
  CHECK(rows.size() >= 1); for (auto* e : rows) std::printf("  %s\n", e->GetInnerRML().substr(0, 90).c_str());
  q->SetValue(""); { Rml::Dictionary d; d["value"] = Rml::String(""); ctl("#q")[0]->DispatchEvent("change", d); } for (int i = 0; i < 4; ++i) { frames(1); std::this_thread::sleep_for(std::chrono::milliseconds(80)); } frames(2);
  std::printf("search cleared: rows %zu\n", ctl("#rows .row").size()); CHECK(ctl("#rows .row").empty());
  // ввод: флажок dg_taa -> применить -> команда "dg_taa 0"
  eval_str("opt.expandAll()"); for (int i = 0; i < 4; ++i) frames(1);
  g_ctx->ProcessMouseMove(5, 5, 0); g_ctx->ProcessMouseButtonDown(0, 0); g_ctx->ProcessMouseButtonUp(0, 0); frames(1);
  for (auto* row : ctl("#rows .row")) if (row->GetInnerRML().find(">dg_taa<") != std::string::npos) { Rml::ElementList l; row->QuerySelectorAll(l, "input.checkbox"); l[0]->Click(); }
  frames(2);
  std::printf("dirty: %s\n", eval_str("JSON.stringify([opt.dirty])").c_str());
  for (auto* b : ctl("button")) if (b->GetInnerRML().find("Применить") != std::string::npos) b->Click();
  frames(2);
  std::printf("status: %s\n", eval_str("opt.status").c_str());
  Rml::RemoveContext("main"); xray::ui::js::shutdown(); Rml::Shutdown();
  std::printf(g_fail ? "FAILED %d\n" : "ALL OK\n", g_fail); return g_fail;
}
