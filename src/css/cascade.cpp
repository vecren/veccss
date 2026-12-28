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
import licolor;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss::css {
static void order_settings(auto &settings) {
    if (settings.len() < usize(2))
        return;
    rstd::slice_::sort_by_key(settings.as_mut_slice().as_mut_ref(), [](const auto &setting) {
        return u32(setting.tag);
    });
    usize count {};
    for (auto setting : settings) {
        if (count != usize() && settings[count - usize(1)].tag == setting.tag)
            --count;
        settings[count++] = setting;
    }
    settings.truncate(count);
}

auto Winner::outranks(const Winner &other) const -> bool {
    return !other.declaration || (rank != other.rank ? rank > other.rank : in_line != other.in_line ? in_line
                                                                       : weight != other.weight     ? weight > other.weight
                                                                       : order != other.order       ? order > other.order
                                                                                                    : position >= other.position);
}

auto Winner::value() const -> ref<str> { return specified() ? declaration->value.as_str() : ""_str; }

auto Winners::target(const Declaration &declaration) -> Winner * {
    if (declaration.property != P::Custom)
        return &element[static_cast<unsigned>(declaration.property)];
    for (auto &winner : variables)
        if (winner.declaration->name == declaration.name)
            return &winner;
    variables.push({});
    return &variables[variables.len() - usize(1)];
}

void Winners::retain_default(const Winner &candidate) {
    for (auto &stored : overridden_defaults) {
        if (candidate.declaration->same_property(*stored.declaration)) {
            if (candidate.outranks(stored))
                stored = candidate;
            return;
        }
    }
    overridden_defaults.push(Winner(candidate));
}

auto Winners::reverted(const Winner &candidate) const -> const Declaration * {
    if (candidate.rank == 0 || candidate.rank == 6)
        return nullptr;
    for (const auto &stored : overridden_defaults)
        if (candidate.declaration->same_property(*stored.declaration))
            return stored.declaration;
    return nullptr;
}

void offer(Cascade &cascade, const Vec<Declaration> &declarations, unsigned origin, Specificity weight,
           bool in_line, usize order, PseudoElement pseudo) {
    Winners *winners = &cascade;
    if (pseudo != PseudoElement::None) {
        auto &slot = cascade.parts[unsigned(pseudo)];
        if (!slot)
            slot = Some(Box<Winners>::make());
        winners = &**slot;
    }
    unsigned position {};
    for (const auto &declaration : declarations) {
        auto *target = winners->target(declaration);
        auto &winner = *target;
        const unsigned rank = origin == 0 && declaration.important ? 6
                              : origin == 2                        ? (declaration.important ? 4 : 3)
                              : origin == 3                        ? (declaration.important ? 5 : 2)
                                                                   : origin;
        const Winner candidate { &declaration, weight, rank, in_line, order, position++ };
        if (winner.declaration && (rank == 0) != (winner.rank == 0))
            winners->retain_default(rank == 0 ? candidate : winner);
        if (candidate.outranks(winner))
            winner = candidate;
    }
}

namespace {
auto resolved_components(ref<str> text, Color inherited_color, Color current_color, bool foreground, RgbSpace space) -> Option<ColorComponents> {
    auto convert = [](Color source) {
        return licolor::css::Color { licolor::css::Space::Srgb,
                                     { f64(source.red / 255.0), f64(source.green / 255.0), f64(source.blue / 255.0) },
                                     f64(source.alpha / 255.0) };
    };
    auto parsed = licolor::css::parse_color(text);
    if (parsed.is_err())
        return None();
    auto value = licolor::css::resolve(parsed.unwrap(), { .current_color = Some(convert(current_color)), .inherited_color = Some(convert(inherited_color)), .for_color_property = foreground });
    if (value.is_err())
        return None();
    const auto rgb = licolor::css::convert(value.unwrap(), space == RgbSpace::DisplayP3 ? licolor::css::Space::DisplayP3 : licolor::css::Space::Srgb);
    return Some(ColorComponents { rgb.channels[0].to_primitive(), rgb.channels[1].to_primitive(), rgb.channels[2].to_primitive(), rgb.alpha.to_primitive() });
}

auto resolved_color(ref<str> text, Color inherited_color, Color current_color, bool foreground = false) -> Option<Color> {
    auto result = resolved_components(text, inherited_color, current_color, foreground, RgbSpace::Srgb);
    return result ? Some(result->rgba8()) : None<Color>();
}

auto mask_layer(ComputedStyle &style) -> MaskLayer & {
    if (!style.mask)
        style.mask = Some(Box<MaskLayer>::make());
    return **style.mask;
}

auto scroll_length(ComputedStyle &style, Property property) -> Length & {
    if (!style.scroll_spacing)
        style.scroll_spacing = Some(Box<ScrollSpacing>::make());
    return scroll_edge(**style.scroll_spacing, property);
}

} // namespace

void copy_property(Property property, ComputedStyle &style, LineHeight &metadata, const ComputedStyle &other,
                   const LineHeight &other_metadata) {
    switch (property) {
    case P::Display:
        style.display = other.display;
        style.webkit_box = other.webkit_box;
        break;
    case P::WebkitBoxOrient:
        style.webkit_vertical = other.webkit_vertical;
        break;
    case P::LineClamp:
        style.line_clamp = other.line_clamp;
        break;
    case P::WebkitLineClamp:
        style.webkit_line_clamp = other.webkit_line_clamp;
        break;
    case P::BorderCollapse:
        style.border_collapse = other.border_collapse;
        break;
    case P::CaptionSide:
        style.caption_bottom = other.caption_bottom;
        break;
    case P::TableLayout:
        style.fixed_table = other.fixed_table;
        break;
    case P::BorderSpacing:
        style.border_spacing = other.border_spacing;
        break;
    case P::BoxSizing:
        style.border_box = other.border_box;
        break;
    case P::Visibility:
        style.visibility = other.visibility;
        break;
    case P::PointerEvents:
        style.pointer_events = other.pointer_events;
        break;
    case P::Position:
        style.position = other.position;
        break;
    case P::Float:
        style.floating = other.floating;
        break;
    case P::MinWidth:
        style.min_width = other.min_width;
        break;
    case P::MinHeight:
        style.min_height = other.min_height;
        break;
    case P::Top:
        style.inset.top = other.inset.top;
        break;
    case P::Right:
        style.inset.right = other.inset.right;
        break;
    case P::Bottom:
        style.inset.bottom = other.inset.bottom;
        break;
    case P::Left:
        style.inset.left = other.inset.left;
        break;
    case P::Order:
        style.order = other.order;
        break;
    case P::ZIndex:
        style.z_index = other.z_index;
        style.z_auto = other.z_auto;
        break;
    case P::OverflowX:
        style.overflow_x = other.overflow_x;
        break;
    case P::OverflowY:
        style.overflow_y = other.overflow_y;
        break;
    case P::OverflowClipMargin:
        style.overflow_clip_margin = other.overflow_clip_margin;
        break;
    case P::TextOverflow:
        style.text_overflow = other.text_overflow;
        break;
    case P::Translate:
        if (other.translate)
            style.translate = Some(Box<Translate>::make(**other.translate));
        break;
    case P::Rotate:
        style.rotate = other.rotate;
        break;
    case P::Scale:
        style.scale = other.scale;
        break;
    case P::Transform:
        if (other.transform)
            style.transform = Some(Box<TransformList>::make(**other.transform));
        break;
    case P::TransformOrigin:
        style.transform_origin_x = other.transform_origin_x;
        style.transform_origin_y = other.transform_origin_y;
        break;
    case P::Opacity:
        style.opacity = other.opacity;
        break;
    case P::TransitionProperty:
    case P::TransitionDelay:
    case P::TransitionDuration:
    case P::TransitionBehavior:
    case P::TransitionTimingFunction: {
        auto &destination = style.transition;
        const auto &source = other.transition;
        if (property == P::TransitionProperty)
            destination.property = source.property;
        if (property == P::TransitionDelay)
            destination.delay_ms = source.delay_ms;
        if (property == P::TransitionDuration)
            destination.duration_ms = source.duration_ms;
        if (property == P::TransitionBehavior)
            destination.discrete = source.discrete;
        if (property == P::TransitionTimingFunction)
            destination.timing = source.timing;
        if (destination.lists || source.lists) {
            if (!destination.lists)
                destination.lists = Some(Box<TransitionLists>::make());
            if (property == P::TransitionTimingFunction)
                (**destination.lists).curves = source.lists ? (**source.lists).curves.clone() : EasingList {};
            else {
                const auto member = transition_member(property);
                (**destination.lists).*member = source.lists ? ((**source.lists).*member).clone() : TransitionList {};
            }
        }
        break;
    }
    case P::AnimationName:
    case P::AnimationDuration:
    case P::AnimationDelay:
    case P::AnimationIterationCount:
    case P::AnimationDirection:
    case P::AnimationFillMode:
    case P::AnimationTimeline:
    case P::AnimationRangeStart:
    case P::AnimationRangeEnd:
    case P::AnimationComposition:
    case P::AnimationPlayState: {
        const auto member = animation_member(property);
        if (other.animation || style.animation) {
            if (!style.animation)
                style.animation = Some(Box<AnimationStyle>::make());
            (**style.animation).*member = other.animation ? ((**other.animation).*member).clone() : AnimationList {};
        }
        break;
    }
    case P::AnimationTimingFunction:
        style.animation_timing = other.animation_timing.clone();
        break;
    case P::FlexDirection:
        style.flex.direction = other.flex.direction;
        break;
    case P::FlexWrap:
        style.flex.wrap = other.flex.wrap;
        style.flex.wrap_reverse = other.flex.wrap_reverse;
        break;
    case P::FlexGrow:
        style.flex.grow = other.flex.grow;
        break;
    case P::FlexShrink:
        style.flex.shrink = other.flex.shrink;
        break;
    case P::FlexBasis:
        style.flex.basis = other.flex.basis;
        style.flex.content_basis = other.flex.content_basis;
        break;
    case P::GridRow:
        style.grid.row = other.grid.row;
        style.grid.row_name = other.grid.row_name.clone();
        style.grid.row_start_span = other.grid.row_start_span;
        break;
    case P::GridRowEnd:
        style.grid.row_end = other.grid.row_end;
        style.grid.row_end_name = other.grid.row_end_name.clone();
        style.grid.row_end_span = other.grid.row_end_span;
        break;
    case P::GridColumn:
        style.grid.column = other.grid.column;
        style.grid.column_name = other.grid.column_name.clone();
        style.grid.column_start_span = other.grid.column_start_span;
        break;
    case P::GridColumnEnd:
        style.grid.column_end = other.grid.column_end;
        style.grid.column_end_name = other.grid.column_end_name.clone();
        style.grid.column_end_span = other.grid.column_end_span;
        break;
    case P::GridAutoFlow:
        style.grid.auto_flow = other.grid.auto_flow;
        break;
    case P::GridAutoRows:
        style.grid.auto_rows = other.grid.auto_rows.clone();
        break;
    case P::GridTemplateRows:
        style.grid.rows = other.grid.rows.clone();
        style.grid.row_repeat = other.grid.row_repeat;
        style.grid.row_lines = other.grid.row_lines.clone();
        break;
    case P::GridTemplateColumns:
        style.grid.columns = other.grid.columns.clone();
        style.grid.column_repeat = other.grid.column_repeat;
        style.grid.column_lines = other.grid.column_lines.clone();
        break;
    case P::AlignContent:
        style.flex.align_content = other.flex.align_content;
        break;
    case P::JustifyContent:
        style.flex.justify = other.flex.justify;
        break;
    case P::JustifyItems:
        style.grid.justify_items = other.grid.justify_items;
        break;
    case P::JustifySelf:
        style.grid.justify_self = other.grid.justify_self;
        break;
    case P::AlignSelf:
        style.flex.align_self = other.flex.align_self;
        break;
    case P::AlignItems:
        style.flex.align = other.flex.align;
        break;
    case P::RowGap:
        style.flex.row_gap = other.flex.row_gap;
        break;
    case P::ColumnGap:
        style.flex.column_gap = other.flex.column_gap;
        break;
    case P::TextFillColor:
        style.text_fill_color = other.text_fill_color;
        break;
    case P::Color:
        style.color = other.color;
        break;
    case P::Fill:
        style.fill = other.fill;
        break;
    case P::Stroke:
        style.stroke = other.stroke;
        break;
    case P::PathData:
        style.svg_path = other.svg_path.clone();
        break;
    case P::Background:
        style.background = other.background;
        break;
    case P::BorderTopColor:
    case P::BorderRightColor:
    case P::BorderBottomColor:
    case P::BorderLeftColor: {
        const auto side = unsigned(property) - unsigned(P::BorderTopColor);
        style.border_side_colors[side] = Some(other.border_color_at(side));
        break;
    }
    case P::BorderTopLeftRadius:
    case P::BorderTopRightRadius:
    case P::BorderBottomRightRadius:
    case P::BorderBottomLeftRadius: {
        const auto corner = unsigned(property) - unsigned(P::BorderTopLeftRadius);
        style.border_radius[corner] = other.border_radius[corner];
        break;
    }
    case P::BackdropFilter:
        style.backdrop_blur = other.backdrop_blur;
        break;
    case P::Filter:
        style.filters = other.filters.clone();
        break;
    case P::BoxShadow:
        style.box_shadows = other.box_shadows.clone();
        break;
    case P::TextShadow:
        style.text_shadows = other.text_shadows.clone();
        break;
    case P::Width:
        style.width = other.width;
        break;
    case P::Height:
        style.height = other.height;
        break;
    case P::MaxWidth:
        style.max_width = other.max_width.clone();
        break;
    case P::MaxHeight:
        style.max_height = other.max_height.clone();
        break;
    case P::AspectRatio:
        style.aspect_ratio = other.aspect_ratio;
        style.aspect_ratio_fallback = other.aspect_ratio_fallback;
        break;
    case P::ObjectFit:
        style.object_fit = other.object_fit;
        break;
    case P::ObjectPosition:
        style.object_position = other.object_position;
        break;
    case P::ImageRendering:
        style.image_rendering = other.image_rendering;
        break;
    case P::Contain:
        style.contained = other.contained;
        break;
    case P::WillChange:
        style.will_change = other.will_change.clone();
        break;
    case P::OutlineStyle:
        style.focus_outline = other.focus_outline;
        break;
    case P::BackgroundOrigin:
        style.background_origins = other.background_origins.clone();
        break;
    case P::BackgroundClip:
        style.background_clips = other.background_clips.clone();
        break;
    case P::BackgroundImage:
        style.background_images = copy_images(other.background_images.as_slice());
        break;
    case P::BackgroundPosition:
        style.background_positions.clear();
        for (const auto &value : other.background_positions)
            style.background_positions.push(ObjectPosition(value));
        break;
    case P::BackgroundSize:
        style.background_sizes.clear();
        for (const auto &value : other.background_sizes)
            style.background_sizes.push(BackgroundSize(value));
        break;
    case P::BackgroundRepeat:
        style.background_repeats = other.background_repeats.clone();
        break;
    case P::MaskImage:
        if (other.mask)
            mask_layer(style).image = (*other.mask)->image.clone();
        break;
    case P::MaskOrigin:
        if (other.mask)
            mask_layer(style).geometry.origin = (*other.mask)->geometry.origin;
        break;
    case P::MaskClip:
        if (other.mask)
            mask_layer(style).geometry.clip = (*other.mask)->geometry.clip;
        break;
    case P::MaskRepeat:
        if (other.mask)
            mask_layer(style).geometry.repeat = (*other.mask)->geometry.repeat;
        break;
    case P::MaskPosition:
        if (other.mask)
            mask_layer(style).geometry.position = (*other.mask)->geometry.position;
        break;
    case P::MaskSize:
        if (other.mask)
            mask_layer(style).geometry.size = (*other.mask)->geometry.size;
        break;
    case P::Indent:
        style.text_indent = other.text_indent;
        break;
    case P::ScrollMarginTop:
    case P::ScrollMarginRight:
    case P::ScrollMarginBottom:
    case P::ScrollMarginLeft:
    case P::ScrollPaddingTop:
    case P::ScrollPaddingRight:
    case P::ScrollPaddingBottom:
    case P::ScrollPaddingLeft:
        scroll_length(style, property) = scroll_edge(other.scroll_edges(), property);
        break;
    case P::MarginTop:
        style.margin.top = other.margin.top;
        break;
    case P::MarginRight:
        style.margin.right = other.margin.right;
        break;
    case P::MarginBottom:
        style.margin.bottom = other.margin.bottom;
        break;
    case P::MarginLeft:
        style.margin.left = other.margin.left;
        break;
    case P::PaddingTop:
        style.padding.top = other.padding.top;
        break;
    case P::PaddingRight:
        style.padding.right = other.padding.right;
        break;
    case P::PaddingBottom:
        style.padding.bottom = other.padding.bottom;
        break;
    case P::PaddingLeft:
        style.padding.left = other.padding.left;
        break;
    case P::BorderTop:
        style.border_width.top = other.border_width.top;
        break;
    case P::BorderRight:
        style.border_width.right = other.border_width.right;
        break;
    case P::BorderBottom:
        style.border_width.bottom = other.border_width.bottom;
        break;
    case P::BorderLeft:
        style.border_width.left = other.border_width.left;
        break;
    case P::BorderTopStyle:
    case P::BorderRightStyle:
    case P::BorderBottomStyle:
    case P::BorderLeftStyle:
        style.border_style[border_index(property)] = other.border_style[border_index(property)];
        break;
    case P::FeatureSettings:
        style.font_features = other.font_features.clone();
        break;
    case P::VariationSettings:
        style.font_variations = other.font_variations.clone();
        break;
    case P::Family:
        style.font_family = other.font_family.clone();
        style.font_fallbacks = other.font_fallbacks.clone();
        break;
    case P::Size:
        style.font_size = other.font_size;
        break;
    case P::Weight:
        style.font_weight = other.font_weight;
        break;
    case P::Italic:
        style.italic = other.italic;
        style.oblique = other.oblique;
        style.oblique_angle = other.oblique_angle;
        break;
    case P::LetterSpacing:
        style.letter_spacing = other.letter_spacing;
        break;
    case P::LineHeight:
        metadata.line_factor = other_metadata.line_factor;
        style.normal_line_height = other.normal_line_height;
        style.line_height = metadata.line_factor < 0 ? other.line_height : metadata.line_factor * style.font_size;
        break;
    case P::OverflowWrap:
        style.overflow_wrap = other.overflow_wrap;
        break;
    case P::WhiteSpace:
        style.white_space = other.white_space;
        break;
    case P::Align:
        style.text_align = other.text_align;
        break;
    case P::ContainerType:
        style.container_type = other.container_type;
        break;
    case P::WritingMode:
        style.writing_mode = other.writing_mode;
        break;
    case P::Direction:
        style.direction = other.direction;
        break;
    case P::VerticalAlign:
        style.vertical_align = other.vertical_align;
        style.vertical_shift = other.vertical_shift;
        break;
    case P::Decoration:
        style.underline = other.underline;
        style.strike = other.strike;
        break;
    case P::ListStyle:
        style.list_style = other.list_style;
        break;
    case P::Clear:
        style.clear = other.clear;
        break;
    case P::Content:
    default:
        break;
    }
}

void set_property(Property property, ComputedStyle &style, LineHeight &metadata, const Declaration &declaration,
                  const ComputedStyle &parent, Scalar root_em, const Computation &context) {
    const auto value = declaration.value.as_str();
    const auto em_size = property == P::Size ? parent.font_size : style.font_size;
    auto dimension = [&] {
        if (!declaration.terms.is_empty()) {
            auto result = computed_sum(declaration.terms.as_slice(), em_size, root_em, context);
            const bool signed_length = (property >= P::MarginTop && property <= P::MarginLeft) ||
                                       (property >= P::ScrollMarginTop && property <= P::ScrollMarginLeft) ||
                                       (property >= P::Top && property <= P::Left) || property == P::Indent ||
                                       property == P::LetterSpacing;
            if (!signed_length && result.unit == LengthUnit::Px)
                result.value = rstd::cmp::max(0., result.value);
            return result;
        }
        return computed_length(length(value, true).unwrap(), em_size, root_em, context);
    };
    auto font_length = [&] {
        return rstd::cmp::max(0., dimension().used(em_size, em_size));
    };
    auto border_width = [&] {
        return computed_length(as_border_width(value).unwrap(), style.font_size, root_em, context);
    };
    auto computed_position = [&](ObjectPosition position) {
        position.x.offset = computed_length(position.x.offset, style.font_size, root_em, context);
        position.y.offset = computed_length(position.y.offset, style.font_size, root_em, context);
        return position;
    };
    auto computed_size = [&](BackgroundSize size) {
        size.width = computed_length(size.width, style.font_size, root_em, context);
        size.height = computed_length(size.height, style.font_size, root_em, context);
        return size;
    };
    switch (property) {
    case P::Display:
        style.display = lookup(value, displays).unwrap();
        style.webkit_box = same_keyword(value, "-webkit-box"_str) || same_keyword(value, "-webkit-inline-box"_str);
        break;
    case P::WebkitBoxOrient:
        style.webkit_vertical = same_keyword(value, "vertical"_str);
        break;
    case P::LineClamp:
    case P::WebkitLineClamp:
        (property == P::LineClamp ? style.line_clamp : style.webkit_line_clamp) = Index(integer(value).unwrap_or(0));
        break;
    case P::BorderCollapse:
        style.border_collapse = lookup(value, border_collapse).unwrap();
        break;
    case P::CaptionSide:
        style.caption_bottom = lookup(value, caption_side).unwrap();
        break;
    case P::TableLayout:
        style.fixed_table = lookup(value, table_layout).unwrap();
        break;
    case P::BorderSpacing: {
        const auto &terms = declaration.terms;
        style.border_spacing = {
            computed_length(terms[usize()], style.font_size, root_em, context).value,
            computed_length(terms[terms.len() - usize(1)], style.font_size, root_em, context).value
        };
        break;
    }
    case P::BoxSizing:
        style.border_box = lookup(value, box_sizing).unwrap();
        break;
    case P::Visibility:
        style.visibility = lookup(value, visibilities).unwrap();
        break;
    case P::PointerEvents:
        style.pointer_events = !same_keyword(value, "none"_str);
        break;
    case P::Position:
        style.position = lookup(value, positions).unwrap();
        break;
    case P::Float:
        style.floating = lookup(value, float_sides).unwrap();
        break;
    case P::MinWidth:
        style.min_width = dimension();
        break;
    case P::MinHeight:
        style.min_height = dimension();
        break;
    case P::Top:
        style.inset.top = dimension();
        break;
    case P::Right:
        style.inset.right = dimension();
        break;
    case P::Bottom:
        style.inset.bottom = dimension();
        break;
    case P::Left:
        style.inset.left = dimension();
        break;
    case P::Order:
        style.order = integer(value).unwrap();
        break;
    case P::ZIndex:
        style.z_auto = same_keyword(value, "auto"_str);
        style.z_index = style.z_auto ? 0 : integer(value).unwrap();
        break;
    case P::OverflowX:
        style.overflow_x = lookup(value, overflows).unwrap();
        break;
    case P::OverflowY:
        style.overflow_y = lookup(value, overflows).unwrap();
        break;
    case P::OverflowClipMargin:
        style.overflow_clip_margin = { declaration.clip_box, computed_sum(declaration.terms.as_slice(), style.font_size, root_em, context).value };
        break;
    case P::TextOverflow:
        style.text_overflow = lookup(value, text_overflows).unwrap();
        break;
    case P::Scale:
        if (declaration.transform) {
            const auto &matrix = (*declaration.transform)->linear;
            style.scale = Some(Scale { matrix.a, matrix.d, (*declaration.transform)->scale_z });
        }
        break;
    case P::Rotate:
        if (declaration.transform) {
            const auto &rotate = **declaration.transform;
            style.rotate = Some(Rotation { rotate.degrees, rotate.linear });
        }
        break;
    case P::Translate:
    case P::Transform:
        if (declaration.transform) {
            const auto &transform = **declaration.transform;
            auto sum = [&](const Vec<Length> &terms) {
                return computed_sum(terms.as_slice(), em_size, root_em, context);
            };
            if (property == P::Translate)
                style.translate = Some(Box<Translate>::make(Translate { sum(transform.x), sum(transform.y) }));
            else
                style.transform = Some(Box<TransformList>::make(TransformList { transform.linear, sum(transform.x), sum(transform.y), sum(transform.x_from_y), sum(transform.y_from_x), transform.scale_z, transform.rotation }));
        }
        break;
    case P::TransformOrigin:
        style.transform_origin_x = computed_length(declaration.terms[usize()], em_size, root_em, context);
        style.transform_origin_y = computed_length(declaration.terms[usize(1)], em_size, root_em, context);
        break;
    case P::Opacity:
        style.opacity = *declaration.number;
        break;
    case P::TransitionProperty:
    case P::TransitionDelay:
    case P::TransitionBehavior:
    case P::TransitionDuration: {
        auto values = declaration.transitions.clone();
        if (!declaration.numbers.is_empty()) {
            Vec<TransitionItem> items;
            for (const auto &item : **values)
                items.push({ item.transition });
            for (const auto &number : declaration.numbers) {
                auto &entry = items[number.index].transition;
                const auto ms = number.evaluate(em_size, root_em, context);
                if (property == P::TransitionDelay)
                    entry.delay_ms = ms;
                else
                    entry.duration_ms = rstd::cmp::max(0., ms);
            }
            values = Some(rstd::sync::Arc<Vec<TransitionItem>>::make(rstd::move(items)));
        }
        const auto &list = **values;
        const auto &item = list[usize()];
        auto &current = style.transition;
        if (property == P::TransitionProperty)
            current.property = item.transition.property;
        else if (property == P::TransitionDelay)
            current.delay_ms = item.transition.delay_ms;
        else if (property == P::TransitionBehavior)
            current.discrete = item.transition.discrete;
        else
            current.duration_ms = item.transition.duration_ms;
        if (list.len() > usize(1) || (property == P::TransitionProperty && !item.name.is_empty())) {
            if (!current.lists)
                current.lists = Some(Box<TransitionLists>::make());
            (**current.lists).*transition_member(property) = rstd::move(values);
        }
        break;
    }
    case P::AnimationName:
    case P::AnimationDuration:
    case P::AnimationDelay:
    case P::AnimationIterationCount:
    case P::AnimationDirection:
    case P::AnimationFillMode:
    case P::AnimationTimeline:
    case P::AnimationRangeStart:
    case P::AnimationRangeEnd:
    case P::AnimationComposition:
    case P::AnimationPlayState: {
        if (!style.animation)
            style.animation = Some(Box<AnimationStyle>::make());
        auto values = declaration.animation.clone();
        if (property >= P::AnimationTimeline && property <= P::AnimationRangeEnd)
            values = computed_attachments(values, em_size, root_em, context);
        if (!declaration.numbers.is_empty()) {
            Vec<AnimationSettings> items;
            for (const auto &item : **values)
                items.push({ .duration_auto = item.duration_auto, .timing = item.timing });
            for (const auto &number : declaration.numbers) {
                auto &entry = items[number.index].timing;
                const auto n = number.evaluate(em_size, root_em, context);
                if (property == P::AnimationDelay)
                    entry.delay_ms = n;
                else if (property == P::AnimationIterationCount)
                    entry.iterations = Some(rstd::cmp::max(0., n));
                else
                    entry.duration_ms = rstd::cmp::max(0., n);
            }
            values = Some(rstd::sync::Arc<Vec<AnimationSettings>>::make(rstd::move(items)));
        }
        (**style.animation).*animation_member(property) = rstd::move(values);
        break;
    }
    case P::TransitionTimingFunction:
    case P::AnimationTimingFunction: {
        auto values = declaration.easing.clone();
        if (!declaration.numbers.is_empty()) {
            auto curves = (**values).clone();
            for (const auto &number : declaration.numbers)
                curves[number.index / usize(4)].arguments[(number.index % usize(4)).to_primitive()] = number.evaluate(em_size, root_em, context);
            for (auto &curve : curves)
                curve = curve.computed();
            values = Some(rstd::sync::Arc<Vec<Easing>>::make(rstd::move(curves)));
        }
        if (property == P::TransitionTimingFunction) {
            style.transition.timing = (**values)[usize()];
            if ((**values).len() > usize(1)) {
                if (!style.transition.lists)
                    style.transition.lists = Some(Box<TransitionLists>::make());
                (**style.transition.lists).curves = rstd::move(values);
            }
        } else
            style.animation_timing = rstd::move(values);
        break;
    }
    case P::FlexDirection:
        style.flex.direction = lookup(value, flex_directions).unwrap();
        break;
    case P::FlexWrap: {
        const auto wrap = lookup(value, flex_wrap).unwrap();
        style.flex.wrap = wrap != Wrap::None;
        style.flex.wrap_reverse = wrap == Wrap::Reverse;
        break;
    }
    case P::FlexGrow:
        style.flex.grow = nonnegative_number(value).unwrap();
        break;
    case P::FlexShrink:
        style.flex.shrink = nonnegative_number(value).unwrap();
        break;
    case P::FlexBasis:
        style.flex.content_basis = same_keyword(value, "content"_str);
        style.flex.basis = style.flex.content_basis ? Length { 0, LengthUnit::Auto } : dimension();
        break;
    case P::GridRow:
        style.grid.row = declaration.grid_line;
        style.grid.row_name = declaration.grid_name.clone();
        style.grid.row_start_span = declaration.grid_span;
        break;
    case P::GridRowEnd:
        style.grid.row_end = declaration.grid_line;
        style.grid.row_end_name = declaration.grid_name.clone();
        style.grid.row_end_span = declaration.grid_span;
        break;
    case P::GridColumn:
        style.grid.column = declaration.grid_line;
        style.grid.column_name = declaration.grid_name.clone();
        style.grid.column_start_span = declaration.grid_span;
        break;
    case P::GridColumnEnd:
        style.grid.column_end = declaration.grid_line;
        style.grid.column_end_name = declaration.grid_name.clone();
        style.grid.column_end_span = declaration.grid_span;
        break;
    case P::GridAutoFlow:
        style.grid.auto_flow = declaration.grid_flow;
        break;
    case P::GridAutoRows:
    case P::GridTemplateRows:
    case P::GridTemplateColumns: {
        auto resolve_track = [&](GridTrack &track) {
            auto resolve = [&](Length &size) {
                if (size.unit == LengthUnit::Auto)
                    return;
                const Length terms[] { size };
                size = computed_sum(slice<Length>::from_array(terms), style.font_size, root_em, context);
            };
            resolve(track.size);
            if (track.maximum)
                resolve(*track.maximum);
        };
        if (property == P::GridAutoRows) {
            style.grid.auto_rows = declaration.tracks[usize()].clone();
            resolve_track(style.grid.auto_rows);
            break;
        }
        (property == P::GridTemplateRows ? style.grid.row_repeat : style.grid.column_repeat) = declaration.grid_repeat;
        (property == P::GridTemplateRows ? style.grid.row_lines : style.grid.column_lines) = declaration.grid_lines.clone();
        auto &tracks = property == P::GridTemplateRows ? style.grid.rows : style.grid.columns;
        tracks = declaration.tracks.clone();
        for (auto &track : tracks)
            resolve_track(track);
        break;
    }
    case P::AlignContent:
        style.flex.align_content = lookup(value, justify_contents).unwrap();
        break;
    case P::JustifyContent:
        style.flex.justify = lookup(value, justify_contents).unwrap();
        break;
    case P::JustifyItems:
        style.grid.justify_items = lookup(value, align_items);
        break;
    case P::JustifySelf:
        style.grid.justify_self = lookup(value, align_items);
        break;
    case P::AlignSelf:
        style.flex.align_self = lookup(value, align_items);
        break;
    case P::AlignItems:
        style.flex.align = lookup(value, align_items).unwrap();
        break;
    case P::RowGap:
        style.flex.row_gap = dimension();
        break;
    case P::ColumnGap:
        style.flex.column_gap = dimension();
        break;
    case P::TextFillColor:
        style.text_fill_color = same_keyword(value, "currentcolor"_str) ? None<Color>() : resolved_color(value, parent.color, style.color);
        break;
    case P::Color:
        style.color = resolved_color(value, parent.color, style.color, true).unwrap_or(style.color);
        break;
    case P::PathData:
        style.svg_path = declaration.quoted ? declaration.value.clone() : String {};
        break;
    case P::Fill:
    case P::Stroke: {
        auto &paint = property == P::Fill ? style.fill : style.stroke;
        if (same_keyword(value, "none"_str))
            paint = {};
        else if (same_keyword(value, "currentcolor"_str))
            paint = { SvgPaint::Kind::CurrentColor };
        else if (auto color = resolved_color(value, parent.color, style.color))
            paint = { SvgPaint::Kind::Solid, *color };
        break;
    }
    case P::Background:
        style.background = resolved_color(value, parent.color, style.color).unwrap_or(style.color);
        break;
    case P::BorderTopColor:
    case P::BorderRightColor:
    case P::BorderBottomColor:
    case P::BorderLeftColor:
        style.border_side_colors[unsigned(property) - unsigned(P::BorderTopColor)] =
            resolved_color(value, parent.color, style.color);
        break;
    case P::BorderTopLeftRadius:
    case P::BorderTopRightRadius:
    case P::BorderBottomRightRadius:
    case P::BorderBottomLeftRadius: {
        const auto axis = [&](usize index) {
            const Length term[] { declaration.terms[index] };
            auto length = computed_sum(slice<Length>::from_array(term), em_size, root_em, context);
            if (length.unit == LengthUnit::Px)
                length.value = rstd::cmp::max(0., length.value);
            return length;
        };
        const auto x = axis(usize());
        style.border_radius[unsigned(property) - unsigned(P::BorderTopLeftRadius)] = { x, declaration.terms.len() == usize(1) ? x : axis(usize(1)) };
    } break;
    case P::BackdropFilter:
        style.backdrop_blur = same_keyword(value, "none"_str) ? None<Scalar>() : Some(rstd::cmp::max(0., dimension().used(0, style.font_size)));
        break;
    case P::Filter:
    case P::BoxShadow:
    case P::TextShadow: {
        const auto px = [&](const Length &term) {
            const Length terms[] { term };
            return computed_sum(slice<Length>::from_array(terms), em_size, root_em, context).value;
        };
        if (property == P::Filter) {
            Vec<FilterOperation> operations;
            if (declaration.filters)
                for (const auto &filter : **declaration.filters)
                    operations.push({ filter.kind, rstd::cmp::max(0., px(filter.sigma)), { px(filter.x), px(filter.y) }, filter.color, filter.amount });
            style.filters = FilterList(rstd::move(operations));
            break;
        }
        auto &shadows = property == P::BoxShadow ? style.box_shadows : style.text_shadows;
        shadows.reserve(declaration.shadows.len());
        for (const auto &shadow : declaration.shadows) {
            const auto &v = shadow.lengths;
            shadows.push({ { px(v[0]), px(v[1]) }, rstd::cmp::max(0., px(v[2])), px(v[3]), shadow.color, shadow.inset });
        }
        break;
    }
    case P::Width:
    case P::Height: {
        auto &size = property == P::Width ? style.width : style.height;
        if (auto intrinsic = intrinsic_width(value))
            size = *intrinsic;
        else
            size = dimension();
        break;
    }
    case P::MaxWidth:
        style.max_width = same_keyword(value, "none"_str) ? None<Length>() : Some(dimension());
        break;
    case P::MaxHeight:
        style.max_height = same_keyword(value, "none"_str) ? None<Length>() : Some(dimension());
        break;
    case P::AspectRatio:
        style.aspect_ratio = declaration.ratio.value > 0 ? Some(Scalar(declaration.ratio.value)) : None<Scalar>();
        style.aspect_ratio_fallback = declaration.ratio.fallback;
        break;
    case P::ObjectFit:
        style.object_fit = lookup(value, object_fits).unwrap();
        break;
    case P::ObjectPosition:
        style.object_position = computed_position(object_position(value, property).unwrap());
        break;
    case P::ImageRendering:
        style.image_rendering = lookup(value, image_renderings).unwrap();
        break;
    case P::Contain:
        style.contained = declaration.containment;
        break;
    case P::WillChange:
        style.will_change = declaration.will_change.clone();
        break;
    case P::OutlineStyle:
        style.focus_outline = same_keyword(value, "auto"_str);
        break;
    case P::BackgroundOrigin:
    case P::BackgroundClip: {
        auto &boxes = property == P::BackgroundClip ? style.background_clips : style.background_origins;
        boxes.clear();
        for (const auto &layer : **declaration.layers)
            boxes.push(BackgroundOrigin(property == P::BackgroundClip ? layer.clip : layer.origin));
        break;
    }
    case P::BackgroundImage:
        style.background_images = copy_images(declaration.images.as_slice());
        break;
    case P::BackgroundRepeat:
        style.background_repeats.clear();
        for (const auto &layer : **declaration.layers)
            style.background_repeats.push(BackgroundRepeat(layer.repeat));
        break;
    case P::BackgroundPosition:
        style.background_positions.clear();
        for (const auto &layer : **declaration.layers)
            style.background_positions.push(computed_position(layer.position));
        break;
    case P::BackgroundSize:
        style.background_sizes.clear();
        for (const auto &layer : **declaration.layers)
            style.background_sizes.push(computed_size(layer.size));
        break;
    case P::MaskImage:
        mask_layer(style).image = declaration.images[usize()].clone();
        break;
    case P::MaskOrigin:
        mask_layer(style).geometry.origin = (**declaration.layers)[usize()].origin;
        break;
    case P::MaskClip:
        mask_layer(style).geometry.clip = (**declaration.layers)[usize()].clip;
        break;
    case P::MaskRepeat:
        mask_layer(style).geometry.repeat = (**declaration.layers)[usize()].repeat;
        break;
    case P::MaskPosition:
        mask_layer(style).geometry.position = computed_position((**declaration.layers)[usize()].position);
        break;
    case P::MaskSize:
        mask_layer(style).geometry.size = computed_size((**declaration.layers)[usize()].size);
        break;
    case P::Indent:
        style.text_indent = dimension();
        break;
    case P::ScrollMarginTop:
    case P::ScrollMarginRight:
    case P::ScrollMarginBottom:
    case P::ScrollMarginLeft:
    case P::ScrollPaddingTop:
    case P::ScrollPaddingRight:
    case P::ScrollPaddingBottom:
    case P::ScrollPaddingLeft:
        scroll_length(style, property) = dimension();
        break;
    case P::MarginTop:
        style.margin.top = dimension();
        break;
    case P::MarginRight:
        style.margin.right = dimension();
        break;
    case P::MarginBottom:
        style.margin.bottom = dimension();
        break;
    case P::MarginLeft:
        style.margin.left = dimension();
        break;
    case P::PaddingTop:
        style.padding.top = dimension();
        break;
    case P::PaddingRight:
        style.padding.right = dimension();
        break;
    case P::PaddingBottom:
        style.padding.bottom = dimension();
        break;
    case P::PaddingLeft:
        style.padding.left = dimension();
        break;
    case P::BorderTop:
        style.border_width.top = border_width();
        break;
    case P::BorderRight:
        style.border_width.right = border_width();
        break;
    case P::BorderBottom:
        style.border_width.bottom = border_width();
        break;
    case P::BorderLeft:
        style.border_width.left = border_width();
        break;
    case P::BorderTopStyle:
    case P::BorderRightStyle:
    case P::BorderBottomStyle:
    case P::BorderLeftStyle:
        style.border_style[border_index(property)] = lookup(value, border_styles).unwrap();
        break;
    case P::FeatureSettings:
        style.font_features = declaration.features.clone();
        for (const auto &number : declaration.numbers) {
            const auto value = number.evaluate(em_size, root_em, context);
            style.font_features[number.index].value = computed_count(value);
        }
        order_settings(style.font_features);
        break;
    case P::VariationSettings:
        style.font_variations = declaration.variations.clone();
        for (const auto &number : declaration.numbers)
            style.font_variations[number.index].value = number.evaluate(em_size, root_em, context);
        order_settings(style.font_variations);
        break;
    case P::Family: {
        auto names = family(value).unwrap();
        style.font_family = rstd::move(names.first);
        style.font_fallbacks = rstd::move(names.fallbacks);
        break;
    }
    case P::Size:
        if (auto fixed = lookup(value, font_sizes))
            style.font_size = *fixed;
        else if (same_keyword(value, "larger"_str))
            style.font_size = parent.font_size * 1.2;
        else if (same_keyword(value, "smaller"_str))
            style.font_size = parent.font_size / 1.2;
        else
            style.font_size = font_length();
        style.font_size = rstd::cmp::min(style.font_size, Scalar(16384));
        break;
    case P::Weight:
        if (same_keyword(value, "normal"_str))
            style.font_weight = 400;
        else if (same_keyword(value, "bold"_str))
            style.font_weight = 700;
        else if (same_keyword(value, "bolder"_str))
            style.font_weight = parent.font_weight < 350 ? 400 : parent.font_weight < 550 ? 700
                                                             : parent.font_weight < 900   ? 900
                                                                                          : parent.font_weight;
        else if (same_keyword(value, "lighter"_str))
            style.font_weight = parent.font_weight <= 100 ? parent.font_weight : parent.font_weight < 550 ? 100
                                                                             : parent.font_weight < 750   ? 400
                                                                                                          : 700;
        else
            style.font_weight = sequential_weight(value).unwrap();
        break;
    case P::Italic:
        style.oblique_angle = oblique_degrees(value);
        style.oblique = style.oblique_angle.is_some() || same_keyword(value, "oblique"_str);
        style.italic = style.oblique_angle ? *style.oblique_angle != 0 : !same_keyword(value, "normal"_str);
        break;
    case P::LetterSpacing:
        style.letter_spacing = same_keyword(value, "normal"_str) ? Length {} : dimension();
        break;
    case P::LineHeight:
        style.normal_line_height = same_keyword(value, "normal"_str);
        if (style.normal_line_height)
            style.line_height = 0;
        else if (auto factor = declaration.number ? declaration.number : nonnegative_number(value)) {
            metadata.line_factor = declaration.numbers.is_empty() ? *factor : rstd::cmp::max(0., declaration.numbers[usize()].evaluate(em_size, root_em, context));
            style.line_height = style.font_size * metadata.line_factor;
        } else
            style.line_height = font_length();
        break;
    case P::OverflowWrap:
        style.overflow_wrap = lookup(value, overflow_wrap_modes).unwrap();
        break;
    case P::WhiteSpace:
        style.white_space = lookup(value, whitespace_modes).unwrap();
        break;
    case P::Align:
        style.text_align = lookup(value, alignments).unwrap();
        break;
    case P::ContainerType:
        style.container_type = lookup(value, container_types).unwrap();
        break;
    case P::WritingMode:
        style.writing_mode = lookup(value, writing_modes).unwrap();
        break;
    case P::Direction:
        style.direction = lookup(value, directions).unwrap();
        break;
    case P::VerticalAlign:
        if (auto align = lookup(value, verticals))
            style.vertical_align = *align;
        else
            style.vertical_shift = dimension();
        break;
    case P::Decoration: {
        const auto effects = decorations(value).unwrap();
        style.underline = effects.underline;
        style.strike = effects.strike;
        break;
    }
    case P::ListStyle:
        style.list_style = lookup(value, marker_styles).unwrap();
        break;
    case P::Clear:
        style.clear = lookup(value, clear_sides).unwrap();
        break;
    case P::Content:
    default:
        break;
    }
}

} // namespace veccss::css

namespace veccss {
using namespace css;

auto ColorComponents::rgba8() const -> Color {
    auto byte = [](double scalar) -> unsigned char {
        if (!f64(scalar).is_finite() || scalar <= 0)
            return 0;
        if (scalar >= 1)
            return 255;
        return static_cast<unsigned char>(scalar * 255 + .5);
    };
    return { byte(red), byte(green), byte(blue), byte(alpha) };
}

auto parse_color_components(ref<str> value, RgbSpace space, Color current) -> Option<ColorComponents> {
    return resolved_components(value, current, current, false, space);
}

auto parse_color(ref<str> value, Color current) -> Option<Color> {
    return resolved_color(value, current, current);
}

} // namespace veccss
