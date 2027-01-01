#include "BuiltUi.hpp"

#include <screens.h> // written by Slint's compiler: its warnings are its own

#include "rmw/base/Log.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <type_traits>
#include <utility>
#include <vector>

// The tables of cmake/RmwScreens.cmake are written in these.
// NOLINTBEGIN(cppcoreguidelines-macro-usage)

namespace rmw::barapp
{
namespace
{

using slint::interpreter::Struct;
using slint::interpreter::Value;

template <typename T>
struct ListOf
{
    using Item = void;
};
template <typename T>
struct ListOf<std::shared_ptr<slint::Model<T>>>
{
    using Item = T;
};

template <typename T>
void takeStruct(const Struct& from, T& to); // one for each of theirs, below

// What a Value says, in the type the screen has for it; something else leaves it as it was.
template <typename T>
void take(const Value& value, T& to)
{
    if constexpr (std::is_same_v<T, slint::SharedString>)
    {
        to = value.to_string().value_or(to);
    }
    else if constexpr (std::is_same_v<T, bool>)
    {
        to = value.to_bool().value_or(to);
    }
    else if constexpr (std::is_integral_v<T>)
    {
        to = static_cast<T>(std::lround(value.to_number().value_or(static_cast<double>(to))));
    }
    else if constexpr (std::is_floating_point_v<T>)
    {
        to = static_cast<T>(value.to_number().value_or(static_cast<double>(to)));
    }
    else if constexpr (std::is_same_v<T, slint::Brush>)
    {
        to = value.to_brush().value_or(to);
    }
    else if constexpr (std::is_same_v<T, slint::Color>)
    {
        if (const auto brush = value.to_brush())
        {
            to = brush->color();
        }
    }
    else if constexpr (std::is_same_v<T, slint::Image>)
    {
        to = value.to_image().value_or(to);
    }
    else if constexpr (!std::is_void_v<typename ListOf<T>::Item>)
    {
        using Item = typename ListOf<T>::Item;
        std::vector<Item> items;
        if (const auto array = value.to_array())
        {
            items.reserve(array->size());
            for (const Value& one : *array)
            {
                Item item{};
                take(one, item);
                items.push_back(std::move(item));
            }
        }
        to = std::make_shared<slint::VectorModel<Item>>(std::move(items));
    }
    else if (const auto fields = value.to_struct())
    {
        takeStruct(*fields, to);
    }
}

template <typename T>
Value give(const T& from)
{
    if constexpr (std::is_same_v<T, bool> || std::is_same_v<T, slint::SharedString> ||
                  std::is_same_v<T, slint::Brush> || std::is_same_v<T, slint::Image>)
    {
        return Value(from);
    }
    else if constexpr (std::is_arithmetic_v<T>)
    {
        return Value(static_cast<double>(from));
    }
    else if constexpr (std::is_same_v<T, slint::Color>)
    {
        return Value(slint::Brush(from));
    }
    else
    {
        return {}; // a list or a struct: nobody asks for one back
    }
}

#define RMW_STRUCT(type)                                                                                     \
    template <>                                                                                              \
    void takeStruct<type>(const Struct& from, type& to)                                                      \
    {
#define RMW_FIELD(name, id)                                                                                  \
    if (const auto value = from.get_field(name))                                                             \
    {                                                                                                        \
        take(*value, to.id);                                                                                 \
    }
#define RMW_STRUCT_END }
#define RMW_SCREEN(type)
#define RMW_IN(name, id)
#define RMW_OUT(name, id)
#define RMW_CALLBACKS
#define RMW_CALLBACK(name, id)
#define RMW_FUNCTIONS
#define RMW_FUNCTION(name, id)
#define RMW_SCREEN_END
#include "ScreenTables.inc"
#undef RMW_STRUCT
#undef RMW_FIELD
#undef RMW_STRUCT_END
#undef RMW_SCREEN
#undef RMW_IN
#undef RMW_OUT
#undef RMW_CALLBACKS
#undef RMW_CALLBACK
#undef RMW_FUNCTIONS
#undef RMW_FUNCTION
#undef RMW_SCREEN_END

template <typename Made>
struct Property
{
    std::string_view name;
    void (*set)(const Made&, const Value&); // null: it is only read
    bool (*follow)(const Made&, const BuiltUi::Rows&);
    Value (*get)(const Made&);
};
template <typename Made>
struct Listener
{
    std::string_view name;
    void (*set)(const Made&, BuiltUi::Callback);
};
template <typename Made>
struct Function
{
    std::string_view name;
    void (*call)(const Made&);
};
template <typename Made>
struct Table; // one for each screen, below

// Its list, each row in the screen's type when it is asked for.
template <typename List, typename Made, typename Set>
bool followed(const Made& made, const BuiltUi::Rows& rows, Set set)
{
    using Item = typename ListOf<List>::Item;
    if constexpr (std::is_void_v<Item>)
    {
        return false;
    }
    else
    {
        set(made, std::make_shared<slint::MapModel<Value, Item>>(rows, [](const Value& value) {
                Item item{};
                take(value, item);
                return item;
            }));
        return true;
    }
}

#define RMW_STRUCT(type)
#define RMW_FIELD(name, id)
#define RMW_STRUCT_END
#define RMW_SCREEN(type)                                                                                     \
    template <>                                                                                              \
    struct Table<type>                                                                                       \
    {                                                                                                        \
        using Made = type;                                                                                   \
        static constexpr auto properties = std::to_array<Property<Made>>({
#define RMW_IN(name, id)                                                                                     \
    {name,                                                                                                   \
     [](const Made& made, const Value& value) {                                                              \
         auto now = made.get_##id();                                                                         \
         take(value, now);                                                                                   \
         made.set_##id(now);                                                                                 \
     },                                                                                                      \
     [](const Made& made, const BuiltUi::Rows& rows) {                                                       \
         return followed<std::remove_cvref_t<decltype(made.get_##id())>>(                                    \
             made, rows, [](const Made& to, const auto& list) { to.set_##id(list); });                       \
     },                                                                                                      \
     [](const Made& made) { return give(made.get_##id()); }},
#define RMW_OUT(name, id) {name, nullptr, nullptr, [](const Made& made) { return give(made.get_##id()); }},
#define RMW_CALLBACKS                                                                                        \
    });                                                                                                      \
    static constexpr auto listeners = std::to_array<Listener<Made>>({
#define RMW_CALLBACK(name, id)                                                                               \
    {name, [](const Made& made, BuiltUi::Callback callback) {                                                \
         made.on_##id([callback = std::move(callback)](const auto&... arguments) {                           \
             const std::array<Value, sizeof...(arguments)> values{give(arguments)...};                       \
             callback(values);                                                                               \
         });                                                                                                 \
     }},
#define RMW_FUNCTIONS                                                                                        \
    {                                                                                                        \
        "", nullptr                                                                                          \
    }                                                                                                        \
    });                                                                                                      \
    static constexpr auto functions = std::to_array<Function<Made>>({
#define RMW_FUNCTION(name, id) {name, [](const Made& made) { made.invoke_##id(); }},
#define RMW_SCREEN_END                                                                                       \
    {                                                                                                        \
        "", nullptr                                                                                          \
    }                                                                                                        \
    });                                                                                                      \
    }                                                                                                        \
    ;
#include "ScreenTables.inc"

template <typename Made>
class Built final : public BuiltUi
{
public:
    Built()
        : m_made(Made::create())
    {
    }
    bool set_property(std::string_view name, const Value& value) const override
    {
        const auto* const property = find(Table<Made>::properties, name);
        if (property == nullptr || property->set == nullptr)
        {
            return unknown(name);
        }
        property->set(*m_made, value);
        return true;
    }
    bool set_rows(std::string_view name, const Rows& rows) const override
    {
        const auto* const property = find(Table<Made>::properties, name);
        return (property != nullptr && property->follow != nullptr && property->follow(*m_made, rows)) ||
               unknown(name);
    }
    [[nodiscard]] std::optional<Value> get_property(std::string_view name) const override
    {
        const auto* const property = find(Table<Made>::properties, name);
        if (property == nullptr)
        {
            unknown(name);
            return std::nullopt;
        }
        return property->get(*m_made);
    }
    bool set_callback(std::string_view name, Callback callback) const override
    {
        const auto* const listener = find(Table<Made>::listeners, name);
        if (listener == nullptr)
        {
            return unknown(name);
        }
        listener->set(*m_made, std::move(callback));
        return true;
    }
    bool invoke(std::string_view name) const override
    {
        const auto* const function = find(Table<Made>::functions, name);
        if (function == nullptr)
        {
            return unknown(name);
        }
        function->call(*m_made);
        return true;
    }
    void show() override { m_made->show(); }
    void hide() override { m_made->hide(); }
    [[nodiscard]] slint::Window& window() const override { return m_made->window(); }

private:
    template <typename Entries>
    static auto find(const Entries& entries, std::string_view name) -> decltype(entries.data())
    {
        for (const auto& entry : entries)
        {
            if (!name.empty() && entry.name == name)
            {
                return &entry;
            }
        }
        return nullptr;
    }
    static bool unknown(std::string_view name)
    {
        log::error("a screen has no \"{}\"", name);
        return false;
    }

    slint::ComponentHandle<Made> m_made;
};

} // namespace

Ui makeUi(std::string_view name)
{
#define RMW_NAMED(file, type)                                                                                \
    if (name == (file))                                                                                      \
    {                                                                                                        \
        return std::make_shared<Built<type>>();                                                              \
    }
#include "ScreenNames.inc"
    log::error("there is no screen \"{}\"", name);
    return nullptr;
}

} // namespace rmw::barapp

// NOLINTEND(cppcoreguidelines-macro-usage)
