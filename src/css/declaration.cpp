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
    if (auto size = grid_length(word, true))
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
    const auto minimum = grid_length(trim(function.read_components(","_str)));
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

auto parse_features(Declaration &result, ref<str> value) -> bool {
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
        Index enabled = 1;
        if (same_keyword(setting, "off"_str))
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

auto parse_shadows(Declaration &result, ref<str> value) -> bool {
    const bool box = result.property == P::BoxShadow;
    if (same_keyword(value, "none"_str)) {
        result.value = String::make("none"_str);
        return true;
    }
    Tokenizer list { value };
    do {
        Tokenizer cursor { trim(list.read_components(","_str)) };
        SpecifiedShadow shadow;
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
        if (!result.shadows.is_empty())
            result.value.push_str(", "_str);
        if (color) {
            result.value.push_str(*color);
            result.value.push_ascii(' ');
        }
        result.value.push_str(lengths.as_str());
        if (shadow.inset)
            result.value.push_str(" inset"_str);
        result.shadows.push(rstd::move(shadow));
    } while (list.take(','));
    return list.end();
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
    } else if (property == P::FeatureSettings) {
        Declaration result { .property = property, .important = important, .resolved = Resolution::Specified };
        if (parse_features(result, value))
            output.push(rstd::move(result));
    } else if (property == P::BackdropFilter) {
        Declaration result { property, String::make(value), important };
        if (!same_keyword(value, "none"_str)) {
            Tokenizer cursor { value };
            auto function = cursor.identifier();
            if (!function || !same_keyword(function->as_str(), "blur"_str) || !cursor.take('('))
                return;
            const auto arg = trim(cursor.read_components(")"_str));
            if (!cursor.take(')') || !cursor.end())
                return;
            if (arg->is_empty()) {
                result.terms.push(Length {});
            } else if (auto term = length(arg)) {
                if (term->unit == LengthUnit::Percent || term->value < 0)
                    return;
                result.terms.push(Length(*term));
            } else {
                auto calc = calculation(arg);
                if (!calc || calc->is_number())
                    return;
                for (const auto &term : calc->terms)
                    if (term.unit == LengthUnit::Percent)
                        return;
                result.terms = rstd::move(calc->terms);
            }
        }
        output.push(rstd::move(result));
    } else if (property == P::BoxShadow || property == P::TextShadow) {
        Declaration result { .property = property, .important = important, .resolved = Resolution::Specified };
        if (parse_shadows(result, value))
            output.push(rstd::move(result));
    } else if (property == P::AspectRatio) {
        if (auto ratio = aspect_ratio(value))
            output.push({ .property = property, .value = String::make(value), .important = important, .ratio = *ratio });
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
    } else if (property == P::Transform) {
        Declaration result { property, String::make(value), important };
        if (!same_keyword(value, "none"_str)) {
            auto transform = transform_list(value);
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
    } else if (property == P::TransitionDuration || property == P::TransitionDelay) {
        auto time = milliseconds(value);
        if (time && (property == P::TransitionDelay || *time >= 0))
            output.push({ .property = property, .value = String::make(value), .important = important, .number = time });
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
                property == P::BorderRadius || property == P::Indent ||
                (property >= P::Top && property <= P::Left) || (property >= P::ScrollMarginTop && property <= P::PaddingLeft)) &&
               value->contains("("_str)) {
        auto sum = calculation(value);
        if (!sum || (sum->is_number() && property != P::LineHeight))
            return;
        if (property == P::LetterSpacing || (property >= P::ScrollMarginTop && property <= P::ScrollMarginLeft))
            for (const auto &term : sum->terms)
                if (term.has_percentage())
                    return;
        Declaration result { property, String::make(value), important };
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
                if (!box)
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

void edges(Vec<Declaration> &output, Property top, ref<str> value, bool important) {
    const auto list = words(value);
    const auto count = list.len().to_primitive();
    if (!count || count > 4)
        return;
    const usize positions[] { usize(0), usize(count == 1 ? 0 : 1), usize(count >= 3 ? 2 : 0), usize(count == 4 ? 3 : count == 1 ? 0
                                                                                                                                : 1) };
    const auto before = output.len();
    for (unsigned i {}; i < 4; ++i)
        declare(output, Property(static_cast<unsigned>(top) + i), list[positions[i]], important);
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
    constexpr Property fields[] { P::Italic, P::Weight, P::Size, P::LineHeight, P::Family, P::FeatureSettings };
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
    const ref<str> values[] { italic, weight, size, height, families, "normal"_str };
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
                if (clip)
                    return;
                if (!origin) {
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
        if ((after_slash && size.is_empty()) || (!repeat && !image && !origin && !color && !scroll && position.is_empty()))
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
        for (auto key : { P::TransitionProperty, P::TransitionDuration, P::TransitionDelay, P::TransitionTimingFunction })
            declare(output, key, value, important);
        return;
    }
    Option<ref<str>> property, duration, delay, timing;
    for (auto item : words(value)) {
        if (!property && lookup(item, transition_properties))
            property = Some(item);
        else if (!timing && lookup(item, timing_functions))
            timing = Some(item);
        else if (auto ms = milliseconds(item); ms && !delay) {
            if (duration)
                delay = Some(item);
            else if (*ms >= 0)
                duration = Some(item);
            else
                return;
        } else
            return;
    }
    declare(output, P::TransitionProperty, property.unwrap_or("all"_str), important);
    declare(output, P::TransitionDuration, duration.unwrap_or("0s"_str), important);
    declare(output, P::TransitionDelay, delay.unwrap_or("0s"_str), important);
    declare(output, P::TransitionTimingFunction, timing.unwrap_or("ease"_str), important);
}

void assign_fixed(Vec<Declaration> &output, ref<str> name, ref<str> value, bool important) {
    if (auto property = lookup(name, properties)) {
        declare(output, *property, value, important);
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

void serialize_value(String &result, const Declaration &declaration) {
    if (declaration.property == P::FeatureSettings && declaration.resolved == Resolution::Specified)
        return serialize_features(result, declaration.features.as_slice());
    if (declaration.property == P::PathData && declaration.quoted) {
        result.push_str("path("_str);
        serialize_quoted(result, declaration.value.as_str());
        result.push_ascii(')');
        return;
    }
    if (declaration.quoted)
        return serialize_quoted(result, declaration.value.as_str());
    if (declaration.property == P::Family && declaration.resolved == Resolution::Specified) {
        Tokenizer list { declaration.value.as_str() };
        do {
            result.push_str(trim(list.read_components(","_str)));
            if (!list.take(','))
                return;
            result.push_str(", "_str);
        } while (true);
    }
    if (declaration.images.is_empty())
        return result.push_str(declaration.value.as_str());
    for (usize i {}; i < declaration.images.len(); ++i) {
        if (i != usize())
            result.push_str(", "_str);
        const auto &image = declaration.images[i];
        if (image.has_url()) {
            result.push_str("url("_str);
            serialize_quoted(result, image.source.as_str());
            result.push_ascii(')');
        } else
            result.push_str(image.gradient ? image.source.as_str() : "none"_str);
    }
}

auto serialize_declarations(slice<Declaration> entries) -> String {
    String result;
    auto previous = ""_str;
    const Declaration *x {}, *y {};
    for (const auto &entry : entries) {
        if (entry.property == P::OverflowX)
            x = &entry;
        if (entry.property == P::OverflowY)
            y = &entry;
    }
    const bool combine = x && y && x->important == y->important && x->resolved == y->resolved &&
                         x->name.is_empty() && y->name.is_empty();
    for (const auto &entry : entries) {
        if (combine && &entry == y)
            continue;
        if (!entry.name.is_empty() && previous == entry.name.as_str())
            continue;
        previous = entry.name.as_str();
        if (!result.is_empty())
            result.push_ascii(' ');
        const auto name = entry.name.is_empty() ? property_name(entry.property) : entry.name.as_str();
        result.push_str(combine && &entry == x ? "overflow"_str : name);
        result.push_str(": "_str);
        serialize_value(result, entry);
        if (combine && &entry == x && x->value != y->value) {
            result.push_ascii(' ');
            serialize_value(result, *y);
        }
        if (entry.important)
            result.push_str(" !important"_str);
        result.push_ascii(';');
    }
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

StyleDeclaration::State::State(ref<str> text) : source(String::make(text)) {
    auto parsed = inline_declarations(text);
    for (auto &entry : parsed)
        put(rstd::move(entry), false);
}

auto StyleDeclaration::State::get(Property property) const -> const Declaration * {
    for (const auto &entry : entries)
        if (entry.property == property)
            return &entry;
    return nullptr;
}

auto StyleDeclaration::State::put(Declaration entry, bool replace) -> bool {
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

auto StyleDeclaration::State::edit(ref<str> name, ref<str> value, bool important) -> bool {
    Vec<Declaration> changes;
    if (value->is_empty()) {
        assign(changes, name, "initial"_str, false);
        const auto before = entries.len();
        entries.retain([&](const Declaration &entry) {
            for (const auto &change : changes)
                if (entry.same_property(change))
                    return false;
            return true;
        });
        return entries.len() != before;
    }
    changes = property_declarations(name, value, important);
    bool changed {};
    for (auto &entry : changes)
        changed |= put(rstd::move(entry), true);
    return changed;
}

auto StyleDeclaration::State::read(ref<str> name, String *value) const -> bool {
    if (custom_name(name)) {
        for (const auto &entry : entries) {
            if (entry.property != P::Custom || entry.name.as_str() != name)
                continue;
            if (value)
                *value = entry.value.clone();
            return entry.important;
        }
        return false;
    }
    if (auto property = lookup(name, properties)) {
        const auto *entry = get(*property);
        if (value && entry)
            serialize_value(*value, *entry);
        return entry && entry->important;
    }
    Vec<Declaration> expanded;
    assign(expanded, name, "initial"_str, false);
    if (expanded.is_empty())
        return false;
    Vec<const Declaration *> members;
    for (const auto &part : expanded) {
        const auto *entry = get(part.property);
        if (!entry || (!members.is_empty() && entry->important != members[usize()]->important))
            return false;
        members.push(rstd::move(entry));
    }
    const auto important = members[usize()]->important;
    if (!value)
        return important;
    if (grid_placement(name)) {
        *value = grid_shorthand_text(members.len(), [&](usize i) {
            return members[i]->value.as_str();
        },
                                     [&](usize i) {
                                         return grid_implicit_edge(*members[i]);
                                     });
        return important;
    }
    const auto count = shorthand_count(members.len(), [&](unsigned i, unsigned j) {
        return members[usize(i)]->value == members[usize(j)]->value;
    });
    if (count > usize(4))
        return important;
    for (usize i {}; i < count; ++i) {
        if (i != usize())
            value->push_ascii(' ');
        serialize_value(*value, *members[i]);
    }
    return important;
}

StyleDeclaration::StyleDeclaration(ref<str> text) : state_(Box<State>::make(text)) {}
StyleDeclaration::~StyleDeclaration() = default;
StyleDeclaration::StyleDeclaration(StyleDeclaration &&) noexcept = default;
auto StyleDeclaration::operator=(StyleDeclaration &&) noexcept -> StyleDeclaration & = default;
auto StyleDeclaration::len() const -> usize { return state_->entries.len(); }
auto StyleDeclaration::item(usize index) const -> ref<str> {
    if (index >= len())
        return ""_str;
    const auto &entry = state_->entries[index];
    return entry.property == P::Custom ? entry.name.as_str() : property_name(entry.property);
}

auto StyleDeclaration::css_text() const -> String { return serialize_declarations(state_->entries.as_slice()); }
auto StyleDeclaration::property_value(ref<str> name) const -> String {
    String result;
    state_->read(name, &result);
    return result;
}
auto StyleDeclaration::property_important(ref<str> name) const -> bool { return state_->read(name, nullptr); }

} // namespace veccss
