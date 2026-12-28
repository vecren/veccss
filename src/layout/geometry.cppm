module veccss:layout.geometry;
import rstd;
import :model;
import :css;
import :layout;

using namespace rstd::prelude;
using rstd::cmp::max;
using rstd::cmp::min;

namespace veccss::layout_detail {
inline constexpr Scalar max_extent = max_layout_extent;

inline auto valid_extent(Scalar value) -> bool { return __builtin_isfinite(value) && value >= 0 && value <= max_extent; }

auto content_size(Length length, Scalar basis, Scalar font, Scalar insets, bool border_box, Scalar automatic = 0) -> Scalar;

struct SizeLimits {
    Scalar lower {}, upper { max_extent };
    auto clamp(Scalar value) const -> Scalar { return max(lower, min(upper, value)); }
};
auto size_limits(const ComputedStyle &style, const Length &minimum, const Option<Length> &maximum, Option<Scalar> basis, Scalar insets) -> SizeLimits;
auto width_limits(const ComputedStyle &style, Scalar width, Scalar insets) -> SizeLimits;
auto height_limits(const ComputedStyle &style, Option<Scalar> height, Scalar insets) -> SizeLimits;

struct BoxEdges {
    Scalar top {}, right {}, bottom {}, left {};
    auto horizontal() const -> Scalar { return left + right; }
    auto vertical() const -> Scalar { return top + bottom; }
    auto edge(Rect box, unsigned side) const -> Rect;
};
auto relative_offset(const ComputedStyle &style, Scalar width, Option<Scalar> height) -> Point;
auto resolve_edges(Edges edges, Scalar width, Scalar font) -> BoxEdges;
auto collapsed_table(const ComputedStyle &format) -> bool;
auto border_edges(const ComputedStyle &format, Scalar width) -> BoxEdges;
auto padding_edges(Edges padding, Scalar width, Scalar font) -> BoxEdges;
auto padding_edges(const ComputedStyle &format, Scalar width) -> BoxEdges;
auto inset(Rect box, BoxEdges edges) -> Rect;
auto corner_radius(Rect box, const ComputedStyle &style) -> CornerRadii;
auto inner_radius(Rect box, Rect inner, CornerRadii radius) -> CornerRadii;

auto flex_alignment(const FlexStyle &container, const ComputedStyle &item) -> FlexAlign;
auto self_alignment(FlexAlign value, const ComputedStyle &item, bool horizontal, bool reverse) -> FlexAlign;
auto content_height_basis(const ComputedStyle &style, Option<Scalar> height, Scalar vertical,
                          Scalar margin, bool stretch) -> Option<Scalar>;

struct ImageSize {
    Option<Size> natural;
    Scalar ratio;
    bool ratio_only;

    ImageSize(ImageDimensions dimensions, const ComputedStyle &style);
    auto automatic_width(Option<Scalar> height, SizeLimits limits, Scalar fallback, Scalar available) const -> Scalar;
    auto automatic_height(Scalar width, Scalar fallback) const -> Scalar;
};
auto generated_size(const ComputedStyle &style, Scalar width, Option<Scalar> height, Option<Scalar> outer_width = {},
                    Option<Scalar> outer_height = {}) -> Size;
auto clipped(Rect box, Rect port) -> Rect;

struct Spacing {
    Scalar offset {}, extra {};
};
auto spacing(FlexAlign align, Scalar free, usize count) -> Spacing;
} // namespace veccss::layout_detail
