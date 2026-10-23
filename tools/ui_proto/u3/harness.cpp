#include <RmlUi/Core.h>
#include <quickjs.h>
#include "js_bind.h"
#include "html_ui.h" // net990: xrUICore/html
#include <cstdarg>
#include <cstdio>
#include <chrono>
#include <thread>
#include <fstream>
#include <sstream>
static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %d: %s\n", __LINE__, #c); ++g_fail; } } while (0)
void Msg(const char* fmt, ...) { va_list a; va_start(a, fmt); std::vprintf(fmt, a); va_end(a); std::printf("\n"); }
struct NullRender final : Rml::RenderInterface {
  Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex>, Rml::Span<const int>) override { return 1; }
  void RenderGeometry(Rml::CompiledGeometryHandle, Rml::Vector2f, Rml::TextureHandle) override {}
  void ReleaseGeometry(Rml::CompiledGeometryHandle) override {}
  Rml::TextureHandle LoadTexture(Rml::Vector2i& d, const Rml::String&) override { d = {2048, 2048}; return 1; }
  Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte>, Rml::Vector2i) override { return 1; }
  void ReleaseTexture(Rml::TextureHandle) override {}
  void EnableScissorRegion(bool) override {}
  void SetScissorRegion(Rml::Rectanglei) override {}
};
struct Sys final : Rml::SystemInterface {
  std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
  double GetElapsedTime() override { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); }
  bool LogMessage(Rml::Log::Type t, const Rml::String& m) override { if (t <= Rml::Log::LT_WARNING) std::printf("[rml] %s\n", m.c_str()); return true; }
};
struct Files final : Rml::FileInterface {
  Rml::FileHandle Open(const Rml::String& p) override { auto* f = std::fopen(("ui/" + p).c_str(), "rb"); return (Rml::FileHandle)f; }
  void Close(Rml::FileHandle h) override { std::fclose((FILE*)h); }
  size_t Read(void* b, size_t s, Rml::FileHandle h) override { return std::fread(b, 1, s, (FILE*)h); }
  bool Seek(Rml::FileHandle h, long o, int w) override { return std::fseek((FILE*)h, o, w) == 0; }
  size_t Tell(Rml::FileHandle h) override { return std::ftell((FILE*)h); }
};
// внутренние xrUI
static Rml::Context* g_ctx; static std::vector<std::pair<std::string, Rml::ElementDocument*>> g_docs;
namespace xray::ui {
void ExecuteCommand(pcstr c) { std::printf("cmd %s\n", c); }
bool IsDocumentOpen(pcstr p) { for (auto& d : g_docs) if (d.first == p) return true; return false; }
void CloseDocumentElement(Rml::ElementDocument* d) { for (auto it = g_docs.begin(); it != g_docs.end(); ++it) if (it->second == d) { g_docs.erase(it); break; } d->Close(); }
bool ToggleDocument(pcstr p) {
  for (auto& d : g_docs) if (d.first == p) { CloseDocumentElement(d.second); return false; }
  auto* doc = g_ctx->LoadDocument(p); if (!doc) return false; doc->Show(); g_docs.emplace_back(p, doc); return true; }
}
static std::string eval_str(const char* src) {
  JSContext* c = xray::ui::js::context();
  JSValue v = JS_Eval(c, src, strlen(src), "<t>", JS_EVAL_TYPE_GLOBAL);
  if (JS_IsException(v)) { JSValue e = JS_GetException(c); const char* s = JS_ToCString(c, e); std::printf("eval exc %s: %s\n", src, s); JS_FreeCString(c, s); JS_FreeValue(c, e); return "<exc>"; }
  const char* s = JS_ToCString(c, v); std::string r = s ? s : ""; JS_FreeCString(c, s); JS_FreeValue(c, v); return r; }
static void frames(int n) { for (int i = 0; i < n; ++i) { xray::ui::js::frame(); g_ctx->Update(); xray::ui::js::after_update(); g_ctx->Render(); std::this_thread::sleep_for(std::chrono::milliseconds(4)); } }
int main() {
  NullRender r; Sys s; Files f;
  Rml::SetRenderInterface(&r); Rml::SetSystemInterface(&s); Rml::SetFileInterface(&f);
  CHECK(Rml::Initialise()); CHECK(Rml::LoadFontFace("PT_Sans-Web-Regular.ttf", true));
  Rml::Factory::RegisterElementInstancer("body", xray::ui::js::document_instancer());
  struct Inst : Rml::EventListenerInstancer { Rml::EventListener* InstanceEventListener(const Rml::String& v, Rml::Element* e) override { return xray::ui::js::inline_listener(v, e); } } inst;
  Rml::Factory::RegisterEventListenerInstancer(&inst);
  CHECK(xray::ui::js::init());
  g_ctx = Rml::CreateContext("main", {1280, 720});
  xray::ui::js::set_context(g_ctx);
  for (int round = 0; round < 2; ++round) {
    CHECK(xray::ui::ToggleDocument("test.rml"));
    Rml::ElementDocument* doc = g_docs.back().second;
    frames(15);
    CHECK(eval_str("fmtTest") == "5 RU");
    CHECK(eval_str("helperVersion") == "3");
    CHECK(doc->GetElementById("ext")->GetInnerRML() == "ext ok 3");
    std::printf("title: %s\n", doc->GetElementById("title")->GetInnerRML().c_str());
    CHECK(doc->GetElementById("title")->GetInnerRML() == "timer &lt;b&gt;");
    CHECK(eval_str("rafs()") == "3");
    CHECK(eval_str("styleRead") == "#ff0000");
    std::printf("styleRead=%s cls=%s\n", eval_str("styleRead").c_str(), eval_str("cls").c_str());
    CHECK(eval_str("listCount()") == "3");
    CHECK(doc->GetElementById("money")->GetInnerRML() == "1500");
    // клик по строке модели
    Rml::ElementList rows; doc->QuerySelectorAll(rows, ".row");
    std::vector<Rml::Element*> real; for (auto* e : rows) if (!e->HasAttribute("data-for")) real.push_back(e);
    CHECK(real.size() == 3);
    if (real.size() == 3) { real[2]->Click(); }
    frames(2);
    std::printf("money: %s, sel class: %d\n", doc->GetElementById("money")->GetInnerRML().c_str(), real.size()==3 ? real[2]->IsClassSet("selected") : -1);
    CHECK(doc->GetElementById("money")->GetInnerRML() == "1450");
    // запись в модель через Proxy
    eval_str("inv.items.push({name:'Батон', price: 10}); inv.money = 7;");
    frames(1);
    rows.clear(); doc->QuerySelectorAll(rows, ".row"); real.clear(); for (auto* e : rows) if (!e->HasAttribute("data-for")) real.push_back(e);
    CHECK(real.size() == 4);
    CHECK(doc->GetElementById("money")->GetInnerRML() == "7");
    // кнопка: inline (stopPropagation) + addEventListener
    doc->GetElementById("btn")->Click(); frames(1);
    CHECK(eval_str("clicks()") == "1");
    eval_str("removeH()"); doc->GetElementById("btn")->Click(); frames(1);
    CHECK(eval_str("clicks()") == "1");
    eval_str("removeFirst()"); frames(1);
    CHECK(eval_str("listCount()") == "2");
    std::printf("log: %s\n", eval_str("log.join(', ')").c_str());
    CHECK(eval_str("log.includes('promise')") == "true");
    CHECK(eval_str("log.includes('inline btn U3')") == "true");
    CHECK(eval_str("log.filter(x => x === 'iv').length > 1") == "true");
    // мёртвый элемент
    CHECK(xray::ui::ToggleDocument("test.rml") == false); frames(1);
    std::printf("dead: %s\n", eval_str("try { dead.textContent; 'no' } catch (e) { e.message }").c_str());
    eval_str("delete window.dead; delete window.inv;");
    // перезагрузка JS
    xray::ui::js::reset();
  }
  // бесконечный цикл - предохранитель
  xray::ui::ToggleDocument("test.rml"); frames(2);
  auto t0 = std::chrono::steady_clock::now();
  std::printf("loop: %s\n", eval_str("1").c_str());
  { JSContext* c = xray::ui::js::context(); JSValue fn = JS_Eval(c, "(function(){ for(;;){} })", 25, "<loop>", JS_EVAL_TYPE_GLOBAL);
    JSValue g = JS_GetGlobalObject(c); JS_SetPropertyStr(c, g, "spin", fn); JS_FreeValue(c, g);
    eval_str("setTimeout(spin, 0)"); frames(2); }
  std::printf("loop interrupted after %.0f ms\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
  Rml::RemoveContext("main");
  xray::ui::js::shutdown();
  Rml::Shutdown();
  std::printf(g_fail ? "FAILED %d\n" : "ALL OK\n", g_fail);
  return g_fail;
}
