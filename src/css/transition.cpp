module veccss;
import :model;
import :css;
import :css.tokenizer;
import :css.property;
import :css.values;
import :css.declaration;
import rstd;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss {
using namespace css;

auto transition_name(TransitionProperty property) -> ref<str> {
    for (const auto &entry : transition_properties)
        if (entry.value == property)
            return entry.name;
    return ""_str;
}

auto TransitionStyle::matching(TransitionProperty key) const -> Option<Transition> {
    using Key = TransitionProperty;
    const auto *all = lists ? &**lists : nullptr;
    const auto count = all && all->properties ? (**all->properties).len() : usize(1);
    for (auto n = count; n != usize();) {
        const auto i = --n;
        const auto candidate = all && all->properties ? (**all->properties)[i].transition.property : property;
        if (candidate != Key::All && candidate != key &&
            !(candidate == Key::Margin && key >= Key::MarginTop && key <= Key::MarginLeft) &&
            !(candidate == Key::Inset && key >= Key::Top && key <= Key::Left) &&
            !(candidate == Key::Background && key == Key::BackgroundColor))
            continue;
        Transition result = *this;
        result.property = key;
        if (all && all->durations)
            result.duration_ms = (**all->durations)[i % (**all->durations).len()].transition.duration_ms;
        if (all && all->delays)
            result.delay_ms = (**all->delays)[i % (**all->delays).len()].transition.delay_ms;
        if (all && all->curves)
            result.timing = (**all->curves)[i % (**all->curves).len()];
        if (all && all->behaviors)
            result.discrete = (**all->behaviors)[i % (**all->behaviors).len()].transition.discrete;
        return Some(rstd::move(result));
    }
    return None();
}

auto TransitionStyle::enabled() const -> bool {
    return duration_ms + delay_ms > 0 || (lists && ((**lists).durations || (**lists).delays));
}

namespace css {
auto transition_member(Property property) -> TransitionList TransitionLists::* {
    if (property == P::TransitionDuration)
        return &TransitionLists::durations;
    if (property == P::TransitionDelay)
        return &TransitionLists::delays;
    if (property == P::TransitionBehavior)
        return &TransitionLists::behaviors;
    return &TransitionLists::properties;
}

namespace {
void append_item(String &text, Property property, const TransitionItem &item, bool specified) {
    if (property == P::TransitionProperty) {
        if (!item.name.is_empty())
            text.push_str(serialize_identifier(item.name.as_str()).as_str());
        else
            text.push_str(transition_name(item.transition.property));
    } else if (property == P::TransitionBehavior) {
        text.push_str(item.transition.discrete ? "allow-discrete"_str : "normal"_str);
    } else {
        const bool delay = property == P::TransitionDelay;
        if (specified && item.math) {
            const auto &raw = delay ? (**item.math).delay : (**item.math).duration;
            if (!raw.is_empty())
                return text.push_str(raw.as_str());
        }
        const auto ms = delay ? item.transition.delay_ms : item.transition.duration_ms;
        append_time(text, ms, specified && (delay ? item.delay_ms_unit : item.duration_ms_unit));
    }
}
} // namespace

auto transition_value(Property property, const TransitionList &list, bool specified) -> String {
    String text;
    for (const auto &item : **list) {
        if (!text.is_empty())
            text.push_str(", "_str);
        append_item(text, property, item, specified);
    }
    return text;
}

auto transition_shorthand(const Transition &value, const TransitionLists &lists, bool specified) -> String {
    const auto count = lists.curves ? (**lists.curves).len() : usize(1);
    for (const auto *list : { &lists.properties, &lists.durations, &lists.delays, &lists.behaviors })
        if ((*list ? (***list).len() : usize(1)) != count)
            return {};
    const TransitionItem defaults { value };
    String text;
    for (usize i {}; i < count; ++i) {
        if (i != usize())
            text.push_str(", "_str);
        const auto start = text.len();
        const auto get = [&](const TransitionList &list) -> const TransitionItem & {
            return list ? (**list)[i] : defaults;
        };
        const auto space = [&] {
            if (text.len() != start)
                text.push_ascii(' ');
        };
        const auto append = [&](Property key) {
            space();
            append_item(text, key, get(lists.*transition_member(key)), specified);
        };
        const auto &item = get(lists.properties);
        if (item.transition.property != TransitionProperty::All)
            append(P::TransitionProperty);
        const auto &offset = get(lists.delays);
        const auto &duration = get(lists.durations);
        const bool delay = offset.transition.delay_ms != 0 || (specified && offset.math && !(**offset.math).delay.is_empty());
        if (duration.transition.duration_ms != 0 || delay || (specified && duration.math && !(**duration.math).duration.is_empty()))
            append(P::TransitionDuration);
        const auto &curve = lists.curves ? (**lists.curves)[i] : value.timing;
        if (curve.kind != TimingFunction::Ease || lookup(item.name.as_str(), timing_functions)) {
            space();
            text.push_str(curve.serialize(specified).as_str());
        }
        if (delay)
            append(P::TransitionDelay);
        if (get(lists.behaviors).transition.discrete)
            append(P::TransitionBehavior);
        if (text.len() == start)
            text.push_str("all"_str);
    }
    return text;
}

namespace {
auto behavior_token(TransitionItem &item, ref<str> word) -> bool {
    item.transition.discrete = same_keyword(word, "allow-discrete"_str);
    return item.transition.discrete || same_keyword(word, "normal"_str);
}

auto property_token(TransitionItem &out, ref<str> word) -> bool {
    Tokenizer cursor { word };
    auto name = cursor.identifier();
    if (!name || !cursor.end())
        return false;
    const auto text = name->as_str();
    if (resolution(text) != Resolution::Specified || same_keyword(text, "default"_str) || same_keyword(text, "revert-layer"_str))
        return false;
    const auto property = lookup(text, transition_properties);
    out.transition.property = property ? *property : TransitionProperty::Unsupported;
    if (!property || same_keyword(text, "-webkit-transform"_str))
        out.name = rstd::move(name).unwrap();
    return true;
}

auto transition_time(TransitionItem &item, TimingNumbers &math, ref<str> input, bool delay, usize index, bool &ms) -> Option<Scalar> {
    if (auto time = milliseconds(input, &ms))
        return time;
    auto formula = calculation(input, CalculationUnit::Time);
    return math.read(item.math, delay ? P::TransitionDelay : P::TransitionDuration, index, input, formula);
}

auto transition_item(TransitionItem &item, ref<str> input, Vec<Easing> &curves, Vec<DeferredNumber> &numbers, TimingNumbers &math) -> bool {
    Tokenizer cursor { input };
    bool duration {}, delay {}, property {}, behavior {};
    Option<Easing> curve;
    while (cursor.skip_space(), !cursor.end()) {
        const auto word = cursor.read_components(""_str, true);
        if (word->is_empty())
            return false;
        bool ms {};
        if (auto time = transition_time(item, math, word, duration, curves.len(), ms)) {
            if (!duration && *time >= 0) {
                duration = true;
                item.transition.duration_ms = *time;
                item.duration_ms_unit = ms;
            } else if (duration && !delay) {
                delay = true;
                item.transition.delay_ms = *time;
                item.delay_ms_unit = ms;
            } else
                return false;
        } else if (!curve && (curve = parse_easing(word, &numbers, curves.len())))
            continue;
        else if (!behavior && behavior_token(item, word))
            behavior = true;
        else if (!property && property_token(item, word))
            property = true;
        else
            return false;
    }
    curves.push(curve.unwrap_or(Easing {}));
    return true;
}
} // namespace

void transition_declarations(Vec<Declaration> &output, Option<Property> property, ref<str> value, bool important) {
    Vec<TransitionItem> items;
    Vec<Easing> curves;
    Vec<DeferredNumber> numbers;
    TimingNumbers math;
    Tokenizer cursor { value };
    bool none {};
    do {
        const auto input = trim(cursor.read_components(","_str));
        if (input->is_empty())
            return;
        TransitionItem item;
        if (!property) {
            if (!transition_item(item, input, curves, numbers, math))
                return;
        } else if (*property == P::TransitionProperty) {
            if (!property_token(item, input))
                return;
        } else if (*property == P::TransitionBehavior) {
            if (!behavior_token(item, input))
                return;
        } else {
            const bool delay = *property == P::TransitionDelay;
            const auto time = transition_time(item, math, input, delay, items.len(), delay ? item.delay_ms_unit : item.duration_ms_unit);
            if (!time || (!delay && *time < 0))
                return;
            (delay ? item.transition.delay_ms : item.transition.duration_ms) = *time;
        }
        none |= item.transition.property == TransitionProperty::None;
        items.push(rstd::move(item));
    } while (cursor.take(','));
    if (!cursor.end() || (none && items.len() != usize(1)))
        return;
    auto list = Some(rstd::sync::Arc<Vec<TransitionItem>>::make(rstd::move(items)));
    for (auto key : { P::TransitionProperty, P::TransitionDuration, P::TransitionDelay, P::TransitionBehavior })
        if (!property || *property == key)
            output.push({ .property = key, .value = transition_value(key, list, true), .important = important, .resolved = Resolution::Specified, .numbers = math.take(key), .transitions = list.clone() });
    if (!property)
        declare_timing(output, P::TransitionTimingFunction, rstd::move(curves), important, rstd::move(numbers), value);
}
} // namespace css
} // namespace veccss
