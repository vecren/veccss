module veccss;
import :ascii;
import :model;
import :css;
import :css.tokenizer;
import :css.property;
import :css.values;
import rstd;
import licolor;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss {
struct Length::Expression {
    enum class Operation { Sum,
                           Minimum,
                           Maximum };
    Operation operation;
    Vec<Length> operands;
    Option<css::DeferredNumber> factor;

    auto multiplier(Scalar em, Scalar root_em, const css::Computation &context) const -> Scalar {
        return factor ? factor->evaluate(em, root_em, context) : 1.;
    }

    static auto combine(Operation op, Scalar left, Scalar right) -> Scalar {
        if (op == Operation::Minimum)
            return rstd::cmp::min(left, right);
        if (op == Operation::Maximum)
            return rstd::cmp::max(left, right);
        return left + right;
    }
    static auto make(Operation op, Vec<Length> operands) -> Length {
        if (operands.len() == usize(1))
            return operands.pop().unwrap();
        return Length(SharedExpression::make(Expression { op, rstd::move(operands) }));
    }
    static auto product(Vec<Length> operands, Vec<css::NumberTerm> factor) -> Length {
        return Length(SharedExpression::make(Expression {
            Operation::Sum,
            rstd::move(operands),
            Some(css::DeferredNumber { {}, rstd::move(factor) }) }));
    }
    static auto compute(Operation op, slice<Length> operands, Scalar em_size, Scalar root_em, const css::Computation &context) -> Length;
};

Length::Length(SharedExpression expression)
    : value(1), unit(LengthUnit::Percent), calculated_(true), expression_(rstd::move(expression)) {}

void Length::copy_expression(const Length &other) {
    rstd::construct_at(&expression_, other.expression_.clone());
}

void Length::drop_expression() {
    expression_.~SharedExpression();
}

auto Length::same_expression(const Length &other) const -> bool {
    if (SharedExpression::ptr_eq(expression_, other.expression_))
        return true;
    const auto &a = *expression_, &b = *other.expression_;
    if (a.operation != b.operation || a.operands.len() != b.operands.len())
        return false;
    if (a.factor.is_some() != b.factor.is_some())
        return false;
    if (a.factor) {
        if (a.factor->terms.len() != b.factor->terms.len())
            return false;
        for (usize i {}; i < a.factor->terms.len(); ++i)
            if (a.factor->terms[i] != b.factor->terms[i])
                return false;
    }
    for (usize i {}; i < a.operands.len(); ++i)
        if (a.operands[i] != b.operands[i])
            return false;
    return true;
}

auto Length::evaluate(Scalar basis, Scalar font) const -> Scalar {
    const auto &terms = expression_->operands;
    Scalar result = terms[usize()].used(basis, font);
    for (usize i(1); i < terms.len(); ++i)
        result = Expression::combine(expression_->operation, result, terms[i].used(basis, font));
    return value * result * expression_->multiplier(font, 16, {});
}

auto Length::has_percentage() const -> bool {
    if (!calculated_)
        return unit == LengthUnit::Percent;
    for (const auto &term : expression_->operands)
        if (term.has_percentage())
            return true;
    return false;
}

auto Length::interpolate(const Length &other, Scalar progress) const -> Length {
    if (!progress || *this == other)
        return *this;
    if (progress == 1)
        return other;
    return combine(other, 1 - progress, progress);
}

auto Length::combine(const Length &other, Scalar left, Scalar right) const -> Length {
    if (!right && left == 1)
        return *this;
    if (!left && right == 1)
        return other;
    if (!calculated_ && !other.calculated_) {
        const auto offset = used(0, 0) * left + other.used(0, 0) * right;
        if (unit == LengthUnit::Px && other.unit == LengthUnit::Px)
            return { offset };
        return { (unit == LengthUnit::Percent ? value * left : 0.) +
                     (other.unit == LengthUnit::Percent ? other.value * right : 0.),
                 LengthUnit::Percent,
                 offset };
    }
    Vec<Length> terms;
    auto scale = [&](Length term, Scalar weight) {
        term.value *= weight;
        if (!term.calculated_)
            term.offset_ *= weight;
        terms.push(rstd::move(term));
    };
    scale(*this, left);
    scale(other, right);
    return Expression::make(Expression::Operation::Sum, rstd::move(terms));
}

auto Length::computed_value() const -> String {
    if (unit == LengthUnit::Px)
        return rstd::format("{}px", value);
    if (unit == LengthUnit::Auto)
        return String::make("auto"_str);
    if (unit == LengthUnit::MinContent)
        return String::make("min-content"_str);
    if (unit == LengthUnit::MaxContent)
        return String::make("max-content"_str);
    if (unit == LengthUnit::FitContent)
        return String::make("fit-content"_str);
    if (unit != LengthUnit::Percent || calculated_)
        return {};
    if (offset_ < 0)
        return rstd::format("calc({}% - {}px)", value, -offset_);
    if (offset_ > 0)
        return rstd::format("calc({}% + {}px)", value, offset_);
    return rstd::format("{}%", value);
}
} // namespace veccss

namespace veccss::css {
auto resolution(ref<str> value) -> Resolution {
    if (same_keyword(value, "inherit"_str))
        return Resolution::Inherit;
    if (same_keyword(value, "initial"_str))
        return Resolution::Initial;
    if (same_keyword(value, "unset"_str))
        return Resolution::Unset;
    if (same_keyword(value, "revert"_str))
        return Resolution::Revert;
    return Resolution::Specified;
}

auto valid_number(Scalar number) -> bool {
    return __builtin_isfinite(number) && __builtin_fabs(number) <= 16'777'216;
}
auto numeric(ref<str> value) -> Option<Decimal> {
    Tokenizer cursor { value };
    cursor.take('+') || cursor.take('-');
    const auto start = cursor.position();
    while (ascii::digit(cursor.peek()))
        cursor.advance();
    const bool integral = cursor.position() != start;
    if (cursor.take('.')) {
        const auto fraction = cursor.position();
        while (ascii::digit(cursor.peek()))
            cursor.advance();
        if (!integral && cursor.position() == fraction)
            return None();
    } else if (!integral) {
        return None();
    }
    const auto exponent = cursor.checkpoint();
    if (ascii::lower(cursor.peek()) == 'e') {
        cursor.advance();
        cursor.take('+') || cursor.take('-');
        const auto first = cursor.position();
        while (ascii::digit(cursor.peek()))
            cursor.advance();
        if (cursor.position() == first)
            cursor.rewind(exponent);
    }
    // from_str accepts a leading sign; disallow partial conversions here.
    auto scalar = rstd::from_str<f64>(cursor.view({}, cursor.position()));
    if (scalar.is_err())
        return None();
    const auto length = scalar.unwrap().to_primitive();
    if (!valid_number(length))
        return None();
    return Some(Decimal { length, cursor.position() });
}
static auto time_dimension(Scalar number, ref<str> unit, bool *ms_unit) -> Option<Scalar> {
    if (ms_unit)
        *ms_unit = same_keyword(unit, "ms"_str);
    if (same_keyword(unit, "ms"_str))
        return Some(Scalar(number));
    if (same_keyword(unit, "s"_str))
        return Some(number * 1000);
    return None();
}

auto milliseconds(ref<str> value, bool *ms_unit) -> Option<Scalar> {
    const auto number = numeric(value);
    if (!number)
        return None();
    return time_dimension(number->number, part(value, number->length, value->len()), ms_unit);
}

void append_time(String &text, Scalar ms, bool ms_unit) {
    const Scalar value = ms == 0 ? 0 : ms_unit ? ms
                                               : ms / 1000;
    text.push_str(rstd::format("{}", value).as_str());
    text.push_str(ms_unit ? "ms"_str : "s"_str);
}

auto dimension(Scalar number, ref<str> unit) -> Option<Length> {
    if (unit->is_empty())
        return number == 0 ? Some(Length {}) : None<Length>();
    if (same_keyword(unit, "%"_str))
        return Some(Length { number, LengthUnit::Percent });
    if (same_keyword(unit, "em"_str))
        return Some(Length { number, LengthUnit::Em });
    // Style resolution has no font metrics yet. CSS Values defines 0.5em as the x-height fallback.
    if (same_keyword(unit, "ex"_str))
        return Some(Length { number * 0.5, LengthUnit::Em });
    if (same_keyword(unit, "rem"_str))
        return Some(Length { number, LengthUnit::Rem });
    if (same_keyword(unit, "cqw"_str))
        return Some(Length { number, LengthUnit::Cqw });
    if (same_keyword(unit, "cqh"_str))
        return Some(Length { number, LengthUnit::Cqh });
    // Without retractable browser chrome all viewport variants share the layout viewport.
    if (same_keyword(unit, "vh"_str) || same_keyword(unit, "svh"_str) || same_keyword(unit, "lvh"_str) || same_keyword(unit, "dvh"_str))
        return Some(Length { number, LengthUnit::Vh });
    if (same_keyword(unit, "vw"_str) || same_keyword(unit, "svw"_str) || same_keyword(unit, "lvw"_str) || same_keyword(unit, "dvw"_str))
        return Some(Length { number, LengthUnit::Vw });
    if (auto ratio = lookup(unit, physical_units))
        return Some(Length { number * *ratio });
    return None();
}
auto length(ref<str> value, bool allow_auto) -> Option<Length> {
    if (allow_auto && same_keyword(value, "auto"_str))
        return Some(Length { 0, LengthUnit::Auto });
    const auto number = numeric(value);
    return number ? dimension(number->number, part(value, number->length, value->len())) : None<Length>();
}
auto computed_length(Length input, Scalar em_size, Scalar root_em, const css::Computation &context) -> Length {
    if (input.unit == LengthUnit::Vw)
        return { input.value * context.viewport.width / 100, LengthUnit::Px };
    if (input.unit == LengthUnit::Cqw)
        return { input.value * context.container.width / 100, LengthUnit::Px };
    if (input.unit == LengthUnit::Cqh)
        return { input.value * context.container.height / 100, LengthUnit::Px };
    if (input.unit == LengthUnit::Vh)
        return { input.value * context.viewport.height / 100, LengthUnit::Px };
    if (input.unit == LengthUnit::Em)
        return { input.value * em_size, LengthUnit::Px };
    if (input.unit == LengthUnit::Rem)
        return { input.value * root_em, LengthUnit::Px };
    return input;
}
auto computed_sum(slice<Length> terms, Scalar em_size, Scalar root_em, const css::Computation &context) -> Length {
    return Length::Expression::compute(Length::Expression::Operation::Sum, terms, em_size, root_em, context);
}
auto as_border_width(ref<str> value) -> Option<Length> {
    if (auto width = lookup(value, border_widths))
        return Some(Length { *width });
    if (auto width = length(value); width && width->value >= 0 && width->unit != LengthUnit::Percent)
        return width;
    return None();
}
auto nonnegative_number(ref<str> value) -> Option<Scalar> {
    if (auto amount = numeric(value); amount && amount->length == value->len() && amount->number >= 0)
        return Some(Scalar(amount->number));
    return None();
}
auto aspect_ratio(ref<str> value) -> Option<AspectRatio> {
    Tokenizer cursor { value };
    auto token = cursor.read_components("/"_str, true);
    bool automatic = same_keyword(token, "auto"_str);
    if (automatic) {
        if (cursor.end())
            return Some(AspectRatio {});
        cursor.skip_space();
        token = cursor.read_components("/"_str, true);
    }
    auto width = nonnegative_number(token);
    if (!width)
        return None();
    cursor.skip_space();
    Scalar height = 1;
    if (cursor.take('/')) {
        cursor.skip_space();
        auto denominator = nonnegative_number(cursor.read_components(""_str, true));
        if (!denominator)
            return None();
        height = *denominator;
        cursor.skip_space();
    }
    if (!cursor.end()) {
        if (automatic || !same_keyword(cursor.read_components(""_str), "auto"_str))
            return None();
        automatic = true;
    }
    if (*width == 0 || height == 0)
        return Some(AspectRatio {});
    const auto ratio = *width / height;
    if (!rstd::f64(ratio).is_finite())
        return None();
    return Some(AspectRatio { ratio, automatic });
}
auto object_position(ref<str> value, Property property) -> Option<ObjectPosition> {
    Tokenizer cursor { value };
    ref<str> words[] { ""_str, ""_str, ""_str, ""_str };
    unsigned count {};
    while (!cursor.end()) {
        cursor.skip_space();
        if (cursor.end())
            break;
        if (count == 4)
            return None();
        words[count++] = cursor.read_components(""_str, true);
    }
    if (count == 0 || (count == 3 && property != P::BackgroundPosition) || (count > 2 && property == P::TransformOrigin))
        return None();
    auto horizontal = [](ref<str> word) {
        return same_keyword(word, "left"_str) || same_keyword(word, "right"_str);
    };
    auto vertical = [](ref<str> word) {
        return same_keyword(word, "top"_str) || same_keyword(word, "bottom"_str);
    };
    const bool reversed = vertical(words[0]) || (count >= 2 && horizontal(words[1]));
    ObjectPosition position;
    unsigned component {};
    for (unsigned i {}; i < count; ++i) {
        if (component >= 2)
            return None();
        const bool x = (component++ == 0) != reversed;
        auto &axis = x ? position.x : position.y;
        const auto word = words[i];
        if (x ? horizontal(word) : vertical(word)) {
            axis.from_end = same_keyword(word, x ? "right"_str : "bottom"_str);
            axis.offset = property == P::TransformOrigin ? Length { 0, LengthUnit::Percent } : Length {};
            if (count >= 3 && i + 1 < count)
                if (const auto offset = length(words[i + 1])) {
                    axis.offset = *offset;
                    ++i;
                }
        } else if (!same_keyword(word, "center"_str)) {
            const auto offset = length(word);
            if (!offset || reversed || count >= 3)
                return None();
            axis.offset = *offset;
        }
    }
    return Some(rstd::move(position));
}
auto background_size(ref<str> value) -> Option<BackgroundSize> {
    BackgroundSize size;
    if (auto fit = lookup(value, object_fits); fit && (*fit == ObjectFit::Cover || *fit == ObjectFit::Contain)) {
        size.fit = *fit;
        return Some(rstd::move(size));
    }
    Tokenizer cursor { value };
    auto width = length(cursor.read_components(""_str, true), true);
    if (!width || width->value < 0)
        return None();
    size.width = *width;
    if (cursor.skip_space() && !cursor.end()) {
        auto height = length(cursor.read_components(""_str, true), true);
        if (!height || height->value < 0 || !cursor.end())
            return None();
        size.height = *height;
    }
    return Some(rstd::move(size));
}
auto url(Tokenizer &cursor) -> Option<String> {
    auto name = cursor.identifier();
    if (!name || !same_keyword(name->as_str(), "url"_str) || !cursor.take('('))
        return None();
    auto source = cursor.url_body();
    cursor.skip_space();
    if (!source || !cursor.take(')'))
        return None();
    return source;
}
void fixup_stops(ImageGradient &gradient) {
    auto &stops = gradient.stops;
    if (stops.is_empty())
        return;
    if (stops[usize()].offset < 0)
        stops[usize()].offset = 0;
    if (auto &last = stops[stops.len() - usize(1)]; last.offset < 0)
        last.offset = 1;
    usize previous {};
    for (usize i { 1 }; i < stops.len(); ++i) {
        if (stops[i].offset < 0)
            continue;
        const auto start = stops[previous].offset;
        stops[i].offset = rstd::cmp::max(stops[i].offset, start);
        const auto step = (stops[i].offset - start) / Scalar((i - previous).to_primitive());
        for (auto j = previous + usize(1); j < i; ++j)
            stops[j].offset = start + step * Scalar((j - previous).to_primitive());
        previous = i;
    }
    const auto end = stops[stops.len() - usize(1)].offset;
    if (end > 1) {
        gradient.extent = end;
        for (auto &stop : stops)
            stop.offset /= end;
    }
}

auto image_gradient(Tokenizer &cursor, bool radial) -> Option<ImageGradient> {
    ImageGradient gradient;
    auto component = trim(cursor.read_components(",)"_str));
    bool direction = true;
    if (radial) {
        Tokenizer shape { component };
        if (!same_keyword(shape.read_components(""_str, true), "circle"_str))
            return None();
        gradient.circle = Some(ObjectPosition {});
        if (shape.skip_space()) {
            if (!same_keyword(shape.read_components(""_str, true), "at"_str) || !shape.skip_space())
                return None();
            gradient.circle = object_position(shape.read_components(""_str));
            if (!gradient.circle)
                return None();
        }
        gradient.needs_size = true;
    } else if (auto angle = numeric(component); angle &&
                                                same_keyword(part(component, angle->length, component->len()), "deg"_str)) {
        const f64 radians(angle->number * 0.017453292519943295);
        gradient.direction = { radians.sin().to_primitive(), -radians.cos().to_primitive() };
    } else if (same_keyword(component, "to right"_str))
        gradient.direction = { 1, 0 };
    else if (same_keyword(component, "to left"_str))
        gradient.direction = { -1, 0 };
    else if (same_keyword(component, "to top"_str))
        gradient.direction = { 0, -1 };
    else if (!same_keyword(component, "to bottom"_str))
        direction = false;
    if (direction) {
        if (!cursor.take(','))
            return None();
        component = trim(cursor.read_components(",)"_str));
    }
    auto &stops = gradient.stops;
    for (;;) {
        if (stops.len() >= usize(256))
            return None();
        Tokenizer item { component };
        const auto text = item.read_components(""_str, true);
        const auto color = parse_color(text);
        if (!color)
            return None();
        Scalar offset = -1;
        bool pixels {};
        if (item.skip_space()) {
            auto position = length(trim(item.read_components(""_str)));
            if (!position || (position->unit != LengthUnit::Percent && position->unit != LengthUnit::Px) || position->value < 0)
                return None();
            pixels = position->unit == LengthUnit::Px;
            gradient.needs_size |= pixels;
            offset = pixels ? position->value : position->value / 100;
        }
        stops.push({ offset, *color, same_keyword(text, "currentcolor"_str), pixels });
        if (!cursor.take(','))
            break;
        component = trim(cursor.read_components(",)"_str));
    }
    if (stops.len() < usize(2) || !cursor.take(')') || !cursor.end())
        return None();
    if (!gradient.needs_size)
        fixup_stops(gradient);
    return Some(rstd::move(gradient));
}

auto copy_images(slice<BackgroundImage> source) -> Vec<BackgroundImage> {
    Vec<BackgroundImage> result;
    result.reserve(source.len());
    for (const auto &image : source)
        result.push(image.clone());
    return result;
}

auto background_image(ref<str> value) -> Option<BackgroundImage> {
    if (same_keyword(value, "none"_str))
        return Some(BackgroundImage {});
    Tokenizer cursor { value };
    const auto start = cursor.checkpoint();
    auto function = cursor.identifier();
    const bool radial = function && same_keyword(function->as_str(), "radial-gradient"_str);
    if (function && (radial || same_keyword(function->as_str(), "linear-gradient"_str)) && cursor.take('(')) {
        auto gradient = image_gradient(cursor, radial);
        if (!gradient)
            return None();
        return Some(BackgroundImage { String::make(value), Some(rstd::sync::Arc<ImageGradient>::make(gradient.unwrap())) });
    }
    cursor.rewind(start);
    auto source = url(cursor);
    if (!source || !cursor.end())
        return None();
    return Some(BackgroundImage { source.unwrap() });
}
auto sequential_weight(ref<str> value) -> Option<unsigned> {
    if (auto amount = numeric(value); amount && amount->length == value->len() && amount->number >= 1 &&
                                      amount->number <= 1000 && __builtin_floor(amount->number) == amount->number)
        return Some(static_cast<unsigned>(amount->number));
    return None();
}

auto angle_degrees(ref<str> angle, bool unitless_zero = false) -> Option<Scalar> {
    auto amount = numeric(angle);
    if (!amount)
        return None();
    const auto unit = part(angle, amount->length, angle->len());
    auto degrees = amount->number;
    if (same_keyword(unit, "rad"_str))
        degrees *= 57.29577951308232;
    else if (same_keyword(unit, "grad"_str))
        degrees *= 0.9;
    else if (same_keyword(unit, "turn"_str))
        degrees *= 360;
    else if (!same_keyword(unit, "deg"_str) && !(unitless_zero && !degrees && unit->is_empty()))
        return None();
    return Some(Scalar(degrees));
}

auto oblique_degrees(ref<str> value) -> Option<float> {
    Tokenizer cursor { value };
    auto keyword = cursor.identifier();
    if (!keyword || !same_keyword(keyword->as_str(), "oblique"_str) || !cursor.skip_space())
        return None();
    const auto degrees = angle_degrees(trim(cursor.read_components(""_str)));
    if (!degrees || !(*degrees >= -90 && *degrees <= 90))
        return None();
    return Some(float(*degrees));
}

auto family_name(ref<str> value) -> Option<String> {
    Tokenizer cursor { value };
    cursor.skip_space();
    if (cursor.peek() == '\'' || cursor.peek() == '"') {
        auto word = cursor.quoted();
        cursor.skip_space();
        if (word && !word->is_empty() && cursor.end())
            return word;
        return None();
    }
    String result;
    do {
        auto word = cursor.identifier();
        if (!word)
            return None();
        if (!result.is_empty())
            result.push_ascii(' ');
        result.push_str(word->as_str());
        if (!cursor.skip_space())
            break;
    } while (!cursor.end() && cursor.peek() != ',');
    if (cursor.end())
        return Some(rstd::move(result));
    return None();
}

auto family(ref<str> value) -> Option<FontFamilies> {
    Tokenizer list { value };
    FontFamilies names;
    do {
        auto parsed = family_name(trim(list.read_components(","_str)));
        if (!parsed)
            return None();
        if (names.first.is_empty())
            names.first = rstd::move(parsed).unwrap();
        else
            names.fallbacks.push(rstd::move(parsed).unwrap());
    } while (list.take(','));
    return Some(rstd::move(names));
}

auto decorations(ref<str> value) -> Option<Decorations> {
    if (same_keyword(value, "none"_str))
        return Some(Decorations {});
    Tokenizer cursor { value };
    Decorations result;
    bool any {};
    while (!cursor.end()) {
        cursor.skip_space();
        const auto word = cursor.read_components(""_str, true);
        if (same_keyword(word, "underline"_str))
            result.underline = true;
        else if (same_keyword(word, "line-through"_str))
            result.strike = true;
        else if (!same_keyword(word, "overline"_str) && !same_keyword(word, "blink"_str))
            return None();
        any = true;
    }
    return any ? Some(result) : None<Decorations>();
}

auto intrinsic_width(ref<str> value) -> Option<Length> {
    if (same_keyword(value, "min-content"_str))
        return Some(Length { 0, LengthUnit::MinContent });
    if (same_keyword(value, "max-content"_str))
        return Some(Length { 0, LengthUnit::MaxContent });
    if (same_keyword(value, "fit-content"_str))
        return Some(Length { 0, LengthUnit::FitContent });
    return {};
}

auto valid(Property property, ref<str> value) -> bool {
    if (value->is_empty())
        return false;
    if (resolution(value) != Resolution::Specified)
        return true;
    switch (property) {
    case P::Display:
        return lookup(value, displays).is_some();
    case P::Content:
        return same_keyword(value, "none"_str) || same_keyword(value, "normal"_str);
    case P::Clear:
        return lookup(value, clear_sides).is_some();
    case P::BorderCollapse:
        return lookup(value, border_collapse).is_some();
    case P::CaptionSide:
        return lookup(value, caption_side).is_some();
    case P::TableLayout:
        return lookup(value, table_layout).is_some();
    case P::BoxSizing:
        return lookup(value, box_sizing).is_some();
    case P::Visibility:
        return lookup(value, visibilities).is_some();
    case P::PointerEvents:
        return same_keyword(value, "auto"_str) || same_keyword(value, "none"_str);
    case P::Position:
        return lookup(value, positions).is_some();
    case P::Float:
        return lookup(value, float_sides).is_some();
    case P::Order:
        return integer(value).is_some();
    case P::ZIndex:
        return same_keyword(value, "auto"_str) || integer(value).is_some();
    case P::OverflowX:
    case P::OverflowY:
        return lookup(value, overflows).is_some();
    case P::LineClamp:
    case P::WebkitLineClamp:
        return same_keyword(value, "none"_str) || integer(value).unwrap_or(0) > 0;
    case P::WebkitBoxOrient:
        return same_keyword(value, "vertical"_str) || same_keyword(value, "horizontal"_str);
    case P::TextOverflow:
        return lookup(value, text_overflows).is_some();
    case P::TransitionProperty:
        return lookup(value, transition_properties).is_some();
    case P::TransitionTimingFunction:
    case P::TransitionBehavior:
    case P::AnimationName:
    case P::AnimationDuration:
    case P::AnimationDelay:
    case P::AnimationIterationCount:
    case P::AnimationDirection:
    case P::AnimationFillMode:
    case P::AnimationPlayState:
    case P::AnimationTimeline:
    case P::AnimationRangeStart:
    case P::AnimationRangeEnd:
    case P::AnimationComposition:
    case P::AnimationTimingFunction:
    case P::TransitionDuration:
    case P::TransitionDelay:
    case P::BoxShadow:
    case P::TextShadow:
    case P::BackdropFilter:
    case P::Filter:
    case P::FeatureSettings:
    case P::VariationSettings:
    case P::Translate:
    case P::Rotate:
    case P::Scale:
    case P::Transform:
    case P::TransformOrigin:
    case P::BorderSpacing:
    case P::OverflowClipMargin:
    case P::Opacity:
        return false;
    case P::Top:
    case P::Right:
    case P::Bottom:
    case P::Left:
        return length(value, true).is_some();
    case P::FlexDirection:
        return lookup(value, flex_directions).is_some();
    case P::FlexWrap:
        return lookup(value, flex_wrap).is_some();
    case P::FlexGrow:
    case P::FlexShrink:
        return nonnegative_number(value).is_some();
    case P::GridRow:
    case P::GridRowEnd:
    case P::GridColumn:
    case P::GridColumnEnd:
    case P::GridAutoFlow:
    case P::GridAutoRows:
    case P::GridTemplateRows:
    case P::GridTemplateColumns:
        return false;
    case P::AlignContent:
    case P::JustifyContent:
        return lookup(value, justify_contents).is_some();
    case P::AlignSelf:
    case P::JustifySelf:
        if (same_keyword(value, "auto"_str))
            return true;
        [[fallthrough]];
    case P::JustifyItems:
    case P::AlignItems:
        return lookup(value, align_items).is_some();
    case P::PathData:
        return same_keyword(value, "none"_str);
    case P::Fill:
    case P::Stroke:
        if (same_keyword(value, "none"_str))
            return true;
        [[fallthrough]];
    case P::Color:
    case P::TextFillColor:
    case P::Background:
    case P::BorderTopColor:
    case P::BorderRightColor:
    case P::BorderBottomColor:
    case P::BorderLeftColor: {
        auto parsed = licolor::css::parse_color(value);
        return parsed.is_ok() && !parsed->system;
    }
    case P::ScrollMarginTop:
    case P::ScrollMarginRight:
    case P::ScrollMarginBottom:
    case P::ScrollMarginLeft:
    case P::ScrollPaddingTop:
    case P::ScrollPaddingRight:
    case P::ScrollPaddingBottom:
    case P::ScrollPaddingLeft:
        return false;
    case P::MarginTop:
    case P::MarginRight:
    case P::MarginBottom:
    case P::MarginLeft:
        return length(value, true).is_some();
    case P::Indent:
        return length(value).is_some();
    case P::LetterSpacing:
        return same_keyword(value, "normal"_str) || length(value).is_some();
    case P::AspectRatio:
        return false;
    case P::ObjectFit:
        return lookup(value, object_fits).is_some();
    case P::ObjectPosition:
        return object_position(value).is_some();
    case P::ImageRendering:
        return lookup(value, image_renderings).is_some();
    case P::Contain:
    case P::WillChange:
        return false;
    case P::OutlineStyle:
        return same_keyword(value, "none"_str) || same_keyword(value, "auto"_str);
    case P::BackgroundOrigin:
    case P::BackgroundClip:
    case P::BackgroundImage:
    case P::BackgroundRepeat:
    case P::BackgroundPosition:
    case P::BackgroundSize:
    case P::MaskOrigin:
    case P::MaskClip:
    case P::MaskImage:
    case P::MaskRepeat:
    case P::MaskPosition:
    case P::MaskSize:
        return false;
    case P::MaxWidth:
    case P::MaxHeight:
        if (same_keyword(value, "none"_str))
            return true;
        [[fallthrough]];
    case P::Width:
    case P::Height:
    case P::MinWidth:
    case P::MinHeight:
    case P::FlexBasis:
    case P::RowGap:
    case P::ColumnGap:
    case P::PaddingTop:
    case P::PaddingRight:
    case P::PaddingBottom:
    case P::PaddingLeft: {
        if ((property == P::Width || property == P::Height) && intrinsic_width(value))
            return true;
        if (property == P::FlexBasis && same_keyword(value, "content"_str))
            return true;
        auto parsed = length(value, property == P::Width || property == P::Height || property == P::FlexBasis || property == P::MinWidth || property == P::MinHeight);
        return parsed && parsed->value >= 0;
    }
    case P::BorderTop:
    case P::BorderRight:
    case P::BorderBottom:
    case P::BorderLeft:
        return as_border_width(value).is_some();
    case P::BorderTopStyle:
    case P::BorderRightStyle:
    case P::BorderBottomStyle:
    case P::BorderLeftStyle:
        return lookup(value, border_styles).is_some();
    case P::Family:
        return family(value).is_some();
    case P::Size: {
        if (lookup(value, font_sizes) || same_keyword(value, "larger"_str) || same_keyword(value, "smaller"_str))
            return true;
        auto parsed = length(value);
        return parsed && parsed->value >= 0;
    }
    case P::Weight:
        return same_keyword(value, "normal"_str) || same_keyword(value, "bold"_str) ||
               same_keyword(value, "bolder"_str) || same_keyword(value, "lighter"_str) || sequential_weight(value).is_some();
    case P::Italic:
        return lookup(value, italic_values).is_some() || oblique_degrees(value).is_some();
    case P::LineHeight: {
        if (same_keyword(value, "normal"_str) || nonnegative_number(value))
            return true;
        auto parsed = length(value);
        return parsed && parsed->value >= 0;
    }
    case P::OverflowWrap:
        return lookup(value, overflow_wrap_modes).is_some();
    case P::WhiteSpace:
        return lookup(value, whitespace_modes).is_some();
    case P::Align:
        return lookup(value, alignments).is_some();
    case P::WritingMode:
        return lookup(value, writing_modes).is_some();
    case P::ContainerType:
        return lookup(value, container_types).is_some();
    case P::Direction:
        return lookup(value, directions).is_some();
    case P::VerticalAlign:
        return lookup(value, verticals).is_some() || length(value).is_some();
    case P::Decoration:
        return decorations(value).is_some();
    case P::ListStyle:
        return lookup(value, marker_styles).is_some();
    default:
        return false;
    }
}

auto add_term(Vec<Length> &terms, Length term, Scalar factor) -> bool {
    term.value *= factor;
    if (term.is_simple()) {
        for (auto &existing : terms) {
            if (existing.unit == term.unit && existing.is_simple()) {
                existing.value += term.value;
                return valid_number(existing.value);
            }
        }
    }
    if (!valid_number(term.value))
        return false;
    terms.push(rstd::move(term));
    return true;
}

auto Computation::sibling(bool count) const -> Scalar {
    if (!document || node == no_node)
        return 1;
    const auto parent = document->node(node).parent;
    if (parent == no_node)
        return 1;
    Index index {};
    for (auto id : document->node(parent).children) {
        if (document->node(id).kind == NodeKind::Element)
            ++index;
        if (!count && id == node)
            break;
    }
    return index;
}

namespace {
auto sign_value(Scalar value) -> Scalar { return value > 0 ? 1 : value < 0 ? -1
                                                                           : value; }

auto binary_number(NumberTerm::Op op, Scalar a, Scalar b) -> Scalar {
    using Op = NumberTerm::Op;
    if (f64(a).is_nan() || f64(b).is_nan() || (op == Op::Divide && a == 0 && b == 0))
        return f64::NAN_.to_primitive();
    switch (op) {
    case Op::Add:
        return a + b;
    case Op::Subtract:
        return a - b;
    case Op::Multiply:
        return a * b;
    case Op::Divide:
        return a / b;
    case Op::Minimum:
        return rstd::cmp::min(a, b);
    case Op::Maximum:
        return rstd::cmp::max(a, b);
    default:
        return 0;
    }
}
}

auto DeferredNumber::evaluate(Scalar em, Scalar root_em, const Computation &context) const -> Scalar {
    using Op = NumberTerm::Op;
    Vec<Scalar> stack;
    for (const auto &term : terms) {
        switch (term.op) {
        case Op::Constant:
            stack.push(Scalar(term.value));
            break;
        case Op::SiblingIndex:
        case Op::SiblingCount:
            stack.push(context.sibling(term.op == Op::SiblingCount));
            break;
        case Op::SignLength: {
            const Length operand[] { term.length };
            stack.push(sign_value(computed_sum(slice<Length>::from_array(operand), em, root_em, context).value));
            break;
        }
        case Op::Sign:
            stack.push(sign_value(stack.pop().unwrap()));
            break;
        default: {
            const auto b = stack.pop().unwrap(), a = stack.pop().unwrap();
            const auto result = binary_number(term.op, a, b);
            stack.push(__builtin_isfinite(result) ? result : 0.);
            break;
        }
        }
    }
    const auto number = stack.pop().unwrap();
    return f64(number).is_nan() ? 0 : number;
}

auto Calculation::combine(Calculation &&other, NumberTerm::Op op) -> bool {
    using Op = NumberTerm::Op;
    if (op == Op::Multiply)
        exponent += other.exponent;
    else if (op == Op::Divide)
        exponent -= other.exponent;
    else if (exponent != other.exponent)
        return false;
    if (expression.is_empty() && other.expression.is_empty()) {
        if (op == Op::Divide && other.number == 0 && number != 0)
            return false;
        number = binary_number(op, number, other.number);
        return valid_number(number) || f64(number).is_nan();
    }
    if (expression.is_empty())
        expression.push({ Op::Constant, number });
    if (other.expression.is_empty())
        expression.push({ Op::Constant, other.number });
    else
        for (auto &term : other.expression)
            expression.push(rstd::move(term));
    expression.push({ op });
    return true;
}

auto Calculation::multiply(Scalar factor) -> bool {
    if (is_number()) {
        number *= factor;
        return valid_number(number);
    }
    for (auto &term : terms) {
        term.value *= factor;
        if (!valid_number(term.value))
            return false;
    }
    return true;
}

auto Calculation::scale(Calculation &&factor, bool divide) -> bool {
    if (factor.expression.is_empty())
        return (!divide || factor.number != 0) && multiply(divide ? 1 / factor.number : factor.number);
    if (divide) {
        Calculation reciprocal { .number = 1 };
        if (!reciprocal.combine(rstd::move(factor), NumberTerm::Op::Divide))
            return false;
        factor = rstd::move(reciprocal);
    }
    auto product = Length::Expression::product(rstd::move(terms), rstd::move(factor.expression));
    terms.push(rstd::move(product));
    return true;
}

auto Calculation::add(Calculation &&other, Scalar sign) -> bool {
    if (is_number() != other.is_number())
        return false;
    if (is_number())
        return combine(rstd::move(other), sign < 0 ? NumberTerm::Op::Subtract : NumberTerm::Op::Add);
    for (const auto &term : other.terms)
        if (!add_term(terms, term, sign))
            return false;
    return true;
}

struct CalculationParser {
    Tokenizer cursor;
    CalculationUnit unit;
    String specified;
    usize copied {};

    auto function(unsigned depth, bool parentheses = false) -> Option<Calculation> {
        using Operation = Length::Expression::Operation;
        using Op = NumberTerm::Op;
        Operation op = Operation::Sum;
        bool sign {};
        if (!parentheses) {
            const auto name = cursor.identifier();
            if (!name)
                return None();
            if (same_keyword(name->as_str(), "min"_str))
                op = Operation::Minimum;
            else if (same_keyword(name->as_str(), "max"_str))
                op = Operation::Maximum;
            else if (same_keyword(name->as_str(), "sign"_str))
                sign = true;
            else if (same_keyword(name->as_str(), "sibling-index"_str) || same_keyword(name->as_str(), "sibling-count"_str)) {
                if (!cursor.take('('))
                    return None();
                cursor.skip_space();
                if (!cursor.take(')'))
                    return None();
                Calculation result;
                result.expression.push({ same_keyword(name->as_str(), "sibling-index"_str) ? Op::SiblingIndex : Op::SiblingCount });
                return Some(rstd::move(result));
            } else if (!same_keyword(name->as_str(), "calc"_str))
                return None();
        }
        if (depth > 64 || !cursor.take('('))
            return None();
        auto result = sum(depth);
        if (sign && result) {
            result->exponent = 0;
            if (!cursor.take(')'))
                return None();
            if (!result->is_number()) {
                for (const auto &term : result->terms)
                    if (term.has_percentage())
                        return None();
                auto argument = Length::Expression::make(Operation::Sum, rstd::move(result->terms));
                result->terms.clear();
                result->expression.push({ Op::SignLength, 0., rstd::move(argument) });
            } else if (!result->expression.is_empty())
                result->expression.push({ Op::Sign });
            else
                result->number = sign_value(result->number);
            return result;
        }
        if (!result || cursor.take(')'))
            return result;
        if (op == Operation::Sum)
            return None();
        const bool numeric = result->is_number();
        Vec<Length> choices;
        if (!numeric)
            choices.push(Length::Expression::make(Operation::Sum, rstd::move(result->terms)));
        while (cursor.take(',')) {
            auto next = sum(depth);
            if (!next || numeric != next->is_number())
                return None();
            if (numeric) {
                if (!result->combine(next.unwrap(), op == Operation::Minimum ? Op::Minimum : Op::Maximum))
                    return None();
            } else
                choices.push(Length::Expression::make(Operation::Sum, rstd::move(next->terms)));
        }
        if (!cursor.take(')'))
            return None();
        if (!numeric)
            result->terms.push(Length::Expression::make(op, rstd::move(choices)));
        return result;
    }
    auto operand(unsigned depth) -> Option<Calculation> {
        cursor.skip_space();
        if (cursor.peek() == '(' || cursor.starts_identifier())
            return function(depth + 1, cursor.peek() == '(');
        const auto token = cursor.read_components("*/,)"_str, true);
        const auto amount = numeric(token);
        if (!amount)
            return None();
        if (amount->length == token->len())
            return Some(Calculation { .number = amount->number });
        const auto suffix = part(token, amount->length, token->len());
        if (unit == CalculationUnit::Time) {
            if (auto ms = time_dimension(amount->number, suffix, nullptr))
                return Some(Calculation { .number = *ms, .exponent = 1 });
        } else if (unit == CalculationUnit::Percent && suffix == "%"_str)
            return Some(Calculation { .number = amount->number, .exponent = 1 });
        const auto term = dimension(amount->number, suffix);
        if (!term)
            return None();
        Calculation result;
        result.terms.push(Length(*term));
        return Some(rstd::move(result));
    }
    auto product(unsigned depth) -> Option<Calculation> {
        cursor.skip_space();
        const auto start = cursor.position();
        auto result = operand(depth);
        if (!result)
            return None();
        for (;;) {
            const auto end = cursor.checkpoint();
            const auto left_end = cursor.position();
            cursor.skip_space();
            const bool divide = cursor.take('/');
            if (!divide && !cursor.take('*')) {
                cursor.rewind(end);
                return result;
            }
            cursor.skip_space();
            const auto right_start = cursor.position();
            auto rhs = operand(depth);
            if (!rhs)
                return None();
            if (result->is_number() && rhs->is_number()) {
                if (!result->combine(rhs.unwrap(), divide ? NumberTerm::Op::Divide : NumberTerm::Op::Multiply))
                    return None();
            } else if (rhs->exponent || result->exponent) {
                return None();
            } else if (rhs->is_number()) {
                if (!result->scale(rhs.unwrap(), divide))
                    return None();
            } else {
                if (divide || !result->is_number())
                    return None();
                if (!result->expression.is_empty() && start >= copied && rhs->terms.len() == usize(1) && rhs->terms[usize()].is_simple()) {
                    specified.push_str(cursor.view(copied, start));
                    specified.push_str(cursor.view(right_start, cursor.position()));
                    specified.push_str(" * "_str);
                    specified.push_str(cursor.view(start, left_end));
                    copied = cursor.position();
                }
                if (!rhs->scale(result.unwrap(), false))
                    return None();
                result = rstd::move(rhs);
            }
        }
    }
    auto sum(unsigned depth) -> Option<Calculation> {
        auto result = product(depth);
        if (!result)
            return None();
        for (;;) {
            const bool separated = cursor.skip_space();
            if (cursor.peek() == ')' || cursor.peek() == ',')
                return result;
            const bool subtract = cursor.take('-');
            if (!separated || (!subtract && !cursor.take('+')) || !cursor.skip_space())
                return None();
            auto rhs = product(depth);
            if (!rhs || !result->add(rhs.unwrap(), subtract ? -1 : 1))
                return None();
        }
    }
};

auto calculation(ref<str> value, CalculationUnit unit) -> Option<Calculation> {
    CalculationParser parser { Tokenizer(value), unit };
    auto result = parser.function(1);
    if (!parser.cursor.end())
        return None();
    if (result && parser.copied != usize()) {
        parser.specified.push_str(parser.cursor.view(parser.copied, parser.cursor.position()));
        result->specified = rstd::move(parser.specified);
    }
    if (result && f64(result->number).is_nan()) {
        result->was_nan = true;
        result->number = 0;
    }
    return result;
}

auto calculated_length(ref<str> value) -> Option<Length> {
    auto parsed = calculation(value);
    if (!parsed || parsed->is_number())
        return None();
    return Some(Length::Expression::make(Length::Expression::Operation::Sum, rstd::move(parsed->terms)));
}

auto nonnegative_length(ref<str> value, bool allow_auto) -> Option<Length> {
    if (auto simple = length(value, allow_auto))
        return simple->value >= 0 ? rstd::move(simple) : None<Length>();
    return calculated_length(value);
}

auto number_or_percent(ref<str> value) -> Option<Scalar> {
    const auto number = numeric(value);
    if (!number)
        return None();
    const auto suffix = part(value, number->length, value->len());
    if (suffix->is_empty())
        return Some(Scalar(number->number));
    return suffix == "%"_str ? Some(number->number / 100) : None<Scalar>();
}

auto translation_terms(Vec<Length> &axis, ref<str> token) -> bool {
    if (const auto offset = length(token))
        return add_term(axis, *offset, 1);
    auto offset = calculation(token);
    if (!offset || offset->is_number())
        return false;
    axis = rstd::move(offset->terms);
    return true;
}

auto rotation(Scalar degrees) -> LinearTransform {
    const auto radians = f64(degrees * 0.017453292519943295);
    const auto turns = degrees / 90;
    const bool quarter = turns == int(turns);
    const auto axis = (int(turns) % 4 + 4) % 4;
    const auto c = quarter ? (axis == 0) - (axis == 2) : radians.cos().to_primitive();
    const auto s = quarter ? (axis == 1) - (axis == 3) : radians.sin().to_primitive();
    return { c, s, s ? -s : 0., c };
}

struct TransformStep {
    TransformMatrix matrix;
    Vec<Length> x, y;
    Option<Scalar> rotation;
};

auto transform_step(Tokenizer &cursor) -> Option<TransformStep> {
    const auto function = cursor.identifier();
    if (!function || !cursor.take('('))
        return None();
    const auto name = function->as_str();
    auto is = [&](ref<str> keyword) {
        return same_keyword(name, keyword);
    };
    TransformStep step;
    auto &m = step.matrix.values;
    auto argument = [&] {
        return trim(cursor.read_components(",)"_str));
    };
    auto translate = [&](Vec<Length> &axis) {
        return translation_terms(axis, argument());
    };
    if (is("matrix"_str) || is("matrix3d"_str)) {
        step.matrix.spatial = is("matrix3d"_str);
        constexpr unsigned planar[] { 0, 1, 4, 5, 12, 13 };
        for (unsigned i = 0; i < (step.matrix.spatial ? 16u : 6u); ++i) {
            if (i && !cursor.take(','))
                return None();
            auto token = argument();
            auto value = numeric(token);
            if (!value || value->length != token->len())
                return None();
            m[step.matrix.spatial ? i : planar[i]] = value->number;
        }
    } else if (is("rotate"_str) || is("rotatez"_str) || is("rotatex"_str) || is("rotatey"_str)) {
        const auto degrees = angle_degrees(argument(), true);
        if (!degrees || !valid_number(*degrees))
            return None();
        step.matrix.spatial = !is("rotate"_str);
        const auto turn = rotation(*degrees);
        if (is("rotate"_str) || is("rotatez"_str))
            step.rotation = Some(Scalar(*degrees));
        const auto a = is("rotatex"_str) ? 1 : is("rotatey"_str) ? 2
                                                                 : 0;
        const auto b = (a + 1) % 3;
        m[a * 5] = m[b * 5] = turn.a;
        m[a * 4 + b] = turn.b;
        m[b * 4 + a] = turn.c;
    } else if (is("skew"_str) || is("skewx"_str) || is("skewy"_str)) {
        auto skew = [&](Scalar &factor) {
            const auto degrees = angle_degrees(argument(), true);
            if (!degrees || !valid_number(*degrees))
                return false;
            factor = f64(*degrees * 0.017453292519943295).tan().to_primitive();
            return valid_number(factor);
        };
        if (!skew(m[is("skewy"_str) ? 1 : 4]))
            return None();
        if (is("skew"_str) && cursor.take(',') && !skew(m[1]))
            return None();
    } else if (is("scale"_str) || is("scalex"_str) || is("scaley"_str) || is("scalez"_str) || is("scale3d"_str)) {
        const auto first = number_or_percent(argument());
        if (!first)
            return None();
        step.matrix.spatial = is("scale3d"_str) || is("scalez"_str);
        m[is("scaley"_str) ? 5 : is("scalez"_str) ? 10
                                                  : 0] = *first;
        if (is("scale"_str) || is("scale3d"_str)) {
            if (cursor.take(',')) {
                auto second = number_or_percent(argument());
                if (!second)
                    return None();
                m[5] = *second;
            } else if (step.matrix.spatial)
                return None();
            else
                m[5] = *first;
            if (step.matrix.spatial) {
                if (!cursor.take(','))
                    return None();
                auto third = number_or_percent(argument());
                if (!third)
                    return None();
                m[10] = *third;
            }
        }
    } else {
        const bool horizontal = is("translatex"_str);
        const bool vertical = is("translatey"_str);
        const bool spatial = is("translate3d"_str);
        const bool depth = is("translatez"_str);
        if (!horizontal && !vertical && !spatial && !depth && !is("translate"_str))
            return None();
        if (!depth && !translate(vertical ? step.y : step.x))
            return None();
        if (spatial) {
            if (!cursor.take(',') || !translate(step.y) || !cursor.take(','))
                return None();
        } else if (!horizontal && !vertical && !depth && cursor.take(',') && !translate(step.y))
            return None();
        if (spatial || depth) {
            const auto z = length(argument());
            if (!z || (z->unit != LengthUnit::Px && (z->value != 0 || z->unit == LengthUnit::Percent || z->unit == LengthUnit::Auto || z->is_intrinsic())))
                return None();
            step.matrix.spatial = true;
            m[14] = z->value;
        }
    }
    if (!cursor.take(')'))
        return None();
    cursor.skip_space();
    return Some(rstd::move(step));
}

auto transform_list(Property property, ref<str> value) -> Option<Transform> {
    Tokenizer cursor(value);
    Transform result;
    if (property != P::Transform) {
        auto next = [&] {
            const auto part = cursor.read_components(""_str, true);
            cursor.skip_space();
            return part;
        };
        if (property == P::Translate) {
            if (!translation_terms(result.x, next()) || (!cursor.end() && !translation_terms(result.y, next())))
                return None();
            if (!cursor.end()) {
                const auto z = length(next());
                if (!z || z->value || z->unit == LengthUnit::Percent)
                    return None();
            }
        } else if (property == P::Scale) {
            const auto x = number_or_percent(next());
            const auto y = cursor.end() ? x : number_or_percent(next());
            if (!x || !y || !valid_number(*x) || !valid_number(*y))
                return None();
            if (!cursor.end()) {
                const auto z = number_or_percent(next());
                if (!z || !valid_number(*z))
                    return None();
                result.scale_z = *z;
            }
            result.linear = { *x, 0, 0, *y };
        } else {
            const auto first = next();
            const bool z = same_keyword(first, "z"_str);
            const auto degrees = angle_degrees(z ? next() : first);
            if (!degrees || !valid_number(*degrees))
                return None();
            if (!z && !cursor.end() && !same_keyword(next(), "z"_str))
                return None();
            result.linear = rotation(*degrees);
            result.degrees = *degrees;
        }
        if (!cursor.end())
            return None();
        return Some(rstd::move(result));
    }
    bool first_step = true;
    do {
        auto step = transform_step(cursor);
        if (!step)
            return None();
        result.rotation = first_step ? step->rotation : Option<Scalar> {};
        first_step = false;
        const auto &m = step->matrix.values;
        if (m[15] != 1 || m[2] || m[3] || m[6] || m[7] || m[8] || m[9] || m[11] || m[14])
            return None();
        auto offset = [&](Vec<Length> &axis, const Vec<Length> &terms, Scalar pixels, Scalar factor) {
            if (!factor)
                return true;
            if (pixels && !add_term(axis, Length { pixels }, factor))
                return false;
            for (const auto &term : terms)
                if (!add_term(axis, term, factor))
                    return false;
            return true;
        };
        // A rotated translateX percentage still uses the width of the reference box.
        auto &linear = result.linear;
        if (!offset(result.x, step->x, m[12], linear.a) || !offset(result.y_from_x, step->x, m[12], linear.b) ||
            !offset(result.x_from_y, step->y, m[13], linear.c) || !offset(result.y, step->y, m[13], linear.d))
            return None();
        result.scale_z *= m[10];
        linear = linear.compose({ m[0], m[1], m[4], m[5], !result.scale_z });
        if (!valid_number(result.scale_z) || !valid_number(linear.a) || !valid_number(linear.b) || !valid_number(linear.c) || !valid_number(linear.d))
            return None();
    } while (!cursor.end());
    return Some(rstd::move(result));
}

} // namespace veccss::css

namespace veccss {
using namespace css;

auto Length::Expression::compute(Operation op, slice<Length> operands, Scalar em_size, Scalar root_em, const css::Computation &context) -> Length {
    Vec<Length> pending;
    Scalar pixels {}, percent {};
    bool fixed {}, relative {};
    for (const auto &term : operands) {
        auto part = term.calculated_ ? compute(term.expression_->operation, term.expression_->operands.as_slice(), em_size, root_em, context)
                                     : computed_length(term, em_size, root_em, context);
        if (term.calculated_) {
            const auto multiplier = term.value * term.expression_->multiplier(em_size, root_em, context);
            part.value *= multiplier;
            if (!part.calculated_)
                part.offset_ *= multiplier;
        }
        if (part.unit == LengthUnit::Px) {
            pixels = fixed ? combine(op, pixels, part.value) : part.value;
            fixed = true;
        } else if (op == Operation::Sum && !part.calculated_) {
            percent += part.value;
            pixels += part.offset_;
            relative = fixed = true;
        } else {
            pending.push(rstd::move(part));
        }
    }
    Length linear { relative ? percent : pixels, relative ? LengthUnit::Percent : LengthUnit::Px, relative ? pixels : 0 };
    if (pending.is_empty())
        return linear;
    if (fixed)
        pending.push(rstd::move(linear));
    return make(op, rstd::move(pending));
}

auto parse_transform_matrix(ref<str> source) -> Option<TransformMatrix> {
    TransformMatrix result;
    if (source->is_empty())
        return Some(result);
    const auto normalized = css::without_comments(source);
    const auto text = trim(normalized ? normalized->as_str() : source);
    if (same_keyword(text, "none"_str))
        return Some(result);
    Tokenizer cursor(text);
    do {
        auto step = transform_step(cursor);
        if (!step)
            return None();
        auto &matrix = step->matrix;
        auto offset = [&](const Vec<Length> &terms, Scalar &pixels) {
            for (const auto &term : terms) {
                if (!term.is_simple() || term.unit != LengthUnit::Px)
                    return false;
                pixels += term.value;
            }
            return true;
        };
        if (!offset(step->x, matrix.values[12]) || !offset(step->y, matrix.values[13]))
            return None();
        const auto before = result;
        result.spatial |= matrix.spatial;
        for (unsigned column = 0; column < 4; ++column)
            for (unsigned row = 0; row < 4; ++row) {
                Scalar dot {};
                for (unsigned k = 0; k < 4; ++k)
                    dot += before.values[k * 4 + row] * matrix.values[column * 4 + k];
                if (!f64(dot).is_finite())
                    return None();
                result.values[column * 4 + row] = dot;
            }
    } while (!cursor.end());
    return Some(result);
}

auto parse_opacity(ref<str> value) -> Option<Scalar> {
    return number_or_percent(trim(value));
}

auto ImageGradient::resolve(Size size, Scalar font) const -> ImageGradient {
    auto line = f64(direction.x).abs().to_primitive() * size.width + f64(direction.y).abs().to_primitive() * size.height;
    ImageGradient result;
    result.direction = direction;
    if (circle) {
        const auto coordinate = [font](const ObjectPosition::Axis &axis, Scalar span) {
            const auto offset = axis.offset.used(span, font);
            return axis.from_end ? span - offset : offset;
        };
        const auto x = coordinate(circle->x, size.width), y = coordinate(circle->y, size.height);
        result.center = { x, y };
        const auto dx = rstd::cmp::max(x, size.width - x);
        const auto dy = rstd::cmp::max(y, size.height - y);
        result.radius = line = f64(dx).hypot(f64(dy)).to_primitive();
    }
    result.stops.reserve(stops.len());
    for (auto stop : stops) {
        if (stop.pixels) {
            stop.offset = line > 0 ? stop.offset / line : 0.;
            stop.pixels = false;
        }
        result.stops.push(rstd::move(stop));
    }
    fixup_stops(result);
    return result;
}

} // namespace veccss
