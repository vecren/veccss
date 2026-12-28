module veccss;
import rstd;
import :layout.geometry;

using namespace rstd::prelude;
using rstd::cmp::max;
using rstd::cmp::min;

namespace veccss::layout_detail {
auto content_size(Length length, Scalar basis, Scalar font, Scalar insets, bool border_box, Scalar automatic) -> Scalar {
    if (length.unit == LengthUnit::Auto)
        return automatic;
    const auto specified = length.used(basis, font);
    return max(0.0, border_box ? specified - insets : specified);
}

auto size_limits(const ComputedStyle &style, const Length &minimum, const Option<Length> &maximum, Option<Scalar> basis, Scalar insets) -> SizeLimits {
    auto resolve = [&](Length value, Scalar fallback) {
        if (value.unit == LengthUnit::Percent && !basis)
            return fallback;
        return content_size(value, basis.unwrap_or(0.), style.font_size, insets, style.border_box);
    };
    return { resolve(minimum, 0), maximum ? resolve(*maximum, max_extent) : max_extent };
}

auto width_limits(const ComputedStyle &style, Scalar width, Scalar insets) -> SizeLimits {
    return size_limits(style, style.min_width, style.max_width, Some(Scalar(width)), insets);
}

auto height_limits(const ComputedStyle &style, Option<Scalar> height, Scalar insets) -> SizeLimits {
    return size_limits(style, style.min_height, style.max_height, height, insets);
}

auto BoxEdges::edge(Rect box, unsigned side) const -> Rect {
    const auto [x, y, width, height] = box;
    switch (side) {
    case 0:
        return { x, y, width, top };
    case 1:
        return { x + width - right, y + top, right, height - vertical() };
    case 2:
        return { x, y + height - bottom, width, bottom };
    default:
        return { x, y + top, left, height - vertical() };
    }
}

auto relative_offset(const ComputedStyle &style, Scalar width, Option<Scalar> height) -> Point {
    if (style.position != BoxPosition::Relative)
        return {};
    const auto offset = [&](Length start, Length end, Scalar basis) {
        return start.unit == LengthUnit::Auto ? -end.used(basis, style.font_size) : start.used(basis, style.font_size);
    };
    return { offset(style.inset.left, style.inset.right, width),
             offset(style.inset.top, style.inset.bottom, height.unwrap_or(0.)) };
}

auto resolve_edges(Edges edges, Scalar width, Scalar font) -> BoxEdges {
    return { edges.top.used(width, font), edges.right.used(width, font), edges.bottom.used(width, font), edges.left.used(width, font) };
}

auto collapsed_table(const ComputedStyle &format) -> bool {
    return format.is_table() && format.border_collapse;
}

auto border_edges(const ComputedStyle &format, Scalar width) -> BoxEdges {
    const auto edges = resolve_edges(format.border_width, width, format.font_size);
    if (!collapsed_table(format))
        return edges;
    return { edges.top / 2, edges.right / 2, edges.bottom / 2, edges.left / 2 };
}

auto padding_edges(Edges padding, Scalar width, Scalar font) -> BoxEdges {
    const auto edges = resolve_edges(padding, width, font);
    return { max(0., edges.top), max(0., edges.right), max(0., edges.bottom), max(0., edges.left) };
}

auto padding_edges(const ComputedStyle &format, Scalar width) -> BoxEdges {
    return collapsed_table(format) ? BoxEdges {} : padding_edges(format.padding, width, format.font_size);
}

auto inset(Rect box, BoxEdges edges) -> Rect {
    return { box.x + edges.left, box.y + edges.top, max(0.0, box.width - edges.horizontal()), max(0.0, box.height - edges.vertical()) };
}

auto corner_radius(Rect box, const ComputedStyle &style) -> CornerRadii {
    const auto get = [&](unsigned i) {
        const auto &r = style.border_radius[i];
        return CornerRadius { max(0., r.x.used(box.width, style.font_size)), max(0., r.y.used(box.height, style.font_size)) };
    };
    return CornerRadii { get(0), get(1), get(2), get(3) }.normalized(box);
}

auto inner_radius(Rect box, Rect inner, CornerRadii radius) -> CornerRadii {
    return radius.inner(box, inner);
}

auto self_alignment(FlexAlign value, const ComputedStyle &item, bool horizontal, bool reverse) -> FlexAlign {
    if (value != FlexAlign::SelfStart && value != FlexAlign::SelfEnd)
        return value;
    const bool flip = item.writing_direction().reversed(horizontal) != reverse;
    return (value == FlexAlign::SelfEnd) != flip ? FlexAlign::End : FlexAlign::Start;
}

auto flex_alignment(const FlexStyle &container, const ComputedStyle &item) -> FlexAlign {
    const auto &m = item.margin;
    const bool cross_auto = container.row() ? m.top.unit == LengthUnit::Auto || m.bottom.unit == LengthUnit::Auto
                                            : m.left.unit == LengthUnit::Auto || m.right.unit == LengthUnit::Auto;
    return cross_auto ? FlexAlign::Start : (item.flex.align_self ? *item.flex.align_self : container.align);
}

auto content_height_basis(const ComputedStyle &style, Option<Scalar> height, Scalar vertical,
                          Scalar margin, bool stretch) -> Option<Scalar> {
    if (style.height.is_intrinsic())
        return None();
    if (style.height.unit == LengthUnit::Auto)
        return stretch && height ? Some(max(0., *height - margin - vertical)) : None<Scalar>();
    if (style.height.unit == LengthUnit::Percent && !height)
        return None();
    return Some(content_size(style.height, height.unwrap_or(0.), style.font_size, vertical, style.border_box));
}

ImageSize::ImageSize(ImageDimensions dimensions, const ComputedStyle &style)
    : natural(dimensions.size), ratio(style.aspect_ratio ? *style.aspect_ratio : 0.0),
      ratio_only(dimensions.sizing == ImageSizing::RatioOnly) {
    if ((!style.aspect_ratio || style.aspect_ratio_fallback) &&
        natural && natural->width > 0 && natural->height > 0)
        ratio = natural->width / natural->height;
}

auto ImageSize::automatic_width(Option<Scalar> height, SizeLimits limits, Scalar fallback, Scalar available) const -> Scalar {
    if (ratio <= 0)
        return natural ? natural->width : fallback;
    if (height)
        return limits.clamp(*height) * ratio;
    const auto width = ratio_only ? max(0., available) : natural ? natural->width
                                                                 : fallback;
    // Transfer the block constraints through the ratio before clamping each axis independently.
    return max(limits.lower * ratio, min(width, limits.upper * ratio));
}

auto ImageSize::automatic_height(Scalar width, Scalar fallback) const -> Scalar {
    return ratio > 0 ? width / ratio : natural ? natural->height
                                               : fallback;
}

auto generated_size(const ComputedStyle &style, Scalar width, Option<Scalar> height, Option<Scalar> outer_width,
                    Option<Scalar> outer_height) -> Size {
    const auto border = border_edges(style, width);
    const auto padding = padding_edges(style, width);
    const auto margin = resolve_edges(style.margin, width, style.font_size);
    const auto horizontal = border.horizontal() + padding.horizontal();
    const auto vertical = border.vertical() + padding.vertical();
    const auto w = outer_width ? *outer_width - horizontal - margin.horizontal()
                               : content_size(style.width, width, style.font_size, horizontal, style.border_box);
    const auto h = outer_height ? *outer_height - vertical - margin.vertical()
                                : content_size(style.height, height.unwrap_or(0.), style.font_size, vertical, style.border_box);
    return { max(0., width_limits(style, width, horizontal).clamp(w) + horizontal + margin.horizontal()),
             max(0., height_limits(style, height, vertical).clamp(h) + vertical + margin.vertical()) };
}

auto clipped(Rect box, Rect port) -> Rect {
    const auto x = max(box.x, port.x), y = max(box.y, port.y);
    return { x, y, max(0., min(box.x + box.width, port.x + port.width) - x), max(0., min(box.y + box.height, port.y + port.height) - y) };
}

auto spacing(FlexAlign align, Scalar free, usize count) -> Spacing {
    const auto n = Scalar(count.to_primitive());
    switch (align) {
    case FlexAlign::Center:
        return { free / 2 };
    case FlexAlign::End:
        return { free };
    case FlexAlign::SpaceBetween:
        return { 0, n > 1 ? max(0., free) / (n - 1) : 0 };
    case FlexAlign::SpaceAround:
        return { max(0., free) / (2 * n), max(0., free) / n };
    case FlexAlign::SpaceEvenly:
        return { max(0., free) / (n + 1), max(0., free) / (n + 1) };
    default:
        return {};
    }
}
} // namespace veccss::layout_detail
