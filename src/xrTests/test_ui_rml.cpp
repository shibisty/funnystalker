// net747 (U1, doc/ui_plan.md): RmlUi 6.3 + QuickJS-ng 0.17.0 без отрисовки - прототип U0
// (tools/ui_proto/proto.cpp) как тест. Документ RML грузится в контекст с пустым интерфейсом
// отрисовки, JS получает подмножество DOM (getElementById, addEventListener, textContent,
// classList, querySelectorAll) и модель данных из обычного JS-объекта (data-for по массиву).
// Замеры - в MESSAGE. Шрифт - PT Sans из res/gamedata/ui/fonts (тест запускается из корня
// репозитория или из bin/<платформа>/<конфигурация>); нет шрифта - тест пропускается.

// Сначала библиотеки: макросы платформы движка (NONE, TRUE, CONST) ломают их заголовки.
#include <RmlUi/Core.h>
#include <RmlUi/Core/DataModelHandle.h>
#include <RmlUi/Core/DataVariable.h>
#include <quickjs.h>

#include "tests.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace
{
using Clock = std::chrono::steady_clock;

static double ms_since(Clock::time_point t)
{
    return std::chrono::duration<double, std::milli>(Clock::now() - t).count();
}

// ---------------------------------------------------------------- RmlUi: интерфейсы
struct NullRender final : Rml::RenderInterface
{
    size_t geometries = 0, draws = 0, textures = 0;

    Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex>, Rml::Span<const int>) override
    {
        return ++geometries;
    }

    void RenderGeometry(Rml::CompiledGeometryHandle, Rml::Vector2f, Rml::TextureHandle) override
    {
        ++draws;
    }

    void ReleaseGeometry(Rml::CompiledGeometryHandle) override {}

    Rml::TextureHandle LoadTexture(Rml::Vector2i& d, const Rml::String&) override
    {
        d = { 16, 16 };
        return ++textures;
    }

    Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte>, Rml::Vector2i) override
    {
        return ++textures;
    }

    void ReleaseTexture(Rml::TextureHandle) override {}

    void EnableScissorRegion(bool) override {}

    void SetScissorRegion(Rml::Rectanglei) override {}
};

struct System final : Rml::SystemInterface
{
    int errors = 0;
    Clock::time_point start = Clock::now();

    double GetElapsedTime() override
    {
        return std::chrono::duration<double>(Clock::now() - start).count();
    }

    bool LogMessage(Rml::Log::Type type, const Rml::String& message) override
    {
        if (type <= Rml::Log::LT_WARNING)
            ++errors;
        return true;
    }
};

// ---------------------------------------------------------------- JS: состояние
static JSClassID g_element_class, g_classlist_class;
static Rml::Context* g_context = nullptr;
static Rml::ElementDocument* g_document = nullptr;
static Rml::DataModelHandle g_model;

static std::vector<std::string> g_console; // console.log и исключения JS

static void js_print_exception(JSContext* ctx)
{
    JSValue e = JS_GetException(ctx);
    const char* s = JS_ToCString(ctx, e);
    JSValue st = JS_GetPropertyStr(ctx, e, "stack");
    const char* ss = JS_IsUndefined(st) ? nullptr : JS_ToCString(ctx, st);
    g_console.push_back(std::string("exception: ") + (s ? s : "?") + "\n" + (ss ? ss : ""));
    if (ss)
        JS_FreeCString(ctx, ss);
    if (s)
        JS_FreeCString(ctx, s);
    JS_FreeValue(ctx, st);
    JS_FreeValue(ctx, e);
}

// Элемент в JS: слабая ссылка. Элемент уничтожен - вызов даёт TypeError, а не вылет.
struct ElementRef
{
    Rml::ObserverPtr<Rml::Element> ptr;
};

static void element_finalizer(JSRuntime* rt, JSValue val)
{
    delete static_cast<ElementRef*>(JS_GetOpaque(val, g_element_class));
}

static void classlist_finalizer(JSRuntime* rt, JSValue val)
{
    delete static_cast<ElementRef*>(JS_GetOpaque(val, g_classlist_class));
}

static JSValue wrap_element(JSContext* ctx, Rml::Element* e)
{
    if (!e)
        return JS_NULL;
    JSValue obj = JS_NewObjectClass(ctx, g_element_class);
    JS_SetOpaque(obj, new ElementRef{ e->GetObserverPtr() });
    return obj;
}

static Rml::Element* unwrap(JSContext* ctx, JSValueConst v, JSClassID cls)
{
    auto* r = static_cast<ElementRef*>(JS_GetOpaque(v, cls));
    if (!r || !r->ptr)
    {
        JS_ThrowTypeError(ctx, "element is dead");
        return nullptr;
    }
    return r->ptr.get();
}

// textContent: текст без разметки (RML-экранирование), как в браузере.
static std::string escape_rml(const char* s)
{
    std::string out;
    for (; *s; ++s)
    {
        switch (*s)
        {
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '&': out += "&amp;"; break;
        default:  out += *s;
        }
    }
    return out;
}

static JSValue el_get_text(JSContext* ctx, JSValueConst self)
{
    Rml::Element* e = unwrap(ctx, self, g_element_class);
    if (!e)
        return JS_EXCEPTION;
    Rml::String text;
    e->GetInnerRML(text);
    return JS_NewString(ctx, text.c_str());
}

static JSValue el_set_text(JSContext* ctx, JSValueConst self, JSValueConst v)
{
    Rml::Element* e = unwrap(ctx, self, g_element_class);
    if (!e)
        return JS_EXCEPTION;
    const char* s = JS_ToCString(ctx, v);
    if (!s)
        return JS_EXCEPTION;
    e->SetInnerRML(escape_rml(s));
    JS_FreeCString(ctx, s);
    return JS_UNDEFINED;
}

static JSValue el_get_id(JSContext* ctx, JSValueConst self)
{
    Rml::Element* e = unwrap(ctx, self, g_element_class);
    if (!e)
        return JS_EXCEPTION;
    return JS_NewString(ctx, e->GetId().c_str());
}

static JSValue el_get_classlist(JSContext* ctx, JSValueConst self)
{
    Rml::Element* e = unwrap(ctx, self, g_element_class);
    if (!e)
        return JS_EXCEPTION;
    JSValue obj = JS_NewObjectClass(ctx, g_classlist_class);
    JS_SetOpaque(obj, new ElementRef{ e->GetObserverPtr() });
    return obj;
}

// addEventListener: слушатель RmlUi держит функцию JS, отцепился - отпускает её.
struct JsListener final : Rml::EventListener
{
    JSContext* ctx;
    JSValue fn;

    JsListener(JSContext* c, JSValueConst f) : ctx(c), fn(JS_DupValue(c, f)) {}

    void ProcessEvent(Rml::Event& ev) override
    {
        JSValue evobj = JS_NewObject(ctx);
        JS_SetPropertyStr(ctx, evobj, "type", JS_NewString(ctx, ev.GetType().c_str()));
        JS_SetPropertyStr(ctx, evobj, "target", wrap_element(ctx, ev.GetTargetElement()));
        JSValue r = JS_Call(ctx, fn, JS_UNDEFINED, 1, &evobj);
        if (JS_IsException(r))
            js_print_exception(ctx);
        JS_FreeValue(ctx, r);
        JS_FreeValue(ctx, evobj);
    }

    void OnDetach(Rml::Element*) override
    {
        JS_FreeValue(ctx, fn);
        delete this;
    }
};

static JSValue el_add_listener(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv)
{
    Rml::Element* e = unwrap(ctx, self, g_element_class);
    if (!e)
        return JS_EXCEPTION;
    if (argc < 2 || !JS_IsFunction(ctx, argv[1]))
        return JS_ThrowTypeError(ctx, "addEventListener(type, fn)");
    const char* type = JS_ToCString(ctx, argv[0]);
    e->AddEventListener(type, new JsListener(ctx, argv[1]));
    JS_FreeCString(ctx, type);
    return JS_UNDEFINED;
}

static JSValue el_set_attribute(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv)
{
    Rml::Element* e = unwrap(ctx, self, g_element_class);
    if (!e)
        return JS_EXCEPTION;
    const char* n = JS_ToCString(ctx, argv[0]);
    const char* v = JS_ToCString(ctx, argv[1]);
    e->SetAttribute(n, Rml::String(v));
    JS_FreeCString(ctx, n);
    JS_FreeCString(ctx, v);
    return JS_UNDEFINED;
}

static JSValue el_query_selector_all(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv)
{
    Rml::Element* e = unwrap(ctx, self, g_element_class);
    if (!e)
        return JS_EXCEPTION;
    const char* sel = JS_ToCString(ctx, argv[0]);
    Rml::ElementList list;
    e->QuerySelectorAll(list, sel);
    JS_FreeCString(ctx, sel);
    JSValue arr = JS_NewArray(ctx);
    for (uint32_t i = 0; i < list.size(); ++i)
        JS_SetPropertyUint32(ctx, arr, i, wrap_element(ctx, list[i]));
    return arr;
}

enum ClassOp
{
    CL_ADD,
    CL_REMOVE,
    CL_TOGGLE,
    CL_CONTAINS
};

static JSValue cl_op(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv, int magic)
{
    Rml::Element* e = unwrap(ctx, self, g_classlist_class);
    if (!e)
        return JS_EXCEPTION;
    const char* n = JS_ToCString(ctx, argv[0]);
    JSValue r = JS_UNDEFINED;
    switch (magic)
    {
    case CL_ADD:    e->SetClass(n, true); break;
    case CL_REMOVE: e->SetClass(n, false); break;
    case CL_TOGGLE:
    {
        const bool on = !e->IsClassSet(n);
        e->SetClass(n, on);
        r = JS_NewBool(ctx, on);
        break;
    }
    case CL_CONTAINS: r = JS_NewBool(ctx, e->IsClassSet(n)); break;
    }
    JS_FreeCString(ctx, n);
    return r;
}

static const JSCFunctionListEntry element_proto[] = {
    JS_CGETSET_DEF("textContent", el_get_text, el_set_text),
    JS_CGETSET_DEF("id", el_get_id, nullptr),
    JS_CGETSET_DEF("classList", el_get_classlist, nullptr),
    JS_CFUNC_DEF("addEventListener", 2, el_add_listener),
    JS_CFUNC_DEF("setAttribute", 2, el_set_attribute),
    JS_CFUNC_DEF("querySelectorAll", 1, el_query_selector_all),
};
static const JSCFunctionListEntry classlist_proto[] = {
    JS_CFUNC_MAGIC_DEF("add", 1, cl_op, CL_ADD),
    JS_CFUNC_MAGIC_DEF("remove", 1, cl_op, CL_REMOVE),
    JS_CFUNC_MAGIC_DEF("toggle", 1, cl_op, CL_TOGGLE),
    JS_CFUNC_MAGIC_DEF("contains", 1, cl_op, CL_CONTAINS),
};

static JSValue doc_get_element_by_id(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv)
{
    if (!g_document)
        return JS_NULL;
    const char* id = JS_ToCString(ctx, argv[0]);
    Rml::Element* e = g_document->GetElementById(id);
    JS_FreeCString(ctx, id);
    return wrap_element(ctx, e);
}

static JSValue js_console_log(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv)
{
    std::string line;
    for (int i = 0; i < argc; ++i)
    {
        const char* s = JS_ToCString(ctx, argv[i]);
        if (i)
            line += ' ';
        line += s ? s : "?";
        if (s)
            JS_FreeCString(ctx, s);
    }
    g_console.push_back(line);
    return JS_UNDEFINED;
}

// ui.dirty('name') - JS сообщает модели, что переменная изменилась (в U3 - сам, через Proxy).
static JSValue js_ui_dirty(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv)
{
    const char* n = JS_ToCString(ctx, argv[0]);
    if (g_model)
        g_model.DirtyVariable(n);
    JS_FreeCString(ctx, n);
    return JS_UNDEFINED;
}

// ---------------------------------------------------------------- модель данных поверх JS
// Значение JS для RmlUi: указатель на JsRef. Корень живёт всё время, дети - на время
// вычисления выражений (пул чистится после Update контекста).
struct JsRef
{
    JSContext* ctx;
    JSValue v;                      // ребёнок: само значение
    JSValue holder{ JS_UNDEFINED }; // корень: объект модели и имя поля - значение читается каждый раз
    std::string key;

    JSValue value() const
    {
        return JS_IsUndefined(holder) ? JS_DupValue(ctx, v) : JS_GetPropertyStr(ctx, holder, key.c_str());
    }
};

static std::deque<JsRef> g_child_refs; // временные дети, адреса стабильны

static void clear_child_refs()
{
    for (auto& r : g_child_refs)
        JS_FreeValue(r.ctx, r.v);
    g_child_refs.clear();
}

struct JsDefs;
static JsDefs* g_defs = nullptr;

struct JsScalarDef final : Rml::VariableDefinition
{
    JsScalarDef() : VariableDefinition(Rml::DataVariableType::Scalar) {}

    bool Get(void* p, Rml::Variant& out) override
    {
        auto* r = static_cast<JsRef*>(p);
        JSContext* ctx = r->ctx;
        JSValue v = r->value();
        if (JS_IsBool(v))
            out = bool(JS_ToBool(ctx, v));
        else if (JS_IsNumber(v))
        {
            double d;
            JS_ToFloat64(ctx, &d, v);
            out = d;
        }
        else
        {
            const char* s = JS_ToCString(ctx, v);
            out = Rml::String(s ? s : "");
            if (s)
                JS_FreeCString(ctx, s);
        }
        JS_FreeValue(ctx, v);
        return true;
    }

    bool Set(void* p, const Rml::Variant& in) override
    {
        return false;
    } // запись из разметки - U3
};

struct JsDefs
{
    JsScalarDef scalar;
    Rml::VariableDefinition* array;
    Rml::VariableDefinition* object;

    Rml::VariableDefinition* For(JSContext* ctx, JSValueConst v)
    {
        if (JS_IsArray(v))
            return array;
        if (JS_IsObject(v) && !JS_IsFunction(ctx, v))
            return object;
        return &scalar;
    }
};

static Rml::DataVariable make_child(JSContext* ctx, JSValue v)
{
    g_child_refs.push_back(JsRef{ ctx, v });
    JsRef* r = &g_child_refs.back();
    return Rml::DataVariable(g_defs->For(ctx, v), r);
}

struct JsArrayDef final : Rml::VariableDefinition
{
    JsArrayDef() : VariableDefinition(Rml::DataVariableType::Array) {}

    int Size(void* p) override
    {
        auto* r = static_cast<JsRef*>(p);
        int64_t len = 0;
        JSValue v = r->value();
        JS_GetLength(r->ctx, v, &len);
        JS_FreeValue(r->ctx, v);
        return int(len);
    }

    Rml::DataVariable Child(void* p, const Rml::DataAddressEntry& a) override
    {
        auto* r = static_cast<JsRef*>(p);
        if (a.index < 0)
            return {};
        JSValue v = r->value();
        JSValue c = JS_GetPropertyUint32(r->ctx, v, uint32_t(a.index));
        JS_FreeValue(r->ctx, v);
        return make_child(r->ctx, c);
    }
};

struct JsObjectDef final : Rml::VariableDefinition
{
    JsObjectDef() : VariableDefinition(Rml::DataVariableType::Struct) {}

    Rml::DataVariable Child(void* p, const Rml::DataAddressEntry& a) override
    {
        auto* r = static_cast<JsRef*>(p);
        if (a.name.empty())
            return {};
        JSValue v = r->value();
        JSValue c = JS_GetPropertyStr(r->ctx, v, a.name.c_str());
        JS_FreeValue(r->ctx, v);
        return make_child(r->ctx, c);
    }
};

// ---------------------------------------------------------------- документ
static const char* k_rml = R"RML(
<rml>
<head>
  <title>proto</title>
  <style>
    body { font-family: PT Sans; font-size: 14dp; width: 800dp; height: 600dp; }
    #title { font-size: 20dp; }
    .row { display: flex; height: 22dp; }
    .row.selected { color: #ffcc00; }
    .name { flex: 1; }
    .weight { width: 60dp; text-align: right; }
    .hidden { display: none; }
  </style>
</head>
<body data-model="inv">
  <div id="title">Инвентарь</div>
  <div id="money">{{money}} RU</div>
  <button id="btn">Взять</button>
  <div id="list">
    <div class="row" data-for="it, i : items" data-class-selected="i == selected">
      <span class="name">{{it.name}}</span><span class="weight">{{it.weight}} кг</span>
    </div>
  </div>
</body>
</rml>
)RML";

static const char* k_js = R"JS(
var clicks = 0;
var btn = document.getElementById('btn');
btn.addEventListener('click', function (e) {
  clicks++;
  document.getElementById('title').textContent = 'Нажато: ' + clicks + ' <b>';
  e.target.classList.toggle('pressed');
});
globalThis.getClicks = function () { return clicks; };
globalThis.addItems = function (n) {
  for (var i = 0; i < n; i++)
    inv.items.push({ name: 'Предмет ' + inv.items.length, weight: (inv.items.length % 7) * 0.5 });
  ui.dirty('items');
};
globalThis.select = function (i) { inv.selected = i; ui.dirty('selected'); };
globalThis.setText = function (n) {
  var t = document.getElementById('money');
  for (var i = 0; i < n; i++) t.textContent = 'x' + i;
};
if (!globalThis.__logged) { globalThis.__logged = true; console.log('script ok, items', inv.items.length); }
)JS";

static JSValue eval(JSContext* ctx, const char* src, const char* name)
{
    JSValue r = JS_Eval(ctx, src, std::strlen(src), name, JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(r))
        js_print_exception(ctx);
    return r;
}

#ifdef __linux__
static long rss_kb()
{
    std::ifstream f("/proc/self/status");
    std::string l;
    while (std::getline(f, l))
        if (l.rfind("VmRSS:", 0) == 0)
            return std::atol(l.c_str() + 6);
    return 0;
}
#else
static long rss_kb()
{
    return 0;
} // память процесса - только Linux; JS - везде
#endif

// Шрифт из репозитория: тест запускается из корня или из bin/<платформа>/<конфигурация>.
static const char* find_font()
{
    static const char* candidates[] = {
        "res/gamedata/ui/fonts/PT_Sans-Web-Regular.ttf",
        "../../../res/gamedata/ui/fonts/PT_Sans-Web-Regular.ttf",
        "../res/gamedata/ui/fonts/PT_Sans-Web-Regular.ttf",
    };
    for (const char* c : candidates)
        if (std::ifstream(c).good())
            return c;
    return nullptr;
}
} // namespace

TEST_CASE("ui: rmlui + quickjs document, dom subset, data model")
{
    const char* font = find_font();
    if (!font)
    {
        MESSAGE("PT Sans not found (res/gamedata/ui/fonts) - test skipped");
        return;
    }

    NullRender render;
    System sys;
    Rml::SetRenderInterface(&render);
    Rml::SetSystemInterface(&sys);
    auto t = Clock::now();
    REQUIRE(Rml::Initialise());
    REQUIRE(Rml::LoadFontFace(font, true));
    const double t_init = ms_since(t);
    Rml::Context* context = Rml::CreateContext("main", { 1920, 1080 });
    g_context = context;
    context->SetDensityIndependentPixelRatio(1080.f / 768.f);

    // JS
    JSRuntime* rt = JS_NewRuntime();
    JS_SetMemoryLimit(rt, 64 << 20);
    JSContext* ctx = JS_NewContext(rt);
    JS_NewClassID(rt, &g_element_class);
    JS_NewClassID(rt, &g_classlist_class);
    JSClassDef el_def{ "Element", element_finalizer };
    JSClassDef cl_def{ "DOMTokenList", classlist_finalizer };
    JS_NewClass(rt, g_element_class, &el_def);
    JS_NewClass(rt, g_classlist_class, &cl_def);
    JSValue el_proto = JS_NewObject(ctx);
    JS_SetPropertyFunctionList(ctx, el_proto, element_proto, sizeof(element_proto) / sizeof(element_proto[0]));
    JS_SetClassProto(ctx, g_element_class, el_proto);
    JSValue cl_proto = JS_NewObject(ctx);
    JS_SetPropertyFunctionList(ctx, cl_proto, classlist_proto, sizeof(classlist_proto) / sizeof(classlist_proto[0]));
    JS_SetClassProto(ctx, g_classlist_class, cl_proto);

    JSValue global = JS_GetGlobalObject(ctx);
    JSValue document = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, document, "getElementById", JS_NewCFunction(ctx, doc_get_element_by_id, "getElementById", 1));
    JS_SetPropertyStr(ctx, global, "document", document);
    JSValue console = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, console, "log", JS_NewCFunction(ctx, js_console_log, "log", 1));
    JS_SetPropertyStr(ctx, global, "console", console);
    JSValue ui = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, ui, "dirty", JS_NewCFunction(ctx, js_ui_dirty, "dirty", 1));
    JS_SetPropertyStr(ctx, global, "ui", ui);

    // модель: обычный JS-объект
    JS_FreeValue(ctx,
        eval(ctx,
            "globalThis.inv = { money: 1500, selected: 2, items: [] };"
            "for (var i = 0; i < 50; i++) inv.items.push({ name: 'Предмет ' + i, weight: (i % 7) * 0.5 });",
            "model.js"));
    JSValue inv = JS_GetPropertyStr(ctx, global, "inv");

    JsArrayDef array_def;
    JsObjectDef object_def;
    JsDefs defs{ {}, &array_def, &object_def };
    g_defs = &defs;
    std::vector<std::unique_ptr<JsRef>> roots;
    {
        Rml::DataModelConstructor c = context->CreateDataModel("inv");
        CHECK(bool(c));
        for (const char* name : { "money", "selected", "items" })
        {
            JSValue v = JS_GetPropertyStr(ctx, inv, name);
            roots.push_back(std::make_unique<JsRef>(JsRef{ ctx, JS_UNDEFINED, JS_DupValue(ctx, inv), name }));
            CHECK(c.BindCustomDataVariable(name, Rml::DataVariable(defs.For(ctx, v), roots.back().get())));
            JS_FreeValue(ctx, v);
        }
        g_model = c.GetModelHandle();
    }

    // 1. загрузка документа
    t = Clock::now();
    Rml::ElementDocument* doc = context->LoadDocumentFromMemory(k_rml, "proto.rml");
    CHECK(doc);
    g_document = doc;
    doc->Show();
    context->Update();
    clear_child_refs();
    const double t_load = ms_since(t);

    // 2. скрипт документа
    t = Clock::now();
    JS_FreeValue(ctx, eval(ctx, k_js, "proto.js"));
    const double t_script = ms_since(t);

    auto rows = [&]
    {
        // строки data-for; сам шаблон (с атрибутом data-for, скрыт) не считается
        Rml::ElementList l, out;
        doc->QuerySelectorAll(l, ".row");
        for (Rml::Element* e : l)
            if (!e->HasAttribute("data-for"))
                out.push_back(e);
        return out;
    };
    CHECK(rows().size() == 50);
    {
        Rml::ElementList sel;
        doc->QuerySelectorAll(sel, ".row.selected");
        CHECK(sel.size() == 1);
    }
    {
        Rml::String s;
        doc->GetElementById("money")->GetInnerRML(s);
        CHECK(s == "1500 RU");
    }

    // 3. кадр контекста (Update + Render, пустая отрисовка), 50 строк
    const int frames = 1000;
    t = Clock::now();
    for (int i = 0; i < frames; ++i)
    {
        context->Update();
        context->Render();
        clear_child_refs();
    }
    const double t_frame = ms_since(t) / frames;
    const size_t draws_per_frame = render.draws / (frames + 1);

    // 4. событие -> JS
    Rml::Element* btn = doc->GetElementById("btn");
    const int clicks = 10000;
    t = Clock::now();
    for (int i = 0; i < clicks; ++i)
        btn->DispatchEvent("click", Rml::Dictionary());
    const double t_event_us = ms_since(t) * 1000.0 / clicks;
    {
        JSValue r = eval(ctx, "getClicks()", "q");
        int32_t n = 0;
        JS_ToInt32(ctx, &n, r);
        CHECK(n == clicks);
        Rml::String title;
        doc->GetElementById("title")->GetInnerRML(title);
        CHECK(title == "Нажато: 10000 &lt;b&gt;"); // textContent экранирует разметку
    }

    // 5. JS -> элемент (textContent)
    t = Clock::now();
    JS_FreeValue(ctx, eval(ctx, "setText(10000)", "q"));
    const double t_settext_us = ms_since(t) * 1000.0 / 10000;

    // 6. модель: +450 предметов (до 500), Update
    t = Clock::now();
    JS_FreeValue(ctx, eval(ctx, "addItems(450)", "q"));
    context->Update();
    clear_child_refs();
    const double t_model_500 = ms_since(t);
    CHECK(rows().size() == 500);
    t = Clock::now();
    for (int i = 0; i < 100; ++i)
    {
        context->Update();
        context->Render();
        clear_child_refs();
    }
    const double t_frame_500 = ms_since(t) / 100;
    // смена выделения
    t = Clock::now();
    for (int i = 0; i < 100; ++i)
    {
        char q[32];
        std::snprintf(q, sizeof(q), "select(%d)", i);
        JS_FreeValue(ctx, eval(ctx, q, "q"));
        context->Update();
        clear_child_refs();
    }
    const double t_select = ms_since(t) / 100;
    {
        Rml::ElementList sel;
        doc->QuerySelectorAll(sel, ".row.selected");
        CHECK(sel.size() == 1);
    }

    // 7. мёртвый элемент: ссылка JS пережила документ
    JS_FreeValue(ctx, eval(ctx, "globalThis.keep = document.getElementById('title');", "q"));
    g_document = nullptr;
    doc->Close();
    context->Update();
    {
        JSValue r = JS_Eval(ctx, "keep.textContent = 'x'", 22, "q", JS_EVAL_TYPE_GLOBAL);
        CHECK(JS_IsException(r)); // TypeError, не вылет
        JSValue e = JS_GetException(ctx);
        const char* s = JS_ToCString(ctx, e);
        REQUIRE(s != nullptr);
        CHECK(std::strstr(s, "dead") != nullptr);
        JS_FreeCString(ctx, s);
        JS_FreeValue(ctx, e);
        JS_FreeValue(ctx, r);
    }

    // 8. 1000 открытий/закрытий документа со скриптом: память
    JS_FreeValue(ctx, eval(ctx, "inv.items.length = 50; ui.dirty('items'); keep = null;", "q"));
    auto open_close = [&](int n)
    {
        for (int i = 0; i < n; ++i)
        {
            Rml::ElementDocument* d = context->LoadDocumentFromMemory(k_rml, "proto.rml");
            g_document = d;
            d->Show();
            JS_FreeValue(ctx, eval(ctx, k_js, "proto.js"));
            context->Update();
            clear_child_refs();
            d->GetElementById("btn")->DispatchEvent("click", Rml::Dictionary());
            g_document = nullptr;
            d->Close();
            context->Update();
            clear_child_refs();
        }
        JS_RunGC(rt);
    };
    open_close(100); // прогрев
    const long rss0 = rss_kb();
    JSMemoryUsage mu0;
    JS_ComputeMemoryUsage(rt, &mu0);
    t = Clock::now();
    open_close(1000);
    const double t_open_close = ms_since(t) / 1000;
    const long rss1 = rss_kb();
    JSMemoryUsage mu1;
    JS_ComputeMemoryUsage(rt, &mu1);

    char report[1024];
    std::snprintf(report, sizeof(report),
        "RmlUi %s + QuickJS-ng %s: init+font %.2f ms, document (50 rows) %.2f ms, script %.2f ms, "
        "frame 50 rows %.3f ms (%zu draws), click->JS %.2f us, textContent %.2f us, +450 rows %.2f ms, "
        "frame 500 rows %.3f ms, select %.3f ms, open+script+close %.2f ms; 1000 open/close: RSS %ld -> %ld KB, "
        "JS heap %lld -> %lld KB, objects %lld -> %lld",
        Rml::GetVersion().c_str(), JS_GetVersion(), t_init, t_load, t_script, t_frame, draws_per_frame, t_event_us, t_settext_us, t_model_500, t_frame_500,
        t_select, t_open_close, rss0, rss1, (long long)(mu0.malloc_size / 1024), (long long)(mu1.malloc_size / 1024), (long long)mu0.obj_count,
        (long long)mu1.obj_count);
    MESSAGE(report);
#ifdef __linux__
    CHECK(rss1 - rss0 < 2048);
#endif
    CHECK(mu1.obj_count <= mu0.obj_count + 16);

    // выход
    for (auto& r : roots)
        JS_FreeValue(ctx, r->holder);
    JS_FreeValue(ctx, inv);
    JS_FreeValue(ctx, global);
    Rml::Shutdown();
    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
    CHECK(sys.errors == 0);
}
