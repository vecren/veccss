module veccss;
import :model;
import :css;
import :css.tokenizer;
import :css.selector;
import :css.property;
import :css.values;
import :css.declaration;
import :css.cascade;
import rstd;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss::css {
struct LayerProperties {
    Property image, origin, clip, repeat, position, size;
};
constexpr LayerProperties background_properties { P::BackgroundImage, P::BackgroundOrigin, P::BackgroundClip, P::BackgroundRepeat, P::BackgroundPosition, P::BackgroundSize };
constexpr LayerProperties mask_properties { P::MaskImage, P::MaskOrigin, P::MaskClip, P::MaskRepeat, P::MaskPosition, P::MaskSize };

auto grid_breadth(ref<str> word) -> Option<GridTrack> {
    if (same_keyword(word, "min-content"_str))
        return Some(GridTrack { .intrinsic = Some(GridTrack::Intrinsic::MinContent) });
    if (same_keyword(word, "max-content"_str))
        return Some(GridTrack { .intrinsic = Some(GridTrack::Intrinsic::MaxContent) });
    if (auto size = nonnegative_length(word, true))
        return Some(GridTrack { *size, 0, {}, size->unit != LengthUnit::Auto });
    const auto factor = numeric(word);
    if (!factor || factor->number < 0 || !same_keyword(part(word, factor->length, word->len()), "fr"_str))
        return None();
    return Some(GridTrack { {}, factor->number });
}

auto grid_track(ref<str> word) -> Option<GridTrack> {
    if (!word->contains("("_str))
        return grid_breadth(word);
    Tokenizer function(word);
    const auto name = function.identifier();
    if (!name || !same_keyword(name->as_str(), "minmax"_str) || !function.take('('))
        return grid_breadth(word);
    const auto minimum = nonnegative_length(trim(function.read_components(","_str)));
    if (!minimum || !function.take(','))
        return None();
    const auto maximum = grid_breadth(trim(function.read_components(")"_str)));
    if (!maximum || !function.take(')') || !function.end() || maximum->size.unit == LengthUnit::Auto)
        return None();
    GridTrack track { *minimum, maximum->fraction, {}, true };
    if (maximum->fixed_minimum)
        track.maximum = Some(Length(maximum->size));
    return Some(rstd::move(track));
}

auto grid_name(ref<str> name) -> bool {
    return resolution(name) == Resolution::Specified && !same_keyword(name, "auto"_str) && !same_keyword(name, "span"_str) &&
           !same_keyword(name, "default"_str) && !same_keyword(name, "revert"_str) && !same_keyword(name, "revert-layer"_str);
}

auto grid_tracks(ref<str> value, Vec<GridTrack> &tracks, Vec<GridLineNames> &lines, GridRepeat *repeat) -> bool {
    if (repeat && same_keyword(value, "none"_str))
        return true;
    Tokenizer cursor(value);
    while (cursor.skip_space(), !cursor.end()) {
        if (cursor.take('[')) {
            Vec<String> names;
            while (cursor.skip_space(), !cursor.take(']')) {
                auto name = cursor.identifier();
                if (!name || !grid_name(name->as_str()))
                    return false;
                names.push(rstd::move(name).unwrap());
            }
            if (!names.is_empty())
                lines.push({ Index(tracks.len().to_primitive()), rstd::sync::Arc<Vec<String>>::make(rstd::move(names)) });
            cursor.skip_space();
            if (cursor.end())
                break;
        }
        const auto word = cursor.read_components("["_str, true);
        if (word->is_empty() || tracks.len() == usize(GridStyle::track_limit))
            return false;
        if (auto track = grid_track(word)) {
            tracks.push(rstd::move(*track));
            continue;
        }
        Tokenizer function(word);
        const auto name = function.identifier();
        if (!repeat || !name || !same_keyword(name->as_str(), "repeat"_str) || !function.take('('))
            return false;
        const auto repetitions = trim(function.read_components(","_str));
        if (!function.take(','))
            return false;
        Vec<GridTrack> pattern;
        Vec<GridLineNames> pattern_lines;
        if (!grid_tracks(trim(function.read_components(")"_str)), pattern, pattern_lines, nullptr) || !function.take(')') || !function.end())
            return false;
        const bool fit = same_keyword(repetitions, "auto-fit"_str);
        const bool automatic = fit || same_keyword(repetitions, "auto-fill"_str);
        Index count = 1;
        if (automatic) {
            if (repeat->count)
                return false;
            *repeat = { Index(tracks.len().to_primitive()), Index(pattern.len().to_primitive()), fit };
        } else {
            const auto number = rstd::from_str<u32>(repetitions);
            if (!number || *number == u32())
                return false;
            count = number->to_primitive();
        }
        if (usize(count) > (usize(GridStyle::track_limit) - tracks.len()) / pattern.len())
            return false;
        for (Index i {}; i < count; ++i) {
            for (const auto &line : pattern_lines)
                lines.push({ Index(tracks.len().to_primitive()) + line.offset, line.names.clone(), automatic });
            for (const auto &track : pattern)
                tracks.push(track.clone());
        }
    }
    if (repeat && repeat->count)
        for (const auto &track : tracks)
            if (!track.fixed_minimum)
                return false;
    return !tracks.is_empty();
}

auto parse_font_settings(Declaration &result, ref<str> value) -> bool {
    if (same_keyword(value, "normal"_str))
        return true;
    Tokenizer cursor { value };
    do {
        cursor.skip_space();
        auto name = cursor.quoted();
        if (!name || name->len() != usize(4))
            return false;
        Index tag {};
        for (const auto byte : name->as_str()->as_bytes()) {
            auto ch = byte.to_primitive();
            if (ch < 32 || ch > 126)
                return false;
            tag = (tag << 8) | ch;
        }
        const auto setting = trim(cursor.read_components(","_str));
        auto calc = calculation(setting);
        if (calc && !calc->is_number())
            return false;
        if (calc && !calc->expression.is_empty()) {
            result.numbers.push({ result.property == P::VariationSettings ? result.variations.len() : result.features.len(), rstd::move(calc->expression) });
            if (result.value.is_empty())
                result.value = String::make(value);
        }
        if (result.property == P::VariationSettings) {
            if (calc)
                result.variations.push({ tag, calc->number });
            else if (auto n = numeric(setting); n && n->length == setting->len() && !setting->ends_with("."_str))
                result.variations.push({ tag, n->number });
            else
                return false;
            continue;
        }
        Index enabled = 1;
        if (calc)
            enabled = computed_count(calc->number);
        else if (same_keyword(setting, "off"_str))
            enabled = 0;
        else if (!setting->is_empty() && !same_keyword(setting, "on"_str)) {
            const auto n = integer(setting);
            if (!n || *n < 0)
                return false;
            enabled = Index(*n);
        }
        result.features.push({ tag, enabled });
    } while (cursor.take(','));
    return cursor.end();
}

auto parse_shadow(ref<str> input, bool box, SpecifiedShadow &shadow, String &text) -> bool {
    Tokenizer cursor { input };
    Option<ref<str>> color;
    String lengths;
    unsigned count {};
    bool complete {};
    while (cursor.skip_space(), !cursor.end()) {
        const auto token = cursor.read_components(""_str, true);
        auto term = length(token);
        const bool expression = !term && token->contains("("_str);
        if (expression)
            term = calculated_length(token);
        if (term) {
            if (complete || count == (box ? 4u : 3u) || term->has_percentage() || (count == 2 && !expression && term->value < 0))
                return false;
            if (count)
                lengths.push_ascii(' ');
            if (!expression && term->unit == LengthUnit::Px)
                lengths.push_str(term->computed_value().as_str());
            else
                lengths.push_str(token);
            shadow.lengths[count++] = term.unwrap();
            continue;
        }
        complete = count != 0;
        if (box && !shadow.inset && same_keyword(token, "inset"_str))
            shadow.inset = true;
        else if (!color) {
            if (!same_keyword(token, "currentcolor"_str)) {
                shadow.color = parse_color(token);
                if (!shadow.color)
                    return false;
            }
            color = Some(ref<str>(token));
        } else
            return false;
    }
    if (count < 2)
        return false;
    if (color) {
        text.push_str(*color);
        text.push_ascii(' ');
    }
    text.push_str(lengths.as_str());
    if (shadow.inset)
        text.push_str(" inset"_str);
    return true;
}

auto parse_filters(Declaration &result, ref<str> value) -> bool {
    if (same_keyword(value, "none"_str)) {
        result.value = String::make("none"_str);
        return true;
    }
    const bool backdrop = result.property == P::BackdropFilter;
    Tokenizer cursor { value };
    Vec<SpecifiedFilter> operations;
    while (cursor.skip_space(), !cursor.end()) {
        auto function = cursor.identifier();
        if (!function || !cursor.take('('))
            return false;
        const auto arg = trim(cursor.read_components(")"_str));
        if (!cursor.take(')'))
            return false;
        if (!operations.is_empty()) {
            if (backdrop)
                return false;
            result.value.push_ascii(' ');
        }
        if (same_keyword(function->as_str(), "blur"_str)) {
            auto sigma = arg->is_empty() ? Some(Length {}) : nonnegative_length(arg, false);
            if (!sigma || sigma->has_percentage())
                return false;
            result.value.push_str("blur("_str);
            if (!arg->is_empty()) {
                if (sigma->is_simple() && sigma->unit == LengthUnit::Px)
                    result.value.push_str(sigma->computed_value().as_str());
                else
                    result.value.push_str(arg);
            }
            operations.push({ FilterOperation::Kind::Blur, sigma.unwrap() });
        } else if (!backdrop && same_keyword(function->as_str(), "brightness"_str)) {
            auto amount = arg->is_empty() ? Some(1.) : number_or_percent(arg);
            if (!amount) {
                auto formula = calculation(arg, CalculationUnit::Percent);
                if (!formula || !formula->is_number() || !formula->expression.is_empty() ||
                    (formula->exponent != 0 && formula->exponent != 1))
                    return false;
                amount = Some(rstd::cmp::max(0., formula->number / (formula->exponent ? 100. : 1.)));
            }
            if (*amount < 0.)
                return false;
            result.value.push_str("brightness("_str);
            result.value.push_str(arg);
            operations.push({ .kind = FilterOperation::Kind::Brightness, .amount = *amount });
        } else if (!backdrop && same_keyword(function->as_str(), "drop-shadow"_str)) {
            result.value.push_str("drop-shadow("_str);
            SpecifiedShadow shadow;
            if (!parse_shadow(arg, false, shadow, result.value))
                return false;
            const auto &v = shadow.lengths;
            operations.push({ FilterOperation::Kind::DropShadow, v[2], v[0], v[1], shadow.color });
        } else
            return false;
        result.value.push_ascii(')');
    }
    if (operations.is_empty())
        return false;
    if (backdrop)
        result.terms.push(operations[usize()].sigma.clone());
    else
        result.filters = Some(Box<Vec<SpecifiedFilter>>::make(rstd::move(operations)));
    return true;
}

auto parse_shadows(Declaration &result, ref<str> value) -> bool {
    const bool box = result.property == P::BoxShadow;
    if (same_keyword(value, "none"_str)) {
        result.value = String::make("none"_str);
        return true;
    }
    Tokenizer list { value };
    do {
        SpecifiedShadow shadow;
        if (!result.shadows.is_empty())
            result.value.push_str(", "_str);
        if (!parse_shadow(trim(list.read_components(","_str)), box, shadow, result.value))
            return false;
        result.shadows.push(rstd::move(shadow));
    } while (list.take(','));
    return list.end();
}

auto TimingNumbers::read(Option<Box<TimingText>> &text, Property property, usize index, ref<str> input,
                         Option<Calculation> &formula) -> Option<Scalar> {
    const bool count = property == P::AnimationIterationCount;
    if (!formula || !formula->is_number() || formula->exponent != int(!count))
        return None();
    const bool delay = property == P::TransitionDelay || property == P::AnimationDelay;
    if (!text)
        text = Some(Box<TimingText>::make());
    auto &raw = **text;
    (count ? raw.iterations : delay ? raw.delay
                                    : raw.duration) = String::make(input);
    if (!formula->expression.is_empty())
        (count ? counts : delay ? delays
                                : durations)
            .push({ index, rstd::move(formula->expression) });
    return Some(delay ? Scalar(formula->number) : rstd::cmp::max(0., formula->number));
}

auto TimingNumbers::take(Property property) -> Vec<DeferredNumber> {
    if (property == P::AnimationIterationCount)
        return rstd::move(counts);
    if (property == P::TransitionDelay || property == P::AnimationDelay)
        return rstd::move(delays);
    if (property == P::TransitionDuration || property == P::AnimationDuration)
        return rstd::move(durations);
    return {};
}

void declare_timing(Vec<Declaration> &output, Property property, Vec<Easing> values, bool important, Vec<DeferredNumber> numbers, ref<str> specified) {
    String text;
    if (numbers.is_empty()) {
        for (auto &easing : values) {
            if (!text.is_empty())
                text.push_str(", "_str);
            text.push_str(easing.serialize(true).as_str());
            easing = easing.computed();
        }
    } else
        text = String::make(specified);
    output.push({ .property = property, .value = rstd::move(text), .important = important, .numbers = rstd::move(numbers), .easing = Some(rstd::sync::Arc<Vec<Easing>>::make(rstd::move(values))) });
}

void declare_radius(Vec<Declaration> &output, Property property, ref<str> x, ref<str> y, bool important) {
    auto horizontal = nonnegative_length(x);
    if (!horizontal)
        return;
    Declaration result { property, String::make(x), important };
    result.terms.push(rstd::move(horizontal).unwrap());
    if (x != y) {
        auto vertical = nonnegative_length(y);
        if (!vertical)
            return;
        result.radius_split = static_cast<Index>(x->len().to_primitive());
        result.value.push_ascii(' ');
        result.value.push_str(y);
        result.terms.push(rstd::move(vertical).unwrap());
    }
    output.push(rstd::move(result));
}

auto parse_will_change(ref<str> value) -> Option<WillChange> {
    Tokenizer cursor { value };
    WillChange result;
    do {
        cursor.skip_space();
        auto ident = cursor.identifier();
        if (!ident)
            return None();
        const auto name = ident->as_str();
        const auto is = [&](ref<str> key) {
            return same_keyword(name, key);
        };
        if (resolution(name) != Resolution::Specified || is("revert-layer"_str) || is("revert-rule"_str) ||
            is("default"_str) || is("will-change"_str) || is("none"_str) || is("all"_str) || is("auto"_str))
            return None();
        if (!result.names.is_empty())
            result.names.push_str(", "_str);
        result.names.push_str(serialize_identifier(name).as_str());
        if (is("position"_str))
            result.position = true;
        else if (is("transform"_str) || is("-webkit-transform"_str) || is("transform-style"_str) ||
                 is("perspective"_str) || is("-webkit-perspective"_str) || is("translate"_str) ||
                 is("rotate"_str) || is("scale"_str) || is("offset-path"_str) || is("contain"_str))
            result.transform = true;
        else if (is("filter"_str) || is("backdrop-filter"_str))
            result.filter = true;
        else if (is("z-index"_str))
            result.z_index = true;
        else if (is("opacity"_str) || is("mix-blend-mode"_str) || is("isolation"_str) ||
                 is("clip-path"_str) || is("mask"_str) || is("mask-image"_str) || is("view-transition-name"_str))
            result.stacking = true;
        cursor.skip_space();
    } while (cursor.take(','));
    return cursor.end() ? Some(rstd::move(result)) : None<WillChange>();
}

auto parse_containment(ref<str> value) -> Option<Containment> {
    if (same_keyword(value, "none"_str))
        return Some(Containment {});
    if (same_keyword(value, "strict"_str) || same_keyword(value, "content"_str))
        return Some(Containment { .size = same_keyword(value, "strict"_str), .layout = true, .style = true, .paint = true });
    Containment result;
    Tokenizer cursor { value };
    while (cursor.skip_space(), !cursor.end()) {
        auto word = cursor.read_components(""_str, true);
        if (same_keyword(word, "size"_str) && !result.size && !result.inline_size)
            result.size = true;
        else if (same_keyword(word, "inline-size"_str) && !result.size && !result.inline_size)
            result.inline_size = true;
        else if (same_keyword(word, "layout"_str) && !result.layout)
            result.layout = true;
        else if (same_keyword(word, "style"_str) && !result.style)
            result.style = true;
        else if (same_keyword(word, "paint"_str) && !result.paint)
            result.paint = true;
        else
            return None();
    }
    return result ? Some(Containment(result)) : None<Containment>();
}

auto parse_clip_margin(Declaration &result, ref<str> value) -> bool {
    Tokenizer cursor { value };
    Option<BackgroundOrigin> box;
    String offset;
    while (cursor.skip_space(), !cursor.end()) {
        const auto word = cursor.read_components(""_str, true);
        if (auto origin = lookup(word, background_boxes)) {
            if (box || *origin == BackgroundOrigin::Text)
                return false;
            box = origin;
            continue;
        }
        if (!result.terms.is_empty())
            return false;
        if (auto parsed = length(word)) {
            if (parsed->has_percentage())
                return false;
            offset = parsed->unit == LengthUnit::Px ? parsed->computed_value() : String::make(word);
            result.terms.push(rstd::move(parsed).unwrap());
            continue;
        }
        auto expression = calculation(word);
        if (!expression || expression->is_number())
            return false;
        bool pixels = true;
        for (const auto &term : expression->terms) {
            if (term.has_percentage())
                return false;
            pixels &= term.is_simple() && term.unit == LengthUnit::Px;
        }
        result.terms = rstd::move(expression->terms);
        if (pixels)
            offset = rstd::format("calc({})", computed_sum(result.terms.as_slice(), 0, 0, {}).computed_value());
        else
            offset = String::make(word);
    }
    if (result.terms.is_empty()) {
        if (!box)
            return false;
        result.terms.push(Length {});
        offset = String::make("0px"_str);
    }
    result.clip_box = box.unwrap_or(BackgroundOrigin::PaddingBox);
    result.value = clip_margin_text(result.clip_box, offset.as_str());
    return true;
}

void declare(Vec<Declaration> &output, Property property, ref<str> value, bool important) {
    if (property >= P::InlineSize && property < P::Count) {
        const auto first = output.len();
        declare(output, physical_property(property, WritingMode::HorizontalTb, Direction::Ltr), value, important);
        if (output.len() > first)
            output[first].property = property;
        return;
    }
    if (resolution(value) != Resolution::Specified) {
        output.push({ property, String::make(value), important });
    } else if (property >= P::BorderTopLeftRadius && property <= P::BorderBottomLeftRadius) {
        Tokenizer cursor { value };
        const auto x = cursor.read_components(""_str, true);
        cursor.skip_space();
        const auto y = cursor.end() ? x : cursor.read_components(""_str, true);
        cursor.skip_space();
        if (cursor.end())
            declare_radius(output, property, x, y, important);
    } else if (property == P::PathData && !same_keyword(value, "none"_str)) {
        Tokenizer cursor { value };
        auto name = cursor.identifier();
        if (!name || !same_keyword(name->as_str(), "path"_str) || !cursor.take('('))
            return;
        cursor.skip_space();
        auto string = cursor.quoted();
        cursor.skip_space();
        if (string && cursor.take(')') && cursor.end())
            output.push({ .property = property, .value = rstd::move(string).unwrap(), .important = important, .resolved = Resolution::Specified, .quoted = true });
    } else if (property == P::FeatureSettings || property == P::VariationSettings) {
        Declaration result { .property = property, .important = important, .resolved = Resolution::Specified };
        if (parse_font_settings(result, value))
            output.push(rstd::move(result));
    } else if (property == P::BackdropFilter || property == P::Filter) {
        Declaration result { .property = property, .important = important, .resolved = Resolution::Specified };
        if (parse_filters(result, value))
            output.push(rstd::move(result));
    } else if (property == P::BoxShadow || property == P::TextShadow) {
        Declaration result { .property = property, .important = important, .resolved = Resolution::Specified };
        if (parse_shadows(result, value))
            output.push(rstd::move(result));
    } else if (property == P::AspectRatio) {
        if (auto ratio = aspect_ratio(value))
            output.push({ .property = property, .value = String::make(value), .important = important, .ratio = *ratio });
    } else if (property == P::WillChange) {
        if (same_keyword(value, "auto"_str))
            output.push({ property, String::make("auto"_str), important });
        else if (auto parsed = parse_will_change(value))
            output.push({ .property = property, .important = important, .resolved = Resolution::Specified, .will_change = Some(rstd::sync::Arc<WillChange>::make(rstd::move(parsed).unwrap())) });
    } else if (property == P::Contain) {
        if (auto parsed = parse_containment(value)) {
            const bool shorthand = same_keyword(value, "strict"_str) || same_keyword(value, "content"_str);
            output.push({ .property = property, .value = containment_text(*parsed, shorthand), .important = important, .containment = *parsed });
        }
    } else if (property == P::OverflowClipMargin) {
        Declaration result { .property = property, .important = important, .resolved = Resolution::Specified };
        if (parse_clip_margin(result, value))
            output.push(rstd::move(result));
    } else if (property == P::BorderSpacing) {
        Declaration result { property, String::make(value), important };
        Tokenizer cursor { value };
        while (cursor.skip_space(), !cursor.end()) {
            const auto term = length(cursor.read_components(""_str, true));
            if (!term || term->unit == LengthUnit::Percent || term->value < 0 || result.terms.len() == usize(2))
                return;
            result.terms.push(Length(*term));
        }
        if (!result.terms.is_empty())
            output.push(rstd::move(result));
    } else if (property == P::Transform || property == P::Translate || property == P::Rotate || property == P::Scale) {
        Declaration result { property, String::make(value), important };
        if (!same_keyword(value, "none"_str)) {
            auto transform = transform_list(property, value);
            if (!transform)
                return;
            result.transform = Some(Box<Transform>::make(rstd::move(*transform)));
        }
        output.push(rstd::move(result));
    } else if (property == P::TransformOrigin) {
        const auto origin = object_position(value, property);
        if (!origin)
            return;
        Declaration result { property, String::make(value), important };
        for (const auto &axis : { origin->x, origin->y })
            result.terms.push(axis.from_end ? Length { 100, LengthUnit::Percent } : Length(axis.offset));
        output.push(rstd::move(result));
    } else if (property >= P::AnimationTimeline && property <= P::AnimationRangeEnd) {
        attachment_declarations(output, Some(property), value, important);
    } else if ((property >= P::AnimationName && property <= P::AnimationPlayState) || property == P::AnimationComposition) {
        animation_declarations(output, Some(property), value, important);
    } else if (property == P::TransitionTimingFunction || property == P::AnimationTimingFunction) {
        Tokenizer list(value);
        Vec<Easing> values;
        Vec<DeferredNumber> numbers;
        do {
            auto easing = parse_easing(list.read_components(","_str), &numbers, values.len());
            if (!easing)
                return;
            values.push(easing.unwrap());
        } while (list.take(','));
        if (list.end())
            declare_timing(output, property, rstd::move(values), important, rstd::move(numbers), value);
    } else if (property >= P::TransitionProperty && property <= P::TransitionBehavior) {
        transition_declarations(output, Some(property), value, important);
    } else if (property == P::Opacity) {
        const auto opacity = parse_opacity(value);
        if (!opacity)
            return;
        output.push({ .property = property, .value = String::make(value), .important = important, .number = Some(rstd::cmp::min(1., rstd::cmp::max(0., *opacity))) });
    } else if (property >= P::GridRow && property <= P::GridColumnEnd) {
        Declaration result { property, String::make(value), important };
        if (!same_keyword(value, "auto"_str)) {
            Tokenizer cursor(value);
            bool span {};
            while (cursor.skip_space(), !cursor.end()) {
                if (auto name = cursor.identifier()) {
                    if (!span && same_keyword(name->as_str(), "span"_str)) {
                        if ((result.grid_line || result.grid_name) && !cursor.end())
                            return;
                        span = true;
                    } else if (!result.grid_name && grid_name(name->as_str())) {
                        result.grid_name = Some(rstd::sync::Arc<String>::make(rstd::move(name).unwrap()));
                    } else {
                        return;
                    }
                    if (!cursor.end() && !cursor.skip_space())
                        return;
                } else {
                    const auto line = rstd::from_str<i32>(cursor.read_components(""_str, true));
                    if (result.grid_line || !line || *line == i32())
                        return;
                    const int limit = int(GridStyle::track_limit);
                    result.grid_line = rstd::cmp::max(-limit, rstd::cmp::min(limit, line->to_primitive()));
                }
            }
            if (!result.grid_line && !result.grid_name)
                return;
            if (span) {
                if (result.grid_line < 0)
                    return;
                result.grid_span = result.grid_line ? Index(result.grid_line) : 1u;
                result.grid_line = 0;
            }
        }
        result.value = grid_edge_text(result.grid_line, result.grid_span, result.grid_name);
        output.push(rstd::move(result));
    } else if (property == P::GridAutoFlow) {
        Tokenizer cursor(value);
        GridAutoFlow flow;
        bool direction {};
        while (cursor.skip_space(), !cursor.end()) {
            const auto token = cursor.identifier();
            if (!token)
                return;
            const auto word = token->as_str();
            if (!flow.dense && same_keyword(word, "dense"_str))
                flow.dense = true;
            else if (!direction && (same_keyword(word, "column"_str) || same_keyword(word, "row"_str))) {
                direction = true;
                flow.column = same_keyword(word, "column"_str);
            } else
                return;
        }
        if (direction || flow.dense)
            output.push({ .property = property, .value = flow.serialize(), .important = important, .grid_flow = flow });
    } else if (property == P::GridAutoRows) {
        if (auto track = grid_track(value)) {
            Declaration result { property, String::make(value), important };
            result.tracks.push(rstd::move(*track));
            output.push(rstd::move(result));
        }
    } else if (property == P::GridTemplateRows || property == P::GridTemplateColumns) {
        Declaration result { property, String::make(value), important };
        Vec<GridLineNames> lines;
        if (grid_tracks(value, result.tracks, lines, &result.grid_repeat)) {
            if (!lines.is_empty())
                result.grid_lines = Some(rstd::sync::Arc<Vec<GridLineNames>>::make(rstd::move(lines)));
            output.push(rstd::move(result));
        }
    } else if ((property == P::Width || property == P::Height || property == P::MaxWidth ||
                property == P::MinWidth || property == P::MinHeight || property == P::MaxHeight ||
                property == P::RowGap || property == P::ColumnGap || property == P::FlexBasis ||
                property == P::Size || property == P::LineHeight || property == P::LetterSpacing ||
                property == P::Indent ||
                (property >= P::Top && property <= P::Left) || (property >= P::ScrollMarginTop && property <= P::PaddingLeft)) &&
               value->contains("("_str)) {
        auto sum = calculation(value);
        if (!sum || (sum->is_number() && property != P::LineHeight))
            return;
        if (property >= P::ScrollMarginTop && property <= P::ScrollMarginLeft)
            for (const auto &term : sum->terms)
                if (term.has_percentage())
                    return;
        Declaration result { property, String::make(value), important };
        if (!sum->expression.is_empty())
            result.numbers.push({ {}, rstd::move(sum->expression) });
        if (sum->is_number())
            result.number = Some(rstd::cmp::max(0., sum->number));
        else {
            result.terms = rstd::move(sum->terms);
            bool percentage {}, pixels {}, linear = true;
            for (const auto &term : result.terms) {
                percentage |= term.unit == LengthUnit::Percent;
                pixels |= term.unit == LengthUnit::Px;
                linear &= term.is_simple() && (term.unit == LengthUnit::Percent || term.unit == LengthUnit::Px);
            }
            if (linear && percentage && pixels)
                result.value = computed_sum(result.terms.as_slice(), 0, 0, {}).computed_value();
        }
        output.push(rstd::move(result));
    } else if (property >= P::ScrollMarginTop && property <= P::ScrollPaddingLeft) {
        const bool padding = property >= P::ScrollPaddingTop;
        auto parsed = length(value, padding);
        if (!parsed || (padding ? parsed->value < 0 : parsed->unit == LengthUnit::Percent))
            return;
        Declaration result { property, parsed->unit == LengthUnit::Px ? parsed->computed_value() : String::make(value), important };
        if (parsed->unit != LengthUnit::Auto)
            result.terms.push(parsed.unwrap());
        output.push(rstd::move(result));
    } else if (property >= P::BackgroundOrigin && property <= P::MaskSize) {
        const bool mask = property >= P::MaskOrigin;
        const auto &fields = mask ? mask_properties : background_properties;
        Declaration result { property, String::make(value), important };
        Vec<BackgroundLayer> layers;
        Tokenizer cursor { value };
        do {
            const auto part = trim(cursor.read_components(","_str));
            if (mask && !cursor.end())
                return;
            BackgroundLayer layer;
            if (property == fields.image) {
                auto image = background_image(part);
                if (!image)
                    return;
                result.images.push(image.unwrap());
                continue;
            } else if (property == fields.origin || property == fields.clip) {
                auto box = lookup(part, background_boxes);
                if (!box || (*box == BackgroundOrigin::Text && property != P::BackgroundClip))
                    return;
                (property == fields.clip ? layer.clip : layer.origin) = *box;
            } else if (property == fields.repeat) {
                auto repeat = lookup(part, repeat_keywords);
                if (!repeat)
                    return;
                layer.repeat = *repeat;
            } else if (property == fields.position) {
                auto position = object_position(part, P::BackgroundPosition);
                if (!position)
                    return;
                layer.position = *position;
            } else {
                auto size = background_size(part);
                if (!size)
                    return;
                layer.size = *size;
            }
            layers.push(rstd::move(layer));
        } while (cursor.take(','));
        if (!cursor.end())
            return;
        if (!layers.is_empty())
            result.layers = Some(BackgroundLayers::make(rstd::move(layers)));
        output.push(rstd::move(result));
    } else if (property == P::Content && !value->is_empty() && (byte_at(value, {}) == '"' || byte_at(value, {}) == '\'')) {
        Tokenizer cursor { value };
        auto string = cursor.quoted();
        if (string && cursor.end())
            output.push({ .property = property, .value = rstd::move(string).unwrap(), .important = important, .resolved = Resolution::Specified, .quoted = true });
    } else if (valid(property, value))
        output.push({ property, String::make(value), important });
}

auto words(ref<str> source) -> Vec<ref<str>> {
    Tokenizer cursor { source };
    Vec<ref<str>> result;
    while (cursor.skip_space(), !cursor.end()) {
        result.push(cursor.read_components(""_str, true));
    }
    return result;
}

auto four_sides(ref<str> value) -> Vec<ref<str>> {
    auto list = words(value);
    if (list.is_empty() || list.len() > usize(4))
        return {};
    while (list.len() < usize(4)) {
        auto next = list[list.len() == usize(3) ? usize(1) : usize()];
        list.push(rstd::move(next));
    }
    return list;
}

void edges(Vec<Declaration> &output, Property top, ref<str> value, bool important) {
    const auto list = four_sides(value);
    if (list.is_empty())
        return;
    const auto before = output.len();
    for (unsigned i {}; i < 4; ++i)
        declare(output, Property(static_cast<unsigned>(top) + i), list[usize(i)], important);
    if (output.len() != before + usize(4))
        output.truncate(before);
}

void radii(Vec<Declaration> &output, ref<str> value, bool important) {
    if (resolution(value) != Resolution::Specified)
        return edges(output, P::BorderTopLeftRadius, value, important);
    Tokenizer cursor { value };
    const auto horizontal = four_sides(cursor.read_components("/"_str));
    const bool separate = cursor.take('/');
    const auto vertical = separate ? four_sides(cursor.read_components("/"_str)) : Vec<ref<str>> {};
    if (horizontal.is_empty() || !cursor.end() || (separate && vertical.is_empty()))
        return;
    const auto before = output.len();
    for (unsigned i {}; i < 4; ++i) {
        const auto x = horizontal[usize(i)];
        declare_radius(output, Property(unsigned(P::BorderTopLeftRadius) + i), x, vertical.is_empty() ? x : vertical[usize(i)], important);
    }
    if (output.len() != before + usize(4))
        output.truncate(before);
}

void border(Vec<Declaration> &output, ref<str> value, bool important, unsigned first, unsigned count, bool logical = false) {
    auto width = "medium"_str, style = "none"_str, color = "currentColor"_str;
    if (resolution(value) != Resolution::Specified) {
        width = style = color = value;
    } else {
        bool width_set {}, style_set {}, color_set {};
        for (auto word : words(value)) {
            if (!width_set && as_border_width(word)) {
                width = word;
                width_set = true;
            } else if (!style_set && lookup(word, border_styles)) {
                style = word;
                style_set = true;
            } else if (!color_set && resolution(word) == Resolution::Specified && valid(P::BorderTopColor, word)) {
                color = word;
                color_set = true;
            } else {
                return;
            }
        }
        if (!width_set && !style_set && !color_set)
            return;
    }
    for (unsigned i = first; i < first + count; ++i) {
        declare(output, Property(unsigned(logical ? P::BorderInlineStartWidth : P::BorderTop) + i), width, important);
        declare(output, Property(unsigned(logical ? P::BorderInlineStartStyle : P::BorderTopStyle) + i), style, important);
        declare(output, Property(unsigned(logical ? P::BorderInlineStartColor : P::BorderTopColor) + i), color, important);
    }
}

void font(Vec<Declaration> &output, ref<str> value, bool important) {
    constexpr Property fields[] { P::Italic, P::Weight, P::Size, P::LineHeight, P::Family, P::FeatureSettings, P::VariationSettings };
    if (resolution(value) != Resolution::Specified) {
        for (auto field : fields)
            declare(output, field, value, important);
        return;
    }
    auto italic = "normal"_str, weight = "normal"_str, size = ""_str, height = "normal"_str;
    bool italic_set {}, weight_set {};
    Tokenizer cursor { value };
    while (cursor.skip_space(), !cursor.end()) {
        const auto word = cursor.read_components("/"_str, true);
        if (resolution(word) != Resolution::Specified)
            return;
        if (same_keyword(word, "normal"_str))
            continue;
        if (!italic_set && lookup(word, italic_values)) {
            italic = word;
            italic_set = true;
        } else if (!weight_set && valid(P::Weight, word)) {
            weight = word;
            weight_set = true;
        } else {
            size = word;
            break;
        }
    }
    if (size->is_empty())
        return;
    cursor.skip_space();
    if (cursor.take('/')) {
        cursor.skip_space();
        height = cursor.read_components(""_str, true);
        if (resolution(height) != Resolution::Specified)
            return;
    }
    cursor.skip_space();
    auto families = cursor.view(cursor.position(), value->len());
    if (resolution(families) != Resolution::Specified)
        return;
    const ref<str> values[] { italic, weight, size, height, families, "normal"_str, "normal"_str };
    const auto before = output.len();
    for (unsigned i {}; i < sizeof(fields) / sizeof(*fields); ++i)
        declare(output, fields[i], values[i], important);
    if (output.len() != before + usize(sizeof(fields) / sizeof(*fields)))
        output.truncate(before);
}

void flex_shorthand(Vec<Declaration> &output, ref<str> value, bool important) {
    auto grow = "1"_str, shrink = "1"_str, basis = "0%"_str;
    if (resolution(value) != Resolution::Specified) {
        grow = shrink = basis = value;
    } else if (same_keyword(value, "none"_str)) {
        grow = shrink = "0"_str;
        basis = "auto"_str;
    } else {
        bool have_basis {}, have_grow {}, have_shrink {};
        for (auto token : words(value)) {
            if (nonnegative_number(token) && !have_grow) {
                grow = token;
                have_grow = true;
            } else if (nonnegative_number(token) && !have_shrink) {
                shrink = token;
                have_shrink = true;
            } else if (!have_basis && resolution(token) == Resolution::Specified) {
                basis = token;
                have_basis = true;
            } else {
                return;
            }
        }
        if (!have_grow && !have_basis)
            return;
    }
    const auto before = output.len();
    declare(output, P::FlexGrow, grow, important);
    declare(output, P::FlexShrink, shrink, important);
    declare(output, P::FlexBasis, basis, important);
    if (output.len() != before + usize(3))
        output.truncate(before);
}

void flex_flow(Vec<Declaration> &output, ref<str> value, bool important) {
    auto direction = "row"_str, wrap = "nowrap"_str;
    if (resolution(value) != Resolution::Specified) {
        direction = wrap = value;
    } else {
        bool have_direction {}, have_wrap {};
        for (auto token : words(value)) {
            if (!have_direction && lookup(token, flex_directions)) {
                direction = token;
                have_direction = true;
            } else if (!have_wrap && lookup(token, flex_wrap)) {
                wrap = token;
                have_wrap = true;
            } else {
                return;
            }
        }
        if (!have_direction && !have_wrap)
            return;
    }
    declare(output, P::FlexDirection, direction, important);
    declare(output, P::FlexWrap, wrap, important);
}

void image_shorthand(Vec<Declaration> &output, ref<str> value, bool important, bool mask) {
    const auto &fields = mask ? mask_properties : background_properties;
    if (resolution(value) != Resolution::Specified) {
        if (!mask)
            declare(output, P::Background, value, important);
        for (const auto property : { fields.image, fields.origin, fields.clip, fields.repeat, fields.position, fields.size })
            declare(output, property, value, important);
        return;
    }
    Declaration images { .property = fields.image, .important = important, .resolved = Resolution::Specified };
    Vec<BackgroundLayer> layers;
    String origins, clips, repeats, positions, sizes;
    const auto append = [](String &values, ref<str> item) {
        if (!values.is_empty())
            values.push_str(", "_str);
        values.push_str(item);
    };
    Option<ref<str>> color;
    Tokenizer list { value };
    do {
        BackgroundLayer layer { mask ? BackgroundOrigin::BorderBox : BackgroundOrigin::PaddingBox };
        Option<ref<str>> repeat, origin, clip;
        Option<BackgroundImage> image;
        String position, size;
        Tokenizer cursor { trim(list.read_components(","_str)) };
        if (mask && !list.end())
            return;
        bool after_slash {}, scroll {};
        while (cursor.skip_space(), !cursor.end()) {
            if (cursor.take('/')) {
                if (after_slash || position.is_empty())
                    return;
                after_slash = true;
                continue;
            }
            const auto word = cursor.read_components("/"_str, true);
            if (resolution(word) != Resolution::Specified)
                return;
            if (auto mode = lookup(word, repeat_keywords)) {
                if (repeat)
                    return;
                repeat = Some(ref<str>(word));
                layer.repeat = *mode;
            } else if (!mask && same_keyword(word, "scroll"_str)) {
                if (scroll)
                    return;
                scroll = true;
            } else if (auto box = lookup(word, background_boxes)) {
                if (clip || (mask && *box == BackgroundOrigin::Text))
                    return;
                if (!origin && *box != BackgroundOrigin::Text) {
                    origin = Some(ref<str>(word));
                    layer.origin = *box;
                } else
                    clip = Some(ref<str>(word));
                layer.clip = *box;
            } else if (auto url = background_image(word)) {
                if (image)
                    return;
                image = rstd::move(url);
            } else if (!mask && !color && valid(P::Background, word)) {
                if (!list.end())
                    return;
                color = Some(ref<str>(word));
            } else {
                auto &field = after_slash ? size : position;
                if (!field.is_empty())
                    field.push_ascii(' ');
                field.push_str(word);
            }
        }
        if ((after_slash && size.is_empty()) || (!repeat && !image && !origin && !clip && !color && !scroll && position.is_empty()))
            return;
        if (!position.is_empty()) {
            auto parsed = object_position(position.as_str(), P::BackgroundPosition);
            if (!parsed)
                return;
            layer.position = *parsed;
        }
        if (after_slash) {
            auto parsed = background_size(size.as_str());
            if (!parsed)
                return;
            layer.size = *parsed;
        }
        layers.push(rstd::move(layer));
        images.images.push(rstd::move(image).unwrap_or(BackgroundImage {}));
        append(origins, origin ? *origin : mask ? "border-box"_str
                                                : "padding-box"_str);
        append(clips, clip ? *clip : origin ? *origin
                                            : "border-box"_str);
        append(repeats, repeat ? *repeat : "repeat"_str);
        append(positions, position.is_empty() ? "0% 0%"_str : position.as_str());
        append(sizes, size.is_empty() ? "auto"_str : size.as_str());
    } while (list.take(','));
    if (!list.end())
        return;
    if (!mask)
        declare(output, P::Background, color ? *color : "transparent"_str, important);
    output.push(rstd::move(images));
    const auto shared = BackgroundLayers::make(rstd::move(layers));
    const auto emit = [&](Property property, String &text) {
        output.push({ .property = property, .value = rstd::move(text), .important = important, .layers = Some(shared.clone()) });
    };
    emit(fields.origin, origins);
    emit(fields.clip, clips);
    emit(fields.repeat, repeats);
    emit(fields.position, positions);
    emit(fields.size, sizes);
}

auto grid_implicit_edge(const Declaration &edge) -> bool {
    return edge.resolved != Resolution::Specified || (edge.grid_name && !edge.grid_line && !edge.grid_span);
}

void grid_shorthand(Vec<Declaration> &output, ref<str> name, ref<str> value, bool important) {
    const bool area = same_keyword(name, "grid-area"_str);
    const bool row = same_keyword(name, "grid-row"_str);
    const P properties[] { area || row ? P::GridRow : P::GridColumn,
                           area ? P::GridColumn : row ? P::GridRowEnd
                                                      : P::GridColumnEnd,
                           P::GridRowEnd,
                           P::GridColumnEnd };
    const unsigned count = area ? 4 : 2;
    const auto first = output.len();
    Tokenizer cursor(value);
    for (unsigned i {}; i < count; ++i) {
        if (!i || cursor.take('/')) {
            auto part = trim(cursor.read_components("/"_str));
            if ((i || !cursor.end()) && resolution(part) != Resolution::Specified) {
                output.truncate(first);
                return;
            }
            declare(output, properties[i], part, important);
            if (output.len() != first + usize(i + 1)) {
                output.truncate(first);
                return;
            }
        } else {
            const auto &start = output[first + usize(i == 3)];
            if (grid_implicit_edge(start))
                output.push({ .property = properties[i], .value = start.value.clone(), .important = important, .grid_name = start.grid_name.clone() });
            else
                output.push({ properties[i], String::make("auto"_str), important });
        }
    }
    if (!cursor.end())
        output.truncate(first);
}

void transition_shorthand(Vec<Declaration> &output, ref<str> value, bool important) {
    if (resolution(value) != Resolution::Specified) {
        for (auto key : { P::TransitionProperty, P::TransitionDuration, P::TransitionDelay, P::TransitionTimingFunction, P::TransitionBehavior })
            declare(output, key, value, important);
    } else
        transition_declarations(output, None(), value, important);
}

void assign_fixed(Vec<Declaration> &output, ref<str> name, ref<str> value, bool important) {
    if (auto property = lookup(name, properties)) {
        declare(output, *property, value, important);
    } else if (same_keyword(name, "animation"_str)) {
        if (resolution(value) == Resolution::Specified)
            animation_declarations(output, None(), value, important);
        else
            for (auto i = unsigned(P::AnimationName); i <= unsigned(P::AnimationTimingFunction); ++i)
                declare(output, P(i), value, important);
    } else if (same_keyword(name, "animation-range"_str)) {
        if (resolution(value) == Resolution::Specified)
            attachment_declarations(output, None(), value, important);
        else
            for (auto property : { P::AnimationRangeStart, P::AnimationRangeEnd })
                declare(output, property, value, important);
    } else if (same_keyword(name, "transition"_str)) {
        transition_shorthand(output, value, important);
    } else if (grid_placement(name)) {
        grid_shorthand(output, name, value, important);
    } else if (same_keyword(name, "flex"_str)) {
        flex_shorthand(output, value, important);
    } else if (same_keyword(name, "flex-flow"_str)) {
        flex_flow(output, value, important);
    } else if (same_keyword(name, "overflow"_str)) {
        const auto list = words(value);
        if (list.is_empty() || list.len() > usize(2))
            return;
        const auto x = list[usize()], y = list[list.len() - usize(1)];
        if (valid(P::OverflowX, x) && valid(P::OverflowY, y) &&
            (list.len() == usize(1) || (resolution(x) == Resolution::Specified && resolution(y) == Resolution::Specified))) {
            declare(output, P::OverflowX, x, important);
            declare(output, P::OverflowY, y, important);
        }
    } else if (same_keyword(name, "grid-template"_str) || same_keyword(name, "grid"_str)) {
        auto rows = value, columns = value;
        if (resolution(value) == Resolution::Specified && !same_keyword(value, "none"_str)) {
            Tokenizer cursor(value);
            rows = trim(cursor.read_components("/"_str));
            if (!cursor.take('/'))
                return;
            columns = trim(cursor.read_components(""_str));
            if (!cursor.end() || resolution(rows) != Resolution::Specified || resolution(columns) != Resolution::Specified)
                return;
        }
        const auto before = output.len();
        declare(output, P::GridTemplateRows, rows, important);
        declare(output, P::GridTemplateColumns, columns, important);
        if (output.len() != before + usize(2))
            output.truncate(before);
        else if (same_keyword(name, "grid"_str)) {
            const bool reset = resolution(value) == Resolution::Specified;
            declare(output, P::GridAutoFlow, reset ? "row"_str : value, important);
            declare(output, P::GridAutoRows, reset ? "auto"_str : value, important);
        }
    } else if (same_keyword(name, "gap"_str) || same_keyword(name, "grid-gap"_str)) {
        const auto list = words(value);
        if (list.is_empty() || list.len() > usize(2))
            return;
        const auto row = list[usize()], column = list[list.len() - usize(1)];
        if (list.len() != usize(1) && (resolution(row) != Resolution::Specified || resolution(column) != Resolution::Specified))
            return;
        const auto before = output.len();
        declare(output, P::RowGap, row, important);
        declare(output, P::ColumnGap, column, important);
        if (output.len() != before + usize(2))
            output.truncate(before);
    } else if (same_keyword(name, "inset"_str)) {
        edges(output, P::Top, value, important);
    } else if (same_keyword(name, "scroll-margin"_str)) {
        edges(output, P::ScrollMarginTop, value, important);
    } else if (same_keyword(name, "scroll-padding"_str)) {
        edges(output, P::ScrollPaddingTop, value, important);
    } else if (same_keyword(name, "margin"_str)) {
        edges(output, P::MarginTop, value, important);
    } else if (same_keyword(name, "padding"_str)) {
        edges(output, P::PaddingTop, value, important);
    } else if (same_keyword(name, "margin-inline"_str) || same_keyword(name, "padding-inline"_str) ||
               same_keyword(name, "margin-block"_str) || same_keyword(name, "padding-block"_str)) {
        const auto list = words(value);
        if (list.is_empty() || list.len() > usize(2))
            return;
        const auto start = list[usize()], end = list[list.len() - usize(1)];
        if (list.len() > usize(1) && (resolution(start) != Resolution::Specified || resolution(end) != Resolution::Specified))
            return;
        const auto property = same_keyword(name, "margin-inline"_str) ? P::MarginInlineStart : same_keyword(name, "margin-block"_str) ? P::MarginBlockStart
                                                                                           : same_keyword(name, "padding-inline"_str) ? P::PaddingInlineStart
                                                                                                                                      : P::PaddingBlockStart;
        const auto before = output.len();
        declare(output, property, start, important);
        declare(output, Property(unsigned(property) + 1), end, important);
        if (output.len() != before + usize(2))
            output.truncate(before);
    } else if (same_keyword(name, "border-radius"_str)) {
        radii(output, value, important);
    } else if (same_keyword(name, "border-width"_str)) {
        edges(output, P::BorderTop, value, important);
    } else if (same_keyword(name, "border-style"_str)) {
        edges(output, P::BorderTopStyle, value, important);
    } else if (same_keyword(name, "border-color"_str)) {
        edges(output, P::BorderTopColor, value, important);
    } else if (same_keyword(name, "border"_str)) {
        border(output, value, important, 0, 4);
    } else if (same_keyword(name, "border-inline"_str) || same_keyword(name, "border-block"_str)) {
        border(output, value, important, same_keyword(name, "border-inline"_str) ? 0 : 2, 2, true);
    } else if (same_keyword(name, "border-inline-start"_str) || same_keyword(name, "border-inline-end"_str)) {
        border(output, value, important, same_keyword(name, "border-inline-start"_str) ? 0 : 1, 1, true);
    } else if (same_keyword(name, "border-block-start"_str) || same_keyword(name, "border-block-end"_str)) {
        border(output, value, important, same_keyword(name, "border-block-start"_str) ? 2 : 3, 1, true);
    } else if (same_keyword(name, "border-top"_str)) {
        border(output, value, important, 0, 1);
    } else if (same_keyword(name, "border-right"_str)) {
        border(output, value, important, 1, 1);
    } else if (same_keyword(name, "border-bottom"_str)) {
        border(output, value, important, 2, 1);
    } else if (same_keyword(name, "border-left"_str)) {
        border(output, value, important, 3, 1);
    } else if (same_keyword(name, "outline"_str)) {
        declare(output, P::OutlineStyle, value, important);
    } else if (same_keyword(name, "background"_str)) {
        image_shorthand(output, value, important, false);
    } else if (same_keyword(name, "mask"_str) || same_keyword(name, "-webkit-mask"_str)) {
        image_shorthand(output, value, important, true);
    } else if (same_keyword(name, "list-style"_str)) {
        for (auto word : words(value))
            if (valid(P::ListStyle, word))
                declare(output, P::ListStyle, word, important);
    } else if (same_keyword(name, "font"_str)) {
        font(output, value, important);
    }
}

auto custom_name(ref<str> name) -> bool {
    return name->len() > usize(2) && name->starts_with("--"_str);
}

auto next_variable(Tokenizer &cursor) -> Option<VariableUse> {
    while (!cursor.end()) {
        if (cursor.peek() == '"' || cursor.peek() == '\'') {
            cursor.quoted();
        } else if (cursor.starts_identifier()) {
            const auto start = cursor.position();
            auto word = cursor.identifier();
            if (word && cursor.take('(')) {
                const bool environment = same_keyword(word->as_str(), "env"_str);
                if (environment || same_keyword(word->as_str(), "var"_str))
                    return Some(VariableUse { start, environment });
            }
            if (cursor.position() == start)
                cursor.advance();
        } else {
            cursor.advance();
        }
    }
    return None();
}

auto environment_value(ref<str> name) -> Option<ref<str>> {
    // The layout viewport currently has no cutouts or occluded edges.
    const ref<str> insets[] { "safe-area-inset-top"_str, "safe-area-inset-right"_str, "safe-area-inset-bottom"_str, "safe-area-inset-left"_str, "safe-area-max-inset-top"_str, "safe-area-max-inset-right"_str, "safe-area-max-inset-bottom"_str, "safe-area-max-inset-left"_str };
    for (auto inset : insets)
        if (name == inset)
            return Some("0px"_str);
    return None();
}

void assign(Vec<Declaration> &output, ref<str> name, ref<str> value, bool important) {
    if (custom_name(name)) {
        output.push({ .property = P::Custom, .value = String::make(value), .important = important, .name = String::make(name) });
        return;
    }
    Tokenizer cursor { value };
    if (!value->contains("("_str) || !next_variable(cursor)) {
        assign_fixed(output, name, value, important);
        return;
    }
    // A shorthand competes in the cascade before its variables are substituted.
    const auto first = output.len();
    assign_fixed(output, name, "initial"_str, important);
    for (auto i = first; i < output.len(); ++i) {
        output[i].name = String::make(name);
        output[i].value = String::make(value);
        output[i].resolved = Resolution::Specified;
    }
}

auto property_declarations(ref<str> name, ref<str> value, bool important) -> Vec<Declaration> {
    Vec<Declaration> result;
    const auto normalized = css::without_comments(value);
    Tokenizer cursor { normalized ? normalized->as_str() : value };
    const auto specified = trim(cursor.read_components(";!{}"_str));
    if (cursor.end() && (!specified->is_empty() || custom_name(name)))
        assign(result, name, specified, important);
    return result;
}

auto feature_condition(Tokenizer &cursor, unsigned depth, bool allow_declaration) -> Option<bool> {
    if (depth > 32)
        return None();
    cursor.skip_space();
    const auto start = cursor.checkpoint();
    auto name = cursor.identifier();
    const bool spaced = cursor.skip_space();
    if (allow_declaration && name && cursor.take(':'))
        return Some(!property_declarations(name->as_str(), cursor.read_components(""_str), false).is_empty());
    const bool negate = name && same_keyword(name->as_str(), "not"_str) && spaced;
    if (!negate)
        cursor.rewind(start);
    Option<bool> result, conjunction;
    for (;;) {
        cursor.skip_space();
        const auto fn = cursor.identifier();
        if (!cursor.take('('))
            return None();
        Tokenizer contents { trim(cursor.read_components(")"_str)) };
        if (!cursor.take(')'))
            return None();
        bool supported {};
        if (!fn)
            supported = feature_condition(contents, depth + 1, true).unwrap_or(false);
        else if (same_keyword(fn->as_str(), "selector"_str))
            supported = supports_selector(contents);
        if (!result)
            result = Some(negate ? !supported : supported);
        else
            *result = *conjunction ? *result && supported : *result || supported;
        cursor.skip_space();
        if (cursor.end())
            return result;
        const auto op = cursor.identifier();
        if (negate || !op || !cursor.skip_space())
            return None();
        const bool and_op = same_keyword(op->as_str(), "and"_str);
        if ((!and_op && !same_keyword(op->as_str(), "or"_str)) || (conjunction && *conjunction != and_op))
            return None();
        conjunction = Some(bool(and_op));
    }
}

auto declarations(Tokenizer &cursor, bool in_rule) -> Vec<Declaration> {
    const auto end = in_rule ? ";}"_str : ";"_str;
    const auto value_end = in_rule ? ";!}"_str : ";!"_str;
    Vec<Declaration> result;
    while (cursor.skip_space(), !cursor.end()) {
        if (in_rule && cursor.take('}'))
            break;
        if (cursor.take(';'))
            continue;

        auto name = cursor.identifier();
        cursor.skip_space();
        if (!name || !cursor.take(':')) {
            cursor.read_components(end);
            cursor.take(';');
            continue;
        }

        const auto value = trim(cursor.read_components(value_end));
        const bool important = cursor.take('!');
        if (important) {
            cursor.skip_space();
            const auto keyword = cursor.identifier();
            cursor.skip_space();
            const bool terminated = cursor.end() || cursor.peek() == ';' || (in_rule && cursor.peek() == '}');
            if (!keyword || !same_keyword(keyword->as_str(), "important"_str) || !terminated) {
                cursor.read_components(end);
                cursor.take(';');
                continue;
            }
        }
        cursor.take(';');
        assign(result, name->as_str(), value, important);
    }
    return result;
}

auto inline_declarations(ref<str> source) -> Vec<Declaration> {
    const auto normalized = css::without_comments(source);
    Tokenizer cursor { normalized ? normalized->as_str() : source };
    return declarations(cursor, false);
}

auto put_property(Vec<Declaration> &entries, Declaration &&entry, bool replace) -> bool {
    for (auto &existing : entries) {
        if (!existing.same_property(entry))
            continue;
        if (!replace && existing.important && !entry.important)
            return false;
        if (existing.value == entry.value && existing.important == entry.important &&
            existing.resolved == entry.resolved && existing.quoted == entry.quoted && existing.name == entry.name)
            return false;
        existing = rstd::move(entry);
        return true;
    }
    entries.push(rstd::move(entry));
    return true;
}

auto inline_properties(ref<str> text) -> Vec<Declaration> {
    auto parsed = inline_declarations(text);
    if (parsed.len() < usize(2))
        return parsed;
    Vec<Declaration> result;
    for (auto &entry : parsed)
        put_property(result, rstd::move(entry), false);
    return result;
}

} // namespace veccss::css

namespace veccss {
using namespace css;

auto supports_declaration(ref<str> property, ref<str> value) -> bool {
    Tokenizer name { property };
    if (!name.identifier() || !name.end())
        return false;
    return !property_declarations(property, value, false).is_empty();
}

auto supports_condition(ref<str> condition) -> bool {
    const auto normalized = css::without_comments(condition);
    Tokenizer cursor { normalized ? normalized->as_str() : condition };
    return feature_condition(cursor, 0, true).unwrap_or(false);
}

auto parse_font(ref<str> value) -> Option<Font> {
    Vec<Declaration> declarations;
    font(declarations, value, false);
    if (declarations.is_empty())
        return None();
    ComputedStyle style;
    const ComputedStyle parent;
    LineHeight metrics;
    for (const auto &declaration : declarations) {
        if (declaration.resolved != Resolution::Specified)
            return None();
        set_property(declaration.property, style, metrics, declaration, parent, parent.font_size);
    }
    return Some(Font { rstd::move(style.font_family), style.font_size, style.font_weight, style.italic, rstd::move(style.font_fallbacks) });
}

} // namespace veccss
