module veccss;
import :model;
import :css;
import :css.tokenizer;
import :css.property;
import :css.values;
import rstd;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss {
using namespace css;
namespace {
constexpr Keyword<Easing::Position> step_positions[] {
    { "start"_str, Easing::Position::Start },
    { "end"_str, Easing::Position::End },
    { "jump-start"_str, Easing::Position::JumpStart },
    { "jump-end"_str, Easing::Position::End },
    { "jump-none"_str, Easing::Position::JumpNone },
    { "jump-both"_str, Easing::Position::JumpBoth },
};

struct StopValue {
    Scalar value {};
    bool percent {}, calculated {};

    void append(String &text) const {
        if (calculated)
            text.push_str("calc("_str);
        text.push_str(rstd::format("{}", value == 0 ? 0 : value).as_str());
        if (percent)
            text.push_ascii('%');
        if (calculated)
            text.push_ascii(')');
    }
};

auto stop_value(ref<str> token) -> Option<StopValue> {
    if (auto amount = numeric(token)) {
        const auto suffix = part(token, amount->length, token->len());
        if ((!suffix->is_empty() && suffix != "%"_str) || token->ends_with("."_str))
            return None();
        return Some(StopValue { amount->number, !suffix->is_empty() });
    }
    const auto calc = calculation(token, CalculationUnit::Percent);
    if (!calc || !calc->is_number() || !calc->expression.is_empty() || (calc->exponent != 0 && calc->exponent != 1))
        return None();
    return Some(StopValue { calc->number, calc->exponent == 1, true });
}

auto parse_linear(Tokenizer &cursor) -> Option<Easing> {
    Easing::Linear data;
    auto &points = data.points;
    auto &text = data.specified;
    text.push_str("linear("_str);
    usize previous {}, entries {};
    bool calculated_output {};
    auto append = [&](Scalar input, Scalar output) {
        const auto index = points.len();
        if (index != usize()) {
            const auto start = points[previous].input;
            input = rstd::cmp::max(start, input);
            for (auto i = previous + usize(1); i < index; ++i)
                points[i].input = start + (input - start) * (i - previous).to_primitive() / (index - previous).to_primitive();
        }
        points.push({ input, output });
        previous = index;
    };
    do {
        Tokenizer stop { cursor.read_components(",)"_str) };
        Option<StopValue> output;
        StopValue positions[2];
        unsigned count {};
        bool positions_first {};
        while (stop.skip_space(), !stop.end()) {
            const auto word = stop.read_components(""_str, true);
            auto value = stop_value(word);
            if (!value)
                return None();
            if (value->percent) {
                if (count >= 2 || (positions_first && output))
                    return None();
                positions_first = !output;
                positions[count++] = *value;
            } else if (!output)
                output = value;
            else
                return None();
        }
        if (!output)
            return None();
        calculated_output |= output->calculated;
        if (entries++ != usize())
            text.push_str(", "_str);
        output->append(text);
        if (!count) {
            if (points.is_empty() || cursor.peek() == ')')
                append(points.is_empty() ? 0 : 100, output->value);
            else
                points.push({ 0, output->value });
        }
        for (unsigned i = 0; i < count; ++i) {
            text.push_ascii(' ');
            positions[i].append(text);
            append(positions[i].value, output->value);
        }
    } while (cursor.take(','));
    if (entries < usize(2) || !cursor.take(')') || !cursor.end())
        return None();
    text.push_ascii(')');
    if (calculated_output)
        text.clear();
    Easing result { TimingFunction::PiecewiseLinear };
    result.linear = Some(rstd::sync::Arc<Easing::Linear>::make(rstd::move(data)));
    return Some(rstd::move(result));
}
}

Easing::Easing(const Easing &other)
    : kind(other.kind), position(other.position), calculations(other.calculations), linear(other.linear.clone()) {
    for (unsigned i = 0; i < 4; ++i)
        arguments[i] = other.arguments[i];
}

auto Easing::operator=(const Easing &other) -> Easing & {
    if (this != &other)
        *this = Easing(other);
    return *this;
}

auto Easing::operator==(const Easing &other) const -> bool {
    if (kind != other.kind || position != other.position || calculations != other.calculations || linear.is_some() != other.linear.is_some())
        return false;
    for (unsigned i = 0; i < 4; ++i)
        if (arguments[i] != other.arguments[i])
            return false;
    if (!linear || rstd::sync::Arc<Linear>::ptr_eq(*linear, *other.linear))
        return true;
    const auto &a = (**linear).points, &b = (**other.linear).points;
    if (a.len() != b.len())
        return false;
    for (usize i {}; i < a.len(); ++i)
        if (a[i] != b[i])
            return false;
    return true;
}

auto Easing::parse(ref<str> input) -> Option<Easing> {
    return css::parse_easing(input, nullptr, {});
}

auto css::parse_easing(ref<str> input, Vec<DeferredNumber> *numbers, usize index) -> Option<Easing> {
    using Position = Easing::Position;
    input = trim(input);
    if (auto kind = lookup(input, timing_functions)) {
        if (*kind == TimingFunction::StepStart || *kind == TimingFunction::StepEnd) {
            Easing result { TimingFunction::Steps };
            result.position = *kind == TimingFunction::StepStart ? Position::Start : Position::End;
            result.arguments[0] = 1;
            return Some(rstd::move(result));
        }
        return Some(Easing { *kind });
    }
    Tokenizer cursor(input);
    auto function = cursor.identifier();
    if (!function || !cursor.take('('))
        return None();
    if (same_keyword(function->as_str(), "linear"_str))
        return parse_linear(cursor);
    const bool steps = same_keyword(function->as_str(), "steps"_str);
    if (!steps && !same_keyword(function->as_str(), "cubic-bezier"_str))
        return None();
    Easing result { steps ? TimingFunction::Steps : TimingFunction::CubicBezier };
    for (unsigned i = 0; i < (steps ? 1u : 4u); ++i) {
        if (i && !cursor.take(','))
            return None();
        auto token = trim(cursor.read_components(",)"_str));
        if (auto calc = calculation(token); calc && calc->is_number()) {
            if (steps && calc->was_nan)
                return None();
            if (!calc->expression.is_empty()) {
                if (!numbers)
                    return None();
                numbers->push({ index * usize(4) + usize(i), rstd::move(calc->expression) });
            }
            result.calculations |= 1u << i;
            result.arguments[i] = calc->number;
        } else if (steps) {
            auto count = integer(token);
            if (!count || *count < 1)
                return None();
            result.arguments[0] = *count;
        } else {
            auto value = numeric(token);
            if (!value || value->length != token->len() || token->ends_with("."_str))
                return None();
            if (i % 2 == 0 && (value->number < 0 || value->number > 1))
                return None();
            result.arguments[i] = value->number;
        }
    }
    if (steps && cursor.take(',')) {
        const auto direction = trim(cursor.read_components(")"_str));
        auto position = lookup(direction, slice<Keyword<Position>>::from_array(step_positions));
        if (!position || (*position == Position::JumpNone && !result.calculations && result.arguments[0] == 1))
            return None();
        result.position = *position;
    }
    return cursor.take(')') && cursor.end() ? Some(rstd::move(result)) : None<Easing>();
}

auto Easing::computed() const -> Easing {
    auto result = *this;
    if (calculations) {
        if (kind == TimingFunction::Steps) {
            result.arguments[0] = computed_count(arguments[0], position == Position::JumpNone ? 2 : 1);
        } else {
            for (unsigned i : { 0u, 2u })
                result.arguments[i] = rstd::cmp::max(0., rstd::cmp::min(1., arguments[i]));
        }
        result.calculations = 0;
    }
    return result;
}

namespace {
auto sample_linear(slice<Easing::Point> points, Scalar input, bool before) -> Scalar {
    if (before && input == points[usize()].input)
        return points[usize()].output;
    usize low {}, high = points.len();
    while (low < high) {
        const auto mid = low + (high - low) / usize(2);
        if (input < points[mid].input)
            high = mid;
        else
            low = mid + usize(1);
    }
    if (low != usize() && points[low - usize(1)].input == input)
        return points[low - usize(1)].output;
    const auto index = low == usize() ? usize(1) : low == points.len() ? low - usize(1)
                                                                       : low;
    const auto &a = points[index - usize(1)], &b = points[index];
    if (a.input == b.input)
        return input < a.input ? a.output : b.output;
    return a.output + (b.output - a.output) * (input - a.input) / (b.input - a.input);
}

auto bezier(Scalar x, Scalar x1, Scalar y1, Scalar x2, Scalar y2) -> Scalar {
    if (x == 0 || x == 1)
        return x;
    // A vertical tangent stays at the endpoint. Only a coincident control point is skipped.
    if (x < 0) {
        if (x1 > 0)
            return x * y1 / x1;
        if (y1 != 0)
            return 0;
        return x2 > 0 ? x * y2 / x2 : y2 == 0 ? x
                                              : 0;
    }
    if (x > 1) {
        if (x2 < 1)
            return 1 + (x - 1) * (1 - y2) / (1 - x2);
        if (y2 != 1)
            return 1;
        return x1 < 1 ? 1 + (x - 1) * (1 - y1) / (1 - x1) : y1 == 1 ? x
                                                                    : 1;
    }
    auto cubic = [](Scalar t, Scalar a, Scalar b) {
        return 3 * t * (1 - t) * ((1 - t) * a + t * b) + t * t * t;
    };
    Scalar low = 0, high = 1;
    for (unsigned i = 0; i < 32; ++i) {
        const auto t = (low + high) / 2;
        const auto value = cubic(t, x1, x2);
        if (value == x)
            return cubic(t, y1, y2);
        if (value < x)
            low = t;
        else
            high = t;
    }
    return cubic((low + high) / 2, y1, y2);
}
}

auto Easing::sample(Scalar x, bool before) const -> Scalar {
    switch (kind) {
    case TimingFunction::Linear:
        return x;
    case TimingFunction::PiecewiseLinear:
        return sample_linear((**linear).points.as_slice(), x * 100, before);
    case TimingFunction::Ease:
        return bezier(x, .25, .1, .25, 1);
    case TimingFunction::EaseIn:
        return bezier(x, .42, 0, 1, 1);
    case TimingFunction::EaseOut:
        return bezier(x, 0, 0, .58, 1);
    case TimingFunction::EaseInOut:
        return bezier(x, .42, 0, .58, 1);
    case TimingFunction::CubicBezier:
        return bezier(x, arguments[0], arguments[1], arguments[2], arguments[3]);
    case TimingFunction::StepStart:
    case TimingFunction::StepEnd:
    case TimingFunction::Steps: {
        const auto steps = kind == TimingFunction::Steps ? arguments[0] : 1;
        const auto jumps = steps + (position == Position::JumpBoth ? 1 : position == Position::JumpNone ? -1
                                                                                                        : 0);
        const auto value = steps * x;
        auto current = f64(value).floor().to_primitive();
        if (before && current == value)
            --current;
        if (kind == TimingFunction::StepStart || position == Position::Start || position == Position::JumpStart || position == Position::JumpBoth)
            ++current;
        if (x >= 0 && current < 0)
            return 0;
        if (x <= 1 && current > jumps)
            return 1;
        return current / jumps;
    }
    }
}

auto Easing::serialize(bool specified) const -> String {
    if (linear) {
        if (specified && !(**linear).specified.is_empty())
            return (**linear).specified.clone();
        auto text = String::make("linear("_str);
        const auto &points = (**linear).points;
        for (usize i {}; i < points.len(); ++i) {
            if (i != usize())
                text.push_str(", "_str);
            const auto percent = f64(points[i].input * 1e6).round().to_primitive() / 1e6;
            text.push_str(rstd::format("{} {}%", points[i].output, percent).as_str());
        }
        text.push_ascii(')');
        return text;
    }
    for (const auto &entry : timing_functions)
        if (entry.value == kind)
            return String::make(entry.name);
    const bool steps = kind == TimingFunction::Steps;
    auto text = String::make(steps ? "steps("_str : "cubic-bezier("_str);
    for (unsigned i = 0; i < (steps ? 1u : 4u); ++i) {
        if (i)
            text.push_str(", "_str);
        if (calculations & (1u << i))
            text.push_str("calc("_str);
        text.push_str(rstd::format("{}", arguments[i]).as_str());
        if (calculations & (1u << i))
            text.push_ascii(')');
    }
    if (steps && position != Position::End)
        for (const auto &entry : step_positions)
            if (entry.value == position) {
                text.push_str(", "_str);
                text.push_str(entry.name);
                break;
            }
    text.push_ascii(')');
    return text;
}
}
