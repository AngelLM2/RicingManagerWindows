#include "BuiltUi.hpp"

#include "rmw/bar/Geometry.hpp"
#include "rmw/base/Log.hpp"

#include <screens.h> // written by Slint's compiler: its warnings are its own

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <map>
#include <set>
#include <string>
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

// A list of a bar's widget, followed: what changes in `rows` changes on it. False when it has no such list.
template <typename T>
bool followIn(std::string_view field, const BuiltUi::Rows& rows, T& to);

// The names of a struct's fields.
template <typename T>
std::set<std::string_view> fieldsOf();
#define RMW_STRUCT(type)                                                                                     \
    template <>                                                                                              \
    [[maybe_unused]] std::set<std::string_view> fieldsOf<type>()                                             \
    {                                                                                                        \
        return                                                                                               \
        {
#define RMW_FIELD(name, id) name,
#define RMW_STRUCT_END                                                                                       \
    }                                                                                                        \
    ;                                                                                                        \
    }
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
template <typename List, typename To, typename Set>
bool followed(To& to, const BuiltUi::Rows& rows, Set set)
{
    using Item = typename ListOf<List>::Item;
    if constexpr (std::is_void_v<Item>)
    {
        return false;
    }
    else
    {
        set(to, std::make_shared<slint::MapModel<Value, Item>>(rows, [](const Value& value) {
                Item item{};
                take(value, item);
                return item;
            }));
        return true;
    }
}

#define RMW_STRUCT(type)                                                                                     \
    template <>                                                                                              \
    bool followIn<type>(std::string_view field, const BuiltUi::Rows& rows, type& to)                         \
    {
#define RMW_FIELD(name, id)                                                                                  \
    if (field == (name))                                                                                     \
    {                                                                                                        \
        return followed<decltype(to.id)>(to, rows, [](auto& in, auto list) { in.id = list; });               \
    }
#define RMW_STRUCT_END                                                                                       \
    return false;                                                                                            \
    }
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
class Built : public BuiltUi
{
public:
    Built()
        : m_made(Made::create())
    {
    }
    [[nodiscard]] bool has(std::string_view name) const override
    {
        return find(Table<Made>::properties, name) != nullptr;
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
    void settle() override
    {
        if constexpr (requires { m_made->template global<RmwMotion>(); })
        {
            m_made->template global<RmwMotion>().set_settled(true);
        }
    }
    void show() override { m_made->show(); }
    void hide() override { m_made->hide(); }
    [[nodiscard]] slint::Window& window() const override { return m_made->window(); }

protected:
    static bool unknown(std::string_view name)
    {
        log::error("a screen has no \"{}\"", name);
        return false;
    }

    slint::ComponentHandle<Made> m_made;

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
};

// The bar: what is said of "w3-..." is said of its third widget, a row of one of its zones.
template <typename Made>
class BuiltBar final : public Built<Made>
{
public:
    using Value = BuiltUi::Value;
    using Callback = BuiltUi::Callback;

    BuiltBar(const domain::BarConfig& bar, std::span<const bar::Slot> slots)
    {
        constexpr std::array<const char*, 4> kEdges = {"top", "bottom", "left", "right"};
        const Made& made = *this->m_made;
        made.set_bar_thickness(static_cast<float>(bar.thickness));
        made.set_bar_edge(slint::SharedString(kEdges[static_cast<std::size_t>(bar.position)]));
        for (const bar::Slot& slot : slots)
        {
            const auto& zone = m_zones[slot.zone];
            m_slots.push_back({slot.prefix, slot.zone, zone->row_count(), 0.0F, 0.0F, {}});
            RmwSlot row{};
            row.kind = slint::SharedString(slot.kind->component);
            row.number = static_cast<int>(m_slots.size()) - 1;
            zone->push_back(row);
        }
        made.set_start(m_zones[0]);
        made.set_middle(m_zones[1]);
        made.set_end(m_zones[2]);
        made.on_told([this](int slot, const slint::SharedString& what) { tell(slot, what); });
        made.on_told_which(
            [this](int slot, const slint::SharedString& what, int which) { tell(slot, what, Value(which)); });
        made.on_told_on(
            [this](int slot, const slint::SharedString& what, bool on) { tell(slot, what, Value(on)); });
        made.on_told_which_on([this](int slot, const slint::SharedString& what, int which, bool on) {
            tell(slot, what, Value(which), Value(on));
        });
        made.on_told_which_far([this](int slot, const slint::SharedString& what, int which, int far) {
            tell(slot, what, Value(which), Value(far));
        });
        made.on_placed([this](int slot, float at, float length) {
            if (slot >= 0 && static_cast<std::size_t>(slot) < m_slots.size())
            {
                m_slots[static_cast<std::size_t>(slot)].at = at;
                m_slots[static_cast<std::size_t>(slot)].length = length;
            }
        });
    }

    bool set_property(std::string_view name, const Value& value) const override
    {
        const auto [slot, field] = slotOf(name);
        if (slot == nullptr)
        {
            return Built<Made>::set_property(name, value);
        }
        if (!hasField(field))
        {
            return BuiltBar::unknown(name);
        }
        Struct one;
        one.set_field(field, value);
        RmwSlot row = *m_zones[slot->zone]->row_data(slot->row);
        takeStruct(one, row);
        m_zones[slot->zone]->set_row_data(slot->row, row);
        return true;
    }
    bool set_rows(std::string_view name, const BuiltUi::Rows& rows) const override
    {
        const auto [slot, field] = slotOf(name);
        if (slot == nullptr)
        {
            return Built<Made>::set_rows(name, rows);
        }
        RmwSlot row = *m_zones[slot->zone]->row_data(slot->row);
        if (!followIn(field, rows, row))
        {
            return BuiltBar::unknown(name);
        }
        m_zones[slot->zone]->set_row_data(slot->row, row);
        return true;
    }
    [[nodiscard]] std::optional<Value> get_property(std::string_view name) const override
    {
        const auto [slot, field] = slotOf(name);
        if (slot == nullptr)
        {
            return Built<Made>::get_property(name);
        }
        if (field == "at" || field == "long")
        {
            return Value(static_cast<double>(field == "at" ? slot->at : slot->length));
        }
        BuiltBar::unknown(name);
        return std::nullopt;
    }
    bool set_callback(std::string_view name, Callback callback) const override
    {
        const auto [slot, field] = slotOf(name);
        if (slot == nullptr)
        {
            return Built<Made>::set_callback(name, std::move(callback));
        }
        slot->callbacks.insert_or_assign(std::string(field), std::move(callback));
        return true;
    }

private:
    struct Slot
    {
        std::string prefix;
        std::size_t zone = 0;
        std::size_t row = 0;
        float at = 0.0F;
        float length = 0.0F;
        std::map<std::string, Callback, std::less<>> callbacks;
    };

    [[nodiscard]] std::pair<Slot*, std::string_view> slotOf(std::string_view name) const
    {
        const auto dash = name.find('-');
        if (dash == std::string_view::npos || !name.starts_with('w'))
        {
            return {nullptr, {}};
        }
        const auto slot = std::ranges::find(m_slots, name.substr(0, dash), &Slot::prefix);
        return {slot == m_slots.end() ? nullptr : &*slot, name.substr(dash + 1)};
    }
    static bool hasField(std::string_view name)
    {
        static const std::set<std::string_view> names = fieldsOf<RmwSlot>();
        return names.contains(name);
    }
    template <typename... Values>
    void tell(int slot, std::string_view what, Values... values) const
    {
        if (slot < 0 || static_cast<std::size_t>(slot) >= m_slots.size())
        {
            return;
        }
        const auto& callbacks = m_slots[static_cast<std::size_t>(slot)].callbacks;
        const auto found = callbacks.find(what);
        if (found != callbacks.end())
        {
            const Callback callback = found->second; // it may change what is listened to
            const std::array<Value, sizeof...(Values)> all{std::move(values)...};
            callback(all);
        }
    }

    std::array<std::shared_ptr<slint::VectorModel<RmwSlot>>, 3> m_zones = {
        std::make_shared<slint::VectorModel<RmwSlot>>(), std::make_shared<slint::VectorModel<RmwSlot>>(),
        std::make_shared<slint::VectorModel<RmwSlot>>()};
    mutable std::vector<Slot> m_slots;
};

// A bar with a plugin's widget.
class Interpreted final : public BuiltUi
{
public:
    explicit Interpreted(slint::ComponentHandle<slint::interpreter::ComponentInstance> instance)
        : m_instance(std::move(instance))
    {
    }
    [[nodiscard]] bool has(std::string_view name) const override
    {
        return m_instance->get_property(name).has_value();
    }
    bool set_property(std::string_view name, const Value& value) const override
    {
        return m_instance->set_property(name, value);
    }
    bool set_rows(std::string_view name, const Rows& rows) const override
    {
        return m_instance->set_property(name, Value(rows));
    }
    [[nodiscard]] std::optional<Value> get_property(std::string_view name) const override
    {
        return m_instance->get_property(name);
    }
    bool set_callback(std::string_view name, Callback callback) const override
    {
        return m_instance->set_callback(name, std::move(callback));
    }
    bool invoke(std::string_view name) const override { return m_instance->invoke(name, {}).has_value(); }
    void settle() override { m_instance->set_global_property("RmwMotion", "settled", Value(true)); }
    void show() override { m_instance->show(); }
    void hide() override { m_instance->hide(); }
    [[nodiscard]] slint::Window& window() const override
    {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast): the one a compiled screen gives is not const
        return const_cast<slint::Window&>(m_instance->window());
    }

private:
    slint::ComponentHandle<slint::interpreter::ComponentInstance> m_instance;
};

} // namespace

Ui makeBarUi(const domain::BarConfig& bar, std::span<const bar::Slot> slots)
{
    return bar::isHorizontal(bar.position) ? Ui(std::make_shared<BuiltBar<RmwBar>>(bar, slots))
                                           : Ui(std::make_shared<BuiltBar<RmwBarColumn>>(bar, slots));
}

Ui interpretedUi(slint::ComponentHandle<slint::interpreter::ComponentInstance> instance)
{
    return std::make_shared<Interpreted>(std::move(instance));
}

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
