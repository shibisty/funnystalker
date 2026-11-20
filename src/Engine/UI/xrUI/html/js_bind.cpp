// net966 (U3, doc/ui_plan.md): привязка QuickJS-ng <-> RmlUi (по образцу плагина Lua RmlUi и прототипа U0).
//
// * Скрипты документа: <script> в RML - модуль ES; в начале модуля - const document (свой документ), window.
//   <script src="x.js"> - то же из файла; import - из gamedata\ui (пути от модуля или от корня).
// * Элемент в JS - слабая ссылка: элемент уничтожен - вызов даёт TypeError, а не вылет.
// * Модели данных - обычный объект JS (ui.model): разметка data-* читает его напрямую, запись через возвращённый
//   Proxy сама помечает переменную грязной; функции объекта - обработчики data-event-*.
// * Таймеры и requestAnimationFrame - по кадру; задания Promise - каждый кадр; вызов JS ограничен по времени
//   (предохранитель от зависшего мода).
// Сначала библиотеки: макросы платформы движка (NONE, TRUE, CONST в PlatformLinux.inl) ломают их заголовки.
#include <RmlUi/Core.h>
#include <RmlUi/Core/DataModelHandle.h>
#include <RmlUi/Core/DataVariable.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <quickjs.h>

#include "Core/xrCore/common/Common.hpp"
#include "Core/xrCore/xrCore.h"
#include "Core/xrCore/frame_census.h" // net1364: замер RmlUi (после xrCore.h - нужен XRCORE_API)

#include "js_bind.h"
#include "html_ui.h" // net990

#include <algorithm>
#include <chrono>
#include <cstring>
#include <iterator>
#include <map>
#include <deque>
#include <memory>
#include <string>
#include <vector>

namespace xray::ui
{
// xrUI.cpp (внутренние)
void ExecuteCommand(pcstr command); // консоль движка
void CloseDocumentElement(Rml::ElementDocument* doc);
} // namespace xray::ui

namespace xray::ui::js
{
namespace
{
constexpr size_t JS_MEMORY_LIMIT = 64u << 20;
constexpr size_t JS_STACK_LIMIT = 256u << 10;
constexpr double JS_CALL_LIMIT_S = 0.25; // один вызов JS дольше - прерывается (мод завис)

using Clock = std::chrono::steady_clock;

JSRuntime* g_rt = nullptr;
JSContext* g_ctx = nullptr;
JSClassID g_element_class = 0, g_classlist_class = 0;
Rml::Context* g_rml = nullptr;
Clock::time_point g_deadline{};
bool g_has_deadline = false;
Rml::ElementDocument* g_loading_doc = nullptr; // документ, чей скрипт сейчас выполняется
// net1442: документ-владелец кода, который выполняется сейчас (скрипт документа, обработчик его события, его таймер,
// его подписка на модель игры). Таймеры и подписки, созданные в это время, принадлежат ему и уходят вместе с ним
// (forget_document). Раньше они жили до ui_reload: после закрытия окна его таймеры и обработчики моделей продолжали
// срабатывать («element is dead»), а модели закрытых окон - собираться 10 раз в секунду.
Rml::ElementDocument* g_owner_doc = nullptr;
struct OwnerScope
{
    Rml::ElementDocument* prev;
    explicit OwnerScope(Rml::ElementDocument* doc) : prev(g_owner_doc) { g_owner_doc = doc; }
    ~OwnerScope() { g_owner_doc = prev; }
    OwnerScope(const OwnerScope&) = delete;
    OwnerScope& operator=(const OwnerScope&) = delete;
};
std::vector<Rml::ElementDocument*> g_closed_docs; // закрытые в этом кадре: их уже снятые в снимок таймеры не зовутся
u32 g_script_counter = 0;

double now_s()
{
    return Rml::GetSystemInterface() ? Rml::GetSystemInterface()->GetElapsedTime() : 0.0;
}

// net967: QuickJS меряет стек от вершины, запомненной при создании движка (поток и глубина Initialize); кадр
// интерфейса идёт с другого места стека (другой поток / глубже) - "Maximum call stack size exceeded" на первом
// вызове. Вершину - заново при каждом входе в JS из движка.
void enter()
{
    if (g_rt)
        JS_UpdateStackTop(g_rt);
}

int interrupt(JSRuntime*, void*)
{
    return g_has_deadline && Clock::now() > g_deadline ? 1 : 0;
}

void print_exception(JSContext* ctx, pcstr where)
{
    JSValue e = JS_GetException(ctx);
    pcstr s = JS_ToCString(ctx, e);
    JSValue st = JS_IsObject(e) ? JS_GetPropertyStr(ctx, e, "stack") : JS_UNDEFINED;
    pcstr ss = JS_IsUndefined(st) ? nullptr : JS_ToCString(ctx, st);
    Msg("! [js] %s: %s", where, s ? s : "?");
    if (ss && *ss)
        Msg("! [js] %s", ss);
    if (ss)
        JS_FreeCString(ctx, ss);
    if (s)
        JS_FreeCString(ctx, s);
    JS_FreeValue(ctx, st);
    JS_FreeValue(ctx, e);
}

// Вызов JS из движка: предохранитель по времени, ошибка - в лог. Возвращает результат (освобождает вызывающий).
JSValue call(JSValueConst fn, JSValueConst self, int argc, JSValueConst* argv, pcstr where)
{
    const bool outer = !g_has_deadline;
    if (outer)
    {
        enter();
        g_deadline = Clock::now() + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(JS_CALL_LIMIT_S));
        g_has_deadline = true;
    }
    JSValue r = JS_Call(g_ctx, fn, self, argc, argv);
    if (outer)
        g_has_deadline = false;
    if (JS_IsException(r))
        print_exception(g_ctx, where);
    return r;
}

void run_jobs()
{
    if (!g_rt)
        return;
    const bool outer = !g_has_deadline;
    if (outer)
    {
        enter();
        g_deadline = Clock::now() + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(JS_CALL_LIMIT_S));
        g_has_deadline = true;
    }
    JSContext* jctx = nullptr;
    for (int n = 0; n < 1000 && JS_IsJobPending(g_rt); ++n)
        if (JS_ExecutePendingJob(g_rt, &jctx) < 0 && jctx)
            print_exception(jctx, "promise job");
    if (outer)
        g_has_deadline = false;
}

xr_string to_string(JSContext* ctx, JSValueConst v)
{
    pcstr s = JS_ToCString(ctx, v);
    xr_string out = s ? s : "";
    if (s)
        JS_FreeCString(ctx, s);
    return out;
}

// ------------------------------------------------------------------------------------------- элементы
struct ElementRef
{
    Rml::ObserverPtr<Rml::Element> ptr;
    Rml::ElementPtr owned; // createElement: ещё не вставлен - владеет JS
};

void element_finalizer(JSRuntime*, JSValue val)
{
    delete static_cast<ElementRef*>(JS_GetOpaque(val, g_element_class));
}
void classlist_finalizer(JSRuntime*, JSValue val)
{
    delete static_cast<ElementRef*>(JS_GetOpaque(val, g_classlist_class));
}

JSValue wrap(JSContext* ctx, Rml::Element* e)
{
    if (!e)
        return JS_NULL;
    JSValue obj = JS_NewObjectClass(ctx, int(g_element_class));
    JS_SetOpaque(obj, new ElementRef{e->GetObserverPtr(), nullptr});
    return obj;
}

ElementRef* ref_of(JSValueConst v)
{
    return static_cast<ElementRef*>(JS_GetOpaque(v, g_element_class));
}

Rml::Element* unwrap(JSContext* ctx, JSValueConst v, JSClassID cls = 0)
{
    auto* r = static_cast<ElementRef*>(JS_GetOpaque(v, cls ? cls : g_element_class));
    if (!r || !r->ptr)
    {
        JS_ThrowTypeError(ctx, "element is dead");
        return nullptr;
    }
    return r->ptr.get();
}

#define SELF(e)                                 \
    Rml::Element* e = unwrap(ctx, this_val);    \
    if (!e)                                     \
        return JS_EXCEPTION

Rml::String escape_rml(pcstr s)
{
    Rml::String out;
    for (; *s; ++s)
        switch (*s)
        {
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '&': out += "&amp;"; break;
        default: out += *s;
        }
    return out;
}

JSValue list_to_array(JSContext* ctx, const Rml::ElementList& list)
{
    JSValue arr = JS_NewArray(ctx);
    for (u32 i = 0; i < list.size(); ++i)
        JS_SetPropertyUint32(ctx, arr, i, wrap(ctx, list[i]));
    return arr;
}

// --- свойства
JSValue el_get_text(JSContext* ctx, JSValueConst this_val)
{
    SELF(e);
    Rml::String text;
    e->GetInnerRML(text);
    return JS_NewString(ctx, text.c_str());
}
JSValue el_set_text(JSContext* ctx, JSValueConst this_val, JSValueConst v)
{
    SELF(e);
    e->SetInnerRML(escape_rml(to_string(ctx, v).c_str()));
    return JS_UNDEFINED;
}
JSValue el_get_inner(JSContext* ctx, JSValueConst this_val)
{
    SELF(e);
    return JS_NewString(ctx, e->GetInnerRML().c_str());
}
JSValue el_set_inner(JSContext* ctx, JSValueConst this_val, JSValueConst v)
{
    SELF(e);
    e->SetInnerRML(to_string(ctx, v).c_str());
    return JS_UNDEFINED;
}
JSValue el_get_id(JSContext* ctx, JSValueConst this_val)
{
    SELF(e);
    return JS_NewString(ctx, e->GetId().c_str());
}
JSValue el_set_id(JSContext* ctx, JSValueConst this_val, JSValueConst v)
{
    SELF(e);
    e->SetId(to_string(ctx, v).c_str());
    return JS_UNDEFINED;
}
JSValue el_get_tag(JSContext* ctx, JSValueConst this_val)
{
    SELF(e);
    return JS_NewString(ctx, e->GetTagName().c_str());
}
JSValue el_get_class_name(JSContext* ctx, JSValueConst this_val)
{
    SELF(e);
    return JS_NewString(ctx, e->GetClassNames().c_str());
}
JSValue el_set_class_name(JSContext* ctx, JSValueConst this_val, JSValueConst v)
{
    SELF(e);
    e->SetClassNames(to_string(ctx, v).c_str());
    return JS_UNDEFINED;
}
JSValue el_get_value(JSContext* ctx, JSValueConst this_val)
{
    SELF(e);
    if (auto* fc = rmlui_dynamic_cast<Rml::ElementFormControl*>(e))
        return JS_NewString(ctx, fc->GetValue().c_str());
    return JS_NewString(ctx, e->GetAttribute<Rml::String>("value", "").c_str());
}
JSValue el_set_value(JSContext* ctx, JSValueConst this_val, JSValueConst v)
{
    SELF(e);
    const xr_string s = to_string(ctx, v);
    if (auto* fc = rmlui_dynamic_cast<Rml::ElementFormControl*>(e))
        fc->SetValue(s.c_str());
    else
        e->SetAttribute("value", Rml::String(s.c_str()));
    return JS_UNDEFINED;
}
JSValue el_get_checked(JSContext* ctx, JSValueConst this_val)
{
    SELF(e);
    return JS_NewBool(ctx, e->HasAttribute("checked"));
}
JSValue el_set_checked(JSContext* ctx, JSValueConst this_val, JSValueConst v)
{
    SELF(e);
    if (JS_ToBool(ctx, v))
        e->SetAttribute("checked", Rml::String());
    else
        e->RemoveAttribute("checked");
    return JS_UNDEFINED;
}
JSValue el_get_parent(JSContext* ctx, JSValueConst this_val)
{
    SELF(e);
    return wrap(ctx, e->GetParentNode());
}
JSValue el_get_children(JSContext* ctx, JSValueConst this_val)
{
    SELF(e);
    JSValue arr = JS_NewArray(ctx);
    for (int i = 0, n = e->GetNumChildren(); i < n; ++i)
        JS_SetPropertyUint32(ctx, arr, u32(i), wrap(ctx, e->GetChild(i)));
    return arr;
}
JSValue el_get_first(JSContext* ctx, JSValueConst this_val)
{
    SELF(e);
    return wrap(ctx, e->GetFirstChild());
}
JSValue el_get_last(JSContext* ctx, JSValueConst this_val)
{
    SELF(e);
    return wrap(ctx, e->GetLastChild());
}
JSValue el_get_next(JSContext* ctx, JSValueConst this_val)
{
    SELF(e);
    return wrap(ctx, e->GetNextSibling());
}
JSValue el_get_prev(JSContext* ctx, JSValueConst this_val)
{
    SELF(e);
    return wrap(ctx, e->GetPreviousSibling());
}
JSValue el_get_owner(JSContext* ctx, JSValueConst this_val)
{
    SELF(e);
    return wrap(ctx, e->GetOwnerDocument());
}
JSValue el_get_classlist(JSContext* ctx, JSValueConst this_val)
{
    SELF(e);
    JSValue obj = JS_NewObjectClass(ctx, int(g_classlist_class));
    JS_SetOpaque(obj, new ElementRef{e->GetObserverPtr(), nullptr});
    return obj;
}
enum Metric { M_OFFSET_W, M_OFFSET_H, M_OFFSET_L, M_OFFSET_T, M_CLIENT_W, M_CLIENT_H, M_SCROLL_W, M_SCROLL_H, M_SCROLL_T, M_SCROLL_L };
JSValue el_get_metric(JSContext* ctx, JSValueConst this_val, int magic)
{
    SELF(e);
    float v = 0.f;
    switch (magic)
    {
    case M_OFFSET_W: v = e->GetOffsetWidth(); break;
    case M_OFFSET_H: v = e->GetOffsetHeight(); break;
    case M_OFFSET_L: v = e->GetOffsetLeft(); break;
    case M_OFFSET_T: v = e->GetOffsetTop(); break;
    case M_CLIENT_W: v = e->GetClientWidth(); break;
    case M_CLIENT_H: v = e->GetClientHeight(); break;
    case M_SCROLL_W: v = e->GetScrollWidth(); break;
    case M_SCROLL_H: v = e->GetScrollHeight(); break;
    case M_SCROLL_T: v = e->GetScrollTop(); break;
    case M_SCROLL_L: v = e->GetScrollLeft(); break;
    }
    return JS_NewFloat64(ctx, double(v));
}
JSValue el_set_scroll(JSContext* ctx, JSValueConst this_val, JSValueConst v, int magic)
{
    SELF(e);
    double d = 0;
    JS_ToFloat64(ctx, &d, v);
    if (magic == M_SCROLL_T)
        e->SetScrollTop(float(d));
    else
        e->SetScrollLeft(float(d));
    return JS_UNDEFINED;
}

// --- методы
JSValue el_get_attribute(JSContext* ctx, JSValueConst this_val, int, JSValueConst* argv)
{
    SELF(e);
    const xr_string n = to_string(ctx, argv[0]);
    if (!e->HasAttribute(n.c_str()))
        return JS_NULL;
    return JS_NewString(ctx, e->GetAttribute<Rml::String>(n.c_str(), "").c_str());
}
JSValue el_set_attribute(JSContext* ctx, JSValueConst this_val, int, JSValueConst* argv)
{
    SELF(e);
    e->SetAttribute(to_string(ctx, argv[0]).c_str(), Rml::String(to_string(ctx, argv[1]).c_str()));
    return JS_UNDEFINED;
}
JSValue el_remove_attribute(JSContext* ctx, JSValueConst this_val, int, JSValueConst* argv)
{
    SELF(e);
    e->RemoveAttribute(to_string(ctx, argv[0]).c_str());
    return JS_UNDEFINED;
}
JSValue el_has_attribute(JSContext* ctx, JSValueConst this_val, int, JSValueConst* argv)
{
    SELF(e);
    return JS_NewBool(ctx, e->HasAttribute(to_string(ctx, argv[0]).c_str()));
}
JSValue el_query_selector(JSContext* ctx, JSValueConst this_val, int, JSValueConst* argv)
{
    SELF(e);
    return wrap(ctx, e->QuerySelector(to_string(ctx, argv[0]).c_str()));
}
JSValue el_query_selector_all(JSContext* ctx, JSValueConst this_val, int, JSValueConst* argv)
{
    SELF(e);
    Rml::ElementList list;
    e->QuerySelectorAll(list, to_string(ctx, argv[0]).c_str());
    return list_to_array(ctx, list);
}
JSValue el_get_by_id(JSContext* ctx, JSValueConst this_val, int, JSValueConst* argv)
{
    SELF(e);
    return wrap(ctx, e->GetElementById(to_string(ctx, argv[0]).c_str()));
}
JSValue el_get_by_tag(JSContext* ctx, JSValueConst this_val, int, JSValueConst* argv)
{
    SELF(e);
    Rml::ElementList list;
    e->GetElementsByTagName(list, to_string(ctx, argv[0]).c_str());
    return list_to_array(ctx, list);
}
JSValue el_get_by_class(JSContext* ctx, JSValueConst this_val, int, JSValueConst* argv)
{
    SELF(e);
    Rml::ElementList list;
    e->GetElementsByClassName(list, to_string(ctx, argv[0]).c_str());
    return list_to_array(ctx, list);
}
JSValue el_create_element(JSContext* ctx, JSValueConst this_val, int, JSValueConst* argv)
{
    SELF(e);
    Rml::ElementDocument* doc = e->GetOwnerDocument();
    if (!doc)
        return JS_ThrowTypeError(ctx, "createElement: no document");
    Rml::ElementPtr el = doc->CreateElement(to_string(ctx, argv[0]).c_str());
    if (!el)
        return JS_NULL;
    JSValue obj = JS_NewObjectClass(ctx, int(g_element_class));
    Rml::Element* raw = el.get();
    JS_SetOpaque(obj, new ElementRef{raw->GetObserverPtr(), std::move(el)});
    return obj;
}
// Дочерний элемент для вставки: созданный createElement (владеет JS) или уже стоящий в дереве (переносится).
Rml::ElementPtr take_child(JSContext* ctx, JSValueConst v)
{
    ElementRef* r = ref_of(v);
    if (!r || !r->ptr)
    {
        JS_ThrowTypeError(ctx, "element is dead");
        return nullptr;
    }
    if (r->owned)
        return std::move(r->owned);
    Rml::Element* c = r->ptr.get();
    if (Rml::Element* p = c->GetParentNode())
        return p->RemoveChild(c);
    JS_ThrowTypeError(ctx, "element has no owner");
    return nullptr;
}
JSValue el_append_child(JSContext* ctx, JSValueConst this_val, int, JSValueConst* argv)
{
    SELF(e);
    Rml::ElementPtr c = take_child(ctx, argv[0]);
    if (!c)
        return JS_EXCEPTION;
    e->AppendChild(std::move(c));
    return JS_DupValue(ctx, argv[0]);
}
JSValue el_insert_before(JSContext* ctx, JSValueConst this_val, int, JSValueConst* argv)
{
    SELF(e);
    Rml::Element* before = JS_IsNull(argv[1]) || JS_IsUndefined(argv[1]) ? nullptr : unwrap(ctx, argv[1]);
    Rml::ElementPtr c = take_child(ctx, argv[0]);
    if (!c)
        return JS_EXCEPTION;
    if (before && before->GetParentNode() == e)
        e->InsertBefore(std::move(c), before);
    else
        e->AppendChild(std::move(c));
    return JS_DupValue(ctx, argv[0]);
}
JSValue el_remove_child(JSContext* ctx, JSValueConst this_val, int, JSValueConst* argv)
{
    SELF(e);
    Rml::Element* c = unwrap(ctx, argv[0]);
    if (!c)
        return JS_EXCEPTION;
    if (c->GetParentNode() != e)
        return JS_ThrowTypeError(ctx, "removeChild: not a child");
    if (ElementRef* r = ref_of(argv[0]))
        r->owned = e->RemoveChild(c); // жив, пока жив объект JS (можно вставить снова)
    return JS_DupValue(ctx, argv[0]);
}
JSValue el_remove(JSContext* ctx, JSValueConst this_val, int, JSValueConst*)
{
    SELF(e);
    if (Rml::Element* p = e->GetParentNode())
        p->RemoveChild(e);
    return JS_UNDEFINED;
}
JSValue el_focus(JSContext* ctx, JSValueConst this_val, int, JSValueConst*)
{
    SELF(e);
    return JS_NewBool(ctx, e->Focus());
}
JSValue el_blur(JSContext* ctx, JSValueConst this_val, int, JSValueConst*)
{
    SELF(e);
    e->Blur();
    return JS_UNDEFINED;
}
JSValue el_click(JSContext* ctx, JSValueConst this_val, int, JSValueConst*)
{
    SELF(e);
    e->Click();
    return JS_UNDEFINED;
}
JSValue el_scroll_into_view(JSContext* ctx, JSValueConst this_val, int, JSValueConst*)
{
    SELF(e);
    e->ScrollIntoView();
    return JS_UNDEFINED;
}
JSValue el_dispatch(JSContext* ctx, JSValueConst this_val, int, JSValueConst* argv)
{
    SELF(e);
    return JS_NewBool(ctx, e->DispatchEvent(to_string(ctx, argv[0]).c_str(), Rml::Dictionary()));
}
JSValue el_get_style(JSContext* ctx, JSValueConst this_val, int, JSValueConst* argv)
{
    SELF(e);
    const Rml::Property* p = e->GetProperty(to_string(ctx, argv[0]).c_str());
    return p ? JS_NewString(ctx, p->ToString().c_str()) : JS_NULL;
}
JSValue el_set_style(JSContext* ctx, JSValueConst this_val, int argc, JSValueConst* argv)
{
    SELF(e);
    const xr_string name = to_string(ctx, argv[0]);
    if (argc < 2 || JS_IsNull(argv[1]) || JS_IsUndefined(argv[1]))
        e->RemoveProperty(name.c_str());
    else if (!e->SetProperty(name.c_str(), to_string(ctx, argv[1]).c_str()))
        Msg("~ [js] style '%s': value not accepted", name.c_str());
    return JS_UNDEFINED;
}
// --- документ (элемент-документ)
Rml::ElementDocument* doc_of(JSContext* ctx, JSValueConst this_val)
{
    Rml::Element* e = unwrap(ctx, this_val);
    if (!e)
        return nullptr;
    auto* d = rmlui_dynamic_cast<Rml::ElementDocument*>(e);
    if (!d)
        JS_ThrowTypeError(ctx, "not a document");
    return d;
}
JSValue doc_show(JSContext* ctx, JSValueConst this_val, int, JSValueConst*)
{
    if (auto* d = doc_of(ctx, this_val))
    {
        d->Show();
        return JS_UNDEFINED;
    }
    return JS_EXCEPTION;
}
JSValue doc_hide(JSContext* ctx, JSValueConst this_val, int, JSValueConst*)
{
    if (auto* d = doc_of(ctx, this_val))
    {
        d->Hide();
        return JS_UNDEFINED;
    }
    return JS_EXCEPTION;
}
JSValue doc_close(JSContext* ctx, JSValueConst this_val, int, JSValueConst*)
{
    if (auto* d = doc_of(ctx, this_val))
    {
        CloseDocumentElement(d);
        return JS_UNDEFINED;
    }
    return JS_EXCEPTION;
}
JSValue doc_get_title(JSContext* ctx, JSValueConst this_val)
{
    if (auto* d = doc_of(ctx, this_val))
        return JS_NewString(ctx, d->GetTitle().c_str());
    return JS_EXCEPTION;
}

// --- события
struct JsListener;
xr_vector<JsListener*> g_listeners; // для removeEventListener

JSValue event_flag(JSContext* ctx, JSValueConst this_val, int, JSValueConst*, int magic)
{
    JS_SetPropertyStr(ctx, this_val, magic ? "__stopImmediate" : "__stop", JS_TRUE);
    return JS_UNDEFINED;
}

JSValue variant_to_js(JSContext* ctx, const Rml::Variant& v)
{
    switch (v.GetType())
    {
    case Rml::Variant::BOOL: return JS_NewBool(ctx, v.Get<bool>());
    case Rml::Variant::INT:
    case Rml::Variant::INT64:
    case Rml::Variant::UINT:
    case Rml::Variant::UINT64:
    case Rml::Variant::BYTE: return JS_NewInt64(ctx, v.Get<int64_t>());
    case Rml::Variant::FLOAT:
    case Rml::Variant::DOUBLE: return JS_NewFloat64(ctx, v.Get<double>());
    case static_cast<Rml::Variant::Type>('-'): return JS_UNDEFINED; // Variant::NONE (макрос NONE платформы Linux)
    default: return JS_NewString(ctx, v.Get<Rml::String>().c_str());
    }
}

JSValue make_event(JSContext* ctx, Rml::Event& ev)
{
    JSValue o = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, o, "type", JS_NewString(ctx, ev.GetType().c_str()));
    JS_SetPropertyStr(ctx, o, "target", wrap(ctx, ev.GetTargetElement()));
    JS_SetPropertyStr(ctx, o, "currentTarget", wrap(ctx, ev.GetCurrentElement()));
    JSValue params = JS_NewObject(ctx);
    for (const auto& [k, v] : ev.GetParameters())
        JS_SetPropertyStr(ctx, params, k.c_str(), variant_to_js(ctx, v));
    // частое - прямо в событии (как в браузере): value, key, button, координаты
    static constexpr const char* direct[] = {"value", "key_identifier", "button", "mouse_x", "mouse_y", "wheel_delta_y",
        "ctrl_key", "shift_key", "alt_key"};
    const Rml::Dictionary& ps = ev.GetParameters();
    for (const char* k : direct)
        if (auto it = ps.find(k); it != ps.end())
            JS_SetPropertyStr(ctx, o, k, variant_to_js(ctx, it->second));
    JS_SetPropertyStr(ctx, o, "params", params);
    JS_SetPropertyStr(ctx, o, "stopPropagation", JS_NewCFunctionMagic(ctx, event_flag, "stopPropagation", 0, JS_CFUNC_generic_magic, 0));
    JS_SetPropertyStr(ctx, o, "stopImmediatePropagation",
        JS_NewCFunctionMagic(ctx, event_flag, "stopImmediatePropagation", 0, JS_CFUNC_generic_magic, 1));
    return o;
}

void finish_event(JSContext* ctx, JSValueConst o, Rml::Event& ev)
{
    auto flag = [&](pcstr name) {
        JSValue v = JS_GetPropertyStr(ctx, o, name);
        const bool on = JS_ToBool(ctx, v);
        JS_FreeValue(ctx, v);
        return on;
    };
    if (flag("__stopImmediate"))
        ev.StopImmediatePropagation();
    else if (flag("__stop"))
        ev.StopPropagation();
}

struct JsListener final : Rml::EventListener
{
    JSValue fn;
    Rml::Element* element;
    Rml::String type;
    bool capture;
    JsListener(JSValueConst f, Rml::Element* e, Rml::String t, bool c) : fn(JS_DupValue(g_ctx, f)), element(e), type(std::move(t)), capture(c)
    {
        g_listeners.push_back(this);
    }
    void ProcessEvent(Rml::Event& ev) override
    {
        if (!g_ctx)
            return;
        OwnerScope owner(ev.GetCurrentElement() ? ev.GetCurrentElement()->GetOwnerDocument() : nullptr); // net1442
        JSValue o = make_event(g_ctx, ev);
        JSValue self = wrap(g_ctx, ev.GetCurrentElement());
        JSValue r = call(fn, self, 1, &o, ("event " + type).c_str());
        finish_event(g_ctx, o, ev);
        JS_FreeValue(g_ctx, r);
        JS_FreeValue(g_ctx, self);
        JS_FreeValue(g_ctx, o);
        run_jobs();
    }
    void OnDetach(Rml::Element*) override
    {
        g_listeners.erase(std::remove(g_listeners.begin(), g_listeners.end(), this), g_listeners.end());
        if (g_ctx)
            JS_FreeValue(g_ctx, fn);
        delete this;
    }
};

JSValue el_add_listener(JSContext* ctx, JSValueConst this_val, int argc, JSValueConst* argv)
{
    SELF(e);
    if (argc < 2 || !JS_IsFunction(ctx, argv[1]))
        return JS_ThrowTypeError(ctx, "addEventListener(type, fn[, capture])");
    const bool capture = argc > 2 && JS_ToBool(ctx, argv[2]);
    const xr_string type = to_string(ctx, argv[0]);
    e->AddEventListener(type.c_str(), new JsListener(argv[1], e, type.c_str(), capture), capture);
    return JS_UNDEFINED;
}
JSValue el_remove_listener(JSContext* ctx, JSValueConst this_val, int argc, JSValueConst* argv)
{
    SELF(e);
    if (argc < 2)
        return JS_UNDEFINED;
    const xr_string type = to_string(ctx, argv[0]);
    const bool capture = argc > 2 && JS_ToBool(ctx, argv[2]);
    for (JsListener* l : g_listeners)
        if (l->element == e && l->type == type.c_str() && l->capture == capture && JS_IsStrictEqual(ctx, l->fn, argv[1]))
        {
            e->RemoveEventListener(type.c_str(), l, capture); // OnDetach удалит
            break;
        }
    return JS_UNDEFINED;
}

// --- classList
enum ClassOp { CL_ADD, CL_REMOVE, CL_TOGGLE, CL_CONTAINS };
JSValue cl_op(JSContext* ctx, JSValueConst this_val, int argc, JSValueConst* argv, int magic)
{
    Rml::Element* e = unwrap(ctx, this_val, g_classlist_class);
    if (!e)
        return JS_EXCEPTION;
    const xr_string n = to_string(ctx, argv[0]);
    switch (magic)
    {
    case CL_ADD: e->SetClass(n.c_str(), true); return JS_UNDEFINED;
    case CL_REMOVE: e->SetClass(n.c_str(), false); return JS_UNDEFINED;
    case CL_TOGGLE:
    {
        const bool on = argc > 1 ? bool(JS_ToBool(ctx, argv[1])) : !e->IsClassSet(n.c_str());
        e->SetClass(n.c_str(), on);
        return JS_NewBool(ctx, on);
    }
    default: return JS_NewBool(ctx, e->IsClassSet(n.c_str()));
    }
}

const JSCFunctionListEntry element_proto[] = {
    JS_CGETSET_DEF("textContent", el_get_text, el_set_text),
    JS_CGETSET_DEF("innerRML", el_get_inner, el_set_inner),
    JS_CGETSET_DEF("innerHTML", el_get_inner, el_set_inner),
    JS_CGETSET_DEF("id", el_get_id, el_set_id),
    JS_CGETSET_DEF("tagName", el_get_tag, nullptr),
    JS_CGETSET_DEF("className", el_get_class_name, el_set_class_name),
    JS_CGETSET_DEF("value", el_get_value, el_set_value),
    JS_CGETSET_DEF("checked", el_get_checked, el_set_checked),
    JS_CGETSET_DEF("parentElement", el_get_parent, nullptr),
    JS_CGETSET_DEF("children", el_get_children, nullptr),
    JS_CGETSET_DEF("firstElementChild", el_get_first, nullptr),
    JS_CGETSET_DEF("lastElementChild", el_get_last, nullptr),
    JS_CGETSET_DEF("nextElementSibling", el_get_next, nullptr),
    JS_CGETSET_DEF("previousElementSibling", el_get_prev, nullptr),
    JS_CGETSET_DEF("ownerDocument", el_get_owner, nullptr),
    JS_CGETSET_DEF("classList", el_get_classlist, nullptr),
    JS_CGETSET_MAGIC_DEF("offsetWidth", el_get_metric, nullptr, M_OFFSET_W),
    JS_CGETSET_MAGIC_DEF("offsetHeight", el_get_metric, nullptr, M_OFFSET_H),
    JS_CGETSET_MAGIC_DEF("offsetLeft", el_get_metric, nullptr, M_OFFSET_L),
    JS_CGETSET_MAGIC_DEF("offsetTop", el_get_metric, nullptr, M_OFFSET_T),
    JS_CGETSET_MAGIC_DEF("clientWidth", el_get_metric, nullptr, M_CLIENT_W),
    JS_CGETSET_MAGIC_DEF("clientHeight", el_get_metric, nullptr, M_CLIENT_H),
    JS_CGETSET_MAGIC_DEF("scrollWidth", el_get_metric, nullptr, M_SCROLL_W),
    JS_CGETSET_MAGIC_DEF("scrollHeight", el_get_metric, nullptr, M_SCROLL_H),
    JS_CGETSET_MAGIC_DEF("scrollTop", el_get_metric, el_set_scroll, M_SCROLL_T),
    JS_CGETSET_MAGIC_DEF("scrollLeft", el_get_metric, el_set_scroll, M_SCROLL_L),
    JS_CGETSET_DEF("title", doc_get_title, nullptr),
    JS_CFUNC_DEF("getAttribute", 1, el_get_attribute),
    JS_CFUNC_DEF("setAttribute", 2, el_set_attribute),
    JS_CFUNC_DEF("removeAttribute", 1, el_remove_attribute),
    JS_CFUNC_DEF("hasAttribute", 1, el_has_attribute),
    JS_CFUNC_DEF("querySelector", 1, el_query_selector),
    JS_CFUNC_DEF("querySelectorAll", 1, el_query_selector_all),
    JS_CFUNC_DEF("getElementById", 1, el_get_by_id),
    JS_CFUNC_DEF("getElementsByTagName", 1, el_get_by_tag),
    JS_CFUNC_DEF("getElementsByClassName", 1, el_get_by_class),
    JS_CFUNC_DEF("createElement", 1, el_create_element),
    JS_CFUNC_DEF("appendChild", 1, el_append_child),
    JS_CFUNC_DEF("insertBefore", 2, el_insert_before),
    JS_CFUNC_DEF("removeChild", 1, el_remove_child),
    JS_CFUNC_DEF("remove", 0, el_remove),
    JS_CFUNC_DEF("focus", 0, el_focus),
    JS_CFUNC_DEF("blur", 0, el_blur),
    JS_CFUNC_DEF("click", 0, el_click),
    JS_CFUNC_DEF("scrollIntoView", 0, el_scroll_into_view),
    JS_CFUNC_DEF("dispatchEvent", 1, el_dispatch),
    JS_CFUNC_DEF("addEventListener", 2, el_add_listener),
    JS_CFUNC_DEF("removeEventListener", 2, el_remove_listener),
    JS_CFUNC_DEF("getStyle", 1, el_get_style),
    JS_CFUNC_DEF("setStyle", 2, el_set_style),
    JS_CFUNC_DEF("show", 0, doc_show),
    JS_CFUNC_DEF("hide", 0, doc_hide),
    JS_CFUNC_DEF("close", 0, doc_close),
};
const JSCFunctionListEntry classlist_proto[] = {
    JS_CFUNC_MAGIC_DEF("add", 1, cl_op, CL_ADD),
    JS_CFUNC_MAGIC_DEF("remove", 1, cl_op, CL_REMOVE),
    JS_CFUNC_MAGIC_DEF("toggle", 1, cl_op, CL_TOGGLE),
    JS_CFUNC_MAGIC_DEF("contains", 1, cl_op, CL_CONTAINS),
};

// ------------------------------------------------------------------------------------------- модели данных
// Значение JS для RmlUi: держатель (объект/массив) + ключ или индекс - читается каждый раз заново, пишется туда же.
struct JsRef
{
    JSValue holder{JS_UNDEFINED};
    std::string key;
    int index{-1};
    JSValue value() const
    {
        return index >= 0 ? JS_GetPropertyUint32(g_ctx, holder, u32(index)) : JS_GetPropertyStr(g_ctx, holder, key.c_str());
    }
    void set(JSValue v) const // v - забирается
    {
        if (index >= 0)
            JS_SetPropertyUint32(g_ctx, holder, u32(index), v);
        else
            JS_SetPropertyStr(g_ctx, holder, key.c_str(), v);
    }
};
std::deque<JsRef> g_child_refs; // временные (на время вычисления выражений)

void clear_child_refs()
{
    if (g_ctx)
        for (JsRef& r : g_child_refs)
            JS_FreeValue(g_ctx, r.holder);
    g_child_refs.clear();
}

JSValue raw(JSValue v) // Proxy (из ui.model) -> его цель: RmlUi читает объект напрямую
{
    while (JS_IsProxy(v))
    {
        JSValue t = JS_GetProxyTarget(g_ctx, v);
        JS_FreeValue(g_ctx, v);
        v = t;
    }
    return v;
}

struct ScalarDef final : Rml::VariableDefinition
{
    ScalarDef() : VariableDefinition(Rml::DataVariableType::Scalar) {}
    bool Get(void* p, Rml::Variant& out) override
    {
        JSValue v = static_cast<JsRef*>(p)->value();
        if (JS_IsBool(v))
            out = bool(JS_ToBool(g_ctx, v));
        else if (JS_IsNumber(v))
        {
            double d = 0;
            JS_ToFloat64(g_ctx, &d, v);
            out = d;
        }
        else if (JS_IsUndefined(v) || JS_IsNull(v))
            out = Rml::String();
        else
            out = Rml::String(to_string(g_ctx, v).c_str());
        JS_FreeValue(g_ctx, v);
        return true;
    }
    bool Set(void* p, const Rml::Variant& in) override // data-value, присваивания в data-event
    {
        static_cast<JsRef*>(p)->set(variant_to_js(g_ctx, in));
        return true;
    }
};

struct Defs;
Defs* g_defs = nullptr;
Rml::DataVariable make_child(JSValueConst holder, std::string key, int index);

struct ArrayDef final : Rml::VariableDefinition
{
    ArrayDef() : VariableDefinition(Rml::DataVariableType::Array) {}
    int Size(void* p) override
    {
        JSValue v = static_cast<JsRef*>(p)->value();
        int64_t len = 0;
        JS_GetLength(g_ctx, v, &len);
        JS_FreeValue(g_ctx, v);
        return int(len);
    }
    Rml::DataVariable Child(void* p, const Rml::DataAddressEntry& a) override
    {
        if (a.index < 0)
            return a.name == "size" ? Rml::MakeLiteralIntVariable(Size(p)) : Rml::DataVariable{}; // {{items.size}}
        JSValue v = raw(static_cast<JsRef*>(p)->value());
        Rml::DataVariable c = make_child(v, {}, a.index);
        JS_FreeValue(g_ctx, v);
        return c;
    }
};

struct ObjectDef final : Rml::VariableDefinition
{
    ObjectDef() : VariableDefinition(Rml::DataVariableType::Struct) {}
    Rml::DataVariable Child(void* p, const Rml::DataAddressEntry& a) override
    {
        if (a.name.empty())
            return {};
        JSValue v = raw(static_cast<JsRef*>(p)->value());
        Rml::DataVariable c = make_child(v, a.name.c_str(), -1);
        JS_FreeValue(g_ctx, v);
        return c;
    }
};

struct Defs
{
    ScalarDef scalar;
    ArrayDef array;
    ObjectDef object;
    Rml::VariableDefinition* of(JSValueConst v)
    {
        if (JS_IsArray(v))
            return &array;
        if (JS_IsObject(v) && !JS_IsFunction(g_ctx, v))
            return &object;
        return &scalar;
    }
};

Rml::DataVariable make_child(JSValueConst holder, std::string key, int index)
{
    g_child_refs.push_back(JsRef{JS_DupValue(g_ctx, holder), std::move(key), index});
    JsRef* r = &g_child_refs.back();
    JSValue v = raw(r->value());
    Rml::VariableDefinition* def = g_defs->of(v);
    JS_FreeValue(g_ctx, v);
    return Rml::DataVariable(def, r);
}

struct Model
{
    Rml::String name;
    Rml::DataModelHandle handle;
    JSValue object{JS_UNDEFINED};
    std::vector<std::unique_ptr<JsRef>> roots;
    std::vector<JSValue> callbacks;
};
std::vector<std::unique_ptr<Model>> g_models;

void free_models(bool remove_from_rml)
{
    for (auto& m : g_models)
    {
        if (remove_from_rml && g_rml)
            g_rml->RemoveDataModel(m->name);
        if (g_ctx)
        {
            for (auto& r : m->roots)
                JS_FreeValue(g_ctx, r->holder);
            for (JSValue& f : m->callbacks)
                JS_FreeValue(g_ctx, f);
            JS_FreeValue(g_ctx, m->object);
        }
    }
    g_models.clear();
}

// __model(name, obj): модель RmlUi из объекта JS. Поля - переменные (тип - по начальному значению), функции -
// обработчики data-event-* (fn(event, ...аргументы)).
JSValue js_model(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv)
{
    if (argc < 2 || !JS_IsObject(argv[1]))
        return JS_ThrowTypeError(ctx, "ui.model(name, object)");
    if (!g_rml)
        return JS_ThrowInternalError(ctx, "ui.model: no UI context");
    const xr_string name = to_string(ctx, argv[0]);
    for (auto it = g_models.begin(); it != g_models.end(); ++it)
        if ((*it)->name == name.c_str()) // модель с тем же именем (документ открыт снова) - заменить
        {
            g_rml->RemoveDataModel((*it)->name);
            for (auto& r : (*it)->roots)
                JS_FreeValue(ctx, r->holder);
            for (JSValue& f : (*it)->callbacks)
                JS_FreeValue(ctx, f);
            JS_FreeValue(ctx, (*it)->object);
            g_models.erase(it);
            break;
        }
    Rml::DataModelConstructor c = g_rml->CreateDataModel(name.c_str());
    if (!c)
        return JS_ThrowInternalError(ctx, "ui.model: model '%s' was not created", name.c_str());
    auto m = std::make_unique<Model>();
    m->name = name.c_str();
    m->object = raw(JS_DupValue(ctx, argv[1]));
    JSPropertyEnum* props = nullptr;
    uint32_t n = 0;
    if (JS_GetOwnPropertyNames(ctx, &props, &n, m->object, JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) == 0)
    {
        for (uint32_t i = 0; i < n; ++i)
        {
            pcstr key = JS_AtomToCString(ctx, props[i].atom);
            if (!key)
                continue;
            JSValue v = raw(JS_GetProperty(ctx, m->object, props[i].atom));
            if (JS_IsFunction(ctx, v))
            {
                JSValue fn = JS_DupValue(ctx, v);
                m->callbacks.push_back(fn);
                c.BindEventCallback(key, [fn](Rml::DataModelHandle, Rml::Event& ev, const Rml::VariantList& args) {
                    if (!g_ctx)
                        return;
                    std::vector<JSValue> argv2;
                    argv2.push_back(make_event(g_ctx, ev));
                    for (const Rml::Variant& a : args)
                        argv2.push_back(variant_to_js(g_ctx, a));
                    JSValue r = call(fn, JS_UNDEFINED, int(argv2.size()), argv2.data(), "data-event");
                    finish_event(g_ctx, argv2[0], ev);
                    JS_FreeValue(g_ctx, r);
                    for (JSValue& a : argv2)
                        JS_FreeValue(g_ctx, a);
                    run_jobs();
                });
            }
            else
            {
                auto r = std::make_unique<JsRef>(JsRef{JS_DupValue(ctx, m->object), key, -1});
                c.BindCustomDataVariable(key, Rml::DataVariable(g_defs->of(v), r.get()));
                m->roots.push_back(std::move(r));
            }
            JS_FreeValue(ctx, v);
            JS_FreeCString(ctx, key);
        }
        JS_FreePropertyEnum(ctx, props, n);
    }
    m->handle = c.GetModelHandle();
    g_models.push_back(std::move(m));
    return JS_TRUE;
}

// __dirty(name[, key]): переменная модели изменилась (Proxy ui.model зовёт сам)
JSValue js_dirty(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv)
{
    const xr_string name = to_string(ctx, argv[0]);
    for (auto& m : g_models)
        if (m->name == name.c_str())
        {
            if (argc > 1 && !JS_IsUndefined(argv[1]))
                m->handle.DirtyVariable(to_string(ctx, argv[1]).c_str());
            else
                m->handle.DirtyAllVariables();
        }
    return JS_UNDEFINED;
}

// ------------------------------------------------------------------------------------------- данные игры (U4)
struct GameModel
{
    GameModelBuilder builder{};
    Rml::ElementDocument* owner{}; // net1442: документ, который подписался последним (nullptr - не из документа)
    bool watched{};
    u64 hash{};
    double next{}; // время следующего опроса
};
std::map<std::string, GameModel> g_game_models;
std::map<std::string, GameActionHandler> g_game_actions;
GameAccess g_game_access = nullptr; // net1443 (UI2c): права документа по описанию его экрана
constexpr double GAME_POLL_S = 0.1;

u64 fnv1a(const char* s)
{
    u64 h = 1469598103934665603ull;
    for (; *s; ++s)
        h = (h ^ u8(*s)) * 1099511628211ull;
    return h;
}

// __gameGet(name) -> JSON или null (и модель начинает опрашиваться)
JSValue js_game_get(JSContext* ctx, JSValueConst, int, JSValueConst* argv)
{
    const xr_string model_name = to_string(ctx, argv[0]);
    if (g_game_access && !g_game_access(g_owner_doc, model_name.c_str(), false)) // net1443
        return JS_ThrowTypeError(ctx, "ui.game.model: this screen has no right to read model '%s'", model_name.c_str());
    auto it = g_game_models.find(model_name.c_str());
    if (it == g_game_models.end() || !it->second.builder)
        return JS_NULL;
    const char* json = it->second.builder();
    if (!json)
        return JS_NULL;
    it->second.watched = true;
    it->second.owner = g_owner_doc; // net1442
    it->second.hash = fnv1a(json);
    it->second.next = now_s() + GAME_POLL_S;
    return JS_NewString(ctx, json);
}

// __gameAct("ns.action", argsJson) -> bool
JSValue js_game_act(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv)
{
    const xr_string full = to_string(ctx, argv[0]);
    const xr_string args = argc > 1 ? to_string(ctx, argv[1]) : xr_string("{}");
    const size_t dot = full.find('.');
    if (dot == xr_string::npos)
        return JS_ThrowTypeError(ctx, "ui.game.act: 'ns.action' expected, got '%s'", full.c_str());
    const std::string ns(full.c_str(), dot);
    if (g_game_access && !g_game_access(g_owner_doc, ns.c_str(), true)) // net1443
        return JS_ThrowTypeError(ctx, "ui.game.act: this screen has no right to send '%s' actions", ns.c_str());
    auto it = g_game_actions.find(ns);
    if (it == g_game_actions.end() || !it->second)
        return JS_ThrowTypeError(ctx, "ui.game.act: no actions '%s'", ns.c_str());
    const bool ok = it->second(full.c_str() + dot + 1, args.c_str());
    for (auto& [n, m] : g_game_models) // ответ мира - в ближайший опрос
        m.next = 0;
    return JS_NewBool(ctx, ok);
}

void game_poll()
{
    const double now = now_s();
    for (auto& [name, m] : g_game_models)
    {
        if (!m.watched || !m.builder || now < m.next)
            continue;
        m.next = now + GAME_POLL_S;
        const char* json = nullptr;
        {
            frame_census::Scope z("rml", "poll_build"); // net1364: сборка снимка модели игры (JSON)
            json = m.builder();
        }
        if (!json)
            continue;
        const u64 h = fnv1a(json);
        if (h == m.hash)
            continue;
        m.hash = h;
        frame_census::Scope zapply("rml", "poll_apply"); // net1364: __gameUpdate (JS и обновление модели), n/с = сколько раз снимок менялся
        JSValue global = JS_GetGlobalObject(g_ctx);
        JSValue fn = JS_GetPropertyStr(g_ctx, global, "__gameUpdate");
        JSValue args[2] = {JS_NewString(g_ctx, name.c_str()), JS_NewString(g_ctx, json)};
        OwnerScope owner(m.owner); // net1442: таймеры из обработчика модели - того же документа
        JSValue r = call(fn, JS_UNDEFINED, 2, args, "ui.game update");
        JS_FreeValue(g_ctx, r);
        JS_FreeValue(g_ctx, args[0]);
        JS_FreeValue(g_ctx, args[1]);
        JS_FreeValue(g_ctx, fn);
        JS_FreeValue(g_ctx, global);
    }
}

void game_unwatch_all()
{
    for (auto& [n, m] : g_game_models)
    {
        m.watched = false;
        m.owner = nullptr;
    }
}

// ------------------------------------------------------------------------------------------- консоль, тексты (U5.2)
CvarGet g_cvar_get = nullptr;
CvarInfo g_cvar_info = nullptr;
CvarList g_cvar_list = nullptr; // net994
Translator g_translator = nullptr;

JSValue js_cvar_get(JSContext* ctx, JSValueConst, int, JSValueConst* argv)
{
    const char* v = g_cvar_get ? g_cvar_get(to_string(ctx, argv[0]).c_str()) : nullptr;
    return v ? JS_NewString(ctx, v) : JS_NULL;
}
JSValue js_cvar_info(JSContext* ctx, JSValueConst, int, JSValueConst* argv)
{
    const char* v = g_cvar_info ? g_cvar_info(to_string(ctx, argv[0]).c_str()) : nullptr;
    return v ? JS_NewString(ctx, v) : JS_NULL;
}
JSValue js_cvar_list(JSContext* ctx, JSValueConst, int, JSValueConst* argv) // net994
{
    const char* v = g_cvar_list ? g_cvar_list(to_string(ctx, argv[0]).c_str()) : nullptr;
    return v ? JS_NewString(ctx, v) : JS_NULL;
}
JSValue js_text(JSContext* ctx, JSValueConst, int, JSValueConst* argv)
{
    const xr_string id = to_string(ctx, argv[0]);
    const char* v = g_translator ? g_translator(id.c_str()) : nullptr;
    return JS_NewString(ctx, v ? v : id.c_str());
}

// ------------------------------------------------------------------------------------------- таймеры
struct Timer
{
    u32 id;
    double due, interval; // interval < 0 - один раз
    JSValue fn;
    bool frame; // requestAnimationFrame
    Rml::ElementDocument* owner; // net1442: документ, чей код завёл таймер (nullptr - ничей)
};
std::vector<Timer> g_timers;
u32 g_timer_id = 0;

JSValue add_timer(JSContext* ctx, int argc, JSValueConst* argv, bool repeat, bool frame)
{
    if (argc < 1 || !JS_IsFunction(ctx, argv[0]))
        return JS_ThrowTypeError(ctx, "callback expected");
    double ms = 0;
    if (!frame && argc > 1)
        JS_ToFloat64(ctx, &ms, argv[1]);
    ms = std::max(ms, 0.0);
    const u32 id = ++g_timer_id;
    g_timers.push_back({id, now_s() + ms / 1000.0, repeat ? std::max(ms, 1.0) / 1000.0 : -1.0, JS_DupValue(ctx, argv[0]), frame, g_owner_doc});
    return JS_NewUint32(ctx, id);
}
JSValue js_set_timeout(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) { return add_timer(ctx, argc, argv, false, false); }
JSValue js_set_interval(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) { return add_timer(ctx, argc, argv, true, false); }
JSValue js_raf(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) { return add_timer(ctx, argc, argv, false, true); }
JSValue js_clear_timer(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv)
{
    uint32_t id = 0;
    if (argc > 0)
        JS_ToUint32(ctx, &id, argv[0]);
    for (auto it = g_timers.begin(); it != g_timers.end(); ++it)
        if (it->id == id)
        {
            JS_FreeValue(ctx, it->fn);
            g_timers.erase(it);
            break;
        }
    return JS_UNDEFINED;
}

void free_timers()
{
    if (g_ctx)
        for (Timer& t : g_timers)
            JS_FreeValue(g_ctx, t.fn);
    g_timers.clear();
}

// ------------------------------------------------------------------------------------------- глобальные
JSValue js_log(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv, int magic)
{
    xr_string line;
    for (int i = 0; i < argc; ++i)
    {
        if (i)
            line += ' ';
        line += to_string(ctx, argv[i]);
    }
    static constexpr const char* prefix[] = {"* [js]", "~ [js]", "! [js]"};
    Msg("%s %s", prefix[magic], line.c_str());
    return JS_UNDEFINED;
}
JSValue js_now(JSContext* ctx, JSValueConst, int, JSValueConst*) { return JS_NewFloat64(ctx, now_s() * 1000.0); }
JSValue js_doc(JSContext* ctx, JSValueConst, int, JSValueConst*) { return wrap(ctx, g_loading_doc); }
JSValue js_ui_toggle(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv, int magic)
{
    if (argc < 1)
        return JS_UNDEFINED;
    const xr_string path = to_string(ctx, argv[0]);
    const bool open = IsDocumentOpen(path.c_str());
    switch (magic)
    {
    case 0: return JS_NewBool(ctx, ToggleDocument(path.c_str())); // toggle
    case 1: return JS_NewBool(ctx, open || ToggleDocument(path.c_str())); // open (уже открыт - оставить)
    default: // close
        if (open)
            ToggleDocument(path.c_str());
        return JS_UNDEFINED;
    }
}
JSValue js_ui_console(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv)
{
    if (argc > 0)
        ExecuteCommand(to_string(ctx, argv[0]).c_str());
    return JS_UNDEFINED;
}

// Обёртки на JS: style (Proxy), ui.model с Proxy, который сам помечает переменные грязными.
constexpr char kBootstrap[] = R"JS(
(function () {
  const kebab = (k) => String(k).replace(/[A-Z]/g, (c) => '-' + c.toLowerCase());
  const proto = Object.getPrototypeOf(__doc_probe);
  Object.defineProperty(proto, 'style', {
    get() {
      const el = this;
      return new Proxy({}, {
        get(_, k) { return k === 'setProperty' ? (n, v) => el.setStyle(n, v)
                         : k === 'removeProperty' ? (n) => el.setStyle(n, null)
                         : k === 'getPropertyValue' ? (n) => el.getStyle(n)
                         : el.getStyle(kebab(k)); },
        set(_, k, v) { el.setStyle(kebab(k), v === '' ? null : String(v)); return true; },
      });
    },
  });
  const proxies = new WeakMap();
  function deep(name, target, root) {
    if (target === null || typeof target !== 'object') return target;
    const key = root;
    let byName = proxies.get(target);
    if (byName && byName[name + '\u0000' + key]) return byName[name + '\u0000' + key];
    const p = new Proxy(target, {
      get(t, k) { const v = t[k]; return (typeof v === 'object' && v !== null) ? deep(name, v, key ?? k) : v; },
      set(t, k, v) { t[k] = v; __dirty(name, key ?? k); return true; },
      deleteProperty(t, k) { delete t[k]; __dirty(name, key ?? k); return true; },
    });
    if (!byName) { byName = {}; proxies.set(target, byName); }
    byName[name + '\u0000' + key] = p;
    return p;
  }
  ui.model = function (name, data) {
    __model(name, data);
    return deep(name, data, undefined);
  };
  ui.dirty = function (name, key) { __dirty(name, key); };
  // net971 (U5.2): консоль и тексты
  ui.cvar = {
    get(name) { return __cvarGet(name); },
    info(name) { const j = __cvarInfo(name); return j === null ? null : JSON.parse(j); },
    // net994: имена переменных по префиксам (массив или строка через запятую)
    list(prefixes) { const j = __cvarList(Array.isArray(prefixes) ? prefixes.join(',') : String(prefixes || '')); return j === null ? [] : JSON.parse(j); },
    set(name, value) { ui.console(name + ' ' + value); },
  };
  ui.text = function (id) { return __text(id); };
  // net969 (U4): данные игры
  const gameModels = {};
  const gameHooks = {};
  ui.game = {
    // extras - свои поля и функции документа в той же модели (выбор, обработчики data-event); игра их не трогает
    // onUpdate(model) - после каждого обновления из игры (пересчитать производные поля)
    model(name, extras, onUpdate) {
      // net981: каждый вызов - новая модель (ui.model заменяет одноимённую): документ, открытый снова, получает свои
      // поля и функции; прежде возвращалась старая модель - с функциями прошлого, уже закрытого документа
      // («element is dead») и его состоянием
      if (onUpdate) gameHooks[name] = onUpdate; else delete gameHooks[name];
      const json = __gameGet(name);
      if (json === null) { console.error('ui.game.model: no game model "' + name + '"'); return null; }
      const m = (gameModels[name] = ui.model(name, Object.assign(JSON.parse(json), extras || {})));
      if (onUpdate) onUpdate(m);
      return m;
    },
    act(action, args) { return __gameAct(action, JSON.stringify(args === undefined ? {} : args)); },
  };
  globalThis.__gameUpdate = function (name, json) {
    const m = gameModels[name];
    if (!m) return;
    const data = JSON.parse(json);
    for (const k in data) m[k] = data[k];
    if (gameHooks[name]) gameHooks[name](m);
  };
  // net1442: документ, подписанный на модель, закрыт - его обработчик и его поля модели больше не нужны
  globalThis.__gameForget = function (name) { delete gameModels[name]; delete gameHooks[name]; };
})();
)JS";

void add_func(JSValueConst obj, pcstr name, JSCFunction* fn, int len)
{
    JS_SetPropertyStr(g_ctx, obj, name, JS_NewCFunction(g_ctx, fn, name, len));
}
void add_magic(JSValueConst obj, pcstr name, JSCFunctionMagic* fn, int len, int magic)
{
    JS_SetPropertyStr(g_ctx, obj, name, JS_NewCFunctionMagic(g_ctx, fn, name, len, JS_CFUNC_generic_magic, magic));
}

bool make_context()
{
    g_ctx = JS_NewContext(g_rt);
    if (!g_ctx)
        return false;
    JSValue el_proto = JS_NewObject(g_ctx);
    JS_SetPropertyFunctionList(g_ctx, el_proto, element_proto, int(std::size(element_proto)));
    JS_SetClassProto(g_ctx, g_element_class, el_proto);
    JSValue cl_proto = JS_NewObject(g_ctx);
    JS_SetPropertyFunctionList(g_ctx, cl_proto, classlist_proto, int(std::size(classlist_proto)));
    JS_SetClassProto(g_ctx, g_classlist_class, cl_proto);

    JSValue global = JS_GetGlobalObject(g_ctx);
    JS_SetPropertyStr(g_ctx, global, "window", JS_DupValue(g_ctx, global));
    JSValue console = JS_NewObject(g_ctx);
    add_magic(console, "log", js_log, 1, 0);
    add_magic(console, "info", js_log, 1, 0);
    add_magic(console, "debug", js_log, 1, 0);
    add_magic(console, "warn", js_log, 1, 1);
    add_magic(console, "error", js_log, 1, 2);
    JS_SetPropertyStr(g_ctx, global, "console", console);
    JSValue perf = JS_NewObject(g_ctx);
    add_func(perf, "now", js_now, 0);
    JS_SetPropertyStr(g_ctx, global, "performance", perf);
    add_func(global, "setTimeout", js_set_timeout, 2);
    add_func(global, "setInterval", js_set_interval, 2);
    add_func(global, "clearTimeout", js_clear_timer, 1);
    add_func(global, "clearInterval", js_clear_timer, 1);
    add_func(global, "requestAnimationFrame", js_raf, 1);
    add_func(global, "cancelAnimationFrame", js_clear_timer, 1);
    add_func(global, "__doc", js_doc, 0);
    add_func(global, "__model", js_model, 2);
    add_func(global, "__dirty", js_dirty, 2);
    add_func(global, "__gameGet", js_game_get, 1); // net969
    add_func(global, "__gameAct", js_game_act, 2);
    add_func(global, "__cvarGet", js_cvar_get, 1); // net971
    add_func(global, "__cvarInfo", js_cvar_info, 1);
    add_func(global, "__cvarList", js_cvar_list, 1); // net994
    add_func(global, "__text", js_text, 1);
    JSValue ui = JS_NewObject(g_ctx);
    add_magic(ui, "toggle", js_ui_toggle, 1, 0);
    add_magic(ui, "open", js_ui_toggle, 1, 1);
    add_magic(ui, "close", js_ui_toggle, 1, 2);
    add_func(ui, "console", js_ui_console, 1);
    JS_SetPropertyStr(g_ctx, ui, "version", JS_NewString(g_ctx, "U3"));
    JS_SetPropertyStr(g_ctx, global, "ui", ui);
    // прототип элемента для обёрток на JS - объект класса без элемента
    JSValue probe = JS_NewObjectClass(g_ctx, int(g_element_class));
    JS_SetPropertyStr(g_ctx, global, "__doc_probe", probe);
    JSValue r = JS_Eval(g_ctx, kBootstrap, sizeof(kBootstrap) - 1, "<ui bootstrap>", JS_EVAL_TYPE_GLOBAL);
    const bool ok = !JS_IsException(r);
    if (!ok)
        print_exception(g_ctx, "bootstrap");
    JS_FreeValue(g_ctx, r);
    JSAtom probe_atom = JS_NewAtom(g_ctx, "__doc_probe");
    JS_DeleteProperty(g_ctx, global, probe_atom, 0);
    JS_FreeAtom(g_ctx, probe_atom);
    JS_FreeValue(g_ctx, global);
    return ok;
}

// ------------------------------------------------------------------------------------------- модули
xr_string read_ui_file(pcstr path, bool& ok)
{
    ok = false;
    Rml::FileInterface* fi = Rml::GetFileInterface();
    if (!fi)
        return {};
    Rml::FileHandle h = fi->Open(path);
    if (!h)
        return {};
    const size_t len = fi->Length(h);
    xr_string out;
    out.resize(len);
    fi->Read(out.data(), len, h);
    fi->Close(h);
    ok = true;
    return out;
}

// "dir/a/../b.js" -> "dir/b.js"
xr_string normalize_path(const xr_string& path)
{
    xr_vector<xr_string> parts;
    size_t start = 0;
    for (size_t i = 0; i <= path.size(); ++i)
        if (i == path.size() || path[i] == '/' || path[i] == '\\')
        {
            const xr_string p = path.substr(start, i - start);
            start = i + 1;
            if (p.empty() || p == ".")
                continue;
            if (p == "..")
            {
                if (!parts.empty())
                    parts.pop_back();
                continue;
            }
            parts.push_back(p);
        }
    xr_string out;
    for (const xr_string& p : parts)
        out += (out.empty() ? "" : "/") + p;
    return out;
}

char* module_normalize(JSContext* ctx, const char* base, const char* name, void*)
{
    xr_string full;
    if (name[0] == '.')
    {
        xr_string b = base ? base : "";
        if (const size_t hash = b.find('#'); hash != xr_string::npos) // встроенный скрипт "doc.rml#3"
            b.erase(hash);
        const size_t slash = b.find_last_of("/\\");
        full = (slash == xr_string::npos ? xr_string() : b.substr(0, slash + 1)) + name;
    }
    else
        full = name; // от корня gamedata\ui ("lib/x.js", "/lib/x.js")
    full = normalize_path(full);
    if (full.find('.', full.find_last_of('/') == xr_string::npos ? 0 : full.find_last_of('/')) == xr_string::npos)
        full += ".js";
    return js_strdup(ctx, full.c_str());
}

JSModuleDef* module_loader(JSContext* ctx, const char* name, void*)
{
    bool ok = false;
    const xr_string src = read_ui_file(name, ok);
    if (!ok)
    {
        JS_ThrowReferenceError(ctx, "module '%s' not found in gamedata\\ui", name);
        return nullptr;
    }
    JSValue fn = JS_Eval(ctx, src.c_str(), src.size(), name, JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
    if (JS_IsException(fn))
        return nullptr;
    auto* m = static_cast<JSModuleDef*>(JS_VALUE_GET_PTR(fn));
    JS_FreeValue(ctx, fn);
    return m;
}

// Скрипт документа - модуль ES; первая строка - свой document (номера строк не сдвигаются).
void run_document_script(Rml::ElementDocument* doc, const xr_string& code, const Rml::String& source, int line)
{
    if (!g_ctx)
        return;
    std::string name = source.empty() ? "inline" : source.c_str();
    if (line > 0) // встроенный: свой номер, иначе модули с одним именем путаются
        name += "#" + std::to_string(++g_script_counter) + ":" + std::to_string(line);
    const std::string full = "const document = __doc(); " + std::string(code.c_str(), code.size());
    Rml::ElementDocument* prev = g_loading_doc;
    g_loading_doc = doc;
    OwnerScope owner(doc); // net1442
    if (!g_has_deadline)
        enter();
    g_deadline = Clock::now() + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(JS_CALL_LIMIT_S));
    g_has_deadline = true;
    JSValue r = JS_Eval(g_ctx, full.c_str(), full.size(), name.c_str(), JS_EVAL_TYPE_MODULE);
    g_has_deadline = false;
    if (JS_IsException(r))
        print_exception(g_ctx, name.c_str());
    else
    {
        run_jobs();
        if (JS_PromiseState(g_ctx, r) == JS_PROMISE_REJECTED)
        {
            JSValue e = JS_PromiseResult(g_ctx, r);
            JS_Throw(g_ctx, e);
            print_exception(g_ctx, name.c_str());
        }
    }
    JS_FreeValue(g_ctx, r);
    g_loading_doc = prev;
}

// net1442: документ закрывается - его таймеры снимаются, модели игры, на которые он подписан, перестают опрашиваться,
// обработчики этих моделей в JS забываются. Повторный вызов для того же документа ничего не делает.
void forget_document(Rml::ElementDocument* doc, bool closing_now)
{
    if (!doc)
        return;
    for (auto it = g_timers.begin(); it != g_timers.end();)
    {
        if (it->owner != doc)
        {
            ++it;
            continue;
        }
        if (g_ctx)
            JS_FreeValue(g_ctx, it->fn);
        it = g_timers.erase(it);
    }
    for (auto& [name, m] : g_game_models)
    {
        if (m.owner != doc)
            continue;
        m.owner = nullptr;
        m.watched = false;
        if (!g_ctx)
            continue;
        JSValue global = JS_GetGlobalObject(g_ctx);
        JSValue fn = JS_GetPropertyStr(g_ctx, global, "__gameForget");
        if (JS_IsFunction(g_ctx, fn))
        {
            JSValue arg = JS_NewString(g_ctx, name.c_str());
            JSValue r = call(fn, JS_UNDEFINED, 1, &arg, "ui.game forget");
            JS_FreeValue(g_ctx, r);
            JS_FreeValue(g_ctx, arg);
        }
        JS_FreeValue(g_ctx, fn);
        JS_FreeValue(g_ctx, global);
    }
    // Отметка «закрыт в этом кадре» - только при закрытии: при разрушении документа его память уже уходит, и новый
    // документ может получить тот же адрес раньше, чем отметка будет снята.
    if (closing_now && std::find(g_closed_docs.begin(), g_closed_docs.end(), doc) == g_closed_docs.end())
        g_closed_docs.push_back(doc);
}

class JsDocument final : public Rml::ElementDocument
{
public:
    using Rml::ElementDocument::ElementDocument;
    ~JsDocument() override { forget_document(this, false); } // net1442: закрыт не через xrUI (сам RmlUi, сброс контекста)

protected:
    void LoadInlineScript(const Rml::String& content, const Rml::String& source_path, int source_line) override
    {
        run_document_script(this, content.c_str(), source_path, std::max(source_line, 1));
    }
    void LoadExternalScript(const Rml::String& source_path) override
    {
        bool ok = false;
        const xr_string src = read_ui_file(source_path.c_str(), ok);
        if (!ok)
        {
            Msg("! [js] script '%s' not found", source_path.c_str());
            return;
        }
        run_document_script(this, src, source_path, 0);
    }
};
Rml::ElementInstancerGeneric<JsDocument> g_document_instancer;

// onclick="код": функция (event, document), this - элемент; видит глобальные имена (window.x = ... в модуле)
struct InlineListener final : Rml::EventListener
{
    JSValue fn{JS_UNDEFINED};
    explicit InlineListener(const Rml::String& code)
    {
        if (!g_ctx)
            return;
        const xr_string src = "(function (event, document) {\n" + xr_string(code.c_str()) + "\n})";
        if (!g_has_deadline)
            enter();
        fn = JS_Eval(g_ctx, src.c_str(), src.size(), "<inline handler>", JS_EVAL_TYPE_GLOBAL);
        if (JS_IsException(fn))
        {
            print_exception(g_ctx, code.c_str());
            fn = JS_UNDEFINED;
        }
    }
    void ProcessEvent(Rml::Event& ev) override
    {
        if (!g_ctx || JS_IsUndefined(fn))
            return;
        OwnerScope owner(ev.GetCurrentElement() ? ev.GetCurrentElement()->GetOwnerDocument() : nullptr); // net1442
        JSValue args[2] = {make_event(g_ctx, ev), wrap(g_ctx, ev.GetCurrentElement() ? ev.GetCurrentElement()->GetOwnerDocument() : nullptr)};
        JSValue self = wrap(g_ctx, ev.GetCurrentElement());
        JSValue r = call(fn, self, 2, args, "inline handler");
        finish_event(g_ctx, args[0], ev);
        JS_FreeValue(g_ctx, r);
        JS_FreeValue(g_ctx, self);
        JS_FreeValue(g_ctx, args[0]);
        JS_FreeValue(g_ctx, args[1]);
        run_jobs();
    }
    void OnDetach(Rml::Element*) override
    {
        if (g_ctx)
            JS_FreeValue(g_ctx, fn);
        delete this;
    }
};

Defs g_defs_storage;
} // namespace

bool init()
{
    if (g_rt)
        return true;
    g_rt = JS_NewRuntime();
    if (!g_rt)
        return false;
    JS_SetMemoryLimit(g_rt, JS_MEMORY_LIMIT);
    JS_SetMaxStackSize(g_rt, JS_STACK_LIMIT);
    JS_SetInterruptHandler(g_rt, interrupt, nullptr);
    JS_SetModuleLoaderFunc(g_rt, module_normalize, module_loader, nullptr);
    JS_NewClassID(g_rt, &g_element_class);
    JS_NewClassID(g_rt, &g_classlist_class);
    JSClassDef el_def{};
    el_def.class_name = "Element";
    el_def.finalizer = element_finalizer;
    JSClassDef cl_def{};
    cl_def.class_name = "DOMTokenList";
    cl_def.finalizer = classlist_finalizer;
    JS_NewClass(g_rt, g_element_class, &el_def);
    JS_NewClass(g_rt, g_classlist_class, &cl_def);
    g_defs = &g_defs_storage;
    enter();
    if (!make_context())
        return false;
    // проба: движок считает
    JSValue v = JS_Eval(g_ctx, "String(6 * 7)", 13, "<probe>", JS_EVAL_TYPE_GLOBAL);
    const bool ok = to_string(g_ctx, v) == "42";
    JS_FreeValue(g_ctx, v);
    return ok;
}

void shutdown()
{
    clear_child_refs();
    free_models(false); // контекст RmlUi уже удалён - его модели вместе с ним
    free_timers();
    g_listeners.clear();
    if (g_ctx)
        JS_FreeContext(g_ctx);
    g_ctx = nullptr;
    if (g_rt)
    {
        JS_RunGC(g_rt);
        JS_FreeRuntime(g_rt);
    }
    g_rt = nullptr;
    g_rml = nullptr;
}

void reset()
{
    game_unwatch_all(); // net969: модели игры - заново по ui.game.model
    g_closed_docs.clear(); // net1442
    clear_child_refs();
    free_models(true);
    free_timers();
    if (g_ctx)
        JS_FreeContext(g_ctx);
    g_ctx = nullptr;
    JS_RunGC(g_rt);
    enter();
    if (!make_context())
        Msg("! [js] context was not recreated");
}

void set_context(Rml::Context* context) { g_rml = context; }

void document_closed(Rml::ElementDocument* doc) { forget_document(doc, true); } // net1442

void frame()
{
    if (!g_ctx)
        return;
    enter();
    const double now = now_s();
    // снимок: колбэки могут добавлять и снимать таймеры
    std::vector<Timer> due;
    for (auto it = g_timers.begin(); it != g_timers.end();)
        if (it->frame || it->due <= now)
        {
            due.push_back(*it);
            if (it->interval > 0)
            {
                it->due = now + it->interval;
                it->fn = JS_DupValue(g_ctx, it->fn); // ссылка остаётся у таймера, снимку - своя
                ++it;
            }
            else
                it = g_timers.erase(it); // ссылка уходит в снимок
        }
        else
            ++it;
    for (Timer& t : due)
    {
        // net1442: документ закрыт раньше в этом же кадре (другим таймером) - его таймер из снимка не зовётся
        const bool closed = t.owner && std::find(g_closed_docs.begin(), g_closed_docs.end(), t.owner) != g_closed_docs.end();
        if (!closed)
        {
            OwnerScope owner(t.owner);
            JSValue arg = JS_NewFloat64(g_ctx, now * 1000.0);
            JSValue r = call(t.fn, JS_UNDEFINED, t.frame ? 1 : 0, &arg, t.frame ? "requestAnimationFrame" : "timer");
            JS_FreeValue(g_ctx, r);
        }
        JS_FreeValue(g_ctx, t.fn);
    }
    g_closed_docs.clear();
    game_poll(); // net969
    run_jobs();
}

void after_update() { clear_child_refs(); }

Rml::ElementInstancer* document_instancer() { return &g_document_instancer; }

Rml::EventListener* inline_listener(const Rml::String& code, Rml::Element*) { return new InlineListener(code); }

JSContext* context() { return g_ctx; }

void game_register_model(const char* name, GameModelBuilder builder)
{
    if (name)
        g_game_models[name].builder = builder;
}
void game_register_actions(const char* ns, GameActionHandler handler)
{
    if (ns)
        g_game_actions[ns] = handler;
}
void game_unregister(const char* name)
{
    if (!name)
        return;
    g_game_models.erase(name);
    g_game_actions.erase(name);
}
void set_cvar_handlers(CvarGet get, CvarInfo info)
{
    g_cvar_get = get;
    g_cvar_info = info;
}
void set_cvar_list(CvarList list) { g_cvar_list = list; } // net994
void set_translator(Translator translator) { g_translator = translator; }

void run_code(const Rml::String& code, Rml::Element* self)
{
    if (!g_ctx)
        return;
    OwnerScope owner(self ? self->GetOwnerDocument() : nullptr); // net1443: код data-escape - тоже код документа
    if (!g_has_deadline)
        enter();
    const std::string src = "(function (event, document) {\n" + std::string(code.c_str()) + "\n})";
    JSValue fn = JS_Eval(g_ctx, src.c_str(), src.size(), "<data-escape>", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(fn))
    {
        print_exception(g_ctx, code.c_str());
        return;
    }
    JSValue args[2] = {JS_NULL, wrap(g_ctx, self ? self->GetOwnerDocument() : nullptr)};
    JSValue me = wrap(g_ctx, self);
    JSValue r = call(fn, me, 2, args, "data-escape");
    JS_FreeValue(g_ctx, r);
    JS_FreeValue(g_ctx, me);
    JS_FreeValue(g_ctx, args[1]);
    JS_FreeValue(g_ctx, fn);
    run_jobs();
}

void set_game_access(GameAccess access) { g_game_access = access; } // net1443

void game_names(std::vector<std::string>& models, std::vector<std::string>& actions)
{
    for (const auto& [name, model] : g_game_models)
        if (model.builder)
            models.push_back(name);
    for (const auto& [name, handler] : g_game_actions)
        if (handler)
            actions.push_back(name);
}

void game_touch(const char* name)
{
    for (auto& [n, m] : g_game_models)
        if (!name || n == name)
            m.next = 0;
}

const char* version() { return JS_GetVersion(); }
} // namespace xray::ui::js
