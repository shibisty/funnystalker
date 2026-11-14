#pragma once

#include "xrScriptEngine.hpp"

#include <array>

namespace xray::script_export
{
class XRSCRIPTENGINE_API node;

using export_func = void(*)(lua_State* luaState);
using dependencies_getter = std::pair<const node* const*, size_t>(*)();

class XRSCRIPTENGINE_API node
{
    node(const node&) = delete;
    node(node&&) = delete;

    node& operator=(const node&) = delete;
    node& operator=(node&&) = delete;

public:
    node(export_func export_func, dependencies_getter deps_getter);
    ~node();

    static void export_all(lua_State* luaState);

private:
    static void sort();

    static node* first_node;

    node* m_next_node{};
    export_func m_export_func{};
    dependencies_getter m_deps_getter{};
};

namespace detail
{
template <typename... Args>
auto get_dependencies()
{
    static const std::array<const node*, sizeof...(Args)> dependencies
    {
        Args::script_export_node()...
    };
    return std::pair<const node* const*, size_t>
    {
        dependencies.data(),
        dependencies.size()
    };
}
} // namespace detail
} // namespace xray::::script_export

#define DECLARE_SCRIPT_REGISTER_FUNCTION(...)                          \
    static void script_register(lua_State* luaState);                  \
    template <typename... Args>                                        \
    friend auto xray::script_export::detail::get_dependencies();       \
    static const xray::script_export::node* script_export_node()       \
    {                                                                  \
        return &m_script_export_node;                                  \
    }                                                                  \
    inline static const xray::script_export::node m_script_export_node \
    {                                                                  \
        &script_register,                                              \
        xray::script_export::detail::get_dependencies<__VA_ARGS__>     \
    }

// net1257 (G1b.26): узел экспорта вне заголовка - для класса, который виден двум модулям (xrGameplay.dll и xrGame.dll)
// и экспортируется по членам: inline-узел определился бы в каждом модуле, и script_register регистрировался бы дважды.
// В заголовке - DECLARE_SCRIPT_REGISTER_FUNCTION_API(API, зависимости...), в .cpp модуля-владельца -
// IMPLEMENT_SCRIPT_REGISTER_NODE(класс, зависимости...). API - макрос экспорта модуля (например, XRGAMEPLAY_API).
#define DECLARE_SCRIPT_REGISTER_FUNCTION_API(API, ...)                  \
    API static void script_register(lua_State* luaState);              \
    template <typename... Args>                                        \
    friend auto xray::script_export::detail::get_dependencies();       \
    API static const xray::script_export::node* script_export_node();  \
    API static const xray::script_export::node m_script_export_node

#define IMPLEMENT_SCRIPT_REGISTER_NODE(Class, ...)                                       \
    const xray::script_export::node Class::m_script_export_node                          \
    {                                                                                    \
        &Class::script_register,                                                         \
        xray::script_export::detail::get_dependencies<__VA_ARGS__>                       \
    };                                                                                   \
    const xray::script_export::node* Class::script_export_node() { return &m_script_export_node; }

// net1257: то же без экспорта - узел определяет .cpp с script_register (IMPLEMENT_SCRIPT_REGISTER_NODE) в модуле, где
// живёт тело. Для классов, чей script_register - в xrGame (домен), а заголовок видит и xrGameplay (общий PCH):
// inline-узел определился бы и в xrGameplay.dll со ссылкой на тело, которого там нет
#define DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(...)                   \
    static void script_register(lua_State* luaState);                  \
    template <typename... Args>                                        \
    friend auto xray::script_export::detail::get_dependencies();       \
    static const xray::script_export::node* script_export_node();      \
    static const xray::script_export::node m_script_export_node
