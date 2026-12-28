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

namespace veccss::css {
namespace {
using Direction = AnimationTiming::Direction;
using Fill = AnimationTiming::Fill;
using Composite = AnimationTiming::Composite;
constexpr Keyword<Composite> composites[] {
    { "replace"_str, Composite::Replace }, { "add"_str, Composite::Add }, { "accumulate"_str, Composite::Accumulate }
};
constexpr Keyword<Direction> playback_directions[] {
    { "normal"_str, Direction::Normal }, { "reverse"_str, Direction::Reverse }, { "alternate"_str, Direction::Alternate }, { "alternate-reverse"_str, Direction::AlternateReverse }
};
constexpr Keyword<Fill> fills[] {
    { "none"_str, Fill::None }, { "forwards"_str, Fill::Forwards }, { "backwards"_str, Fill::Backwards }, { "both"_str, Fill::Both }
};
constexpr Keyword<bool> states[] { { "running"_str, false }, { "paused"_str, true } };

auto reserved_name(ref<str> text) -> bool {
    return text->is_empty() || resolution(text) != Resolution::Specified || same_keyword(text, "none"_str) ||
           same_keyword(text, "default"_str) || same_keyword(text, "revert-layer"_str);
}

void serialize_item(String &text, Property property, const AnimationSettings &value, bool specified, bool preserve_auto = false) {
    const auto &timing = value.timing;
    if (specified && value.math) {
        const auto &math = **value.math;
        const auto *raw = property == P::AnimationIterationCount ? &math.iterations
                          : property == P::AnimationDelay        ? &math.delay
                          : property == P::AnimationDuration     ? &math.duration
                                                                 : nullptr;
        if (raw && !raw->is_empty())
            return text.push_str(raw->as_str());
    }
    switch (property) {
    case P::AnimationName:
        if (!value.name)
            text.push_str("none"_str);
        else if (value.quoted && reserved_name(value.name->as_str()))
            serialize_quoted(text, value.name->as_str());
        else
            text.push_str(serialize_identifier(value.name->as_str()).as_str());
        break;
    case P::AnimationDelay:
    case P::AnimationDuration: {
        const bool delay = property == P::AnimationDelay;
        const auto ms = delay ? timing.delay_ms : timing.duration_ms;
        if ((specified || preserve_auto) && !delay && value.duration_auto)
            text.push_str("auto"_str);
        else
            append_time(text, ms, specified && (delay ? value.delay_ms_unit : value.duration_ms_unit));
        break;
    }
    case P::AnimationIterationCount:
        if (timing.iterations)
            text.push_str(rstd::format("{}", *timing.iterations).as_str());
        else
            text.push_str("infinite"_str);
        break;
    case P::AnimationDirection:
        text.push_str(timing.direction_name());
        break;
    case P::AnimationFillMode:
        text.push_str(timing.fill_name());
        break;
    case P::AnimationPlayState:
        text.push_str(states[timing.paused].name);
        break;
    case P::AnimationComposition:
        text.push_str(AnimationTiming::composite_name(timing.composite));
        break;
    case P::AnimationTimeline:
    case P::AnimationRangeStart:
    case P::AnimationRangeEnd:
        text.push_str(attachment_value(property, value).as_str());
        break;
    default:
        break;
    }
}

auto consume(AnimationSettings &value, Property property, ref<str> word, usize index, TimingNumbers &numbers, Option<Calculation> &formula) -> bool {
    auto &timing = value.timing;
    if (formula) {
        if (property != P::AnimationIterationCount && property != P::AnimationDelay && property != P::AnimationDuration)
            return false;
        const auto amount = numbers.read(value.math, property, index, word, formula);
        if (!amount)
            return false;
        if (property == P::AnimationIterationCount)
            timing.iterations = amount;
        else if (property == P::AnimationDelay)
            timing.delay_ms = *amount;
        else {
            value.duration_auto = false;
            timing.duration_ms = *amount;
        }
        return true;
    }
    switch (property) {
    case P::AnimationName:
        if (same_keyword(word, "none"_str))
            return true;
        value.name = keyframes_name(word, value.quoted);
        return value.name.is_some();
    case P::AnimationDuration:
        if (same_keyword(word, "auto"_str))
            return true;
        if (auto time = milliseconds(word, &value.duration_ms_unit); time && *time >= 0) {
            value.duration_auto = false;
            timing.duration_ms = *time;
            return true;
        }
        return false;
    case P::AnimationDelay:
        if (auto time = milliseconds(word, &value.delay_ms_unit)) {
            timing.delay_ms = *time;
            return true;
        }
        return false;
    case P::AnimationIterationCount:
        if (same_keyword(word, "infinite"_str)) {
            timing.iterations = None();
            return true;
        }
        if (auto count = nonnegative_number(word)) {
            timing.iterations = count;
            return true;
        }
        return false;
    case P::AnimationDirection:
        if (auto direction = lookup(word, slice<Keyword<Direction>>::from_array(playback_directions))) {
            timing.direction = *direction;
            return true;
        }
        return false;
    case P::AnimationFillMode:
        if (auto fill = lookup(word, slice<Keyword<Fill>>::from_array(fills))) {
            timing.fill = *fill;
            return true;
        }
        return false;
    case P::AnimationPlayState:
        if (auto paused = lookup(word, slice<Keyword<bool>>::from_array(states))) {
            timing.paused = *paused;
            return true;
        }
        return false;
    case P::AnimationComposition:
        if (auto composite = lookup(word, slice<Keyword<Composite>>::from_array(composites))) {
            timing.composite = *composite;
            return true;
        }
        return false;
    default:
        return false;
    }
}

auto shorthand_item(AnimationSettings &value, ref<str> input, Vec<Easing> &curves, Vec<DeferredNumber> &numbers, TimingNumbers &math) -> bool {
    Tokenizer cursor { input };
    bool duration {};
    Option<Easing> easing;
    unsigned seen {};
    while (cursor.skip_space(), !cursor.end()) {
        const auto word = cursor.read_components(""_str, true);
        if (word->is_empty())
            return false;
        if (!easing && (easing = parse_easing(word, &numbers, curves.len())))
            continue;
        auto formula = calculation(word, CalculationUnit::Time);
        bool matched {};
        for (auto property : { duration ? P::AnimationDelay : P::AnimationDuration, P::AnimationIterationCount, P::AnimationDirection, P::AnimationFillMode, P::AnimationPlayState, P::AnimationName }) {
            const auto bit = 1u << (unsigned(property) - unsigned(P::AnimationName));
            if (!(seen & bit) && consume(value, property, word, curves.len(), math, formula)) {
                duration |= property == P::AnimationDuration;
                seen |= bit;
                matched = true;
                break;
            }
        }
        if (!matched)
            return false;
    }
    curves.push(easing.unwrap_or(Easing {}));
    return true;
}
} // namespace

auto keyframes_name(ref<str> value, bool &quoted) -> Option<String> {
    Tokenizer cursor { trim(value) };
    quoted = cursor.peek() == '\'' || cursor.peek() == '"';
    auto name = quoted ? cursor.quoted() : cursor.identifier();
    if (!name || name->is_empty() || !cursor.end())
        return None();
    const auto text = name->as_str();
    if (!quoted && reserved_name(text))
        return None();
    return name;
}

auto animation_member(Property property) -> AnimationList AnimationStyle::* {
    constexpr AnimationList AnimationStyle::*members[] {
        &AnimationStyle::names,
        &AnimationStyle::durations,
        &AnimationStyle::delays,
        &AnimationStyle::iterations,
        &AnimationStyle::directions,
        &AnimationStyle::fills,
        &AnimationStyle::states,
        &AnimationStyle::timelines,
        &AnimationStyle::range_starts,
        &AnimationStyle::range_ends
    };
    if (property == P::AnimationComposition)
        return &AnimationStyle::compositions;
    return members[unsigned(property) - unsigned(P::AnimationName)];
}

auto animation_value(Property property, const AnimationList &list, bool specified, bool preserve_auto) -> String {
    String result;
    if (!list)
        serialize_item(result, property, {}, specified, preserve_auto);
    else
        for (const auto &item : **list) {
            if (!result.is_empty())
                result.push_str(", "_str);
            serialize_item(result, property, item, specified, preserve_auto);
        }
    return result;
}

auto animation_shorthand(const AnimationStyle &style, const EasingList &curves, bool specified) -> String {
    if (!style.default_timeline() || (style.range_starts && ((**style.range_starts).len() != usize(1) || (**style.range_starts)[usize()].attachment)) ||
        (style.range_ends && ((**style.range_ends).len() != usize(1) || (**style.range_ends)[usize()].attachment)))
        return {};
    const auto count = curves ? (**curves).len() : usize(1);
    for (auto p = unsigned(P::AnimationName); p <= unsigned(P::AnimationPlayState); ++p) {
        const auto &list = style.*animation_member(P(p));
        if ((list ? (**list).len() : usize(1)) != count)
            return {};
    }
    String text;
    const AnimationSettings defaults;
    for (usize i {}; i < count; ++i) {
        if (i != usize())
            text.push_str(", "_str);
        const auto start = text.len();
        const auto get = [&](const AnimationList &list) -> const AnimationSettings & {
            return list ? (**list)[i] : defaults;
        };
        const auto &key = get(style.names);
        const auto name = key.name ? key.name->as_str() : ""_str;
        const auto append = [&](Property property) {
            if (text.len() != start)
                text.push_ascii(' ');
            serialize_item(text, property, get(style.*animation_member(property)), specified);
        };
        const auto &duration = get(style.durations);
        const auto &delay = get(style.delays);
        const bool has_delay = delay.timing.delay_ms != 0 || (specified && delay.math && !(**delay.math).delay.is_empty());
        if ((specified ? !duration.duration_auto : duration.timing.duration_ms != 0) || has_delay || same_keyword(name, "auto"_str))
            append(P::AnimationDuration);
        const auto easing = curves ? (**curves)[i] : Easing {};
        if (easing.kind != TimingFunction::Ease || lookup(name, timing_functions)) {
            if (text.len() != start)
                text.push_ascii(' ');
            text.push_str(easing.serialize(specified).as_str());
        }
        if (has_delay)
            append(P::AnimationDelay);
        const auto &iterations = get(style.iterations);
        if (iterations.timing.iterations != defaults.timing.iterations || same_keyword(name, "infinite"_str) || (specified && iterations.math && !(**iterations.math).iterations.is_empty()))
            append(P::AnimationIterationCount);
        if (get(style.directions).timing.direction != AnimationTiming::Direction::Normal || lookup(name, slice<Keyword<AnimationTiming::Direction>>::from_array(playback_directions)))
            append(P::AnimationDirection);
        if (get(style.fills).timing.fill != Fill::None || (!reserved_name(name) && lookup(name, slice<Keyword<Fill>>::from_array(fills))))
            append(P::AnimationFillMode);
        if (get(style.states).timing.paused || lookup(name, slice<Keyword<bool>>::from_array(states)))
            append(P::AnimationPlayState);
        if (key.name || text.len() == start)
            append(P::AnimationName);
    }
    return text;
}

void animation_declarations(Vec<Declaration> &output, Option<Property> property, ref<str> value, bool important) {
    Vec<AnimationSettings> settings;
    Vec<Easing> curves;
    Vec<DeferredNumber> numbers;
    TimingNumbers math;
    Tokenizer cursor { value };
    do {
        const auto input = trim(cursor.read_components(","_str));
        AnimationSettings item;
        if (input->is_empty())
            return;
        if (property) {
            auto formula = calculation(input, CalculationUnit::Time);
            if (!consume(item, *property, input, settings.len(), math, formula))
                return;
        } else if (!shorthand_item(item, input, curves, numbers, math))
            return;
        settings.push(rstd::move(item));
    } while (cursor.take(','));
    if (!cursor.end())
        return;
    auto list = Some(rstd::sync::Arc<Vec<AnimationSettings>>::make(rstd::move(settings)));
    if (property) {
        output.push({ .property = *property, .value = animation_value(*property, list, true), .important = important, .resolved = Resolution::Specified, .numbers = math.take(*property), .animation = rstd::move(list) });
        return;
    }
    for (auto i = unsigned(P::AnimationName); i <= unsigned(P::AnimationPlayState); ++i) {
        output.push({ .property = P(i), .value = animation_value(P(i), list, true), .important = important, .resolved = Resolution::Specified, .numbers = math.take(P(i)), .animation = list.clone() });
    }
    for (auto reset : { P::AnimationTimeline, P::AnimationRangeStart, P::AnimationRangeEnd })
        output.push({ .property = reset, .value = attachment_value(reset, {}), .important = important, .resolved = Resolution::Specified });
    declare_timing(output, P::AnimationTimingFunction, rstd::move(curves), important, rstd::move(numbers), value);
}
} // namespace veccss::css

namespace veccss {
auto AnimationTiming::direction_name() const -> ref<str> { return css::playback_directions[unsigned(direction)].name; }
auto AnimationTiming::fill_name() const -> ref<str> { return css::fills[unsigned(fill)].name; }
auto AnimationTiming::composite_name(Composite value) -> ref<str> { return css::composites[unsigned(value)].name; }
auto AnimationStyle::default_timeline() const -> bool {
    return !timelines || ((**timelines).len() == usize(1) && (**timelines)[usize()].timing.timeline == AnimationTiming::Timeline::Auto);
}
} // namespace veccss
