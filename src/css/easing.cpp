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
}

auto Easing::parse(ref<str> input) -> Option<Easing> {
    return css::parse_easing(input, nullptr, {});
}

auto css::parse_easing(ref<str> input, Vec<DeferredNumber> *numbers, usize index) -> Option<Easing> {
    using Position = Easing::Position;
    input = trim(input);
    if (auto kind = lookup(input, timing_functions)) {
        if (*kind == TimingFunction::StepStart || *kind == TimingFunction::StepEnd)
            return Some(Easing { TimingFunction::Steps, *kind == TimingFunction::StepStart ? Position::Start : Position::End, { 1 } });
        return Some(Easing { *kind });
    }
    Tokenizer cursor(input);
    auto function = cursor.identifier();
    if (!function || !cursor.take('('))
        return None();
    const bool steps = same_keyword(function->as_str(), "steps"_str);
    if (!steps && !same_keyword(function->as_str(), "cubic-bezier"_str))
        return None();
    Easing result { steps ? TimingFunction::Steps : TimingFunction::CubicBezier };
    for (unsigned i = 0; i < (steps ? 1u : 4u); ++i) {
        if (i && !cursor.take(','))
            return None();
        auto token = trim(cursor.read_components(",)"_str));
        if (auto calc = calculation(token); calc && calc->is_number()) {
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
    return cursor.take(')') && cursor.end() ? Some(result) : None<Easing>();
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

auto Easing::serialize() const -> String {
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
