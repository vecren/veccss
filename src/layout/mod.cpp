module veccss;
import :layout;
import :layout.grid;
import :layout.table;
import liunicode;

using namespace rstd::prelude;
using namespace rstd::literals;
using rstd::cmp::max;
using rstd::cmp::min;

namespace veccss {
namespace {
constexpr auto password_mark = "\u2022"_str;
constexpr auto mark_bytes = Index(password_mark->len().to_primitive());
constexpr Scalar max_extent = 16777216;
constexpr Index max_depth = 256, max_table_columns = 4096;

auto valid_extent(Scalar value) -> bool { return __builtin_isfinite(value) && value >= 0 && value <= max_extent; }

auto used(Length length, Scalar basis, Scalar font, Scalar automatic = 0) -> Scalar {
    return length.used(basis, font, automatic);
}

auto content_size(Length length, Scalar basis, Scalar font, Scalar insets, bool border_box, Scalar automatic = 0) -> Scalar {
    if (length.unit == LengthUnit::Auto)
        return automatic;
    const auto specified = used(length, basis, font);
    return max(0.0, border_box ? specified - insets : specified);
}

struct SizeLimits {
    Scalar lower {}, upper { max_extent };

    auto clamp(Scalar value) const -> Scalar { return max(lower, min(upper, value)); }
};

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

struct BoxEdges {
    Scalar top {}, right {}, bottom {}, left {};
    auto horizontal() const -> Scalar { return left + right; }
    auto vertical() const -> Scalar { return top + bottom; }
    auto edge(Rect box, unsigned side) const -> Rect {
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
};

struct FloatContext {
    struct Exclusion {
        bool left, occupies;
        Scalar edge, top, bottom, prefix_bottom;
    };
    struct Mark {
        usize count;
        Scalar left, right;
    };
    struct Row {
        Scalar left {}, right {}, bottom { -max_extent }, upcoming { max_extent };
    };

    Vec<Exclusion> exclusions;
    Scalar left { -max_extent }, right { -max_extent };

    auto mark() const -> Mark { return { exclusions.len(), left, right }; }

    void update_bottom(Exclusion &item) {
        auto &bottom = item.left ? left : right;
        bottom = max(bottom, item.bottom);
        item.prefix_bottom = max(left, right);
    }

    void translate(Mark start, Scalar dy, usize end) {
        left = start.left;
        right = start.right;
        for (auto i = start.count; i < exclusions.len(); ++i) {
            auto &item = exclusions[i];
            if (i < end) {
                item.top += dy;
                item.bottom += dy;
            }
            update_bottom(item);
        }
    }

    auto row(Scalar x, Scalar y, Scalar width) const -> Row {
        Row result;
        for (auto i = exclusions.len(); i > usize(0);) {
            const auto &item = exclusions[--i];
            if (item.prefix_bottom <= y)
                break;
            if (!item.occupies || item.bottom <= y)
                continue;
            const auto extent = item.left ? item.edge - x : x + width - item.edge;
            if (extent <= 0)
                continue;
            if (item.top > y) {
                result.upcoming = min(result.upcoming, item.top);
                continue;
            }
            auto &side = item.left ? result.left : result.right;
            side = max(side, extent);
            result.bottom = result.bottom <= y ? item.bottom : min(result.bottom, item.bottom);
        }
        return result;
    }

    auto line_bands(Point origin, Scalar width) const -> Vec<TextLineBand> {
        Vec<TextLineBand> bands;
        for (auto y = origin.y; y < max(left, right);) {
            const auto band = row(origin.x, y, width);
            const auto bottom = band.bottom > y ? min(band.bottom, band.upcoming) : band.upcoming;
            if (bottom <= y || (band.bottom <= y && bottom == max_extent))
                break;
            auto previous = bands.last_mut();
            if (previous && (*previous)->left == band.left && (*previous)->right == band.right)
                (*previous)->bottom = bottom - origin.y;
            else
                bands.push({ bottom - origin.y, band.left, band.right });
            y = bottom;
        }
        return bands;
    }

    auto place(bool to_left, Point origin, Scalar width, Scalar extent, Scalar height) -> Point {
        auto y = origin.y;
        if (!exclusions.is_empty())
            y = max(y, exclusions[exclusions.len() - usize(1)].top);
        auto band = row(origin.x, y, width);
        while (band.bottom > y && band.left + band.right + extent > width + 1e-7) {
            y = band.bottom;
            band = row(origin.x, y, width);
        }
        const auto x = origin.x + (to_left ? band.left : width - band.right - extent);
        Exclusion item { to_left, extent > 0 && height > 0, to_left ? x + extent : x, y, y + height, 0 };
        update_bottom(item);
        exclusions.push(rstd::move(item));
        return { x, y };
    }

    auto clearance(ClearSide side, Direction direction) const -> Scalar {
        switch (side) {
        case ClearSide::Left:
            return left;
        case ClearSide::Right:
            return right;
        case ClearSide::InlineStart:
            return direction == Direction::Rtl ? right : left;
        case ClearSide::InlineEnd:
            return direction == Direction::Rtl ? left : right;
        case ClearSide::Both:
            return max(left, right);
        case ClearSide::None:
            return -max_extent;
        }
        return -max_extent;
    }
};

struct FragmentMark {
    usize draws, boxes, links, positioned;
};

struct BlockFlow {
    FragmentMark begin {}, end {};
    Scalar height {};
    bool center_button {};
};

struct MarginStrut {
    Scalar positive {}, negative {};

    void append(Scalar value) {
        positive = max(positive, value);
        negative = min(negative, value);
    }
    void append(MarginStrut other) {
        positive = max(positive, other.positive);
        negative = min(negative, other.negative);
    }
    auto sum() const -> Scalar { return positive + negative; }
};

struct MarginAnchor {
    Scalar base {}, clearance { -max_extent };
    MarginStrut pending;
    bool joins_start {};

    auto position(MarginStrut before) const -> Scalar {
        before.append(pending);
        return max(base + before.sum(), clearance);
    }
};

struct BlockMargins {
    MarginStrut before, after;
    MarginAnchor anchor;
    Scalar shift {};
    bool open_start {}, open_end {}, through {}, overlap {};
};

struct InflowMargins {
    BlockMargins *parent;
    MarginStrut pending;
    bool at_start, cleared {};

    explicit InflowMargins(BlockMargins *margins) : parent(margins), at_start(parent && parent->open_start) {}

    void line() {
        at_start = cleared = false;
        pending = {};
    }

    auto anchor(Scalar y, Scalar clearance) const -> MarginAnchor {
        if (at_start && clearance <= y) {
            auto start = parent->anchor;
            start.pending.append(parent->before);
            start.joins_start = true;
            return start;
        }
        return { y - pending.sum(), clearance, pending };
    }

    auto place(Scalar &y, const BlockMargins &child, Scalar height) -> Scalar {
        const auto top = child.anchor.joins_start ? y : child.anchor.position(child.before);
        if (child.anchor.joins_start) {
            parent->before.append(child.before);
            if (child.through) {
                parent->before.append(child.after);
                return top;
            }
        }
        if (child.through) {
            auto combined = pending;
            combined.append(child.before);
            const bool separated = at_start || y - pending.sum() + combined.sum() < child.anchor.clearance;
            // Clearance separates preceding margins, but the cleared box still
            // shares its margins with any adjoining siblings that follow it.
            cleared |= separated;
            pending = separated ? child.before : combined;
            y = top - pending.sum();
            pending.append(child.after);
        } else {
            cleared = false;
            y = top + height;
            pending = child.after;
        }
        at_start = false;
        y += pending.sum();
        return top;
    }

    auto finish(Scalar y) -> Scalar {
        if (!parent)
            return y;
        parent->through &= at_start;
        if (!parent->open_end || cleared)
            return y;
        parent->after.append(pending);
        return y - pending.sum();
    }
};

struct Placement {
    Option<Scalar> outer_width;
    Option<Scalar> containing_height;
    Option<Scalar> outer_height;
    FloatContext *floats {};
    BlockMargins *margins {};
    bool content_height {}, external_margins {};
    const BoxEdges *shared_borders {};
    bool table_cell {};
    Option<usize> paint_group;
};

auto relative_offset(const ComputedStyle &style, Scalar width, Option<Scalar> height) -> Point {
    if (style.position != BoxPosition::Relative)
        return {};
    const auto offset = [&](Length start, Length end, Scalar basis) {
        return start.unit == LengthUnit::Auto ? -used(end, basis, style.font_size) : used(start, basis, style.font_size);
    };
    return { offset(style.inset.left, style.inset.right, width),
             offset(style.inset.top, style.inset.bottom, height.unwrap_or(0.)) };
}

auto resolve_edges(Edges edges, Scalar width, Scalar font) -> BoxEdges {
    return { used(edges.top, width, font), used(edges.right, width, font), used(edges.bottom, width, font), used(edges.left, width, font) };
}

struct TableRule {
    Scalar width {};
    Color color {};
    BorderStyle style {};

    auto operator==(const TableRule &) const -> bool = default;
    static auto priority(BorderStyle style) -> unsigned {
        switch (style) {
        case BorderStyle::Hidden:
            return 6;
        case BorderStyle::Solid:
            return 5;
        case BorderStyle::Dashed:
            return 4;
        case BorderStyle::Dotted:
            return 3;
        case BorderStyle::Outset:
            return 2;
        case BorderStyle::Inset:
            return 1;
        case BorderStyle::None:
            return 0;
        }
        return 0;
    }

    void merge(TableRule candidate) {
        if (style == BorderStyle::Hidden || candidate.style == BorderStyle::None)
            return;
        if (candidate.style == BorderStyle::Hidden || candidate.width > width ||
            (candidate.width == width && priority(candidate.style) > priority(style)))
            *this = candidate;
    }
};

struct TableLines {
    Vec<TableRule> rules;
    usize segments {};

    void init(usize tracks, usize count) {
        segments = count;
        rules.resize((tracks + usize(1)) * segments, TableRule {});
    }
    auto at(usize line, usize offset) const -> const TableRule & { return rules[line * segments + offset]; }

    void merge(usize line, usize first, usize end, TableRule rule) {
        if (rule.style == BorderStyle::None)
            return;
        for (auto i = first; i < end; ++i)
            rules[line * segments + i].merge(rule);
    }
    auto half_width(usize line, usize first, usize end) const -> Scalar {
        Scalar width {};
        for (auto i = first; i < end; ++i)
            width = max(width, at(line, i).width);
        return width / 2;
    }
};

struct TableBorders {
    TableLines horizontal, vertical;
    bool rtl {};

    auto active() const -> bool { return !horizontal.rules.is_empty(); }

    void merge(const ComputedStyle &format, usize top, usize bottom, usize start, usize end) {
        const auto widths = resolve_edges(format.border_width, 0, format.font_size);
        auto edge = [&](unsigned side, Scalar width) {
            const auto color = format.visibility == Visibility::Visible ? format.border_color_at(side) : Color {};
            return TableRule { width, color, format.border_style[side] };
        };
        horizontal.merge(top, start, end, edge(0, widths.top));
        horizontal.merge(bottom, start, end, edge(2, widths.bottom));
        const auto left = edge(3, widths.left), right = edge(1, widths.right);
        vertical.merge(start, top, bottom, rtl ? right : left);
        vertical.merge(end, top, bottom, rtl ? left : right);
    }

    auto insets(usize top, usize bottom, usize start, usize end) const -> BoxEdges {
        const auto before = vertical.half_width(start, top, bottom);
        const auto after = vertical.half_width(end, top, bottom);
        return { horizontal.half_width(top, start, end), rtl ? before : after, horizontal.half_width(bottom, start, end), rtl ? after : before };
    }
};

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

auto corner_radius(Rect box, const ComputedStyle &style) -> Scalar {
    const auto side = min(box.width, box.height);
    return max(0., min(side / 2, used(style.border_radius, side, style.font_size)));
}

auto inner_radius(Rect box, Rect inner, Scalar radius) -> Scalar {
    const auto left = inner.x - box.x, top = inner.y - box.y;
    const auto right = box.width - inner.width - left, bottom = box.height - inner.height - top;
    return max(0., radius - max(max(left, right), max(top, bottom)));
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

struct ImageSize {
    Option<Size> natural;
    Scalar ratio;

    ImageSize(Option<Size> intrinsic, const ComputedStyle &style)
        : natural(intrinsic), ratio(style.aspect_ratio ? *style.aspect_ratio : 0.0) {
        if ((!style.aspect_ratio || style.aspect_ratio_fallback) &&
            intrinsic && intrinsic->width > 0 && intrinsic->height > 0)
            ratio = intrinsic->width / intrinsic->height;
    }

    auto automatic_width(Option<Scalar> height, SizeLimits limits, Scalar fallback) const -> Scalar {
        const auto width = natural ? natural->width : fallback;
        if (ratio <= 0)
            return width;
        if (height)
            return limits.clamp(*height) * ratio;
        // Transfer the block constraints through the ratio before clamping each axis independently.
        return max(limits.lower * ratio, min(width, limits.upper * ratio));
    }

    auto automatic_height(Scalar width, Scalar fallback) const -> Scalar {
        return ratio > 0 ? width / ratio : natural ? natural->height
                                                   : fallback;
    }
};

auto text_style(const ComputedStyle &style) -> TextStyle {
    const auto color = style.visibility == Visibility::Visible ? style.color : Color {};
    const auto shadows = style.visibility == Visibility::Visible ? style.text_shadows.as_slice() : slice<Shadow> {};
    return { style.font_family.as_str(), color, style.font_size, style.font_weight, style.italic, style.underline, style.strike, style.vertical_align, style.font_fallbacks.as_slice(), style.line_height, shadows, style.letter_spacing, style.font_features.as_slice() };
}

auto byte_index(const String &text) -> Index { return static_cast<Index>(text.len().to_primitive()); }

auto white(u8 byte) -> bool {
    return byte == u8(' ') || byte == u8('\t') || byte == u8('\n') || byte == u8('\r') || byte == u8('\f');
}

enum class ItemKind { Skip,
                      Positioned,
                      Item };

auto participates(const Node &node) -> bool { return node.kind == NodeKind::Element || node.is_text(); }

auto item_kind(const Node &node, const ComputedStyle &format) -> ItemKind {
    if (!participates(node) || format.display == Display::None || node.top_layer != TopLayerKind::None)
        return ItemKind::Skip;
    if (out_of_flow(format.position))
        return ItemKind::Positioned;
    if (node.is_text()) {
        for (auto byte : node.text.as_str()->as_bytes())
            if (!white(byte))
                return ItemKind::Item;
        return ItemKind::Skip;
    }
    return ItemKind::Item;
}

struct Link {
    NodeId id { no_node };
    ref<str> target { ""_str };
};

struct PositionedChild {
    NodeId id;
    Point anchor;
    Link link;
    Index depth;
    Point alignment {};
    Option<usize> paint_group;
    const ComputedStyle *generated {};
};

auto generated_size(const ComputedStyle &style, Scalar width, Option<Scalar> height, Option<Scalar> outer_width = {},
                    Option<Scalar> outer_height = {}) -> Size {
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

struct LinkLabel {
    String text;
    bool pending_space {};

    void append(ref<str> input) {
        const auto bytes = input->as_bytes();
        for (usize first {}; first < bytes.len();) {
            auto last = first + usize(1);
            const auto whitespace = white(bytes[first]);
            while (last < bytes.len() && white(bytes[last]) == whitespace)
                ++last;
            if (whitespace) {
                pending_space = true;
            } else {
                if (pending_space && !text.is_empty())
                    text.push_ascii(' ');
                pending_space = false;
                text.push_str(input[Range<usize> { first, last }]);
            }
            first = last;
        }
    }
};

struct Paragraph {
    struct AtomicBox {
        FragmentMark begin, end;
    };
    struct ObjectPlacement {
        Option<AtomicBox> box;
        Point relative {};
        NodeId link { no_node };
        bool space_before {};
        const ComputedStyle *generated {};
    };
    struct PositionedInline {
        PositionedChild child;
        usize marker;
        Option<usize> container;
    };
    Vec<PositionedInline> positioned;
    String text;
    Vec<TextSpan> spans;
    Vec<InlineImage> images;
    Vec<ObjectPlacement> placements;
    Vec<LinkRange> links;
    Vec<InlineRange> inlines;
    Vec<InlineSpace> spaces;
    bool pending_space {}, line_start { true }, has_visible_text {}, atomic_only { true }, needs_atomic_layout {};
    TextStyle pending_style;
    Link pending_link;

    void add(ref<str> source, TextStyle style, Link link, bool atomic = false) {
        if (source->is_empty())
            return;
        atomic_only &= atomic;
        has_visible_text |= style.color.alpha != 0 || !style.shadows.is_empty();
        const auto begin = byte_index(text);
        text.push_str(source);
        const auto end = byte_index(text);
        if (!spans.is_empty() && spans[spans.len() - usize(1)].style == style)
            spans[spans.len() - usize(1)].range.end = end;
        else
            spans.push({ { begin, end }, style });
        if (link.id != no_node) {
            if (!links.is_empty() && links[links.len() - usize(1)].id == link.id &&
                links[links.len() - usize(1)].range.end == begin)
                links[links.len() - usize(1)].range.end = end;
            else
                links.push({ { begin, end }, link.target, link.id });
        }
        line_start = source->as_bytes()[source->len() - usize(1)] == u8('\n');
    }

    void space(bool atomic = false) {
        if (pending_space && !line_start)
            add(" "_str, pending_style, pending_link, atomic);
        pending_space = false;
    }

    void append(ref<str> source, const ComputedStyle &style, Link link) {
        append(source, text_style(style), style.white_space, link);
    }

    void generated(const Option<Box<GeneratedText>> &content, Link link,
                   Scalar width, Option<Scalar> height, Option<usize> container = {}) {
        if (!content || !(*content)->participates)
            return;
        const auto &style = (*content)->style;
        if ((*content)->is_box()) {
            if (out_of_flow(style.position))
                position({ .id = no_node, .link = link, .generated = &style }, container);
            else
                object(no_node, ""_str, style, generated_size(style, width, height), link, { .relative = relative_offset(style, width, height), .generated = &style });
            return;
        }
        append((*content)->text.as_str(), text_style(style), style.white_space, link);
    }

    void append(ref<str> source, TextStyle format, WhiteSpace spaces, Link link) {
        if (spaces == WhiteSpace::Pre || spaces == WhiteSpace::PreWrap) {
            space();
            add(source, format, link);
            return;
        }
        const auto bytes = source->as_bytes();
        usize first {};
        while (first < bytes.len()) {
            auto last = first + usize(1);
            const bool whitespace = white(bytes[first]);
            while (last < bytes.len() && white(bytes[last]) == whitespace)
                ++last;
            if (whitespace) {
                if (!pending_space) {
                    pending_style = format;
                    pending_link = link;
                    pending_space = true;
                }
            } else {
                space();
                add(source[Range<usize> { first, last }], format, link);
            }
            first = last;
        }
    }

    void line_break(const ComputedStyle &style, Link link) {
        pending_space = false;
        add("\n"_str, text_style(style), link);
    }

    void position(PositionedChild child, Option<usize> container = {}) {
        // A zero-length range captures the static position without advancing the line.
        const auto offset = byte_index(text);
        positioned.push({ rstd::move(child), inlines.len(), container });
        inlines.push({ { offset, offset }, no_node });
    }

    void spacing(Scalar advance, const ComputedStyle &style, Link link, InlineEdge edge) {
        if (advance <= 0)
            return;
        space();
        const auto begin = byte_index(text);
        add("\uFFFC"_str, text_style(style), link);
        spaces.push({ { begin, byte_index(text) }, advance, edge });
    }

    void object(NodeId id, const Node &node, const ComputedStyle &style, Size size, Link link,
                ObjectPlacement placement, Option<Scalar> baseline = {}) {
        object(id, node.resource.as_str(), style, size, link, rstd::move(placement), baseline);
    }

    void object(NodeId id, ref<str> source, const ComputedStyle &style, Size size, Link link,
                ObjectPlacement placement, Option<Scalar> baseline = {}) {
        placement.space_before = pending_space && !line_start;
        space(true);
        const auto begin = byte_index(text);
        if (!placement.box && (placement.relative.x || placement.relative.y || style.transformed)) {
            // A moved object needs its own hit bounds outside the text run.
            placement.link = link.id;
            link = {};
        }
        const bool edge = style.vertical_align == VerticalAlign::Top || style.vertical_align == VerticalAlign::Bottom;
        needs_atomic_layout |= placement.box.is_some() || edge;
        auto object_style = text_style(style);
        object_style.line_height = 0;
        add("\uFFFC"_str, object_style, link, edge || style.vertical_align == VerticalAlign::Baseline);
        if (style.vertical_shift != Length {})
            baseline = Some(baseline.unwrap_or(Scalar(size.height)) + used(style.vertical_shift, style.line_height, style.font_size));
        images.push({ { begin, byte_index(text) }, source, size, style.vertical_align, id, baseline });
        placements.push(rstd::move(placement));
    }
};

auto marker_text(ListStyle style, int number) -> String {
    switch (style) {
    case ListStyle::None:
        return String {};
    case ListStyle::Disc:
        return String::make("•"_str);
    case ListStyle::Circle:
        return String::make("◦"_str);
    case ListStyle::Square:
        return String::make("▪"_str);
    case ListStyle::Decimal:
        return rstd::format("{}.", number);
    case ListStyle::UpperAlpha:
    case ListStyle::LowerAlpha: {
        if (number <= 0)
            return rstd::format("{}.", number);
        char reversed[16];
        const char first = style == ListStyle::UpperAlpha ? 'A' : 'a';
        unsigned len {};
        for (; number && len < sizeof(reversed); number /= 26) {
            --number;
            reversed[len++] = char(first + number % 26);
        }
        String result;
        while (len)
            result.push_ascii(reversed[--len]);
        result.push_ascii('.');
        return result;
    }
    case ListStyle::UpperRoman:
    case ListStyle::LowerRoman: {
        if (number <= 0 || number > 3999)
            return rstd::format("{}.", number);
        constexpr int values[] { 1000, 900, 500, 400, 100, 90, 50, 40, 10, 9, 5, 4, 1 };
        constexpr ref<str> upper[] { "M"_str, "CM"_str, "D"_str, "CD"_str, "C"_str, "XC"_str, "L"_str, "XL"_str, "X"_str, "IX"_str, "V"_str, "IV"_str, "I"_str };
        constexpr ref<str> lower[] { "m"_str, "cm"_str, "d"_str, "cd"_str, "c"_str, "xc"_str, "l"_str, "xl"_str, "x"_str, "ix"_str, "v"_str, "iv"_str, "i"_str };
        String result;
        for (unsigned i {}; i < sizeof(values) / sizeof(*values); ++i) {
            while (number >= values[i]) {
                result.push_str(style == ListStyle::UpperRoman ? upper[i] : lower[i]);
                number -= values[i];
            }
        }
        result.push_ascii('.');
        return result;
    }
    }
    return String {};
}

auto intersects(Rect a, Rect b) -> bool {
    return a.x + a.width > b.x && b.x + b.width > a.x && a.y + a.height > b.y && b.y + b.height > a.y;
}
auto clipped(Rect box, Rect port) -> Rect {
    const auto x = max(box.x, port.x), y = max(box.y, port.y);
    return { x, y, max(0., min(box.x + box.width, port.x + port.width) - x), max(0., min(box.y + box.height, port.y + port.height) - y) };
}
} // namespace

ParagraphCache::Entry::Entry(const TextRequest &input, const rstd::sync::Arc<ParagraphLayout> &line, usize count, usize cost)
    : request(input), strings(Vec<String>::with_capacity(count)), spans(Vec<TextSpan>::from(input.spans)),
      images(Vec<InlineImage>::from(input.images)), links(Vec<LinkRange>::from(input.links)),
      inlines(Vec<InlineRange>::from(input.inlines)), spaces(Vec<InlineSpace>::from(input.spaces)),
      line_bands(Vec<TextLineBand>::from(input.line_bands)), result(line.clone()), bytes(cost) {
    // The string array must not grow after we bind the fallback slices.
    auto own = [&](ref<str> value) {
        strings.push(String::make(value));
        return strings[strings.len() - usize(1)].as_str();
    };
    auto save_style = [&](TextStyle &style) {
        style.font_family = own(style.font_family);
        const auto first = strings.len();
        for (const auto &name : style.font_fallbacks)
            strings.push(name.clone());
        style.font_fallbacks = strings.as_slice()[Range<usize> { first, strings.len() }];
        if (!style.font_features.is_empty()) {
            font_features.push(Vec<FontFeature>::from(style.font_features));
            style.font_features = font_features[font_features.len() - usize(1)].as_slice();
        }
        if (!style.shadows.is_empty()) {
            shadows.push(Vec<Shadow>::from(style.shadows));
            style.shadows = shadows[shadows.len() - usize(1)].as_slice();
        }
    };
    request.text = own(input.text);
    save_style(request.style);
    for (auto &span : spans)
        save_style(span.style);
    for (auto &image : images)
        image.source = own(image.source);
    for (auto &link : links)
        link.target = own(link.target);
    request.spans = spans.as_slice();
    request.images = images.as_slice();
    request.links = links.as_slice();
    request.inlines = inlines.as_slice();
    request.spaces = spaces.as_slice();
    request.line_bands = line_bands.as_slice();
}

auto ParagraphCache::lookup(NodeId owner, const TextRequest &request) -> Option<rstd::sync::Arc<ParagraphLayout>> {
    if (auto entries = entries_.get_mut(owner)) {
        for (auto &entry : **entries) {
            if (entry->request == request) {
                entry->used = true;
                return Some(entry->result.clone());
            }
        }
    }
    return None();
}

void ParagraphCache::remember(NodeId owner, const TextRequest &request, const rstd::sync::Arc<ParagraphLayout> &line) {
    // Bound both constraint variants per owner and retained inputs and geometry per document.
    constexpr auto budget = usize(8 * 1024 * 1024);
    auto entries = entries_.get_mut(owner);
    if (entries && (*entries)->len() >= usize(8))
        return;
    auto bytes = usize(sizeof(Entry) + sizeof(ParagraphLayout)) +
                 request.spans.len() * usize(sizeof(TextSpan)) + request.images.len() * usize(sizeof(InlineImage)) +
                 request.links.len() * usize(sizeof(LinkRange)) + request.inlines.len() * usize(sizeof(InlineRange)) +
                 request.spaces.len() * usize(sizeof(InlineSpace)) +
                 request.line_bands.len() * usize(sizeof(TextLineBand)) +
                 (line->images.len() + line->links.len() + line->inlines.len()) * usize(sizeof(TextBox)) +
                 line->selection.len() * usize(sizeof(Rect));
    usize count {};
    auto add = [&](ref<str> value) {
        ++count;
        bytes += usize(sizeof(String)) + value->len();
    };
    auto add_style = [&](const TextStyle &style) {
        add(style.font_family);
        if (!style.font_features.is_empty())
            bytes += usize(sizeof(Vec<FontFeature>)) + style.font_features.len() * usize(sizeof(FontFeature));
        if (!style.shadows.is_empty())
            bytes += usize(sizeof(Vec<Shadow>)) + style.shadows.len() * usize(sizeof(Shadow));
        for (const auto &name : style.font_fallbacks)
            add(name.as_str());
    };
    add(request.text);
    add_style(request.style);
    for (const auto &span : request.spans)
        add_style(span.style);
    for (const auto &image : request.images)
        add(image.source);
    for (const auto &link : request.links)
        add(link.target);
    if (bytes > budget - bytes_)
        return;
    bytes_ += bytes;
    auto entry = Box<Entry>::make(request, line, count, bytes);
    if (entries)
        (*entries)->push(rstd::move(entry));
    else {
        Variants variants;
        variants.push(rstd::move(entry));
        entries_.insert(NodeId(owner), rstd::move(variants));
    }
}

void ParagraphCache::keep(NodeId owner) {
    if (auto entries = entries_.get_mut(owner))
        for (auto &entry : **entries)
            entry->used = true;
}

void ParagraphCache::finish() {
    entries_.retain([&](NodeId, Variants &entries) {
        for (auto i = entries.len(); i > usize();) {
            auto &entry = entries[--i];
            if (!rstd::exchange(entry->used, false)) {
                bytes_ -= entry->bytes;
                entries.remove(i);
            }
        }
        return !entries.is_empty();
    });
}

class DocumentLayout {
    const Document &document_;
    slice<ComputedStyle> styles_;
    ref<dyn<TextBackend>> text_;
    LayoutOptions options_;
    TableCache *tables_ {};
    const StyleCache *style_cache_ {};
    const ComputedStyle *canvas_background_ {};
    struct BackgroundBoxes {
        Rect bounds;
        BoxEdges border {}, padding {};
        auto area(BackgroundOrigin box) const -> Rect {
            if (box == BackgroundOrigin::BorderBox)
                return bounds;
            const auto inner = inset(bounds, border);
            return box == BackgroundOrigin::ContentBox ? inset(inner, padding) : inner;
        }
    };
    Option<BackgroundBoxes> canvas_origin_;
    Layout result_;
    Vec<PositionedChild> positioned_;
    struct PaintGroup {
        FragmentMark begin, contents, end;
        Option<int> level;
        bool isolated {};
        Vec<usize> children;
        Vec<usize> layers;
        bool viewport_fixed {};
        Index sticky { no_node };
        bool masked {};
        Scalar opacity { 1 };
    };
    struct StickyBox {
        usize context;
        usize containing;
    };
    Vec<StickyBox> sticky_boxes_;
    Option<usize> containing_box_;
    Vec<PaintGroup> contexts_;
    usize current_context_ {};
    bool reorder_ {}, measuring_flex_ {};
    rstd::collections::HashMap<usize, usize> link_indices_;
    rstd::collections::HashMap<ref<str>, Option<Size>> image_sizes_;

    auto style(NodeId id) const -> const ComputedStyle & { return styles_[usize(id)]; }

    auto box_children(NodeId id, Vec<NodeId> &buffer) const -> slice<NodeId> {
        const auto children = document_.layout_children(id);
        usize first {};
        while (first < children.len() && style(children[first]).display != Display::Contents)
            ++first;
        if (first == children.len())
            return children;

        // Only the box tree skips display:contents. Inheritance and event targets still use the DOM.
        buffer.reserve(children.len());
        for (usize i {}; i < first; ++i)
            buffer.push(NodeId(children[i]));
        struct Cursor {
            slice<NodeId> nodes;
            usize next;
        };
        Vec<Cursor> pending;
        pending.push({ children, first });
        while (!pending.is_empty()) {
            auto &cursor = pending[pending.len() - usize(1)];
            if (cursor.next == cursor.nodes.len()) {
                pending.pop();
                continue;
            }
            const auto child = cursor.nodes[cursor.next++];
            if (style(child).display == Display::Contents)
                pending.push({ document_.layout_children(child), {} });
            else
                buffer.push(NodeId(child));
        }
        return buffer.as_slice();
    }

    auto link_for(NodeId id, Link inherited) const -> Link {
        while (id != no_node) {
            const auto &node = document_.node(id);
            if (!node.link.is_empty())
                return { id, node.link.as_str() };
            id = document_.layout_parent(id);
            if (id == no_node || style(id).display != Display::Contents)
                break;
        }
        return inherited;
    }

    auto mark() const -> FragmentMark {
        return { result_.draws_.len(), result_.boxes_.len(), result_.links_.len(), positioned_.len() };
    }

    void foreground(FragmentMark first) {
        for (auto i = first.draws; i < result_.draws_.len(); ++i)
            result_.draws_[i].foreground = true;
        for (auto i = first.boxes; i < result_.boxes_.len(); ++i)
            if (result_.boxes_[i].hit_group == no_node)
                result_.boxes_[i].hit_part = Layout::Box::HitPart::Foreground;
    }

    auto paint_group(NodeId id, const ComputedStyle *generated = nullptr) -> Option<usize> {
        const auto &format = generated ? *generated : style(id);
        const auto parent = generated ? no_node : document_.node(id).parent;
        const bool root = !generated && (parent == document_.root() || document_.node(id).top_layer != TopLayerKind::None);
        const bool positioned = format.position != BoxPosition::Static;
        const bool indexed = !format.z_auto && (positioned || (parent != no_node &&
                                                               (style(parent).is_flex() || style(parent).is_grid())));
        const bool isolated = root || indexed || format.position == BoxPosition::Fixed || format.position == BoxPosition::Sticky ||
                              format.transformed || format.backdrop_blur || format.opacity < 1 || format.has_mask();
        if (!isolated && !positioned)
            return None();
        const auto index = contexts_.len();
        PaintGroup group {};
        group.masked = format.has_mask() && format.visibility == Visibility::Visible;
        if (!generated)
            group.opacity = format.opacity;
        reorder_ |= group.masked || group.opacity < 1;
        group.isolated = isolated;
        if (!root) {
            group.level = Some(indexed ? int(format.z_index) : 0);
            contexts_[current_context_].layers.push(usize(index));
            reorder_ = true;
        }
        contexts_.push(rstd::move(group));
        return Some(usize(index));
    }

    void defer_positioned(PositionedChild child) {
        // The containing block resolves geometry later, but the stacking parent is known now.
        if (!child.paint_group)
            child.paint_group = paint_group(child.id, child.generated);
        positioned_.push(rstd::move(child));
    }

    auto sticky_limits(const StickyBox &item, Rect port, Option<usize> scroller) const -> Layout::StickyPosition {
        const auto &box = result_.boxes_[contexts_[item.context].begin.boxes];
        const auto &format = style(box.id);
        const auto &parent = result_.boxes_[item.containing];
        auto area = parent.geometry().content_box();
        if (scroller && *scroller == item.containing) {
            area.x -= parent.scroll_left;
            area.y -= parent.scroll_top;
            area.width += parent.scroll_width - port.width;
            area.height += parent.scroll_height - port.height;
        }
        if (scroller)
            port = result_.boxes_[*scroller].geometry().content_box();
        const auto bounds = box.visual_bounds();
        const auto margin = resolve_edges(format.margin, parent.content_size.width, format.font_size);
        const auto &inset = format.inset;
        auto axis = [&](Scalar position, Scalar size, Scalar origin, Scalar extent, Scalar low, Scalar length, Scalar before, Scalar after, Length start, Length end, bool reverse) {
            auto a = used(start, extent, format.font_size);
            auto b = used(end, extent, format.font_size);
            if (reverse)
                a = min(a, extent - b - size);
            else
                b = min(b, extent - a - size);
            return Layout::StickyPosition::Axis { origin + a - position, origin + extent - b - size - position, min(0., low + before - position), max(0., low + length - after - size - position), start.unit != LengthUnit::Auto, end.unit != LengthUnit::Auto };
        };
        return { axis(bounds.x, bounds.width, port.x, port.width, area.x, area.width, margin.left, margin.right, inset.left, inset.right, format.direction == Direction::Rtl),
                 axis(bounds.y, bounds.height, port.y, port.height, area.y, area.height, margin.top, margin.bottom, inset.top, inset.bottom, false) };
    }

    void stack(Scalar width, Scalar height) {
        if (!reorder_)
            return;
        for (const auto &item : sticky_boxes_) {
            contexts_[item.context].sticky = Index(result_.sticky_positions_.len().to_primitive());
            result_.sticky_positions_.push(sticky_limits(item, { 0, 0, width, height }, None()));
        }
        sticky_boxes_.clear();
        contexts_[usize()].end = mark();
        Vec<Layout::Draw> draws;
        Vec<Layout::Box> boxes;
        Vec<LinkBox> links;
        Vec<Index> link_order;
        link_order.resize(result_.links_.len(), Index {});
        draws.reserve(result_.draws_.len());
        boxes.reserve(result_.boxes_.len());
        links.reserve(result_.links_.len());
        const auto caret = result_.caret_draw_;
        auto append = [&](FragmentMark begin, FragmentMark end, bool fixed, Index sticky, Scalar opacity) {
            for (auto i = begin.draws; i < end.draws; ++i) {
                if (caret && *caret == i)
                    result_.caret_draw_ = Some(draws.len());
                auto &draw = result_.draws_[i];
                if (draw.kind != Layout::Kind::Mask)
                    draw.opacity *= opacity;
                if (fixed || sticky != no_node)
                    result_.scrolling_draws_.push({ draws.len(), draw.bounds, draw.clip, sticky });
                draws.push(rstd::move(draw));
            }
            for (auto i = begin.boxes; i < end.boxes; ++i) {
                auto &box = result_.boxes_[i];
                if (fixed || sticky != no_node) {
                    box.viewport_fixed = fixed;
                    box.sticky = sticky;
                    result_.scrolling_boxes_.push({ boxes.len(), box.transform.offset, box.clip, sticky });
                }
                boxes.push(rstd::move(box));
            }
            for (auto i = begin.links; i < end.links; ++i) {
                link_order[i] = static_cast<Index>(links.len().to_primitive());
                auto &link = result_.links_[i];
                if (fixed || sticky != no_node)
                    result_.scrolling_links_.push({ links.len(), link.bounds, link.clip, sticky });
                links.push(rstd::move(link));
            }
        };
        // Deferred layout may create descendants after later siblings. Collect layers in tree order.
        auto collect_layers = [&](auto &&self, const PaintGroup &parent, Vec<usize> &layers) -> void {
            for (auto i : parent.layers) {
                layers.push(usize(i));
                if (!contexts_[i].isolated)
                    self(self, contexts_[i], layers);
            }
        };
        // Keep the same fragment order for painting and reverse-order hit testing.
        auto visit = [&](auto &&self, PaintGroup &context, bool parent_fixed, Index sticky, Scalar parent_opacity) -> void {
            const bool fixed = parent_fixed || context.viewport_fixed;
            const auto opacity = parent_opacity * context.opacity;
            if (fixed)
                sticky = no_node;
            else if (context.sticky != no_node) {
                result_.sticky_positions_[usize(context.sticky)].parent = sticky;
                sticky = context.sticky;
            }
            const auto first_draw = draws.len();
            append(context.begin, context.contents, fixed, sticky, opacity);
            Vec<usize> layers;
            if (context.isolated || !context.level)
                collect_layers(collect_layers, context, layers);
            rstd::slice_::sort_by_key(layers.as_mut_slice().as_mut_ref(), [&](usize i) {
                return i32(*contexts_[i].level);
            });
            for (auto i : layers)
                if (*contexts_[i].level < 0)
                    self(self, contexts_[i], fixed, sticky, opacity);
            auto cursor = context.contents;
            for (auto i : context.children) {
                auto &child = contexts_[i];
                append(cursor, child.begin, fixed, sticky, opacity);
                if (!child.level)
                    self(self, child, fixed, sticky, opacity);
                cursor = child.end;
            }
            append(cursor, context.end, fixed, sticky, opacity);
            for (auto i : layers)
                if (*contexts_[i].level >= 0)
                    self(self, contexts_[i], fixed, sticky, opacity);
            if (context.masked && first_draw < draws.len())
                draws[first_draw].masked_draws = draws.len() - first_draw - usize(1);
        };
        visit(visit, contexts_[usize()], false, no_node, 1);
        for (auto &link : result_.link_occurrences_)
            for (auto &i : link.boxes)
                i = link_order[usize(i)];
        result_.draws_ = rstd::move(draws);
        result_.boxes_ = rstd::move(boxes);
        result_.links_ = rstd::move(links);
    }

    enum class Mapping { Placement,
                         Scroll,
                         Transform };

    void map_fragments(FragmentMark first, FragmentMark end, BoxTransform mapping, Mapping reason) {
        auto map_clip = [&](auto &item) {
            if (item.clip)
                *item.clip = mapping.map_rect(*item.clip);
        };
        for (auto i = first.draws; i < end.draws; ++i) {
            auto &draw = result_.draws_[i];
            draw.bounds = mapping.map_rect(draw.bounds);
            draw.scale *= mapping.scale;
            if (reason == Mapping::Transform && draw.kind == Layout::Kind::Background)
                draw.kind = Layout::Kind::Fill;
            map_clip(draw);
        }
        for (auto i = first.boxes; i < end.boxes; ++i) {
            auto &box = result_.boxes_[i];
            if (reason == Mapping::Placement) {
                // Relocating a subtree moves its transform origins by the same amount.
                box.bounds = mapping.map_rect(box.bounds);
                box.transform.offset.x += (1 - box.transform.scale) * mapping.offset.x;
                box.transform.offset.y += (1 - box.transform.scale) * mapping.offset.y;
            } else
                box.transform = mapping.compose(box.transform);
            map_clip(box);
        }
        for (auto i = first.links; i < end.links; ++i) {
            auto &link = result_.links_[i];
            link.bounds = mapping.map_rect(link.bounds);
            map_clip(link);
        }
        for (auto i = first.positioned; i < end.positioned; ++i)
            positioned_[i].anchor = mapping.map(positioned_[i].anchor);
    }

    void translate(FragmentMark first, FragmentMark end, Point delta) {
        map_fragments(first, end, { delta }, Mapping::Placement);
    }

    void apply_transform(FragmentMark start, FragmentMark end, const ComputedStyle &format, Rect box) {
        if (format.transformed) {
            const Size size { box.width, box.height };
            const auto origin = format.transform_origin(size);
            auto offset = format.translation(size);
            offset.x += (1 - format.scale) * (box.x + origin.x);
            offset.y += (1 - format.scale) * (box.y + origin.y);
            map_fragments(start, end, { offset, format.scale }, Mapping::Transform);
        }
    }

    void apply_object_effects(FragmentMark start, FragmentMark end, const ComputedStyle &format, Rect box) {
        apply_transform(start, end, format, box);
        if (format.visibility == Visibility::Visible && format.has_mask() && start.draws < end.draws)
            result_.draws_[start.draws].masked_draws = end.draws - start.draws - usize(1);
        if (format.opacity < 1)
            for (auto i = start.draws; i < end.draws; ++i)
                if (result_.draws_[i].kind != Layout::Kind::Mask)
                    result_.draws_[i].opacity *= format.opacity;
    }

    auto scroll_extent(FragmentMark first, FragmentMark end, Point edge) const -> Point {
        for (auto i = first.boxes; i < end.boxes; ++i) {
            const auto &box = result_.boxes_[i];
            const auto visual = box.visual_bounds();
            const auto rect = box.clip ? clipped(visual, *box.clip) : visual;
            if (rect.width > 0)
                edge.x = max(edge.x, rect.x + rect.width);
            if (rect.height > 0)
                edge.y = max(edge.y, rect.y + rect.height);
            if (!box.clip && box.transform.scale != 1) {
                edge.x = max(edge.x, box.bounds.x + box.bounds.width);
                edge.y = max(edge.y, box.bounds.y + box.bounds.height);
            }
        }
        for (auto i = first.draws; i < end.draws; ++i) {
            const auto &draw = result_.draws_[i];
            if (draw.kind != Layout::Kind::Text)
                continue;
            const auto rect = draw.clip ? clipped(draw.bounds, *draw.clip) : draw.bounds;
            if (rect.width > 0)
                edge.x = max(edge.x, rect.x + rect.width);
        }
        return edge;
    }

    auto scroll_offset(NodeId id) const -> Point {
        if (id != no_node)
            for (const auto &entry : options_.scroll_offsets)
                if (entry.node == document_.handle(id))
                    return { entry.left, entry.top };
        return {};
    }

    void apply_overflow(NodeId id, Rect port, FragmentMark contents, FragmentMark end, Scalar extent) {
        auto &owner = result_.boxes_[contents.boxes - usize(1)];
        const auto edge = scroll_extent(contents, end, { port.x + port.width, port.y + max(port.height, extent) });
        owner.scroll_width = edge.x - port.x;
        owner.scroll_height = edge.y - port.y;
        const auto offset = scroll_offset(id);
        owner.scroll_left = max(0., min(offset.x, owner.scroll_width - port.width));
        owner.scroll_top = max(0., min(offset.y, owner.scroll_height - port.height));
        if (owner.scroll_top || owner.scroll_left)
            map_fragments(contents, end, { { -owner.scroll_left, -owner.scroll_top } }, Mapping::Scroll);
        // An inner scrollport consumes its sticky descendants before clipping.
        // The root keeps the remaining constraints for scroll-only updates.
        if (!sticky_boxes_.is_empty())
            sticky_boxes_.retain([&](const StickyBox &item) {
                const auto &group = contexts_[item.context];
                if (group.begin.boxes < contents.boxes || group.begin.boxes >= end.boxes)
                    return true;
                const auto position = sticky_limits(item, port, Some(contents.boxes - usize(1)));
                translate(group.begin, group.end, position.offset({}));
                return false;
            });
        clip_overflow(owner, contents, end, port);
    }

    void clip_overflow(Layout::Box &owner, FragmentMark contents, FragmentMark end, Rect port) {
        const auto &format = style(owner.id);
        if (format.overflow_x == Overflow::Visible) {
            port.x = -max_extent;
            port.width = max_extent * 2;
        } else if (format.overflow_y == Overflow::Visible) {
            port.y = -max_extent;
            port.height = max_extent * 2;
        }
        const auto radius = format.overflow_x == Overflow::Visible || format.overflow_y == Overflow::Visible
                                ? 0.
                                : inner_radius(owner.bounds, port, corner_radius(owner.bounds, format));
        if (radius > 0) {
            owner.overflow_clip = Index(result_.rounded_clips_.len().to_primitive());
            result_.rounded_clips_.push({ { {}, radius } });
        }
        clip_fragments(contents, end, port, owner.overflow_clip);
    }

    void clip_fragments(FragmentMark contents, FragmentMark end, Rect port, Index rounded = no_node) {
        auto clip = [&](auto &item) {
            item.clip = Some(item.clip ? clipped(*item.clip, port) : Rect(port));
            if (item.rounded_clip == no_node)
                item.rounded_clip = rounded;
        };
        for (auto i = contents.draws; i < end.draws; ++i)
            clip(result_.draws_[i]);
        for (auto i = contents.boxes; i < end.boxes; ++i)
            clip(result_.boxes_[i]);
        for (auto i = contents.links; i < end.links; ++i)
            clip(result_.links_[i]);
    }

    void finish_block(FragmentMark start, FragmentMark end, const BlockFlow &flow, BoxEdges border, BoxEdges padding) {
        auto &box = result_.boxes_[start.boxes];
        const auto &format = style(box.id);
        const auto spare = max(0., box.content_size.height - flow.height);
        const auto alignment = format.display == Display::TableCell ? format.vertical_align
                               : flow.center_button                 ? VerticalAlign::Middle
                                                                    : VerticalAlign::Baseline;
        const auto shift = alignment == VerticalAlign::Middle   ? spare / 2
                           : alignment == VerticalAlign::Bottom ? spare
                                                                : 0.;
        if (shift > 0) {
            auto in_flow = flow.end;
            in_flow.positioned = min(in_flow.positioned, end.positioned);
            translate(flow.begin, in_flow, { 0, shift });
            if (box.first_baseline)
                *box.first_baseline += shift;
            if (box.last_baseline && flow.height > 0)
                *box.last_baseline += shift;
        }
        if (result_.is_scroll_container(box.id, format))
            apply_overflow(box.id, inset(box.bounds, border), flow.begin, end, flow.height + padding.vertical());
        else if (box.id != result_.viewport_overflow_ && (format.overflow_x == Overflow::Clip || format.overflow_y == Overflow::Clip))
            clip_overflow(box, flow.begin, end, inset(box.bounds, border));
        apply_transform(start, end, format, box.bounds);
    }

    auto intrinsic_size(ref<str> source) -> Option<Size> {
        if (!options_.image_size || source->is_empty())
            return None();
        if (auto found = image_sizes_.get(source))
            return found->get();
        auto lookup = *options_.image_size;
        auto size = (*lookup)(source);
        if (!size || !valid_extent(size->width) || !valid_extent(size->height) || size->width == 0 || size->height == 0)
            size = None();
        image_sizes_.insert(ref<str>(source), Option<Size>(size));
        return size;
    }

    auto intrinsic_size(NodeId id) -> Option<Size> {
        const auto &node = document_.node(id);
        if (node.is_svg_viewport()) {
            if (options_.svg_size) {
                auto lookup = *options_.svg_size;
                auto size = (*lookup)(id);
                if (size && valid_extent(size->width) && valid_extent(size->height) && size->width > 0 && size->height > 0)
                    return size;
            }
            return None();
        }
        if (node.image_broken && node.attribute("alt"_str))
            return Some(Size {});
        return node.local_image ? node.local_image : intrinsic_size(node.resource.as_str());
    }

    auto inline_replaced_size(NodeId id, const ComputedStyle &format, Scalar width, Option<Scalar> height_basis,
                              bool stretch = false) -> Size {
        const auto &node = document_.node(id);
        const auto border = border_edges(format, width);
        const auto padding = padding_edges(format, width);
        const auto margin = resolve_edges(format.margin, width, format.font_size);
        const auto horizontal = border.horizontal() + padding.horizontal();
        const auto vertical = border.vertical() + padding.vertical();
        const ImageSize image { node.has_image() ? intrinsic_size(id) : None<Size>(), format };
        const auto definite = content_height_basis(format, height_basis, vertical, margin.vertical(), stretch);
        const bool embedded = node.role == ContentRole::Frame || node.is_svg_viewport();
        const auto fallback = definite ? *definite : format.font_size;
        const auto vertical_limits = height_limits(format, height_basis, vertical);
        const auto desired = format.width.unit == LengthUnit::Auto || format.width.is_intrinsic()
                                 ? image.automatic_width(definite, vertical_limits, embedded ? 300.0 : fallback)
                                 : content_size(format.width, width, format.font_size, horizontal, format.border_box);
        const auto advance = width_limits(format, width, horizontal).clamp(desired);
        const auto height = vertical_limits.clamp(definite ? *definite : image.automatic_height(advance, embedded ? 150.0 : fallback));
        return { max(0.0, advance + horizontal + margin.horizontal()), max(0.0, height + vertical + margin.vertical()) };
    }

    auto image_tile(Rect box, Option<Size> natural, ObjectFit fit, ObjectPosition position, Scalar font,
                    BackgroundSize size = {}) const -> Rect {
        Size object { box.width, box.height };
        if (!natural && fit == ObjectFit::None) {
            object.width = used(size.width, box.width, font, box.width);
            object.height = used(size.height, box.height, font, box.height);
        } else if (natural && fit == ObjectFit::None) {
            const auto ratio = natural->width / natural->height;
            object.width = used(size.width, box.width, font, natural->width);
            object.height = used(size.height, box.height, font, object.width / ratio);
            if (size.width.unit == LengthUnit::Auto && size.height.unit != LengthUnit::Auto)
                object.width = object.height * ratio;
        } else if (natural && fit != ObjectFit::Fill) {
            const auto sx = box.width / natural->width, sy = box.height / natural->height;
            auto scale = fit == ObjectFit::Cover ? max(sx, sy) : min(sx, sy);
            if (fit == ObjectFit::ScaleDown)
                scale = min(1.0, scale);
            object = { natural->width * scale, natural->height * scale };
        }
        const auto offset = [&](ObjectPosition::Axis axis, Scalar spare) {
            const auto amount = used(axis.offset, spare, font);
            return axis.from_end ? spare - amount : amount;
        };
        return { offset(position.x, box.width - object.width), offset(position.y, box.height - object.height), object.width, object.height };
    }

    void draw_frame(NodeId id, const ComputedStyle &format, Rect box, Scalar radius) {
        if (format.visibility == Visibility::Visible && box.width > 0 && box.height > 0)
            result_.draws_.push({ .kind = Layout::Kind::Frame, .bounds = box, .radius = radius, .local = Some(document_.handle(id)), .foreground = true });
    }

    void draw_image(NodeId id, const ComputedStyle &format, Rect box, Option<Size> natural, Scalar radius) {
        if (format.visibility != Visibility::Visible || (natural && (!natural->width || !natural->height)))
            return;
        const auto &node = document_.node(id);
        const auto tile = image_tile(box, natural, format.object_fit, format.object_position, format.font_size);
        result_.draws_.push({ .kind = Layout::Kind::Image, .bounds = box, .source = node.resource.clone(), .tile = tile, .rendering = format.image_rendering, .radius = radius, .local = (node.local_image || node.is_svg_viewport()) ? Some(document_.handle(id)) : None<NodeHandle>() });
    }

    template <class F>
    void background_images(const ComputedStyle &style, F visit) const {
        for (auto i = style.background_images.len(); i != usize();) {
            const auto &image = style.background_images[--i];
            if (image.gradient || (image.has_url() && (options_.image_size || options_.image_sizing || options_.image_without_natural_size)))
                visit(i, image);
        }
    }

    void reserve_background(const ComputedStyle &style) {
        if (style.visibility != Visibility::Visible)
            return;
        if (style.background.alpha) {
            const auto plain = !style.has_background_image() && !style.has_mask();
            result_.draws_.push({ plain ? Layout::Kind::Background : Layout::Kind::Fill, {}, style.background });
        }
        background_images(style, [&](usize i, const BackgroundImage &image) {
            result_.draws_.push({ .kind = Layout::Kind::Image, .color = style.color, .source = image.source.clone(), .repeat = style.background_layer(i).repeat, .rendering = style.image_rendering, .gradient = image.gradient.clone() });
        });
    }

    auto image_sizing(ref<str> source) -> ImageSizing {
        if (options_.image_sizing)
            return (**options_.image_sizing)(source);
        if (options_.image_without_natural_size && (**options_.image_without_natural_size)(source))
            return ImageSizing::DefaultObject;
        return ImageSizing::Natural;
    }

    void position_layer(Layout::Draw &draw, const BackgroundLayer &layer, ref<str> source, Rect area, Scalar font) {
        draw.tile = {};
        const auto sizing = draw.gradient ? ImageSizing::DefaultObject : image_sizing(source);
        const auto natural = sizing == ImageSizing::DefaultObject ? None<Size>() : intrinsic_size(source);
        if (sizing == ImageSizing::DefaultObject || natural) {
            auto fit = layer.size.fit;
            if (sizing == ImageSizing::RatioOnly && fit == ObjectFit::None &&
                layer.size.width.unit == LengthUnit::Auto && layer.size.height.unit == LengthUnit::Auto)
                fit = ObjectFit::Contain;
            draw.tile = image_tile(area, natural, fit, layer.position, font, layer.size);
            if (draw.gradient && (*draw.gradient)->needs_size)
                draw.gradient = Some(rstd::sync::Arc<LinearGradient>::make((*draw.gradient)->resolve({ draw.tile.width, draw.tile.height })));
        }
        draw.tile.x += area.x - draw.bounds.x;
        draw.tile.y += area.y - draw.bounds.y;
    }

    auto update_background(usize index, const BackgroundBoxes &boxes, const ComputedStyle &style, Scalar radius = 0, Option<Rect> canvas = {}) -> usize {
        if (style.visibility != Visibility::Visible)
            return index;
        const auto clip = [&](auto &draw, BackgroundOrigin box) {
            draw.bounds = canvas ? *canvas : boxes.area(box);
            draw.radius = canvas ? 0 : inner_radius(boxes.bounds, draw.bounds, radius);
        };
        if (style.background.alpha) {
            const auto last = style.background_images.is_empty() ? usize() : style.background_images.len() - usize(1);
            clip(result_.draws_[index++], style.background_layer(last).clip);
        }
        background_images(style, [&](usize i, const BackgroundImage &image) {
            const auto layer = style.background_layer(i);
            auto &draw = result_.draws_[index++];
            clip(draw, layer.clip);
            position_layer(draw, layer, image.source.as_str(), boxes.area(layer.origin), style.font_size);
        });
        return index;
    }

    static auto rounded_border(BoxEdges border, const ComputedStyle &style) -> bool {
        if (border.top <= 0 || border.top != border.bottom || border.top != border.left || border.top != border.right ||
            style.border_radius == Length {} || collapsed_table(style))
            return false;
        for (unsigned i {}; i < 4; ++i)
            if (style.border_style[i] != BorderStyle::Solid)
                return false;
        return true;
    }

    void reserve_shadows(const ComputedStyle &style, bool inner) {
        for (auto i = style.box_shadows.len(); i != usize();) {
            const auto &shadow = style.box_shadows[--i];
            if (shadow.inset == inner)
                result_.draws_.push({ .kind = Layout::Kind::Shadow, .color = shadow.color ? *shadow.color : style.color, .shadow = Some(rstd::sync::Arc<Shadow>::make(Shadow(shadow))) });
        }
    }

    auto reserve_decoration(BoxEdges border, const ComputedStyle &style, bool shared = false) -> usize {
        const auto first = result_.draws_.len();
        if (style.visibility != Visibility::Visible)
            return first;
        if (style.has_mask()) {
            const auto &mask = **style.mask;
            result_.draws_.push({ .kind = Layout::Kind::Mask, .color = style.color, .source = mask.image.source.clone(), .repeat = mask.geometry.repeat, .rendering = style.image_rendering, .gradient = mask.image.gradient.clone() });
        }
        if (style.backdrop_blur && *style.backdrop_blur > 0)
            result_.draws_.push({ .kind = Layout::Kind::Backdrop, .backdrop_sigma = *style.backdrop_blur });
        if (!shared)
            reserve_shadows(style, false);
        if (&style != canvas_background_)
            reserve_background(style);
        if (shared)
            return first;
        reserve_shadows(style, true);
        const bool rounded = rounded_border(border, style);
        const auto edges = result_.draws_.len();
        const Scalar widths[] { border.top, border.right, border.bottom, border.left };
        for (unsigned i {}; i < 4; ++i) {
            const auto color = style.border_color_at(i);
            if (widths[i] <= 0 || !color.alpha)
                continue;
            if (rounded) {
                auto slot = edges;
                while (slot < result_.draws_.len() && result_.draws_[slot].color != color)
                    ++slot;
                if (slot == result_.draws_.len())
                    result_.draws_.push({ Layout::Kind::Border, {}, color });
                result_.draws_[slot].border_sides |= 1u << i;
                continue;
            }
            const auto kind = style.border_style[i] == BorderStyle::Dashed   ? Layout::Kind::Dashed
                              : style.border_style[i] == BorderStyle::Dotted ? Layout::Kind::Dotted
                                                                             : Layout::Kind::Fill;
            result_.draws_.push({ kind, {}, color });
        }
        if (style.has_mask())
            result_.draws_[first].masked_draws = result_.draws_.len() - first - usize(1);
        return first;
    }

    void update_decoration(usize first_draw, Rect bounds, BoxEdges border, BoxEdges padding, const ComputedStyle &style,
                           bool shared = false) {
        if (style.visibility != Visibility::Visible)
            return;
        auto index = first_draw;
        const bool rounded = !shared && rounded_border(border, style);
        const auto radius = corner_radius(bounds, style);
        if (style.has_mask()) {
            auto &mask = result_.draws_[index++];
            const auto &layer = (*style.mask)->geometry;
            const BackgroundBoxes boxes { bounds, border, padding };
            mask.bounds = boxes.area(layer.clip);
            position_layer(mask, layer, (*style.mask)->image.source.as_str(), boxes.area(layer.origin), style.font_size);
        }
        if (style.backdrop_blur && *style.backdrop_blur > 0) {
            auto &draw = result_.draws_[index++];
            draw.bounds = bounds;
            draw.radius = radius;
        }
        if (!shared)
            for (const auto &shadow : style.box_shadows) {
                if (!shadow.inset) {
                    auto &draw = result_.draws_[index++];
                    draw.bounds = bounds;
                    draw.radius = radius;
                }
            }
        if (&style != canvas_background_)
            index = update_background(index, { bounds, border, padding }, style, radius);
        if (shared)
            return;
        for (const auto &shadow : style.box_shadows) {
            if (shadow.inset) {
                auto &draw = result_.draws_[index++];
                draw.bounds = inset(bounds, border);
                draw.radius = inner_radius(bounds, draw.bounds, radius);
            }
        }
        if (collapsed_table(style)) {
            // Only half of a collapsed border contributes to the table wrapper.
            bounds = { bounds.x - border.left, bounds.y - border.top, bounds.width + border.horizontal(), bounds.height + border.vertical() };
            border = { border.top * 2, border.right * 2, border.bottom * 2, border.left * 2 };
        }
        const Scalar widths[] { border.top, border.right, border.bottom, border.left };
        unsigned painted {};
        for (unsigned i {}; i < 4; ++i) {
            if (widths[i] <= 0 || (painted & (1u << i)) || !style.border_color_at(i).alpha)
                continue;
            auto &draw = result_.draws_[index++];
            draw.bounds = rounded ? bounds : border.edge(bounds, i);
            if (rounded) {
                draw.radius = radius;
                draw.border_width = border.top;
                painted |= draw.border_sides;
            } else if (style.border_style[i] == BorderStyle::Solid && !collapsed_table(style)) {
                const auto join = [&](unsigned adjacent) {
                    return style.border_style[adjacent] == BorderStyle::Solid && style.border_color_at(adjacent) != draw.color
                               ? widths[adjacent]
                               : 0.;
                };
                draw.join_start = join((i + 3) % 4);
                draw.join_end = join((i + 1) % 4);
                if (draw.join_start || draw.join_end) {
                    draw.kind = Layout::Kind::Segment;
                    draw.border_sides = 1u << i;
                    // Plain vertical edges exclude the corner rectangles owned by top and bottom.
                    if (i % 2) {
                        draw.bounds.y -= i == 1 ? draw.join_start : draw.join_end;
                        draw.bounds.height += draw.join_start + draw.join_end;
                    }
                }
            }
        }
    }

    auto link_index(NodeId id) -> usize {
        if (auto index = link_indices_.get(usize(id)))
            return **index;
        const auto index = result_.link_occurrences_.len();
        link_indices_.insert(usize(id), usize(index));
        result_.link_occurrences_.push({ id, {}, {} });
        return index;
    }

    auto place_link(usize occurrence, ref<str> target, Rect bounds) -> bool {
        if (result_.links_.len() == usize(~Index {}))
            return false;
        auto &link = result_.link_occurrences_[occurrence];
        if (bounds.width > 0 && bounds.height > 0)
            link.boxes.push(static_cast<Index>(result_.links_.len().to_primitive()));
        result_.links_.push({ String::make(target), bounds, link.id, {}, style(link.id).pointer_events && style(link.id).visibility == Visibility::Visible });
        return true;
    }

    void append_link_label(LinkLabel &label, NodeId id, NodeId owner, Index depth) const {
        const auto display = style(id).display;
        const auto &node = document_.node(id);
        if (depth > max_depth || !participates(node) || display == Display::None || (id != owner && !node.link.is_empty()))
            return;
        if (node.is_text()) {
            label.append(node.text.as_str());
            return;
        }
        if (node.role == ContentRole::LineBreak) {
            label.pending_space = true;
            return;
        }
        if (node.role == ContentRole::Image) {
            if (const auto alt = node.attribute("alt"_str))
                label.append(*alt);
            return;
        }
        if (display != Display::Inline && display != Display::Contents)
            label.pending_space = true;
        for (auto child : document_.layout_children(id))
            append_link_label(label, child, owner, depth + 1);
        if (display != Display::Inline && display != Display::Contents)
            label.pending_space = true;
    }

    auto layout_text(NodeId owner, const TextRequest &request) -> Result<rstd::sync::Arc<ParagraphLayout>, Error> {
        if (options_.paragraphs) {
            if (auto cached = options_.paragraphs->lookup(owner, request)) {
                ++result_.paragraph_cache_hits_;
                return Ok(rstd::move(cached).unwrap());
            }
        }
        ++result_.text_layouts_;
        auto measured = text_->layout(request);
        if (!measured)
            return Err(measured.unwrap_err());
        if (request.intrinsic)
            *measured = ParagraphLayout { .size = measured->size, .last_baseline = measured->last_baseline, .average_char_width = measured->average_char_width, .max_char_width = measured->max_char_width, .zero_width = measured->zero_width };
        auto line = rstd::sync::Arc<ParagraphLayout>::make(rstd::move(measured).unwrap());
        if (options_.paragraphs)
            options_.paragraphs->remember(owner, request, line);
        return Ok(rstd::move(line));
    }

    auto measure_paragraph(const Paragraph &source, const ComputedStyle &style, Scalar width,
                           Option<IntrinsicWidth> intrinsic = {}, NodeId owner = no_node, slice<TextLineBand> line_bands = {})
        -> Result<rstd::sync::Arc<ParagraphLayout>, Error> {
        const auto mode = intrinsic.unwrap_or(IntrinsicWidth::MaxContent);
        const auto space = intrinsic && mode == IntrinsicWidth::MaxContent ? WhiteSpace::NoWrap : style.white_space;
        TextRequest request { source.text.as_str(), text_style(style), width, style.line_height, used(style.text_indent, width, style.font_size), style.text_align, space, style.direction, source.spans.as_slice(), source.images.as_slice(), source.links.as_slice(), source.inlines.as_slice(), source.spaces.as_slice(), intrinsic.is_some() };
        request.intrinsic_width = mode;
        request.overflow_wrap = style.overflow_wrap;
        request.line_bands = line_bands;
        if (!intrinsic && space == WhiteSpace::NoWrap && style.overflow_x != Overflow::Visible &&
            style.text_overflow == TextOverflow::Ellipsis && source.images.is_empty() && !scroll_offset(owner).x)
            request.text_overflow = style.text_overflow;
        return layout_text(owner, request);
    }

    void paint_generated(const ComputedStyle &format, Rect bounds, Scalar width) {
        const auto start = mark();
        const auto border = border_edges(format, width);
        const auto padding = padding_edges(format, width);
        update_decoration(reserve_decoration(border, format), bounds, border, padding, format);
        apply_object_effects(start, mark(), format, bounds);
    }

    auto place_object(const Paragraph &source, usize index, Rect bounds, Scalar width) -> Result<empty, Error> {
        const auto &placed = source.images[index];
        const auto &placement = source.placements[index];
        if (const auto &box = placement.box) {
            translate(box->begin, box->end, { bounds.x, bounds.y });
            return Ok(empty {});
        }
        const auto start = mark();
        bounds.x += placement.relative.x;
        bounds.y += placement.relative.y;
        const auto &format = placement.generated ? *placement.generated : style(placed.id);
        bounds = inset(bounds, resolve_edges(format.margin, width, format.font_size));
        if (placement.link != no_node && !place_link(link_index(placement.link), document_.node(placement.link).link.as_str(), bounds))
            return Err(Error::Limit);
        if (placement.generated) {
            paint_generated(format, bounds, width);
            return Ok(empty {});
        }
        const auto &node = document_.node(placed.id);
        const auto border = border_edges(format, width);
        const auto padding = padding_edges(format, width);
        const auto content = inset(inset(bounds, border), padding);
        result_.boxes_.push({ placed.id, bounds, { border.left, border.top }, { border.right, border.bottom }, {}, { content.width, content.height }, { padding.left, padding.top } });
        update_decoration(reserve_decoration(border, format), bounds, border, padding, format);
        const auto radius = inner_radius(bounds, content, corner_radius(bounds, format));
        if (node.has_image())
            draw_image(placed.id, format, content, intrinsic_size(placed.id), radius);
        else if (node.role == ContentRole::Frame)
            draw_frame(placed.id, format, content, radius);
        apply_object_effects(start, mark(), format, bounds);
        return Ok(empty {});
    }

    struct AtomicMetrics {
        Scalar ascent {}, descent {}, space {};
    };
    auto atomic_metrics(const Paragraph &source, const ComputedStyle &style, bool strut_needed)
        -> Result<AtomicMetrics, Error> {
        Scalar ascent {}, descent {}, space {};
        const auto gap_needed = [&] {
            for (const auto &placement : source.placements)
                if (placement.space_before)
                    return true;
            return false;
        };
        if (style.font_size > 0 && (strut_needed || gap_needed())) {
            auto strut = layout_text(no_node, { .text = " "_str, .style = text_style(style), .line_height = style.line_height, .intrinsic = true });
            if (!strut)
                return Err(strut.unwrap_err());
            const auto &metrics = **strut;
            space = metrics.size.width;
            if (strut_needed) {
                ascent = metrics.last_baseline ? *metrics.last_baseline : metrics.size.height;
                descent = metrics.size.height - ascent;
            }
        }
        return Ok(AtomicMetrics { ascent, descent, space });
    }

    auto atomic_lines(const Paragraph &source, const ComputedStyle &style, Point origin, Scalar width,
                      Option<Scalar> *last_baseline, slice<TextLineBand> line_bands)
        -> Result<Scalar, Error> {
        const auto start = mark();
        auto metrics = atomic_metrics(source, style, style.normal_line_height || style.line_height > 0);
        if (!metrics)
            return Err(metrics.unwrap_err());
        const auto [ascent, descent, space] = *metrics;
        if (style.writing_mode != WritingMode::HorizontalTb) {
            Scalar y = origin.y;
            for (usize i {}; i < source.images.len(); ++i) {
                const auto &size = source.images[i].size;
                const auto x = style.writing_mode == WritingMode::VerticalRl ? width - size.width : 0.;
                if (source.placements[i].space_before)
                    y += space;
                if (auto placed = place_object(source, i, { origin.x + x, y, size.width, size.height }, width); !placed)
                    return Err(placed.unwrap_err());
                y += size.height;
            }
            foreground(start);
            return Ok(y - origin.y);
        }
        const bool wrap = style.white_space == WhiteSpace::Normal || style.white_space == WhiteSpace::PreWrap;
        const bool rtl = style.direction == Direction::Rtl;
        Scalar height {};
        usize band {};
        for (usize next {}; next < source.images.len();) {
            const auto first = next;
            const auto gap = [&](usize i) {
                return i != first && source.placements[i].space_before ? space : 0.;
            };
            const auto indent = first == usize() ? used(style.text_indent, width, style.font_size) : 0.;
            while (band < line_bands.len() && height >= line_bands[band].bottom)
                ++band;
            const auto left = band < line_bands.len() ? line_bands[band].left : 0.;
            const auto right = band < line_bands.len() ? line_bands[band].right : 0.;
            const auto available = width - left - right - indent;
            if (wrap && left + right > 0 && source.images[next].size.width > available) {
                height = line_bands[band].bottom;
                continue;
            }
            Scalar advance {}, baseline = ascent, below = descent, top {}, bottom {};
            while (next < source.images.len()) {
                const auto &object = source.images[next];
                const auto extent = gap(next) + object.size.width;
                if (wrap && first < next && advance + extent > available)
                    break;
                advance += extent;
                if (object.vertical_align == VerticalAlign::Baseline) {
                    const auto above = object.ascent();
                    baseline = max(baseline, above);
                    below = max(below, object.size.height - above);
                } else if (object.vertical_align == VerticalAlign::Bottom)
                    bottom = max(bottom, object.size.height);
                else
                    top = max(top, object.size.height);
                ++next;
            }
            baseline = max(baseline, bottom - below);
            const auto extent = max(baseline + below, top);
            if (last_baseline)
                *last_baseline = Some(height + baseline);
            const auto free = available - advance;
            const auto align = line_alignment(style.text_align, style.direction, free < 0);
            const auto shift = align == LineAlignment::Right ? free : align == LineAlignment::Center ? free / 2
                                                                                                     : 0.;
            auto x = origin.x + left + (rtl ? advance : indent) + shift;
            for (auto i = first; i < next; ++i) {
                const auto &object = source.images[i];
                const auto y = object.vertical_align == VerticalAlign::Top      ? 0.
                               : object.vertical_align == VerticalAlign::Bottom ? extent - object.size.height
                                                                                : baseline - object.ascent();
                x += rtl ? -gap(i) - object.size.width : gap(i);
                const Rect bounds { x, origin.y + height + y, object.size.width, object.size.height };
                if (auto placed = place_object(source, i, bounds, width); !placed)
                    return Err(placed.unwrap_err());
                if (!rtl)
                    x += object.size.width;
            }
            height += extent;
        }
        foreground(start);
        return Ok(Scalar(height));
    }

    struct InlineGeometry {
        Option<Rect> first;
        Rect last {};
        void add(Rect rect) {
            if (!first)
                first = Some(Rect(rect));
            last = rect;
        }
    };

    auto position_inlines(const Paragraph &source, slice<InlineGeometry> geometry, Point origin, Scalar height) -> Result<empty, Error> {
        for (const auto &entry : source.positioned) {
            auto child = entry.child;
            auto anchor = origin;
            if (source.line_start && source.inlines[entry.marker].range.begin == byte_index(source.text)) {
                anchor.y += height;
            } else if (!geometry.is_empty()) {
                if (const auto &marker = geometry[entry.marker].first)
                    anchor = { marker->x, marker->y };
            }
            child.anchor.x += anchor.x;
            child.anchor.y += anchor.y;
            const auto index = positioned_.len();
            defer_positioned(rstd::move(child));
            if (!entry.container)
                continue;
            Rect bounds { origin.x, origin.y };
            if (!geometry.is_empty()) {
                const auto &fragments = geometry[*entry.container];
                if (fragments.first) {
                    const bool rtl = style(source.inlines[*entry.container].id).direction == Direction::Rtl;
                    const auto &start = *fragments.first;
                    const auto &end = fragments.last;
                    const auto x = rtl ? end.x : start.x;
                    const auto right = rtl ? start.x + start.width : end.x + end.width;
                    bounds = { x, start.y, max(0., right - x), max(0., end.y + end.height - start.y) };
                }
            }
            auto placed = place_positioned(index, bounds, ContainingBlock::Positioned);
            if (!placed)
                return Err(placed.unwrap_err());
        }
        return Ok(empty {});
    }

    auto paragraph(Paragraph &source, const ComputedStyle &style, Point origin, Scalar width, NodeId owner = no_node,
                   Option<Scalar> *last_baseline = nullptr, slice<TextLineBand> line_bands = {})
        -> Result<Scalar, Error> {
        if (source.text.is_empty()) {
            for (const auto &item : source.inlines)
                if (item.id != no_node)
                    result_.boxes_.push({ item.id, { origin.x, origin.y, 0, 0 } });
            if (auto placed = position_inlines(source, {}, origin, 0); !placed)
                return Err(placed.unwrap_err());
            return Ok(Scalar {});
        }
        if (source.atomic_only && source.needs_atomic_layout && source.links.is_empty() && source.inlines.is_empty())
            return atomic_lines(source, style, origin, width, last_baseline, line_bands);
        auto result = measure_paragraph(source, style, width, {}, owner, line_bands);
        if (result.is_err())
            return Err(result.unwrap_err());
        const auto &paragraph = **result;
        const auto size = paragraph.size;
        if (last_baseline)
            *last_baseline = paragraph.last_baseline;
        if (!valid_extent(size.width) || !valid_extent(size.height))
            return Err(Error::Backend);
        Vec<usize> occurrences;
        for (const auto &link : source.links)
            occurrences.push(link_index(link.id));
        for (const auto &link : paragraph.links) {
            if (usize(link.index) >= source.links.len() || !valid_extent(link.bounds.width) ||
                !valid_extent(link.bounds.height) || !__builtin_isfinite(link.bounds.x) || !__builtin_isfinite(link.bounds.y))
                return Err(Error::Backend);
            auto bounds = link.bounds;
            bounds.x += origin.x;
            bounds.y += origin.y;
            const auto &range = source.links[usize(link.index)];
            if (!place_link(occurrences[usize(link.index)], range.target, bounds))
                return Err(Error::Limit);
        }
        const auto first = mark();
        Vec<InlineGeometry> geometry;
        if (!source.positioned.is_empty())
            geometry.resize_with(source.inlines.len(), [] {
                return InlineGeometry {};
            });
        for (const auto &fragment : paragraph.inlines) {
            if (usize(fragment.index) >= source.inlines.len() || !valid_extent(fragment.bounds.width) ||
                !valid_extent(fragment.bounds.height) || !rstd::f64(fragment.bounds.x).is_finite() || !rstd::f64(fragment.bounds.y).is_finite())
                return Err(Error::Backend);
            const auto index = usize(fragment.index);
            const auto id = source.inlines[index].id;
            auto bounds = fragment.bounds;
            bounds.x += origin.x;
            bounds.y += origin.y;
            if (id == no_node) {
                geometry[index].add(bounds);
                continue;
            }
            const auto &format = this->style(id);
            const auto border = border_edges(format, width);
            const auto padding = padding_edges(format, width);
            bounds.y -= border.top + padding.top;
            bounds.height += border.vertical() + padding.vertical();
            if (!geometry.is_empty())
                geometry[index].add(inset(bounds, border));
            result_.boxes_.push({ id, bounds, { border.left, border.top } });
            update_decoration(reserve_decoration(border, format), bounds, border, padding, format);
        }
        if (source.has_visible_text) {
            result_.draws_.push({ .kind = Layout::Kind::Text,
                                  .bounds = { origin.x, origin.y, max(size.width, width), size.height },
                                  .paragraph = Some(rstd::move(result).unwrap()) });
        }
        for (const auto &image : paragraph.images) {
            if (usize(image.index) >= source.images.len() || !valid_extent(image.bounds.width) ||
                !valid_extent(image.bounds.height) || !__builtin_isfinite(image.bounds.x) || !__builtin_isfinite(image.bounds.y))
                return Err(Error::Backend);
            auto bounds = image.bounds;
            bounds.x += origin.x;
            bounds.y += origin.y;
            if (auto placed = place_object(source, usize(image.index), bounds, width); !placed)
                return Err(placed.unwrap_err());
        }
        foreground(first);
        if (auto placed = position_inlines(source, geometry.as_slice(), origin, size.height); !placed)
            return Err(placed.unwrap_err());
        return Ok(Scalar(size.height));
    }

    void fill(Rect bounds, Color color, Scalar radius = 0) {
        result_.draws_.push({ .kind = Layout::Kind::Fill, .bounds = bounds, .color = color, .radius = radius });
    }

    static constexpr Scalar scrollbar_width = 15;
    static constexpr BoxEdges select_insets { 1, scrollbar_width + 1, 1, 4 };

    struct ControlLine {
        ParagraphLayout layout;
        NodeId editor { no_node };
        Color caret_color;
        LineAlignment alignment { LineAlignment::Left };
    };

    struct ControlMetrics {
        Scalar width {}, height {}, line_height {};
        Option<Scalar> baseline;
        Option<Box<ControlLine>> prepared;
    };

    auto control_metrics(NodeId id, bool measure_width, bool prepare = false) -> Result<ControlMetrics, Error> {
        const auto kind = document_.control_kind(id);
        if (kind == ControlKind::Checkbox || kind == ControlKind::Radio)
            return Ok(ControlMetrics {});
        const auto &format = style(id);
        if (document_.node(id).role == ContentRole::Progress)
            return Ok(ControlMetrics { .width = format.font_size * 10, .height = format.font_size });
        const auto measure = [&](ref<str> text) {
            return layout_text(id, { .text = text, .style = text_style(format), .line_height = format.line_height, .white_space = WhiteSpace::NoWrap, .direction = format.direction, .intrinsic = true, .primary_font_metrics = true });
        };
        const bool multiline = document_.node(id).role == ContentRole::TextArea;
        ControlMetrics metrics;
        if (prepare && !multiline) {
            auto text = prepare_control_text(id, {});
            if (!text)
                return Err(text.unwrap_err());
            metrics.prepared = Some(Box<ControlLine>::make(text.unwrap()));
        }
        const auto label = kind == ControlKind::Button || kind == ControlKind::Select ? document_.control_text(id) : ""_str;
        Option<rstd::sync::Arc<ParagraphLayout>> strut;
        if (!metrics.prepared || (*metrics.prepared)->layout.size.height == 0) {
            auto measured = measure(label->is_empty() ? "0"_str : label);
            if (!measured)
                return Err(measured.unwrap_err());
            strut = Some(measured.unwrap());
        }
        const auto &line = strut ? **strut : (*metrics.prepared)->layout;
        if (!valid_extent(line.size.width) || !valid_extent(line.size.height))
            return Err(Error::Backend);
        metrics.height = metrics.line_height = line.size.height;
        metrics.baseline = line.last_baseline;
        if (kind == ControlKind::Button)
            metrics.width = label->is_empty() ? 0 : line.size.width;
        else if (kind == ControlKind::Select) {
            metrics.height += select_insets.vertical();
            if (measure_width) {
                metrics.width = label->is_empty() ? 0. : line.size.width;
                for (auto option : document_.select_options(id)) {
                    const auto text = document_.option_label(option);
                    if (text->is_empty() || text == label)
                        continue;
                    auto item = measure(text);
                    if (!item)
                        return Err(item.unwrap_err());
                    metrics.width = max(metrics.width, (*item)->size.width);
                }
                metrics.width = __builtin_ceil(metrics.width) + select_insets.horizontal();
            }
        } else {
            if (multiline) {
                metrics.baseline = None();
                metrics.height *= document_.text_rows(id);
                if (format.overflow_x == Overflow::Scroll)
                    metrics.height += scrollbar_width;
            }
            if (measure_width) {
                const auto zero = line.zero_width > 0 ? line.zero_width : format.font_size / 2;
                const bool valid = line.average_char_width > 0 && line.average_char_width <= zero * 1.7;
                const auto average = valid ? max(line.average_char_width, __builtin_round(line.average_char_width)) : zero;
                const auto maximum = valid ? __builtin_round(line.max_char_width) : 0.;
                metrics.width = average * document_.text_columns(id);
                if (!multiline)
                    metrics.width += max(0., maximum - average);
                else if (format.overflow_y == Overflow::Auto || format.overflow_y == Overflow::Scroll)
                    metrics.width += scrollbar_width;
                metrics.width = __builtin_ceil(metrics.width);
            }
        }
        return Ok(rstd::move(metrics));
    }

    auto shape_control_line(TextRequest request, NodeId editor = no_node) -> Result<ControlLine, Error> {
        String masked;
        if (request.editable && document_.is_password(editor)) {
            auto boundaries = liunicode::segment_utf8(request.text, { .words = false });
            if (!boundaries || boundaries->graphemes.is_empty())
                return Err(Error::Backend);
            const auto count = boundaries->graphemes.len() - usize(1);
            if (count > usize(~Index {} / mark_bytes))
                return Err(Error::Limit);
            masked = String::with_capacity(count * usize(mark_bytes));
            for (usize i {}; i < count; ++i)
                masked.push_str(password_mark);
            Layout::PasswordMap map { editor, rstd::move(boundaries->graphemes) };
            request.text = masked.as_str();
            request.cursor = map.display_index(request.cursor, true);
            request.selection = request.selection.begin == request.selection.end
                                    ? TextRange { request.cursor, request.cursor }
                                    : TextRange { map.display_index(request.selection.begin, false),
                                                  map.display_index(request.selection.end, true) };
            result_.passwords_.push(rstd::move(map));
        }
        ParagraphLayout line;
        if (!request.text->is_empty()) {
            ++result_.text_layouts_;
            auto measured = text_->layout(request);
            if (!measured)
                return Err(measured.unwrap_err());
            line = rstd::move(measured).unwrap();
            if (!valid_extent(line.size.width) || !valid_extent(line.size.height))
                return Err(Error::Backend);
        }
        const auto caret = request.selection.begin == request.selection.end ? request.style.color : Color {};
        const auto alignment = request.intrinsic ? line_alignment(request.alignment, request.direction, false) : LineAlignment::Left;
        return Ok(ControlLine { rstd::move(line), editor, caret, alignment });
    }

    void draw_control_line(ControlLine text, Point origin, Scalar width, Scalar extent, Scalar line_height) {
        auto &line = text.layout;
        const auto editor = text.editor;
        if (line.size.height == 0)
            line.size.height = line_height;
        const bool multiline = editor != no_node && document_.node(editor).role == ContentRole::TextArea;
        auto top = multiline ? 0. : (extent - line.size.height) / 2;
        const bool active = editor != no_node && editor == options_.focus;
        Rect caret { 0, 0, 1, multiline ? min(line_height, line.size.height) : line.size.height };
        const auto extra = max(0., width - line.size.width);
        auto scroll = text.alignment == LineAlignment::Right ? -extra : text.alignment == LineAlignment::Center ? -extra / 2
                                                                                                                : 0.;
        if (active) {
            if (line.caret)
                caret = { line.caret->x, line.caret->y, 1, line.caret->height };
            if (multiline)
                top = min(0., extent - caret.y - caret.height);
            scroll = max(scroll, caret.x + caret.width - width);
            for (const auto &box : line.selection) {
                const auto left = max(0., box.x - scroll), right = min(width, box.x + box.width - scroll);
                const auto start = max(0., top + box.y), bottom = min(extent, top + box.y + box.height);
                if (right > left && bottom > start)
                    fill({ origin.x + left, origin.y + start, right - left, bottom - start }, { 78, 145, 238, 128 });
            }
        }
        line.clip = Some(Rect { scroll, -top, width, extent });
        result_.draws_.push({ .kind = Layout::Kind::Text,
                              .bounds = { origin.x - scroll, origin.y + top, max(width + scroll, line.size.width), line.size.height },
                              .paragraph = Some(rstd::sync::Arc<ParagraphLayout>::make(rstd::move(line))),
                              .editor = editor });
        if (active && width > 0 && extent > 0) {
            const auto y = max(0., top + caret.y);
            const auto bottom = min(extent, top + caret.y + caret.height);
            result_.caret_draw_ = Some(result_.draws_.len());
            fill({ origin.x + max(0., caret.x - scroll), origin.y + y, min(1., width), max(0., bottom - y) }, text.caret_color);
        }
    }

    auto prepare_control_text(NodeId id, Option<Scalar> width) -> Result<ControlLine, Error> {
        const auto &format = style(id);
        const auto editor = document_.control_kind(id) == ControlKind::Text ? id : no_node;
        const bool focused = editor != no_node && editor == options_.focus;
        const bool composing = focused && options_.editing_text;
        const bool placeholder = editor != no_node && !composing && document_.control_value(id)->is_empty();
        const auto label = composing ? *options_.editing_text : document_.control_text(id);
        const auto length = static_cast<Index>(label->len().to_primitive());
        const auto start = focused && !placeholder ? min(length, options_.selection.begin) : 0;
        const auto end = focused && !placeholder ? min(length, options_.selection.end) : 0;
        auto font = text_style(format);
        if (document_.control_disabled(id))
            font.color = disabled_;
        return shape_control_line({ .text = label, .style = font, .width = width.unwrap_or(0.), .line_height = format.line_height, .alignment = format.text_align, .white_space = width ? format.white_space : WhiteSpace::NoWrap, .direction = format.direction, .intrinsic = !width, .editable = editor != no_node && !placeholder && length != 0, .cursor = end, .selection = { min(start, end), max(start, end) }, .primary_font_metrics = true, .overflow_wrap = format.overflow_wrap },
                                  editor);
    }

    auto control(NodeId id, Point origin, Scalar width, Scalar extent, ControlMetrics &metrics) -> Result<Scalar, Error> {
        const auto &format = style(id);
        const auto kind = document_.control_kind(id);
        if (kind == ControlKind::Checkbox || kind == ControlKind::Radio) {
            if (format.visibility == Visibility::Visible && document_.control_checked(id)) {
                const auto side = min(width, extent);
                const auto x = origin.x + (width - side) / 2, y = origin.y + (extent - side) / 2;
                const auto color = document_.control_disabled(id) ? disabled_ : accent_;
                if (kind == ControlKind::Radio) {
                    fill({ x + side / 6, y + side / 6, side * 2 / 3, side * 2 / 3 }, color, side / 3);
                    return Ok(Scalar(extent));
                }
                fill({ x, y, side, side }, color, side / 9);
                const auto unit = side / 12;
                for (int col = 2; col < 10; ++col) {
                    const auto row = col <= 4 ? 3 + col : 11 - col;
                    fill({ x + unit * col, y + unit * row, unit, unit * 2.5 }, { 255, 255, 255, 255 });
                }
            }
            return Ok(Scalar(extent));
        }
        if (format.visibility != Visibility::Visible)
            return Ok(Scalar(extent));
        if (document_.node(id).role == ContentRole::Progress) {
            fill({ origin.x, origin.y, width, extent }, format.progress_track);
            const auto position = document_.node(id).progress().position();
            if (position > 0) {
                const auto filled = width * position;
                const auto left = format.direction == Direction::Rtl ? origin.x + width - filled : origin.x;
                fill({ left, origin.y, filled, extent }, format.progress_value);
            }
            return Ok(Scalar(extent));
        }
        const auto arrow = kind == ControlKind::Select ? min(width, select_insets.right) : 0.;
        const auto indent = kind == ControlKind::Select ? min(width - arrow, select_insets.left) : 0.;
        const auto available = width - arrow - indent;
        if (!metrics.prepared) {
            auto text = prepare_control_text(id, Some(Scalar(available)));
            if (!text)
                return Err(text.unwrap_err());
            metrics.prepared = Some(Box<ControlLine>::make(text.unwrap()));
        }
        draw_control_line(rstd::move(**metrics.prepared), { origin.x + indent, origin.y }, available, extent, metrics.line_height);
        if (arrow > 0) {
            const auto unit = min(arrow / 14, extent / 4);
            const auto color = document_.control_disabled(id) ? disabled_ : format.color;
            for (unsigned i {}; i < 4; ++i) {
                const auto half = (4 - i) * unit;
                fill({ origin.x + width - arrow / 2 - half, origin.y + extent / 2 + (Scalar(i) - 2) * unit, 2 * half, unit }, color);
            }
        }
        return Ok(Scalar(extent));
    }

    static constexpr Color accent_ { 33, 103, 196, 255 };
    static constexpr Color disabled_ { 128, 128, 128, 255 };

    auto controls(Scalar width) -> Result<empty, Error> {
        if (options_.focus != no_node && document_.contains(options_.focus) &&
            style(options_.focus).visibility == Visibility::Visible && style(options_.focus).focus_outline &&
            (options_.focus != document_.focused_element() || document_.focus_visible())) {
            if (auto box = result_.bounds(options_.focus); box && box->width > 0 && box->height > 0) {
                const auto &target = result_.boxes_[result_.bounds_[usize(options_.focus)]->first];
                const auto edge = 2 * target.transform.magnitude();
                const auto [x, y, w, h] = *box;
                const auto begin = result_.draws_.len();
                const auto outline = [&](Rect rect) {
                    fill(target.clip ? clipped(rect, *target.clip) : rect, accent_);
                };
                outline({ x - edge, y - edge, w + 2 * edge, edge });
                outline({ x - edge, y + h, w + 2 * edge, edge });
                outline({ x - edge, y, edge, h });
                outline({ x + w, y, edge, h });
                if (target.viewport_fixed || target.sticky != no_node)
                    for (auto i = begin; i < result_.draws_.len(); ++i) {
                        const auto &draw = result_.draws_[i];
                        result_.scrolling_draws_.push({ i, draw.bounds, draw.clip, target.sticky });
                    }
            }
        }
        const auto id = options_.open_select;
        if (document_.control_kind(id) != ControlKind::Select || document_.control_disabled(id) ||
            style(id).visibility != Visibility::Visible)
            return Ok(empty {});
        const auto box = result_.bounds(id);
        if (!box || box->width <= 0 || width <= 0)
            return Ok(empty {});
        const auto items = document_.select_options(id);
        if (items.is_empty())
            return Ok(empty {});
        const auto &format = style(id);
        const auto row = max(24., format.font_size * 1.4 + 6);
        auto count = min(usize(12), items.len());
        const auto below = box->y + box->height;
        const auto top = options_.scroll_y;
        const auto bottom = top + options_.viewport_height;
        const bool bounded = options_.viewport_height > 0;
        const auto space_below = bottom - below, space_above = box->y - top;
        const bool above = bounded && space_below < row * Scalar(count.to_primitive()) && space_above > space_below;
        if (bounded) {
            const auto space = above ? space_above : space_below;
            while (count > usize(1) && row * Scalar(count.to_primitive()) > space)
                --count;
        }
        const auto w = min(width, box->width), h = row * Scalar(count.to_primitive());
        const auto x = max(options_.scroll_x, min(box->x, options_.scroll_x + width - w));
        auto y = above ? box->y - h : below;
        if (bounded)
            y = max(top, min(y, bottom - h));
        const auto selected = options_.highlighted_option == no_node ? document_.selected_option(id) : options_.highlighted_option;
        usize first {};
        for (auto i = count; i < items.len(); ++i) {
            if (items[i] == selected) {
                first = i + usize(1) - count;
                break;
            }
        }
        fill({ x - 1, y - 1, w + 2, h + 2 }, { 80, 80, 80, 255 });
        for (auto i = first; i < first + count; ++i, y += row) {
            const auto option = items[i];
            const bool highlight = option == selected;
            const Rect bounds { x, y, w, row };
            result_.boxes_.push({ option, bounds });
            fill(bounds, highlight ? accent_ : Color { 255, 255, 255, 255 });
            auto font = text_style(format);
            font.color = document_.control_disabled(option) ? disabled_
                         : highlight                        ? Color { 255, 255, 255, 255 }
                                                            : Color { 0, 0, 0, 255 };
            auto line = shape_control_line({ .text = document_.option_label(option), .style = font, .width = max(0., w - 12), .white_space = WhiteSpace::NoWrap, .direction = format.direction });
            if (!line)
                return Err(line.unwrap_err());
            draw_control_line(line.unwrap(), { x + 6, y }, max(0., w - 12), row, row);
        }
        return Ok(empty {});
    }

    auto inline_content(Paragraph &paragraph, NodeId id, Scalar width, Link inherited_link, Index depth,
                        Option<Scalar> height, Option<IntrinsicWidth> intrinsic = {}, Option<usize> container = {})
        -> Result<empty, Error> {
        if (depth > max_depth)
            return Err(Error::Limit);
        const auto &node = document_.node(id);
        const auto &format = style(id);
        if (!participates(node) || format.display == Display::None || node.top_layer != TopLayerKind::None)
            return Ok(empty {});
        const auto link = link_for(id, inherited_link);
        // Text runs and moved images produce hit boxes separately, but share DOM order.
        if (!intrinsic && !node.link.is_empty())
            link_index(id);
        if (node.is_text())
            paragraph.append(node.text.as_str(), format, link);
        else if (node.role == ContentRole::LineBreak)
            paragraph.line_break(format, link);
        else if (node.has_image() || node.role == ContentRole::Frame) {
            const auto size = inline_replaced_size(id, format, width, height);
            if (!valid_extent(size.width) || !valid_extent(size.height))
                return Err(Error::Limit);
            paragraph.object(id, node, format, size, link, { .relative = relative_offset(format, width, height) });
        } else if (node.role == ContentRole::Image && node.children.is_empty())
            paragraph.append(node.attribute("alt"_str).unwrap_or(""_str), format, link);
        else if (node.is_replaced_control() || (format.atomic_inline() && node.role == ContentRole::Normal)) {
            Placement placement { .containing_height = height, .external_margins = true };
            if (intrinsic) {
                auto preferred = preferred_width(id, width, depth, height, WidthMeasure::Contribution, *intrinsic);
                if (!preferred)
                    return Err(preferred.unwrap_err());
                paragraph.object(id, node, format, { *preferred, 0 }, link, {});
                return Ok(empty {});
            }
            if (!node.is_replaced_control() && !format.is_table() && format.width.unit == LengthUnit::Auto) {
                auto preferred = fit_content_width(id, width, depth, height, width);
                if (!preferred)
                    return Err(preferred.unwrap_err());
                placement.outer_width = Some(preferred.unwrap());
            }
            const auto begin = mark();
            auto extent = block(id, {}, width, link, depth, 1, placement);
            if (!extent)
                return Err(extent.unwrap_err());
            const auto margin = resolve_edges(format.margin, width, format.font_size);
            const Size size { max(0., result_.boxes_[begin.boxes].bounds.width + margin.horizontal()), max(0., *extent) };
            Option<Scalar> baseline;
            if (node.is_replaced_control() || format.display == Display::InlineGrid ||
                (format.display == Display::InlineBlock && !scrollable(format.overflow_x) &&
                 !scrollable(format.overflow_y))) {
                const auto &box = result_.boxes_[begin.boxes];
                if (auto line = format.display == Display::InlineGrid && !node.is_replaced_control() ? box.first_baseline : box.last_baseline)
                    baseline = Some(*line + margin.top);
            }
            paragraph.object(id, node, format, size, link, { Some(Paragraph::AtomicBox { begin, mark() }) }, baseline);
        } else {
            const auto padding = padding_edges(format, width);
            const auto border = border_edges(format, width);
            const auto margin = resolve_edges(format.margin, width, format.font_size);
            const auto index = paragraph.inlines.len();
            const bool track = options_.inline_boxes || format.position == BoxPosition::Relative;
            if (format.position == BoxPosition::Relative)
                container = Some(usize(index));
            if (track) {
                paragraph.spacing(margin.left, format, inherited_link, InlineEdge::Start);
                const auto begin = byte_index(paragraph.text) + (paragraph.pending_space && !paragraph.line_start ? 1u : 0u);
                paragraph.inlines.push({ { begin, begin }, id });
                paragraph.spacing(padding.left + border.left, format, link, InlineEdge::Start);
            }
            paragraph.generated(format.before, link, width, height, container);
            for (Vec<NodeId> flat; auto child : box_children(id, flat)) {
                const auto &child_style = style(child);
                if (out_of_flow(child_style.position)) {
                    if (!intrinsic && item_kind(document_.node(child), child_style) == ItemKind::Positioned)
                        paragraph.position({ child, {}, link, depth + 1 }, container);
                    continue;
                }
                auto visited = inline_content(paragraph, child, width, link, depth + 1, height, intrinsic, container);
                if (visited.is_err())
                    return Err(visited.unwrap_err());
            }
            paragraph.generated(format.after, link, width, height, container);
            if (track) {
                paragraph.spacing(padding.right + border.right, format, link, InlineEdge::End);
                auto &range = paragraph.inlines[index].range;
                range.end = byte_index(paragraph.text);
                range.begin = min(range.begin, range.end);
                paragraph.spacing(margin.right, format, inherited_link, InlineEdge::End);
            }
        }
        return Ok(empty {});
    }

    auto block(NodeId id, Point origin, Scalar width, Link link, Index depth, int list_number = 1,
               Placement placement = {}, BlockFlow *deferred = nullptr) -> Result<Scalar, Error>;

    auto ordered_children(NodeId id, Vec<NodeId> &buffer) const -> slice<NodeId> {
        auto children = box_children(id, buffer);
        const auto order = [&](NodeId child) {
            const auto &format = style(child);
            return i32(out_of_flow(format.position) ? 0 : format.order);
        };
        for (usize i { 1 }; i < children.len(); ++i) {
            if (order(children[i]) >= order(children[i - usize(1)]))
                continue;
            if (buffer.is_empty()) {
                buffer.reserve(children.len());
                for (auto child : children)
                    buffer.push(NodeId(child));
            }
            rstd::slice_::sort_by_key(buffer.as_mut_slice().as_mut_ref(), order);
            return buffer.as_slice();
        }
        return children;
    }
    auto flex(NodeId id, Point origin, Scalar width, Option<Scalar> height, SizeLimits limits, Link link, Index depth) -> Result<Scalar, Error>;
    struct GridLayout {
        grid::Placement placement;
        Vec<NodeId> positioned;
        grid::Axis columns, rows;
        Scalar width, row_gap;
    };
    auto prepare_grid(NodeId id, Option<Scalar> width, Option<Scalar> height, Index depth,
                      IntrinsicWidth mode = IntrinsicWidth::MaxContent, Scalar min_width = 0) -> Result<GridLayout, Error>;
    auto grid(NodeId id, Point origin, Scalar width, Option<Scalar> height, Link link, Index depth,
              Option<Scalar> &first_baseline) -> Result<Scalar, Error>;
    enum class ContainingBlock { Positioned,
                                 Transformed,
                                 Viewport };
    auto place_positioned(usize first, Rect containing, ContainingBlock kind) -> Result<empty, Error>;
    enum class WidthMeasure { Preferred,
                              Contribution,
                              MinimumContribution,
                              Content };
    auto preferred_width(NodeId id, Scalar width, Index depth, Option<Scalar> height_basis = {},
                         WidthMeasure measure = WidthMeasure::Preferred, IntrinsicWidth mode = IntrinsicWidth::MaxContent, Option<slice<NodeId>> contents = {})
        -> Result<Scalar, Error>;

    auto fit_content_width(NodeId id, Scalar width, Index depth, Option<Scalar> height, Scalar available)
        -> Result<Scalar, Error> {
        auto maximum = preferred_width(id, width, depth, height);
        if (!maximum || *maximum <= available)
            return maximum;
        auto minimum = preferred_width(id, width, depth, height, WidthMeasure::Preferred, IntrinsicWidth::MinContent);
        if (!minimum)
            return Err(minimum.unwrap_err());
        return Ok(min(*maximum, max(available, *minimum)));
    }

    struct TableGrid {
        struct Cell {
            NodeId id;
            Index column, columns;
            usize row, end_row;
            Vec<NodeId> contents;
            FragmentMark begin {}, end {};
            Scalar height {};
            BoxEdges border {};
            BlockFlow flow;
        };
        struct Row {
            NodeId id, parent;
            Point offset {};
            Option<Scalar> specified;
            Scalar height {}, target {};
            bool constrained {}, spans {};
        };
        struct Range {
            NodeId id;
            usize first, end;
        };
        Vec<Row> rows;
        Vec<NodeId> captions;
        Vec<Range> groups, column_boxes;
        Scalar caption_height {};
        Size spacing {};
        Vec<Cell> cells;
        table::Columns columns;
        Scalar caption_minimum {};
        bool collapsed_columns {};
        TableBorders borders;
        BoxEdges border {};

        auto horizontal_spacing() const -> Scalar {
            return columns.tracks.is_empty() ? 0. : spacing.width * (Scalar(columns.tracks.len().to_primitive()) + 1);
        }
        auto minimum(Scalar insets) const -> Scalar {
            return max(columns.minimum + horizontal_spacing(), caption_minimum - insets);
        }
        auto assign_columns(Scalar width) -> Scalar {
            columns.assign(max(0., width - horizontal_spacing()));
            if (!collapsed_columns)
                return width;
            bool visible {};
            for (const auto &column : columns.tracks)
                if (column.collapsed)
                    width -= column.used + spacing.width;
                else
                    visible = true;
            return visible ? max(0., width) : 0.;
        }

        void grow_rows(usize first, usize end, Scalar extent, bool spanning) {
            if (first == end)
                return;
            auto extra = extent - spacing.height * Scalar((end - first - usize(1)).to_primitive());
            Scalar deficit {};
            for (auto i = first; i < end; ++i) {
                extra -= rows[i].height;
                if (!spanning)
                    deficit += max(0., rows[i].target - rows[i].height);
            }
            if (extra <= 0)
                return;
            if (deficit > 0) {
                const auto budget = min(extra, deficit);
                for (auto i = first; i < end; ++i)
                    rows[i].height += max(0., rows[i].target - rows[i].height) * budget / deficit;
                extra -= budget;
                if (extra <= 0)
                    return;
            }
            auto distribute = [&](auto weight) {
                Scalar total {};
                for (auto i = first; i < end; ++i)
                    total += weight(i);
                if (!total)
                    return false;
                for (auto i = first; i < end; ++i)
                    rows[i].height += extra * weight(i) / total;
                return true;
            };
            if (spanning && distribute([&](usize i) {
                    return i != first && rows[i].spans ? 1. : 0.;
                }))
                return;
            if (distribute([&](usize i) {
                    return rows[i].constrained ? 0. : rows[i].height;
                }))
                return;
            if (!spanning && distribute([&](usize i) {
                    return rows[i].constrained ? 0. : 1.;
                }))
                return;
            if (distribute([&](usize i) {
                    return rows[i].height;
                }))
                return;
            if (spanning)
                rows[end - usize(1)].height += extra;
            else
                distribute([](usize) {
                    return 1.;
                });
        }
    };
    rstd::collections::HashMap<NodeId, TableGrid> nested_tables_;
    auto measure_cell(TableGrid::Cell &part, Scalar width, Option<Scalar> height, Link link, Index depth, const BoxEdges *shared)
        -> Result<Scalar, Error>;
    auto table_grid(NodeId id, Index depth) -> Result<TableGrid, Error>;
    auto measure_columns(TableGrid &grid, Index depth) -> Result<empty, Error>;
    void collapse_borders(NodeId id, TableGrid &grid);
    void order_foreground(usize first, usize first_context);
    void table_rules(const TableGrid &grid, Point origin, Scalar width, slice<Scalar> edges, slice<Scalar> tops, bool rtl);
    auto table(NodeId id, Point origin, Scalar width, Option<Scalar> height, Link link, Index depth, TableGrid &grid)
        -> Result<Scalar, Error>;

    struct FlowItem {
        NodeId id;
        Link link;
        Index depth;
        Point shift;
    };

    auto append_flow_item(Vec<FlowItem> &items, FlowItem item, Scalar width, Option<Scalar> height) -> Result<bool, Error> {
        if (item.depth > max_depth)
            return Err(Error::Limit);
        const auto &node = document_.node(item.id);
        const auto &format = style(item.id);
        if (!participates(node) || format.display == Display::None || node.top_layer != TopLayerKind::None ||
            format.display == Display::TableColumn || format.display == Display::TableColumnGroup)
            return Ok(false);
        if (out_of_flow(format.position) || (!node.is_text() && format.display != Display::Inline)) {
            items.push(rstd::move(item));
            return Ok(!out_of_flow(format.position) && !format.atomic_inline());
        }
        if (node.kind == NodeKind::Element && node.role == ContentRole::Normal) {
            const auto start = items.len();
            const auto link = link_for(item.id, item.link);
            const auto relative = relative_offset(format, width, height);
            const Point shift { item.shift.x + relative.x, item.shift.y + relative.y };
            bool split {};
            for (Vec<NodeId> flat; auto child : box_children(item.id, flat)) {
                auto nested = append_flow_item(items, { child, link, item.depth + 1, shift }, width, height);
                if (!nested)
                    return Err(nested.unwrap_err());
                split |= *nested;
            }
            // Preserve an uninterrupted inline subtree as a single paragraph input.
            if (split)
                return Ok(true);
            items.truncate(start);
        }
        items.push(rstd::move(item));
        return Ok(false);
    }

    auto flow(NodeId id, Point origin, Scalar width, Link link, Index depth, Option<Scalar> height = {},
              FloatContext *inherited = nullptr, Option<slice<NodeId>> contents = {},
              Option<Scalar> *last_baseline = nullptr, BlockMargins *margins = nullptr) -> Result<Scalar, Error> {
        const auto &parent = document_.node(id);
        const auto &format = style(id);
        const auto first_context = contexts_.len();
        const auto flow_start = mark();
        Option<FragmentMark> paint_start;
        bool overlap = false;
        FloatContext local;
        auto &floats = inherited ? *inherited : local;
        const auto float_start = floats.mark();
        Paragraph text;
        auto y = origin.y;
        auto list_number = parent.list_start;
        InflowMargins inflow(margins);
        auto generated_float = [&](const Option<Box<GeneratedFloat>> &item) {
            if (contents || !item)
                return;
            const auto &box = **item;
            const auto margin = resolve_edges(box.margin, width, format.font_size);
            const auto padding = padding_edges(box.padding, width, format.font_size);
            const auto extent = content_size(box.width, width, format.font_size, padding.horizontal(), box.border_box) +
                                padding.horizontal() + margin.horizontal();
            const auto size = content_size(box.height, height.unwrap_or(0.), format.font_size, padding.vertical(), box.border_box) +
                              padding.vertical() + margin.vertical();
            floats.place(box.side == FloatSide::Left, { origin.x, y }, width, extent, size);
        };
        auto flush = [&]() -> Result<empty, Error> {
            const bool empty_line = text.text.is_empty();
            if (empty_line && text.inlines.is_empty())
                return Ok(empty {});
            const auto bands = floats.line_bands({ origin.x, y }, width);
            Option<Scalar> baseline;
            auto laid_out = paragraph(text, format, { origin.x, y }, width, contents ? no_node : id, &baseline, bands.as_slice());
            if (laid_out.is_err())
                return Err(laid_out.unwrap_err());
            if (last_baseline && baseline)
                *last_baseline = Some(y - origin.y + *baseline);
            y += laid_out.unwrap();
            text = Paragraph {};
            if (!empty_line)
                inflow.line();
            return Ok(empty {});
        };
        generated_float(format.before_float);
        if (!contents)
            text.generated(format.before, link, width, height);
        Vec<FlowItem> items;
        for (Vec<NodeId> flat; auto child : contents ? *contents : box_children(id, flat)) {
            auto added = append_flow_item(items, { child, link, depth + 1, {} }, width, height);
            if (!added)
                return Err(added.unwrap_err());
        }
        for (const auto &item : items) {
            const auto child = item.id;
            const auto &child_style = style(child);
            if (out_of_flow(child_style.position)) {
                if (text.line_start && !text.text.is_empty())
                    text.position({ child, item.shift, item.link, item.depth });
                else
                    defer_positioned({ child, { origin.x + item.shift.x, y + item.shift.y }, item.link, item.depth });
                continue;
            }
            if (child_style.display == Display::Inline || child_style.atomic_inline() || document_.node(child).is_text()) {
                auto appended = inline_content(text, child, width, item.link, item.depth, height);
                if (appended.is_err())
                    return Err(appended.unwrap_err());
                continue;
            }
            auto flushed = flush();
            if (flushed.is_err())
                return Err(flushed.unwrap_err());
            const auto margin = resolve_edges(child_style.margin, width, child_style.font_size);
            const auto clearance = floats.clearance(child_style.clear, child_style.direction);
            if (child_style.floating != FloatSide::None) {
                const auto first = mark();
                Placement placement { .containing_height = height };
                if (child_style.width.unit == LengthUnit::Auto && !document_.node(child).is_replaced()) {
                    auto preferred = fit_content_width(child, width, item.depth, height, width);
                    if (!preferred)
                        return Err(preferred.unwrap_err());
                    placement.outer_width = Some(preferred.unwrap());
                }
                auto placed = block(child, origin, width, item.link, item.depth, list_number, placement);
                if (!placed)
                    return Err(placed.unwrap_err());
                if (!paint_start)
                    paint_start = Some(FragmentMark(first));
                const auto extent = result_.boxes_[first.boxes].bounds.width + margin.horizontal();
                const auto position = floats.place(child_style.floating == FloatSide::Left, { origin.x, max(y, clearance) }, width, extent, *placed);
                translate(first, mark(), { position.x - origin.x + item.shift.x, position.y - origin.y + item.shift.y });
                continue;
            }
            BlockMargins child_margins;
            child_margins.before.append(margin.top);
            child_margins.after.append(margin.bottom);
            child_margins.anchor = inflow.anchor(y, clearance);
            const auto &anchor = child_margins.anchor;
            const auto estimate = anchor.joins_start && float_start.count == usize() ? y : anchor.position(child_margins.before);
            // Test inherited float exclusions at the collapsed border edge. Earlier
            // floats in this block move with that edge, unlike external floats.
            const auto first_float = floats.mark();
            auto resolve_start = [&](Scalar top, FragmentMark end) {
                if (!anchor.joins_start || float_start.count == usize() || top == y)
                    return;
                const auto delta = top - y;
                translate(flow_start, end, { 0, delta });
                floats.translate(float_start, delta, first_float.count);
                margins->shift += delta;
                origin.y += delta;
                y = top;
            };
            resolve_start(estimate, mark());
            const auto list_item = child_style.display == Display::ListItem;
            if (list_item && document_.node(child).list_value)
                list_number = *document_.node(child).list_value;
            const auto start = mark();
            auto laid_out = block(child, { origin.x, estimate - margin.top }, width, item.link, item.depth, list_number, { .containing_height = height, .floats = &floats, .margins = &child_margins });
            if (laid_out.is_err())
                return Err(laid_out.unwrap_err());
            resolve_start(anchor.position(child_margins.before), start);
            const auto top = inflow.place(y, child_margins, *laid_out - margin.vertical());
            const auto dy = top - estimate - child_margins.shift;
            if (dy)
                floats.translate(first_float, dy, floats.exclusions.len());
            if (item.shift.x || item.shift.y || dy)
                translate(start, mark(), { item.shift.x, item.shift.y + dy });
            const auto &box = result_.boxes_[start.boxes];
            overlap |= margin.top < 0 || margin.bottom < 0 || child_margins.overlap;
            if (!paint_start && box.hit_part == Layout::Box::HitPart::Frame)
                paint_start = Some(FragmentMark(start));
            if (last_baseline && box.last_baseline) {
                const auto relative = relative_offset(child_style, width, height);
                *last_baseline = Some(box.bounds.y - item.shift.y - relative.y - origin.y + *box.last_baseline);
            }
            if (list_item && list_number < 2147483647)
                ++list_number;
        }
        if (!contents)
            text.generated(format.after, link, width, height);
        auto flushed = flush();
        if (flushed.is_err())
            return Err(flushed.unwrap_err());
        if (overlap) {
            if (margins && format.position == BoxPosition::Static && !format.transformed && !format.backdrop_blur && format.opacity == 1)
                margins->overlap = true;
            else
                paint_start = Some(FragmentMark(flow_start));
        }
        if (paint_start) {
            order_foreground(paint_start->draws, first_context);
            const auto group = result_.boxes_[paint_start->boxes].id;
            for (auto i = paint_start->boxes; i < result_.boxes_.len(); ++i)
                if (result_.boxes_[i].hit_group == no_node)
                    result_.boxes_[i].hit_group = group;
        }
        generated_float(format.after_float);
        y = inflow.finish(y);
        if (format.clears_floats_after || !inherited)
            y = max(y, max(floats.left, floats.right));
        return Ok(Scalar(max(0.0, y - origin.y)));
    }

  public:
    DocumentLayout(const Document &document, slice<ComputedStyle> styles, ref<dyn<TextBackend>> text, LayoutOptions options)
        : document_(document), styles_(styles), text_(text), options_(options) {}

    DocumentLayout(const Document &document, const StyleCache &styles, ref<dyn<TextBackend>> text, LayoutOptions options, TableCache &tables)
        : document_(document), styles_(styles.styles()), text_(text), options_(options), tables_(&tables), style_cache_(&styles) {}

    auto run(Scalar width) -> Result<Layout, Error> {
        auto result = layout_document(width);
        if (options_.paragraphs) {
            if (result)
                options_.paragraphs->finish();
            else
                options_.paragraphs->clear();
        }
        return result;
    }

  private:
    auto layout_document(Scalar width) -> Result<Layout, Error> {
        if (!valid_extent(width) || !valid_extent(options_.viewport_height) || styles_.len() != document_.nodes().len())
            return Err(Error::InvalidInput);
        const auto overflow = options_.viewport_overflow;
        if (overflow != no_node) {
            if (usize(overflow) >= styles_.len())
                return Err(Error::InvalidInput);
            result_.viewport_overflow_ = overflow;
            result_.viewport_overflow_y_ = style(overflow).overflow_y;
        }
        const auto canvas = options_.canvas_background;
        if (canvas != no_node) {
            if (usize(canvas) >= styles_.len())
                return Err(Error::InvalidInput);
            canvas_background_ = &style(canvas);
            reserve_background(*canvas_background_);
        }
        Option<Scalar> viewport;
        if (options_.viewport_height > 0)
            viewport = Some(Scalar(options_.viewport_height));
        contexts_.push({ {}, mark() });
        auto height = flow(document_.root(), {}, width, {}, 0, viewport);
        if (height.is_err())
            return Err(height.unwrap_err());
        if (!valid_extent(height.unwrap()))
            return Err(Error::Limit);
        result_.scroll_extent_ = scroll_extent({}, mark(), { width, *height });
        auto positioned = place_positioned({}, { 0, 0, width, viewport.unwrap_or(*height) }, ContainingBlock::Viewport);
        if (!positioned)
            return Err(positioned.unwrap_err());
        if (canvas_background_) {
            const Rect area { 0, 0, result_.scroll_width(), max(result_.scroll_height(), options_.viewport_height) };
            update_background({}, canvas_origin_.unwrap_or(BackgroundBoxes { area }), *canvas_background_, 0, Some(Rect(area)));
        }
        stack(width, viewport.unwrap_or(*height));
        if (!document_.top_layer().is_empty() || options_.open_select != no_node) {
            // Overlay placement depends on both the scrolled anchor and the space left in the viewport.
            if (!result_.set_root_scroll({ options_.scroll_x, options_.scroll_y }))
                return Err(Error::InvalidInput);
            result_.layout_on_scroll_ = true;
        }
        if (!document_.top_layer().is_empty()) {
            const Rect port { options_.scroll_x, options_.scroll_y, width, viewport.unwrap_or(*height) };
            contexts_.clear();
            contexts_.push({ {}, mark() });
            reorder_ = false;
            for (auto id : document_.top_layer()) {
                auto p = id;
                while (p != no_node && p != document_.root() && style(p).display != Display::None) {
                    if (p != id && document_.node(p).role == ContentRole::Frame)
                        break;
                    p = document_.layout_parent(p);
                }
                if (p != document_.root())
                    continue;
                if (document_.node(id).top_layer == TopLayerKind::Modal) {
                    result_.modal_ = id;
                    result_.modal_boxes_ = result_.boxes_.len();
                    result_.modal_links_ = result_.links_.len();
                    result_.draws_.push({ Layout::Kind::Fill, port, { 0, 0, 0, 26 } });
                }
                defer_positioned({ id, {}, {}, 1 });
                if (auto placed = place_positioned({}, port, ContainingBlock::Viewport); !placed)
                    return Err(placed.unwrap_err());
            }
            stack(width, viewport.unwrap_or(*height));
        }
        result_.link_occurrences_.retain([](const LinkOccurrence &link) {
            return !link.boxes.is_empty();
        });
        for (auto &link : result_.link_occurrences_) {
            LinkLabel label;
            append_link_label(label, link.id, link.id, 0);
            link.label = label.text.is_empty() ? String::make(document_.node(link.id).link.as_str()) : rstd::move(label.text);
        }
        result_.bounds_.resize_with(document_.nodes().len(), [] {
            return None<Layout::NodeBounds>();
        });
        result_.index_bounds({});
        const auto before_controls = result_.boxes_.len();
        if (auto placed = controls(width); !placed)
            return Err(placed.unwrap_err());
        result_.index_bounds(before_controls);
        for (auto &box : result_.boxes_) {
            const auto &format = style(box.id);
            box.pointer_events = format.pointer_events && format.visibility == Visibility::Visible;
            box.radius = corner_radius(box.bounds, format) * box.transform.magnitude();
            if (box.overflow_clip != no_node) {
                // Resolve once after placement, scrolling and all ancestor transforms.
                auto &clip = result_.rounded_clips_[usize(box.overflow_clip)];
                clip.parent = box.rounded_clip;
                clip.shape.bounds = box.geometry().padding_box;
                clip.shape.radius *= box.transform.magnitude();
            }
        }
        result_.size_ = { width, height.unwrap() };
        if (!result_.set_root_scroll({ options_.scroll_x, options_.scroll_y }))
            return Err(Error::InvalidInput);
        return Ok(rstd::move(result_));
    }
};

auto DocumentLayout::block(NodeId id, Point origin, Scalar width, Link inherited_link, Index depth,
                           int list_number, Placement placement, BlockFlow *deferred) -> Result<Scalar, Error> {
    if (depth > max_depth)
        return Err(Error::Limit);
    const auto &node = document_.node(id);
    const auto &format = style(id);
    const auto link = link_for(id, inherited_link);
    auto margin = resolve_edges(format.margin, width, format.font_size);
    TableGrid table_data;
    if (format.is_table()) {
        auto prepared = table_grid(id, depth);
        if (!prepared)
            return Err(prepared.unwrap_err());
        table_data = prepared.unwrap();
    }
    const auto *shared = table_data.borders.active() ? &table_data.border : placement.shared_borders;
    const auto border = shared ? *shared : border_edges(format, width);
    const auto padding = padding_edges(format, width);
    const auto horizontal = border.horizontal() + padding.horizontal();
    const auto vertical = border.vertical() + padding.vertical();
    const bool force_width = placement.outer_width.is_some();
    const auto available = max(0.0, placement.outer_width.unwrap_or(width) - margin.horizontal() - horizontal);
    auto content_width = force_width ? available : content_size(format.width, width, format.font_size, horizontal, format.border_box, available);
    const bool image = node.has_image();
    const bool frame = node.role == ContentRole::Frame;
    const bool embedded = frame || node.is_svg_viewport();
    const ImageSize image_size { image ? intrinsic_size(id) : None<Size>(), format };
    const auto basis_height = placement.containing_height.unwrap_or(0.);
    Option<Scalar> definite_height;
    if (placement.outer_height)
        definite_height = Some(max(0., *placement.outer_height - margin.vertical() - vertical));
    else if (!placement.content_height && format.height.unit != LengthUnit::Auto && !format.height.is_intrinsic() &&
             (format.height.unit != LengthUnit::Percent || placement.containing_height))
        definite_height = Some(content_size(format.height, basis_height, format.font_size, vertical, format.border_box));
    const auto vertical_limits = height_limits(format, placement.containing_height, vertical);
    if (definite_height)
        *definite_height = vertical_limits.clamp(*definite_height);
    const bool preferred_ratio = format.aspect_ratio && !node.is_replaced() && !format.is_table() && !placement.table_cell;
    const bool ratio_border_box = format.border_box && !format.aspect_ratio_fallback;
    const auto ratio_x = ratio_border_box ? horizontal : 0.;
    const auto ratio_y = ratio_border_box ? vertical : 0.;
    const bool button = node.role == ContentRole::Normal && document_.control_kind(id) == ControlKind::Button;
    ControlMetrics control_size;
    if (node.is_replaced_control()) {
        const bool automatic = !force_width && (format.width.unit == LengthUnit::Auto || format.width.is_intrinsic());
        auto measured = control_metrics(id, automatic, true);
        if (!measured)
            return Err(measured.unwrap_err());
        control_size = measured.unwrap();
        if (automatic)
            content_width = control_size.width;
        if (!definite_height)
            definite_height = Some(vertical_limits.clamp(control_size.height));
    } else if (!force_width && (image || frame) && (format.width.unit == LengthUnit::Auto || format.width.is_intrinsic()))
        content_width = image_size.automatic_width(definite_height, vertical_limits, embedded ? 300.0 : format.font_size);
    else if (!force_width && preferred_ratio && format.width.unit == LengthUnit::Auto && definite_height)
        content_width = max(0., (*definite_height + ratio_y) * *format.aspect_ratio - ratio_x);
    else if (format.is_table()) {
        if (!force_width && (format.width.unit == LengthUnit::Auto || format.width.is_intrinsic())) {
            const auto natural = table_data.columns.maximum + table_data.horizontal_spacing();
            content_width = format.width.unit == LengthUnit::MaxContent ? natural : format.width.unit == LengthUnit::MinContent ? 0.
                                                                                                                                : min(available, natural);
        }
    } else if (!force_width && (format.width.is_intrinsic() || (button && format.width.unit == LengthUnit::Auto))) {
        const bool fit = format.width.unit == LengthUnit::FitContent || format.width.unit == LengthUnit::Auto;
        auto preferred = fit ? fit_content_width(id, width, depth, placement.containing_height, width)
                             : preferred_width(id, width, depth, placement.containing_height);
        if (!preferred)
            return Err(preferred.unwrap_err());
        content_width = max(0., *preferred - margin.horizontal() - horizontal);
    }
    const auto horizontal_limits = width_limits(format, width, horizontal);
    content_width = horizontal_limits.clamp(content_width);
    if (format.is_table())
        content_width = table_data.assign_columns(max(content_width, table_data.minimum(horizontal)));
    const bool isolated = result_.is_scroll_container(id, format) ||
                          format.display == Display::TableCell || format.atomic_inline() || node.parent == document_.root();
    const bool avoid_floats = isolated || format.is_flex() || format.is_grid() || format.is_table() || node.is_replaced();
    Scalar alignment_width = available;
    const auto border_y = origin.y + margin.top;
    auto block_y = border_y;
    while (placement.floats && avoid_floats) {
        const auto row = placement.floats->row(origin.x, block_y, width);
        if (row.bottom <= block_y)
            break;
        const auto left = max(margin.left, row.left);
        const auto right = max(margin.right, row.right);
        const auto space = width - left - right - horizontal;
        const bool shrink = !force_width && format.width.unit == LengthUnit::Auto && !node.is_replaced() &&
                            !format.is_table() && !(preferred_ratio && definite_height);
        const auto fit = shrink ? horizontal_limits.clamp(max(0., space)) : content_width;
        if (fit <= space) {
            margin.left = left;
            alignment_width = space;
            content_width = fit;
            break;
        }
        block_y = row.bottom;
    }
    const auto clearance = block_y - border_y;
    const bool ratio_height = preferred_ratio && !definite_height && format.height.unit == LengthUnit::Auto;
    if (ratio_height) {
        const auto transferred = (content_width + ratio_x) / *format.aspect_ratio - ratio_y;
        definite_height = Some(vertical_limits.clamp(max(0., transferred)));
    }
    if (!valid_extent(content_width))
        return Err(Error::Limit);
    const bool auto_left = format.margin.left.unit == LengthUnit::Auto;
    const bool auto_right = format.margin.right.unit == LengthUnit::Auto;
    if (auto_left && !placement.external_margins)
        margin.left += max(0.0, alignment_width - content_width) / (auto_right ? 2 : 1);
    const auto box_width = content_width + horizontal;
    const auto relative = relative_offset(format, width, placement.containing_height);
    origin.x += relative.x;
    origin.y += relative.y + clearance;
    const auto x = origin.x + margin.left;
    auto y = origin.y + margin.top;
    const Point content { x + border.left + padding.left, y + border.top + padding.top };
    const auto start = mark();
    const auto box = result_.boxes_.len();
    result_.boxes_.push({ id, {}, { border.left, border.top }, { border.right, border.bottom } });
    result_.boxes_[box].shared_borders = shared != nullptr;
    const auto first_draw = reserve_decoration(border, format, shared != nullptr);
    const auto contents = mark();
    const auto first_absolute = positioned_.len();
    const auto enclosing = current_context_;
    if (auto group = placement.paint_group ? placement.paint_group : paint_group(id)) {
        current_context_ = *group;
        contexts_[enclosing].children.push(usize(current_context_));
        contexts_[current_context_].begin = start;
        contexts_[current_context_].contents = contents;
        if (format.position == BoxPosition::Sticky && containing_box_)
            sticky_boxes_.push({ current_context_, *containing_box_ });
    }

    if (format.display == Display::ListItem && format.list_style != ListStyle::None) {
        Paragraph marker;
        auto label = marker_text(format.list_style, list_number);
        marker.add(label.as_str(), text_style(format), {});
        const auto marker_width = format.font_size * 2;
        auto painted = paragraph(marker, format, { content.x - marker_width, content.y }, marker_width);
        if (painted.is_err())
            return Err(painted.unwrap_err());
    }
    Option<Scalar> first_baseline, last_baseline;
    auto layout_content = [&]() -> Result<Scalar, Error> {
        if (image || frame)
            return Ok(Scalar(embedded ? 150.0 : format.font_size));
        if (node.is_replaced_control()) {
            if (control_size.baseline)
                last_baseline = Some(*control_size.baseline + (*definite_height - control_size.line_height) / 2);
            else if (node.role == ContentRole::TextInput)
                last_baseline = Some(*definite_height + padding.bottom + border.bottom);
            return control(id, content, content_width, *definite_height, control_size);
        }
        if (format.is_table())
            return table(id, content, content_width, definite_height, link, depth, table_data);
        if (format.is_flex())
            return flex(id, content, content_width, definite_height, vertical_limits, link, depth);
        if (format.is_grid())
            return grid(id, content, content_width, definite_height, link, depth, first_baseline);
        if (node.role != ContentRole::Normal || node.is_text()) {
            Paragraph inline_only;
            auto appended = inline_content(inline_only, id, content_width, link, depth, definite_height);
            if (appended.is_err())
                return Err(appended.unwrap_err());
            return paragraph(inline_only, format, content, content_width, id, &last_baseline);
        }
        auto *margins = isolated ? nullptr : placement.margins;
        if (margins) {
            margins->open_start = border.top + padding.top == 0;
            margins->open_end = !definite_height && border.bottom + padding.bottom == 0 && !format.clears_floats_after;
            margins->through = vertical == 0 && vertical_limits.lower == 0 && definite_height.unwrap_or(0.) == 0 &&
                               !format.clears_floats_after;
        }
        return flow(id, content, content_width, link, depth, definite_height, isolated ? nullptr : placement.floats, {}, &last_baseline, margins);
    };
    auto containing = rstd::exchange(containing_box_, Some(usize(box)));
    auto laid_out = layout_content();
    containing_box_ = rstd::move(containing);
    if (laid_out.is_err())
        return Err(laid_out.unwrap_err());
    if (placement.margins)
        y += placement.margins->shift;
    const auto natural_height = laid_out.unwrap();
    auto content_height = definite_height.unwrap_or(Scalar(natural_height));
    if (placement.table_cell ||
        (ratio_height && format.min_height.unit == LengthUnit::Auto && !scrollable(format.overflow_y)))
        content_height = max(content_height, natural_height);
    const bool center_button = button && !format.is_flex() && !format.is_grid() && !format.is_table();
    const BlockFlow flow { contents, mark(), natural_height, center_button };
    if ((image || frame) && !definite_height)
        content_height = image_size.automatic_height(content_width, content_height);
    content_height = vertical_limits.clamp(content_height);
    if (format.is_table())
        content_height = max(content_height, natural_height);
    if (!valid_extent(content_height))
        return Err(Error::Limit);
    const auto height = content_height + padding.vertical() + border.vertical() + table_data.caption_height;
    auto &outer = result_.boxes_[box];
    if (first_baseline)
        outer.first_baseline = Some(border.top + padding.top + *first_baseline);
    if (last_baseline)
        outer.last_baseline = Some(border.top + padding.top + *last_baseline);
    else if (button)
        outer.last_baseline = Some(border.top + padding.top + content_height);
    outer.bounds = { x, y, box_width, height };
    outer.content_size = { content_width, content_height };
    outer.content_offset = { padding.left, padding.top };
    if (format.is_table()) {
        // DOM geometry describes the borderless wrapper, including the caption.
        outer.border = outer.trailing = {};
        outer.content_offset = { padding.left + border.left, padding.top + border.top + table_data.caption_height };
    }
    if (image) {
        const Rect bounds { content.x, content.y, content_width, content_height };
        draw_image(id, format, bounds, image_size.natural, inner_radius(outer.bounds, bounds, corner_radius(outer.bounds, format)));
        if (link.id != no_node && !place_link(link_index(link.id), link.target, bounds))
            return Err(Error::Limit);
    }
    if (frame) {
        outer.hit_part = Layout::Box::HitPart::Frame;
        const Rect bounds { content.x, content.y, content_width, content_height };
        draw_frame(id, format, bounds, inner_radius(outer.bounds, bounds, corner_radius(outer.bounds, format)));
    }
    auto decorated = outer.bounds;
    decorated.y += table_data.caption_height;
    decorated.height -= table_data.caption_height;
    if (canvas_background_ && node.parent == document_.root())
        canvas_origin_ = Some(BackgroundBoxes { decorated, border, padding });
    update_decoration(first_draw, decorated, border, padding, format, outer.shared_borders);
    const bool contains_fixed = format.transformed || (format.backdrop_blur && node.parent != document_.root());
    if ((format.position != BoxPosition::Static || contains_fixed) && positioned_.len() > first_absolute) {
        auto placed = place_positioned(first_absolute, inset(result_.boxes_[box].bounds, border), contains_fixed ? ContainingBlock::Transformed : ContainingBlock::Positioned);
        if (!placed)
            return Err(placed.unwrap_err());
    }
    // Flex, grid and table parents may still change the reference box.
    if (deferred)
        *deferred = flow;
    else
        finish_block(start, mark(), flow, border, padding);
    if (current_context_ != enclosing) {
        auto &group = contexts_[current_context_];
        // A positioned cell without its own stacking context shares the table's background pass.
        if (placement.shared_borders && !group.isolated)
            group.begin.draws = contents.draws;
        foreground(group.begin);
        group.end = mark();
        current_context_ = enclosing;
    } else if (format.atomic_inline() || format.floating != FloatSide::None || image) {
        foreground(start);
    }
    return Ok(Scalar(clearance + height + margin.vertical()));
}

auto DocumentLayout::preferred_width(NodeId id, Scalar width, Index depth, Option<Scalar> height_basis,
                                     WidthMeasure measure, IntrinsicWidth mode, Option<slice<NodeId>> contents)
    -> Result<Scalar, Error> {
    if (depth > max_depth)
        return Err(Error::Limit);
    const auto &node = document_.node(id);
    const auto &format = style(id);
    const auto border = border_edges(format, width);
    const auto padding = padding_edges(format, width);
    const auto margin = resolve_edges(format.margin, width, format.font_size);
    const auto extra = border.horizontal() + padding.horizontal();
    const auto outer = contents ? 0. : extra + margin.horizontal();
    if (measure == WidthMeasure::MinimumContribution) {
        if ((format.width.unit == LengthUnit::Auto || format.width.unit == LengthUnit::Percent) &&
            (format.min_width.unit != LengthUnit::Auto || scrollable(format.overflow_x)))
            return Ok(content_size(format.min_width, 0, format.font_size, extra, format.border_box) + outer);
        measure = WidthMeasure::Contribution;
        mode = IntrinsicWidth::MinContent;
    }
    auto measured_width = [&](Scalar content) -> Result<Scalar, Error> {
        // A child's contribution includes definite limits. Its flex base size does not.
        if (measure == WidthMeasure::Contribution)
            content = size_limits(format, format.min_width, format.max_width, {}, extra).clamp(content);
        return Ok(content + outer);
    };
    // A percentage depending on the parent's intrinsic width cannot size the parent.
    const bool cyclic = measure == WidthMeasure::Contribution && format.width.unit == LengthUnit::Percent &&
                        (!node.is_replaced() || node.is_replaced_control());
    if (cyclic && node.is_replaced_control() && mode == IntrinsicWidth::MinContent)
        return measured_width(content_size(format.width, 0, format.font_size, extra, format.border_box));
    const bool specified = measure != WidthMeasure::Content && !cyclic && format.width.unit != LengthUnit::Auto && !format.width.is_intrinsic();
    if (measure == WidthMeasure::Contribution && format.width.unit == LengthUnit::MaxContent)
        mode = IntrinsicWidth::MaxContent;
    if (measure != WidthMeasure::Content && format.width.unit == LengthUnit::MinContent)
        mode = IntrinsicWidth::MinContent;
    if (!contents && format.is_table()) {
        auto grid = table_grid(id, depth);
        if (!grid)
            return Err(grid.unwrap_err());
        const auto insets = grid->borders.active() ? grid->border.horizontal() : extra;
        const auto minimum = grid->minimum(insets);
        auto preferred = mode == IntrinsicWidth::MinContent ? minimum : grid->columns.maximum + grid->horizontal_spacing();
        if (specified)
            preferred = content_size(format.width, width, format.font_size, insets, format.border_box);
        if (measure == WidthMeasure::Contribution)
            preferred = size_limits(format, format.min_width, format.max_width, {}, insets).clamp(preferred);
        preferred = max(minimum, preferred);
        if (grid->collapsed_columns)
            preferred = grid->assign_columns(preferred);
        nested_tables_.insert(NodeId(id), grid.unwrap());
        return Ok(preferred + insets + margin.horizontal());
    }
    if (specified)
        return measured_width(content_size(format.width, width, format.font_size, extra, format.border_box));
    if (node.has_image() || node.role == ContentRole::Frame)
        return Ok(Scalar(inline_replaced_size(id, format, width, height_basis).width));
    if (node.is_replaced_control()) {
        auto measured = control_metrics(id, true);
        if (!measured)
            return Err(measured.unwrap_err());
        return measured_width(measured->width);
    }
    const auto height = content_height_basis(format, height_basis, border.vertical() + padding.vertical(), margin.vertical(), false);
    Scalar maximum {}, float_width {};
    Paragraph source;
    auto flush = [&]() -> Result<empty, Error> {
        if (source.text.is_empty())
            return Ok(empty {});
        if (source.atomic_only && !source.images.is_empty()) {
            const bool wrap = format.white_space == WhiteSpace::Normal || format.white_space == WhiteSpace::PreWrap;
            const bool single = (mode == IntrinsicWidth::MinContent && wrap) || format.writing_mode != WritingMode::HorizontalTb;
            Scalar advance {}, space {};
            if (!single) {
                auto metrics = atomic_metrics(source, format, false);
                if (!metrics)
                    return Err(metrics.unwrap_err());
                space = metrics->space;
            }
            for (usize i {}; i < source.images.len(); ++i) {
                const auto item = source.images[i].size.width;
                advance = single ? max(advance, item) : advance + item + (source.placements[i].space_before ? space : 0.);
            }
            maximum = max(maximum, advance);
            float_width = 0;
            source = {};
            return Ok(empty {});
        }
        auto measured = measure_paragraph(source, format, width, Some(IntrinsicWidth(mode)), id);
        if (!measured)
            return Err(measured.unwrap_err());
        const auto advance = (*measured)->size.width;
        if (!valid_extent(advance))
            return Err(Error::Backend);
        maximum = max(maximum, advance);
        float_width = 0;
        source = {};
        return Ok(empty {});
    };
    if (node.is_text() || node.role != ContentRole::Normal) {
        auto added = inline_content(source, id, width, {}, depth, height, Some(IntrinsicWidth(mode)));
        if (!added)
            return Err(added.unwrap_err());
    } else if (format.is_grid()) {
        const auto minimum = measure == WidthMeasure::Preferred ? width_limits(format, width, extra).lower
                                                                : size_limits(format, format.min_width, format.max_width, {}, extra).lower;
        auto tracks = prepare_grid(id, {}, height, depth, mode, minimum);
        if (!tracks)
            return Err(tracks.unwrap_err());
        maximum = tracks->width;
    } else if (format.is_flex()) {
        const bool row = format.flex.row();
        const bool single_line = row && !(format.flex.wrap && mode == IntrinsicWidth::MinContent);
        // Percentage gutters have no definite basis during intrinsic sizing.
        const auto gap = used(format.flex.column_gap, 0, format.font_size);
        bool first = true;
        for (Vec<NodeId> flat; auto child : box_children(id, flat)) {
            if (item_kind(document_.node(child), style(child)) != ItemKind::Item)
                continue;
            const auto &child_style = style(child);
            const auto &flex = child_style.flex;
            Scalar contribution {};
            if (row && !flex.grow && !flex.shrink && flex.basis.unit == LengthUnit::Px) {
                const auto inset = border_edges(child_style, width).horizontal() +
                                   padding_edges(child_style, width).horizontal();
                const auto basis = content_size(flex.basis, width, child_style.font_size, inset, child_style.border_box);
                contribution = width_limits(child_style, width, inset).clamp(basis) + inset +
                               resolve_edges(child_style.margin, width, child_style.font_size).horizontal();
            } else if (row && height && !format.flex.wrap && document_.node(child).has_image() &&
                       child_style.height.unit == LengthUnit::Auto && flex_alignment(format.flex, child_style) == FlexAlign::Stretch) {
                contribution = inline_replaced_size(child, child_style, width, height, true).width;
            } else {
                auto item = preferred_width(child, width, depth + 1, height, WidthMeasure::Contribution, mode);
                if (!item)
                    return Err(item.unwrap_err());
                contribution = *item;
            }
            maximum = single_line ? maximum + (first ? 0 : gap) + contribution : max(maximum, contribution);
            first = false;
        }
    } else {
        if (!contents)
            source.generated(format.before, {}, width, height);
        for (Vec<NodeId> flat; auto child : contents ? *contents : box_children(id, flat)) {
            const auto &child_style = style(child);
            if (!participates(document_.node(child)) || child_style.display == Display::None || out_of_flow(child_style.position) ||
                document_.node(child).top_layer != TopLayerKind::None)
                continue;
            if (child_style.display == Display::Inline || child_style.atomic_inline()) {
                auto added = inline_content(source, child, width, {}, depth + 1, height, Some(IntrinsicWidth(mode)));
                if (!added)
                    return Err(added.unwrap_err());
                continue;
            }
            auto measured = flush();
            if (!measured)
                return Err(measured.unwrap_err());
            auto child_width = preferred_width(child, width, depth + 1, height, WidthMeasure::Contribution, mode);
            if (!child_width)
                return Err(child_width.unwrap_err());
            if (child_style.floating == FloatSide::None || child_style.clear != ClearSide::None)
                float_width = 0;
            maximum = max(maximum, float_width + *child_width);
            if (child_style.floating != FloatSide::None)
                float_width += *child_width;
        }
        if (!contents)
            source.generated(format.after, {}, width, height);
    }
    auto measured = flush();
    if (!measured)
        return Err(measured.unwrap_err());
    return measured_width(maximum);
}

auto DocumentLayout::place_positioned(usize first, Rect bounds, ContainingBlock kind) -> Result<empty, Error> {
    if (first == positioned_.len())
        return Ok(empty {});
    Vec<PositionedChild> children;
    auto keep = first;
    for (auto i = first; i < positioned_.len(); ++i) {
        const auto child = positioned_[i];
        const auto &format = child.generated ? *child.generated : style(child.id);
        if (format.position == BoxPosition::Fixed && kind == ContainingBlock::Positioned)
            positioned_[keep++] = child;
        else
            children.push(PositionedChild(child));
    }
    positioned_.truncate(keep);
    for (const auto &child : children) {
        const auto &format = child.generated ? *child.generated : style(child.id);
        auto containing = bounds;
        if (format.position == BoxPosition::Fixed && kind == ContainingBlock::Viewport) {
            if (result_.layout_on_scroll_) {
                containing.x = options_.scroll_x;
                containing.y = options_.scroll_y;
            } else {
                // Defer root scroll until stacking has resolved the final fragment order.
                contexts_[*child.paint_group].viewport_fixed = true;
                reorder_ = true;
            }
            result_.has_fixed_ = true;
        }
        const auto &offset = format.inset;
        const auto left = used(offset.left, containing.width, format.font_size);
        const auto top = used(offset.top, containing.height, format.font_size);
        const auto right = used(offset.right, containing.width, format.font_size);
        const auto bottom = used(offset.bottom, containing.height, format.font_size);
        const bool has_left = offset.left.unit != LengthUnit::Auto;
        const bool has_right = offset.right.unit != LengthUnit::Auto;
        const bool has_top = offset.top.unit != LengthUnit::Auto;
        const bool has_bottom = offset.bottom.unit != LengthUnit::Auto;
        Placement placement { .containing_height = Some(Scalar(containing.height)), .external_margins = true, .paint_group = child.paint_group };
        if (format.height.unit == LengthUnit::Auto && has_top && has_bottom && !format.is_table())
            placement.outer_height = Some(max(0., containing.height - top - bottom));
        const bool transfer = format.aspect_ratio && !format.is_table() &&
                              (placement.outer_height || (format.height.unit != LengthUnit::Auto && !format.height.is_intrinsic()));
        if (format.width.unit == LengthUnit::Auto && (child.generated || !document_.node(child.id).is_replaced())) {
            const auto available = max(0., containing.width - left - right);
            if (has_left && has_right && !format.is_table())
                placement.outer_width = Some(Scalar(available));
            else if (!child.generated && !transfer) {
                auto preferred = fit_content_width(child.id, containing.width, child.depth, placement.containing_height, available);
                if (!preferred)
                    return Err(preferred.unwrap_err());
                placement.outer_width = Some(preferred.unwrap());
            }
        }
        const auto start = mark();
        const auto margin = resolve_edges(format.margin, containing.width, format.font_size);
        Size extent;
        if (child.generated) {
            extent = generated_size(format, containing.width, placement.containing_height, placement.outer_width, placement.outer_height);
            if (!valid_extent(extent.width) || !valid_extent(extent.height))
                return Err(Error::Limit);
            const auto box = inset({ 0, 0, extent.width, extent.height }, margin);
            paint_generated(format, box, containing.width);
            foreground(start);
            auto &group = contexts_[*child.paint_group];
            contexts_[current_context_].children.push(usize(*child.paint_group));
            group.begin = start;
            group.contents = group.end = mark();
        } else {
            auto placed = block(child.id, {}, containing.width, child.link, child.depth, 1, placement);
            if (!placed)
                return Err(placed.unwrap_err());
            extent = { result_.boxes_[start.boxes].bounds.width + margin.horizontal(), *placed };
        }
        const bool center = !child.generated && document_.node(child.id).top_layer != TopLayerKind::None;
        const auto auto_start = [](Length start, Length end, Scalar free) {
            if (start.unit != LengthUnit::Auto)
                return 0.;
            return end.unit == LengthUnit::Auto ? max(0., free) / 2 : free;
        };
        const auto dx = has_left && has_right ? auto_start(format.margin.left, format.margin.right, containing.width - left - right - extent.width) : 0;
        const auto dy = has_top && has_bottom ? auto_start(format.margin.top, format.margin.bottom, containing.height - top - bottom - extent.height) : 0;
        const auto x = has_left    ? containing.x + left + dx
                       : has_right ? containing.x + containing.width - right - extent.width
                       : center    ? containing.x + max(0., (containing.width - extent.width) / 2)
                                   : child.anchor.x - child.alignment.x * extent.width;
        const auto y = has_top      ? containing.y + top + dy
                       : has_bottom ? containing.y + containing.height - bottom - extent.height
                       : center     ? containing.y + max(0., (containing.height - extent.height) / 2)
                                    : child.anchor.y - child.alignment.y * extent.height;
        translate(start, mark(), { x, y });
        if (kind == ContainingBlock::Viewport && format.position != BoxPosition::Fixed && !center)
            result_.scroll_extent_ = scroll_extent(start, mark(), result_.scroll_extent_);
    }
    if (kind != ContainingBlock::Positioned && positioned_.len() > first)
        return place_positioned(first, bounds, kind);
    return Ok(empty {});
}

namespace {
struct FlexItem {
    NodeId id;
    Scalar extras {}, basis {}, target {}, cross {};
    Scalar minimum_cap {}, transferred {};
    SizeLimits limits;
    FlexAlign align { FlexAlign::Stretch };
    Scalar grow {}, shrink {};
    bool frozen {}, definite {};
    Placement placement;
    FragmentMark begin {}, end {};
    BlockFlow flow;
};

struct FlexLine {
    usize first, end;
    Scalar cross {}, occupied {};
};

void distribute(Vec<FlexItem> &items, FlexLine &line, Scalar available, Scalar gap) {
    const auto gaps = gap * Scalar((line.end - line.first - usize(1)).to_primitive());
    const bool grow = line.occupied < available;
    for (auto i = line.first; i < line.end; ++i) {
        auto &item = items[i];
        item.frozen = grow ? item.grow == 0 || item.basis > item.target : item.shrink == 0 || item.basis < item.target;
    }
    // Saturated items no longer take a share of the remaining free space.
    Option<Scalar> initial_free;
    for (;;) {
        Scalar free = available - gaps, factors {}, scaled {};
        for (auto i = line.first; i < line.end; ++i) {
            const auto &item = items[i];
            free -= item.extras + (item.frozen ? item.target : item.basis);
            if (!item.frozen) {
                factors += grow ? item.grow : item.shrink;
                scaled += grow ? item.grow : item.shrink * item.basis;
            }
        }
        if (!initial_free)
            initial_free = Some(Scalar(free));
        if (factors < 1)
            free = grow ? min(free, *initial_free * factors) : max(free, *initial_free * factors);
        bool clamped {};
        for (auto i = line.first; i < line.end; ++i) {
            auto &item = items[i];
            if (item.frozen)
                continue;
            const auto factor = grow ? item.grow : item.shrink * item.basis;
            const auto target = item.basis + (scaled == 0 ? 0 : free * factor / scaled);
            item.target = item.limits.clamp(target);
            if (item.target != target)
                item.frozen = clamped = true;
        }
        if (!clamped)
            break;
    }
    line.occupied = gaps;
    for (auto i = line.first; i < line.end; ++i)
        line.occupied += items[i].target + items[i].extras;
}

struct Spacing {
    Scalar offset {}, extra {};
};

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
} // namespace

auto DocumentLayout::flex(NodeId id, Point origin, Scalar width, Option<Scalar> height, SizeLimits limits, Link link, Index depth)
    -> Result<Scalar, Error> {
    const auto &container = style(id);
    const auto &flex = container.flex;
    const bool row = flex.row();
    const bool rtl = container.direction == Direction::Rtl;
    const bool reverse_main = flex.reversed() != (row && rtl);
    const bool reverse_cross = flex.wrap_reverse != (!row && rtl);
    auto main = row ? width : height.unwrap_or(limits.clamp(max_extent));
    const auto row_gap = max(0., used(flex.row_gap, height.unwrap_or(0.), container.font_size));
    const auto column_gap = max(0., used(flex.column_gap, width, container.font_size));
    const auto main_gap = row ? column_gap : row_gap;
    const auto cross_gap = row ? row_gap : column_gap;
    // Stretch can change a nested container's alignment and the basis of percentage descendants.
    // Keep speculative fragments out of the paint and hit-test lists.
    Option<Box<DocumentLayout>> probe;
    if (!measuring_flex_ && (!row || !height || flex.wrap)) {
        auto walk = document_.shadow_including_subtree(id);
        while (auto descendant = walk.next()) {
            const auto parent = document_.node(*descendant).parent;
            if (*descendant == id || parent == no_node)
                continue;
            const auto &child = style(*descendant);
            if (parent == id) {
                if (!row || (!child.is_flex() && !child.is_grid()) || child.height.unit != LengthUnit::Auto ||
                    flex_alignment(flex, child) != FlexAlign::Stretch ||
                    item_kind(document_.node(*descendant), child) != ItemKind::Item)
                    continue;
            } else {
                const bool column_basis = child.flex.basis.unit == LengthUnit::Percent &&
                                          style(parent).is_flex() && !style(parent).flex.row();
                if (!column_basis && child.height.unit != LengthUnit::Percent && child.min_height.unit != LengthUnit::Percent &&
                    (!child.max_height || child.max_height->unit != LengthUnit::Percent))
                    continue;
            }
            probe = Some(Box<DocumentLayout>::make(DocumentLayout(document_, styles_, text_, options_)));
            (*probe)->measuring_flex_ = true;
            (*probe)->contexts_.push({ {}, {} });
            (*probe)->image_sizes_ = rstd::move(image_sizes_);
            break;
        }
    }
    auto &measurement = probe ? **probe : *this;
    Vec<FlexItem> items;
    struct Pending {
        usize before_item;
        PositionedChild child;
    };
    Vec<Pending> positioned;
    auto pseudo = [&](const Option<Box<GeneratedText>> &content) {
        if (content && (*content)->is_box() && out_of_flow((*content)->style.position))
            positioned.push({ items.len(), { no_node, {}, link, depth + 1, {}, {}, &(*content)->style } });
    };
    // Reserve stacking order alongside real items. Static positions need the final cross size.
    usize next_positioned {};
    auto before_item = [&](usize index) {
        while (next_positioned < positioned.len() && positioned[next_positioned].before_item == index) {
            auto &child = positioned[next_positioned++].child;
            child.paint_group = paint_group(child.id, child.generated);
        }
    };
    pseudo(container.before);
    Scalar occupied {};
    bool minimum_can_grow {};
    Vec<NodeId> ordered;
    for (auto child : ordered_children(id, ordered)) {
        const auto &node = document_.node(child);
        const auto &format = style(child);
        switch (item_kind(node, format)) {
        case ItemKind::Skip:
            continue;
        case ItemKind::Positioned:
            positioned.push({ items.len(), { child, {}, link, depth + 1 } });
            continue;
        case ItemKind::Item:
            break;
        }
        const auto margin = resolve_edges(format.margin, width, format.font_size);
        const auto padding = padding_edges(format, width);
        const auto border = border_edges(format, width);
        const auto horizontal = border.horizontal() + padding.horizontal();
        const auto vertical = border.vertical() + padding.vertical();
        FlexItem item { child };
        item.align = flex_alignment(flex, format);
        item.extras = row ? horizontal + margin.horizontal() : vertical + margin.vertical();
        item.grow = format.flex.grow;
        item.shrink = format.flex.shrink;
        auto basis = format.flex.basis;
        if (basis.unit == LengthUnit::Auto && !format.flex.content_basis)
            basis = row ? format.width : format.height;
        const bool definite = basis.unit != LengthUnit::Auto && !basis.is_intrinsic() &&
                              (row || height || basis.unit != LengthUnit::Percent);
        item.definite = definite;
        if (definite)
            item.basis = content_size(basis, main, format.font_size, row ? horizontal : vertical, format.border_box);
        item.limits = row ? width_limits(format, width, horizontal) : height_limits(format, height, vertical);
        const bool fit_cross = !row && format.width.unit == LengthUnit::Auto && (item.align != FlexAlign::Stretch || flex.wrap);
        const ImageSize image { row && node.has_image() ? measurement.intrinsic_size(child) : None<Size>(), format };
        if (row && node.has_image() && image.ratio > 0) {
            const auto cross = content_height_basis(format, height, vertical, margin.vertical(), !flex.wrap && item.align == FlexAlign::Stretch);
            const auto vertical_limits = height_limits(format, height, vertical);
            const auto automatic = image.automatic_width(cross, vertical_limits, format.font_size);
            if (!definite)
                item.basis = automatic;
            if (format.min_width.unit == LengthUnit::Auto && !scrollable(format.overflow_x) && image.natural) {
                auto minimum = automatic;
                if (format.width.unit != LengthUnit::Auto && !format.width.is_intrinsic())
                    minimum = min(minimum, content_size(format.width, width, format.font_size, horizontal, format.border_box));
                item.limits.lower = min(item.limits.upper, minimum);
            }
        } else if ((row && !definite) || fit_cross) {
            auto preferred = measurement.preferred_width(child, width, depth + 1, height);
            if (!preferred)
                return Err(preferred.unwrap_err());
            if (row)
                item.basis = max(0., *preferred - item.extras);
            else
                item.cross = min(width, *preferred);
        }
        if (!row) {
            auto &placement = item.placement;
            placement.containing_height = height;
            placement.external_margins = true;
            placement.content_height = format.flex.content_basis || (!definite && basis.unit == LengthUnit::Percent);
            if (fit_cross)
                placement.outer_width = Some(Scalar(item.cross));
            else if (node.is_replaced_control() && format.width.unit == LengthUnit::Auto)
                placement.outer_width = Some(Scalar(width));
            if (definite)
                placement.outer_height = Some(item.limits.clamp(item.basis) + item.extras);
            if (!probe)
                before_item(items.len());
            item.begin = measurement.mark();
            auto measured = measurement.block(child, {}, width, link, depth + 1, 1, placement, &item.flow);
            if (!measured)
                return Err(measured.unwrap_err());
            item.end = measurement.mark();
            item.cross = measurement.result_.boxes_[item.begin.boxes].bounds.width + margin.horizontal();
            if (!definite)
                item.basis = max(0., *measured - item.extras);
            if (!node.is_replaced() && format.min_height.unit == LengthUnit::Auto && !scrollable(format.overflow_y)) {
                auto cap = item.limits.upper;
                if (format.height.unit != LengthUnit::Auto && !format.height.is_intrinsic() &&
                    (height || format.height.unit != LengthUnit::Percent))
                    cap = min(cap, content_size(format.height, height.unwrap_or(0.), format.font_size, vertical, format.border_box));
                item.limits.lower = min(cap, item.flow.height);
            }
        }
        if (!valid_extent(item.basis))
            return Err(Error::Limit);
        item.target = item.limits.clamp(item.basis);
        if (row && !node.is_replaced() && format.min_width.unit == LengthUnit::Auto && !scrollable(format.overflow_x)) {
            item.minimum_cap = item.limits.upper;
            if (format.width.unit != LengthUnit::Auto && !format.width.is_intrinsic())
                item.minimum_cap = min(item.minimum_cap, content_size(format.width, width, format.font_size, horizontal, format.border_box));
            if (format.aspect_ratio && format.height.unit != LengthUnit::Auto &&
                (format.height.unit != LengthUnit::Percent || height)) {
                auto cross = content_size(format.height, height.unwrap_or(0.), format.font_size, vertical, format.border_box);
                cross = height_limits(format, height, vertical).clamp(cross);
                const bool outer = format.border_box && !format.aspect_ratio_fallback;
                item.transferred = max(0., (cross + (outer ? vertical : 0.)) * *format.aspect_ratio - (outer ? horizontal : 0.));
            }
            minimum_can_grow |= item.minimum_cap > item.target && (definite || item.transferred > item.target);
        }
        occupied += item.target + item.extras + (items.is_empty() ? 0. : main_gap);
        items.push(rstd::move(item));
    }
    pseudo(container.after);
    auto place_absolute = [&](Scalar natural_height) {
        // The flex container supplies the static position, even when another box establishes the containing block.
        for (auto &pending : positioned) {
            auto &child = pending.child;
            const auto &self = (child.generated ? *child.generated : style(child.id)).flex.align_self;
            const auto alignment = self ? *self : flex.align;
            auto a = spacing(flex.justify, 1, usize(1)).offset;
            auto b = spacing(alignment, 1, usize(1)).offset;
            if (reverse_main)
                a = 1 - a;
            if (reverse_cross)
                b = 1 - b;
            const Point fraction = row ? Point { a, b } : Point { b, a };
            child.alignment = fraction;
            child.anchor = { origin.x + width * fraction.x, origin.y + height.unwrap_or(natural_height) * fraction.y };
            defer_positioned(rstd::move(child));
        }
        return Ok(Scalar(natural_height));
    };
    if (items.is_empty()) {
        if (probe)
            image_sizes_ = rstd::move(measurement.image_sizes_);
        return place_absolute(limits.clamp(0));
    }

    // An auto basis already fits its min-content width. A smaller explicit basis can change line breaks.
    if (row && (occupied > main || minimum_can_grow)) {
        for (auto &item : items) {
            if (item.minimum_cap <= 0 || (!item.shrink && item.minimum_cap <= item.target))
                continue;
            auto min_content = measurement.preferred_width(item.id, width, depth + 1, height, WidthMeasure::Content, IntrinsicWidth::MinContent);
            if (!min_content)
                return Err(min_content.unwrap_err());
            const auto minimum = max(item.transferred, *min_content - item.extras);
            item.limits.lower = min(item.minimum_cap, minimum);
            item.target = item.limits.clamp(item.basis);
        }
    }
    Vec<FlexLine> lines;
    FlexLine line {};
    for (usize i {}; i < items.len(); ++i) {
        const auto extent = items[i].target + items[i].extras;
        if (flex.wrap && line.first != i && line.occupied + main_gap + extent > main) {
            lines.push(FlexLine(line));
            line = { i, i };
        }
        line.occupied += extent + (line.first != i ? main_gap : 0);
        ++line.end;
    }
    lines.push(rstd::move(line));
    if (!row && !height) {
        main = 0;
        for (const auto &current : lines)
            main = max(main, current.occupied);
        main = limits.clamp(main);
    }

    auto total = cross_gap * Scalar((lines.len() - usize(1)).to_primitive());
    for (auto &current : lines) {
        distribute(items, current, main, main_gap);
        for (auto i = current.first; i < current.end; ++i) {
            auto &item = items[i];
            if (row) {
                if (!probe)
                    before_item(i);
                item.begin = measurement.mark();
                auto &placement = item.placement;
                placement.outer_width = Some(item.target + item.extras);
                placement.containing_height = height;
                placement.external_margins = true;
                if (!flex.wrap && item.align == FlexAlign::Stretch && style(item.id).height.unit == LengthUnit::Auto)
                    placement.outer_height = height;
                auto measured = measurement.block(item.id, {}, width, link, depth + 1, 1, placement, &item.flow);
                if (!measured)
                    return Err(measured.unwrap_err());
                item.cross = *measured;
                item.end = measurement.mark();
            }
            current.cross = max(current.cross, item.cross);
        }
        total += current.cross;
    }
    if (probe) {
        image_sizes_ = rstd::move(measurement.image_sizes_);
        result_.text_layouts_ += measurement.result_.text_layouts_;
        result_.paragraph_cache_hits_ += measurement.result_.paragraph_cache_hits_;
    }
    const auto cross_size = row ? height.unwrap_or(limits.clamp(total)) : width;
    const auto extra = flex.align_content == FlexAlign::Stretch ? max(0., cross_size - total) / Scalar(lines.len().to_primitive()) : 0;
    const auto distribution = flex.wrap ? spacing(flex.align_content, cross_size - total, lines.len()) : Spacing {};
    auto cross = distribution.offset;
    for (const auto &current : lines) {
        const auto used_cross = flex.wrap ? current.cross + extra : cross_size;
        const auto free = main - current.occupied;
        unsigned auto_margins {};
        if (free > 0)
            for (auto i = current.first; i < current.end; ++i) {
                const auto &margin = style(items[i].id).margin;
                auto_margins += (row ? margin.left : margin.top).unit == LengthUnit::Auto;
                auto_margins += (row ? margin.right : margin.bottom).unit == LengthUnit::Auto;
            }
        const auto share = auto_margins ? free / auto_margins : 0;
        const auto gaps = spacing(flex.justify, auto_margins ? 0 : free, current.end - current.first);
        auto offset = gaps.offset;
        for (auto i = current.first; i < current.end; ++i) {
            auto &item = items[i];
            const auto &format = style(item.id);
            const auto &m = format.margin;
            const bool before = (row ? m.left : m.top).unit == LengthUnit::Auto;
            const bool after = (row ? m.right : m.bottom).unit == LengthUnit::Auto;
            if (reverse_main ? after : before)
                offset += share;

            const auto remaining = used_cross - item.cross;
            const bool low = (row ? m.top : m.left).unit == LengthUnit::Auto;
            const bool high = (row ? m.bottom : m.right).unit == LengthUnit::Auto;
            const bool stretch = item.align == FlexAlign::Stretch && (row ? format.height : format.width).unit == LengthUnit::Auto;
            auto align = spacing(item.align, remaining, usize(1)).offset;
            if (reverse_cross && !stretch)
                align = remaining - align;
            if (low || high)
                align = low ? max(0., remaining) / (high ? 2 : 1) : 0;
            const auto cross_pos = (reverse_cross ? cross_size - cross - used_cross : cross) + align;
            const auto main_pos = reverse_main ? main - offset - item.target - item.extras : offset;
            if (probe) {
                before_item(i);
                auto placement = item.placement;
                if (!row && (height || item.definite))
                    placement.outer_height = Some(item.target + item.extras);
                if (stretch)
                    (row ? placement.outer_height : placement.outer_width) = Some(Scalar(used_cross));
                item.begin = mark();
                auto laid_out = block(item.id, {}, width, link, depth + 1, 1, placement, &item.flow);
                if (!laid_out)
                    return Err(laid_out.unwrap_err());
                item.end = mark();
            }
            auto &box = result_.boxes_[item.begin.boxes];
            const auto previous = box.bounds;
            if (row && stretch && !probe)
                box.bounds.height += remaining;
            else if (!row && !probe) {
                box.bounds.height = item.target + item.extras - resolve_edges(format.margin, width, format.font_size).vertical();
                if (stretch)
                    box.bounds.width += remaining;
            }
            box.content_size.width += box.bounds.width - previous.width;
            box.content_size.height += box.bounds.height - previous.height;
            const auto border = border_edges(format, width), padding = padding_edges(format, width);
            update_decoration(item.begin.draws, box.bounds, border, padding, format, box.shared_borders);
            finish_block(item.begin, item.end, item.flow, border, padding);
            translate(item.begin, item.end, { origin.x + (row ? main_pos : cross_pos), origin.y + (row ? cross_pos : main_pos) });
            offset += item.target + item.extras + main_gap + gaps.extra;
            if (reverse_main ? before : after)
                offset += share;
        }
        cross += used_cross + cross_gap + distribution.extra;
    }
    return place_absolute(row ? cross_size : main);
}

auto DocumentLayout::prepare_grid(NodeId id, Option<Scalar> width, Option<Scalar> height, Index depth, IntrinsicWidth mode, Scalar min_width)
    -> Result<GridLayout, Error> {
    const auto &container = style(id);
    const auto &alignment = container.alignment();
    auto resolve = [&](Length length, Scalar basis) {
        return max(0., used(length, basis, container.font_size));
    };
    const auto column_gap = max(0., resolve(alignment.column_gap, width.unwrap_or(0.)));
    const auto row_gap = max(0., resolve(alignment.row_gap, height.unwrap_or(0.)));
    const grid::TrackList column_list(container.grid.columns.as_slice(), container.grid.column_repeat, container.grid.column_lines, column_gap, width, resolve, min_width);
    const grid::TrackList row_list(container.grid.rows.as_slice(), container.grid.row_repeat, container.grid.row_lines, row_gap, height, resolve);
    grid::Placement placement(row_list.count(), column_list.count());
    Vec<NodeId> positioned;
    Vec<NodeId> ordered;
    for (auto child : ordered_children(id, ordered)) {
        const auto kind = item_kind(document_.node(child), style(child));
        if (kind == ItemKind::Positioned)
            positioned.push(NodeId(child));
        else if (kind == ItemKind::Item)
            placement.add(child, style(child).grid, row_list, column_list);
    }
    if (!placement.resolve())
        return Err(Error::Limit);
    grid::Axis columns(placement.columns, column_list, column_gap, width, resolve, placement.cells.as_slice(), true);
    grid::Axis rows(placement.rows, row_list, row_gap, height, resolve, placement.cells.as_slice(), false, container.grid.auto_rows.clone());
    const bool stretch = alignment.justify == FlexAlign::Stretch;
    const bool min_content = !width && mode == IntrinsicWidth::MinContent;
    for (const auto &cell : placement.cells) {
        if (cell.span > 1)
            continue;
        auto &track = columns[cell.column];
        auto measure = WidthMeasure::Contribution;
        auto constraint = mode;
        if (track.intrinsic) {
            constraint = *track.intrinsic == GridTrack::Intrinsic::MinContent ? IntrinsicWidth::MinContent : IntrinsicWidth::MaxContent;
        } else if (width) {
            if (!track.automatic_minimum)
                continue;
            measure = WidthMeasure::MinimumContribution;
        } else if (!track.automatic_minimum && (min_content || track.fraction == 0)) {
            continue;
        }
        // The item's percentage basis is its grid area, which is still indefinite.
        auto preferred = preferred_width(cell.id, 0., depth + 1, {}, measure, constraint);
        if (!preferred)
            return Err(preferred.unwrap_err());
        track.size = max(track.size, *preferred);
        if (width && track.automatic && (placement.columns > 1 || !stretch)) {
            auto maximum = preferred_width(cell.id, 0., depth + 1, {}, WidthMeasure::Contribution);
            if (!maximum)
                return Err(maximum.unwrap_err());
            track.maximum = Some(max(track.maximum.unwrap_or(0.), *maximum));
        }
    }
    const auto total = columns.distribute(width, stretch, min_content);
    if (!valid_extent(total))
        return Err(Error::Limit);
    return Ok(GridLayout { rstd::move(placement), rstd::move(positioned), rstd::move(columns), rstd::move(rows), total, row_gap });
}

auto DocumentLayout::grid(NodeId id, Point origin, Scalar width, Option<Scalar> height, Link link, Index depth,
                          Option<Scalar> &first_baseline)
    -> Result<Scalar, Error> {
    auto tracks = prepare_grid(id, Some(Scalar(width)), height, depth);
    if (!tracks)
        return Err(tracks.unwrap_err());
    auto &[placement, positioned, columns, rows, total, row_gap] = *tracks;
    const auto &container = style(id);
    const auto &alignment = container.alignment();
    auto align = [&](const ComputedStyle &item) {
        return item.flex.align_self ? *item.flex.align_self : alignment.align;
    };
    const auto gaps = spacing(alignment.justify, width - total, usize(max(1u, columns.count())));

    struct Fragment {
        FragmentMark begin, end;
        Scalar height;
        BlockFlow flow;
    };
    Vec<Fragment> fragments;
    const grid::Cell *first {};
    for (const auto &cell : placement.cells) {
        if (!first || cell.row < first->row || (cell.row == first->row && cell.column < first->column))
            first = &cell;
        const auto begin = mark();
        Placement box;
        const auto &format = style(cell.id);
        box.containing_height = rows.definite_extent(cell.row, cell.row_span);
        if (align(format) == FlexAlign::Stretch && format.height.unit == LengthUnit::Auto &&
            !document_.node(cell.id).is_replaced())
            box.outer_height = box.containing_height;
        BlockFlow flow;
        auto measured = block(cell.id, {}, columns.extent(cell.column, cell.span, gaps.extra), link, depth + 1, 1, box, &flow);
        if (!measured)
            return Err(measured.unwrap_err());
        fragments.push({ begin, mark(), *measured, flow });
        if (cell.row_span == 1)
            rows.accommodate(cell.row, cell.row_span, *measured);
    }
    for (usize i {}; i < placement.cells.len(); ++i) {
        const auto &cell = placement.cells[i];
        if (cell.row_span > 1)
            rows.accommodate(cell.row, cell.row_span, fragments[i].height);
    }
    const auto extent = rows.distribute(height, alignment.align_content == FlexAlign::Stretch);
    if (!valid_extent(extent))
        return Err(Error::Limit);
    auto vertical = spacing(alignment.align_content, height.unwrap_or(Scalar(extent)) - extent, usize(max(1u, rows.count())));
    // A cyclic percentage gap contributes zero percent to intrinsic sizing, then resolves against the used size.
    if (!height && alignment.row_gap.unit == LengthUnit::Percent)
        vertical.extra += max(0., used(alignment.row_gap, extent, container.font_size)) - row_gap;
    for (usize i {}; i < placement.cells.len(); ++i) {
        const auto &cell = placement.cells[i];
        const auto &fragment = fragments[i];
        const auto &column = columns[cell.column];
        const auto &row = rows[cell.row];
        const auto &format = style(cell.id);
        const auto free = rows.extent(cell.row, cell.row_span, vertical.extra) - fragment.height;
        const auto area_width = columns.extent(cell.column, cell.span, gaps.extra);
        const auto border = border_edges(format, area_width), padding = padding_edges(format, area_width);
        if (free > 0 && align(format) == FlexAlign::Stretch && format.height.unit == LengthUnit::Auto &&
            !document_.node(cell.id).is_replaced()) {
            auto &box = result_.boxes_[fragment.begin.boxes];
            auto &bounds = box.bounds;
            bounds.height += free;
            box.content_size.height += free;
            update_decoration(fragment.begin.draws, bounds, border, padding, format, box.shared_borders);
        }
        const auto x = column.offset + gaps.offset + column.preceding * gaps.extra;
        const auto y = row.offset + vertical.offset + row.preceding * vertical.extra +
                       spacing(align(format), free, usize(1)).offset;
        if (&cell == first) {
            const auto &box = result_.boxes_[fragment.begin.boxes];
            const auto baseline = box.first_baseline ? box.first_baseline : box.last_baseline;
            const auto margin = resolve_edges(format.margin, area_width, format.font_size);
            first_baseline = Some(y + margin.top + (baseline ? *baseline : box.bounds.height));
        }
        finish_block(fragment.begin, fragment.end, fragment.flow, border, padding);
        translate(fragment.begin, fragment.end, { origin.x + x, origin.y + y });
    }
    for (auto child : positioned) {
        const auto fraction = spacing(align(style(child)), 1, usize(1)).offset;
        const Point anchor { origin.x, origin.y + height.unwrap_or(Scalar(extent)) * fraction };
        defer_positioned({ child, anchor, link, depth + 1, { 0, fraction } });
    }
    return Ok(Scalar(extent));
}

auto DocumentLayout::measure_cell(TableGrid::Cell &part, Scalar width, Option<Scalar> height, Link link, Index depth,
                                  const BoxEdges *shared) -> Result<Scalar, Error> {
    const auto id = part.id;
    const auto handle = document_.handle(id);
    const auto revision = style_cache_ ? style_cache_->subtree_revision(id) : 0;
    const bool cacheable = revision && link.id == no_node;
    if (cacheable) {
        if (auto &found = tables_->cells_[usize(id)]) {
            auto &cell = **found;
            const auto &outer = cell.boxes[usize()];
            const bool same_border = shared ? outer.shared_borders &&
                                                  outer.border.x == shared->left && outer.border.y == shared->top &&
                                                  outer.trailing.x == shared->right && outer.trailing.y == shared->bottom
                                            : !outer.shared_borders;
            if (cell.handle == handle && cell.revision == revision && cell.width == width && cell.containing_height == height &&
                cell.depth == depth && cell.inline_boxes == options_.inline_boxes && same_border) {
                cell.used = true;
                ++result_.reused_cells_;
                for (const auto &box : cell.boxes) {
                    result_.boxes_.push(Layout::Box(box));
                    if (options_.paragraphs)
                        options_.paragraphs->keep(box.id);
                }
                for (const auto &draw : cell.draws)
                    result_.draws_.push(draw.clone());
                auto contents = part.begin;
                ++contents.boxes;
                contents.draws += cell.decoration_count;
                part.flow = { contents, mark(), cell.natural_height };
                return Ok(Scalar(cell.height));
            }
        }
    }

    ++result_.measured_cells_;
    const auto start = mark();
    const auto groups = contexts_.len();
    auto measured = block(id, {}, width, link, depth, 1, { .outer_width = Some(Scalar(width)), .containing_height = height, .shared_borders = shared, .table_cell = true }, &part.flow);
    // A cell snapshot only owns boxes and draws. Replaying it cannot restore a stacking group.
    if (!measured || !cacheable || contexts_.len() != groups)
        return measured;

    // Links, controls, image sizes and absolute positioning can depend on state outside the cell.
    auto walk = document_.shadow_including_subtree(id);
    while (auto child = walk.next()) {
        const auto &node = document_.node(*child);
        const auto &format = style(*child);
        if ((node.role != ContentRole::Normal && node.role != ContentRole::LineBreak) ||
            !node.link.is_empty() || out_of_flow(format.position) || format.position == BoxPosition::Sticky || !format.z_auto ||
            format.transformed || format.backdrop_blur || format.opacity < 1 ||
            format.overflow_y != Overflow::Visible || format.overflow_x != Overflow::Visible ||
            format.has_background_image() || format.has_mask() || (format.before && (*format.before)->is_box()) ||
            (format.after && (*format.after)->is_box()) || format.is_table() || &format == canvas_background_)
            return measured;
    }
    // Store local coordinates before the row stretches the outer box or its decoration.
    TableCache::Cell cell { handle, revision, width, *measured, height, depth, options_.inline_boxes, true, part.flow.height, part.flow.begin.draws - start.draws };
    cell.boxes.reserve(result_.boxes_.len() - start.boxes);
    cell.draws.reserve(result_.draws_.len() - start.draws);
    for (auto i = start.boxes; i < result_.boxes_.len(); ++i)
        cell.boxes.push(Layout::Box(result_.boxes_[i]));
    for (auto i = start.draws; i < result_.draws_.len(); ++i)
        cell.draws.push(result_.draws_[i].clone());
    tables_->cells_[usize(id)] = Some(Box<TableCache::Cell>::make(rstd::move(cell)));
    return measured;
}

auto DocumentLayout::table_grid(NodeId id, Index depth) -> Result<TableGrid, Error> {
    if (depth > max_depth)
        return Err(Error::Limit);
    if (auto prepared = nested_tables_.remove(id))
        return Ok(prepared.unwrap());
    TableGrid grid;
    const auto &format = style(id);
    grid.columns.fixed = format.fixed_table && format.width.unit != LengthUnit::Auto && format.width.unit != LengthUnit::MaxContent;
    if (!format.border_collapse)
        grid.spacing = style(id).border_spacing;
    auto &rows = grid.rows;
    auto &captions = grid.captions;
    auto &cells = grid.cells;
    Vec<usize> limits;
    NodeId header = no_node, footer = no_node;
    for (Vec<NodeId> flat; auto child : box_children(id, flat)) {
        if (document_.node(child).kind != NodeKind::Element)
            continue;
        if (style(child).display == Display::TableHeaderGroup && header == no_node)
            header = child;
        if (style(child).display == Display::TableFooterGroup && footer == no_node)
            footer = child;
    }
    auto finish_group = [&] {
        while (limits.len() < rows.len())
            limits.push(rows.len());
    };
    auto continuing_cell = [&] {
        if (cells.is_empty() || rows.len() == limits.len())
            return false;
        const auto &last = cells[cells.len() - usize(1)];
        return last.id == no_node && last.row + usize(1) == rows.len();
    };
    auto add_cell = [&](NodeId child) {
        const auto row = rows.len() - usize(1);
        if (style(child).display == Display::TableCell) {
            cells.push({ child, 0, max(1u, document_.node(child).column_span), row, row + usize(1) });
            return;
        }
        if (item_kind(document_.node(child), style(child)) == ItemKind::Skip &&
            !(document_.node(child).is_text() && continuing_cell()))
            return;
        if (!continuing_cell())
            cells.push({ no_node, 0, 1, row, row + usize(1) });
        cells[cells.len() - usize(1)].contents.push(NodeId(child));
    };
    auto add_row_item = [&](NodeId parent, NodeId child) {
        if (item_kind(document_.node(child), style(child)) == ItemKind::Skip) {
            if (document_.node(child).is_text() && continuing_cell() && rows[rows.len() - usize(1)].id == no_node)
                add_cell(child);
            return;
        }
        if (style(child).display == Display::TableRow) {
            rows.push({ child, parent });
            for (Vec<NodeId> nested; auto cell : box_children(child, nested))
                add_cell(cell);
        } else {
            if (rows.is_empty() || rows.len() == limits.len() || rows[rows.len() - usize(1)].id != no_node)
                rows.push({ no_node, parent });
            add_cell(child);
        }
    };
    auto group = [&](NodeId child) {
        finish_group();
        const auto first = rows.len();
        for (Vec<NodeId> nested; auto row : box_children(child, nested))
            add_row_item(child, row);
        if (rows.len() != first)
            grid.groups.push({ child, first, rows.len() });
        finish_group();
    };
    usize declared {};
    auto add_column = [&](NodeId column) {
        const auto span = max(1u, document_.node(column).column_span);
        const auto end = min(usize(max_table_columns), declared + usize(span));
        if (declared < end)
            grid.column_boxes.push({ column, declared, end });
        declared = end;
    };
    if (header != no_node)
        group(header);
    for (Vec<NodeId> flat; auto child : box_children(id, flat)) {
        if (child == header || child == footer)
            continue;
        switch (style(child).display) {
        case Display::TableCaption:
            finish_group();
            captions.push(NodeId(child));
            break;
        case Display::TableColumn:
            finish_group();
            add_column(child);
            break;
        case Display::TableColumnGroup: {
            finish_group();
            const auto index = grid.column_boxes.len();
            grid.column_boxes.push({ child, declared, declared });
            for (Vec<NodeId> nested; auto column : box_children(child, nested))
                if (style(column).display == Display::TableColumn)
                    add_column(column);
            auto &range = grid.column_boxes[index];
            if (range.first == declared)
                declared = min(usize(max_table_columns), declared + usize(max(1u, document_.node(child).column_span)));
            range.end = declared;
            break;
        }
        case Display::TableHeaderGroup:
        case Display::TableFooterGroup:
        case Display::TableRowGroup:
            group(child);
            break;
        default:
            add_row_item(id, child);
            break;
        }
    }
    if (footer != no_node)
        group(footer);
    finish_group();
    Vec<usize> occupied;
    Index column {};
    usize previous {};
    for (auto &cell : cells) {
        const auto row = cell.row;
        if (row != previous)
            column = 0;
        previous = row;
        const auto columns = cell.columns;
        if (columns > max_table_columns)
            return Err(Error::Limit);
        for (;;) {
            if (column + columns > max_table_columns)
                return Err(Error::Limit);
            Index free {};
            while (free < columns && (usize(column + free) >= occupied.len() || occupied[usize(column + free)] <= row))
                ++free;
            if (free == columns)
                break;
            column += free + 1;
        }
        cell.column = column;
        const auto span = cell.id == no_node ? 1u : document_.node(cell.id).row_span;
        cell.end_row = span ? row + min(limits[row] - row, usize(span)) : limits[row];
        if (usize(column + columns) > occupied.len())
            occupied.resize(usize(column + columns), usize {});
        for (Index i {}; i != columns; ++i)
            occupied[usize(column + i)] = cell.end_row;
        column += columns;
    }
    // Slots covered only by spans do not create additional gutters in auto layout.
    Vec<Index> starts;
    if (grid.columns.fixed && declared > occupied.len())
        occupied.resize(declared, usize {});
    starts.resize(occupied.len(), Index(grid.columns.fixed));
    starts.push(Index {});
    for (const auto &cell : cells)
        starts[usize(cell.column)] = 1;
    for (auto &range : grid.column_boxes) {
        range.first = min(range.first, occupied.len());
        range.end = min(range.end, occupied.len());
        if (style(range.id).width.is_simple() && style(range.id).width.value > 0)
            for (auto i = range.first; i < range.end; ++i)
                starts[i] = 1;
    }
    Index count {};
    for (auto &start : starts) {
        const auto active = start;
        start = count;
        count += active;
    }
    for (auto &cell : cells) {
        const auto first = starts[usize(cell.column)];
        cell.columns = starts[usize(cell.column + cell.columns)] - first;
        cell.column = first;
    }
    for (auto &range : grid.column_boxes) {
        range.first = usize(starts[range.first]);
        range.end = usize(starts[range.end]);
    }
    grid.columns.tracks.resize_with(usize(count), [] {
        return table::Column {};
    });
    if (style(id).border_collapse && count && !rows.is_empty()) {
        if (rows.len() > usize(1024 * 1024) / usize(count))
            return Err(Error::Limit);
        collapse_borders(id, grid);
    }
    auto measured = measure_columns(grid, depth);
    if (!measured)
        return Err(measured.unwrap_err());
    return Ok(rstd::move(grid));
}

auto DocumentLayout::measure_columns(TableGrid &grid, Index depth) -> Result<empty, Error> {
    auto &columns = grid.columns;
    auto &tracks = columns.tracks;
    for (auto id : grid.captions) {
        auto caption = preferred_width(id, 0, depth + 1, {}, WidthMeasure::Contribution, IntrinsicWidth::MinContent);
        if (!caption)
            return Err(caption.unwrap_err());
        grid.caption_minimum = max(grid.caption_minimum, *caption);
    }
    const auto percentage = [](const Length &length) {
        return length.unit == LengthUnit::Percent && length.is_simple() ? max(0., length.value / 100.) : 0.;
    };
    for (const auto &range : grid.column_boxes) {
        const auto &format = style(range.id);
        const auto width = format.width.unit == LengthUnit::Px ? format.width.value : 0.;
        const auto percent = percentage(format.width);
        for (auto i = range.first; i < range.end; ++i) {
            auto &column = tracks[i];
            if (width || percent) {
                column.constrained = width > 0;
                column.maximum = width;
                column.minimum = columns.fixed ? width : 0.;
                column.percent = percent;
            }
            column.collapsed |= format.visibility == Visibility::Collapse;
            grid.collapsed_columns |= column.collapsed;
        }
    }
    Vec<table::Span> spans;
    for (const auto &cell : grid.cells) {
        if (columns.fixed && (cell.row != usize() || cell.id == no_node))
            continue;
        const auto &row = grid.rows[cell.row];
        const bool anonymous = cell.id == no_node;
        const auto owner = anonymous ? (row.id == no_node ? row.parent : row.id) : cell.id;
        const auto &format = style(owner);
        const auto first = usize(cell.column), end = first + usize(cell.columns);
        const auto spacing = grid.spacing.width * (cell.columns - 1);
        const auto decoration = padding_edges(format, 0).horizontal() + border_edges(format, 0).horizontal();
        const auto border = grid.borders.active() ? cell.border : border_edges(format, 0);
        const auto insets = anonymous ? 0. : padding_edges(format, 0).horizontal() + border.horizontal();
        const auto fixed = !anonymous && format.width.unit == LengthUnit::Px;
        const auto specified = fixed ? content_size(format.width, 0, format.font_size, insets, format.border_box) : 0.;
        table::Measure measure;
        measure.constrained = fixed;
        measure.percent = anonymous ? 0. : percentage(format.width);
        if (columns.fixed) {
            if (!fixed && !measure.percent)
                continue;
            for (auto i = first; i < end; ++i) {
                auto &column = tracks[i];
                if (column.constrained || column.percent)
                    continue;
                column.percent = measure.percent / cell.columns;
                if (fixed) {
                    column.minimum = column.maximum = max(0., specified + insets - spacing) / cell.columns;
                    column.constrained = true;
                }
            }
            continue;
        }
        const auto limits = anonymous ? SizeLimits {} : size_limits(format, format.min_width, format.max_width, {}, insets);
        const auto extra = anonymous ? 0. : decoration + resolve_edges(format.margin, 0, format.font_size).horizontal();
        auto content = [&](IntrinsicWidth mode) -> Result<Scalar, Error> {
            Option<slice<NodeId>> children;
            if (anonymous)
                children = Some(cell.contents.as_slice());
            auto amount = preferred_width(owner, 0, depth + 1, {}, WidthMeasure::Content, mode, children);
            if (!amount)
                return Err(amount.unwrap_err());
            return Ok(limits.clamp(max(0., *amount - extra)) + insets);
        };
        auto minimum = content(IntrinsicWidth::MinContent);
        if (!minimum)
            return Err(minimum.unwrap_err());
        measure.minimum = max(0., *minimum - spacing);
        if (fixed)
            measure.maximum = max(measure.minimum, limits.clamp(specified) + insets - spacing);
        else {
            auto maximum = content(IntrinsicWidth::MaxContent);
            if (!maximum)
                return Err(maximum.unwrap_err());
            measure.maximum = max(measure.minimum, *maximum - spacing);
        }
        if (cell.columns == 1)
            tracks[first].include(measure);
        else
            spans.push({ first, end, measure });
    }
    columns.resolve(spans, max_extent - grid.horizontal_spacing());
    if (!valid_extent(columns.maximum))
        return Err(Error::Limit);
    return Ok(empty {});
}

void DocumentLayout::collapse_borders(NodeId id, TableGrid &grid) {
    const auto rows = grid.rows.len(), columns = grid.columns.tracks.len();
    auto &borders = grid.borders;
    borders.rtl = style(id).direction == Direction::Rtl;
    borders.horizontal.init(rows, columns);
    borders.vertical.init(columns, rows);

    // On equal width and style the earlier candidate wins, in CSS table order.
    for (const auto &cell : grid.cells) {
        const usize start(cell.column), end(cell.column + cell.columns);
        if (cell.id != no_node)
            borders.merge(style(cell.id), cell.row, cell.end_row, start, end);
        for (auto i = cell.row + usize(1); i < cell.end_row; ++i)
            borders.horizontal.merge(i, start, end, { .style = BorderStyle::Hidden });
        for (auto i = start + usize(1); i < end; ++i)
            borders.vertical.merge(i, cell.row, cell.end_row, { .style = BorderStyle::Hidden });
    }
    for (usize i {}; i < rows; ++i)
        if (const auto row = grid.rows[i].id; row != no_node)
            borders.merge(style(row), i, i + usize(1), {}, columns);
    for (const auto &group : grid.groups)
        borders.merge(style(group.id), group.first, group.end, {}, columns);
    for (const auto &range : grid.column_boxes) {
        const auto &column = style(range.id);
        if (column.display == Display::TableColumn)
            for (auto i = range.first; i < range.end; ++i)
                borders.merge(column, {}, rows, i, i + usize(1));
    }
    for (const auto &range : grid.column_boxes) {
        const auto &group = style(range.id);
        if (group.display == Display::TableColumnGroup && range.first < range.end)
            borders.merge(group, {}, rows, range.first, range.end);
    }
    borders.merge(style(id), {}, rows, {}, columns);
    grid.border = borders.insets({}, rows, {}, columns);
    for (auto &cell : grid.cells)
        cell.border = borders.insets(cell.row, cell.end_row, usize(cell.column), usize(cell.column + cell.columns));
}

auto DocumentLayout::table(NodeId id, Point origin, Scalar width, Option<Scalar> height, Link link, Index depth, TableGrid &grid)
    -> Result<Scalar, Error> {
    auto &rows = grid.rows;
    auto &captions = grid.captions;
    auto &cells = grid.cells;
    auto &columns = grid.columns.tracks;
    if (rows.is_empty() && captions.is_empty())
        return flow(id, origin, width, link, depth);
    auto &caption_height = grid.caption_height;
    for (auto child : captions) {
        auto caption = block(child, { origin.x, origin.y + caption_height }, width, link, depth + 1);
        if (caption.is_err())
            return Err(caption.unwrap_err());
        caption_height += caption.unwrap();
    }

    if (columns.is_empty())
        return Ok(Scalar {});

    const auto dx = grid.spacing.width, dy = grid.spacing.height;
    Vec<Scalar> edges;
    edges.push(Scalar(dx));
    for (const auto &column : columns)
        edges.push(edges[edges.len() - usize(1)] + column.used + dx);
    if (tables_ && tables_->cells_.len() < styles_.len())
        tables_->cells_.resize_with(styles_.len(), [] {
            return None<Box<TableCache::Cell>>();
        });
    const auto first_column = mark();
    const auto first_context = contexts_.len();
    for (const auto &column : grid.column_boxes) {
        result_.boxes_.push({ column.id, {} });
        result_.boxes_[result_.boxes_.len() - usize(1)].pointer_events = false;
        reserve_background(style(column.id));
    }
    for (const auto &group : grid.groups) {
        result_.boxes_.push({ group.id, {} });
        reserve_background(style(group.id));
    }
    auto block_size = [](const ComputedStyle &style, Option<Scalar> basis) -> Option<Scalar> {
        if (style.height.unit == LengthUnit::Auto || style.height.is_intrinsic() || (style.height.unit == LengthUnit::Percent && !basis))
            return None();
        return Some(used(style.height, basis.unwrap_or(0.), style.font_size));
    };
    auto constrain = [&](TableGrid::Row &row, const ComputedStyle &format) {
        const auto size = block_size(format, height);
        if (!size)
            return;
        row.constrained = true;
        if (format.height.unit == LengthUnit::Percent)
            row.target = max(row.target, *size);
    };
    for (auto &row : rows) {
        auto containing = height;
        if (row.parent != id && row.parent != no_node) {
            row.offset = relative_offset(style(row.parent), width, height);
            containing = block_size(style(row.parent), height);
        }
        if (row.id == no_node)
            continue;
        const auto &format = style(row.id);
        result_.boxes_.push({ row.id, {} });
        reserve_background(format);
        const auto local = relative_offset(format, width, containing);
        row.offset.x += local.x;
        row.offset.y += local.y;
        constrain(row, format);
        row.specified = block_size(format, None());
        if (row.specified)
            row.height = *row.specified;
    }
    for (auto &cell : cells) {
        cell.begin = mark();
        const auto left = edges[usize(cell.column)], right = edges[usize(cell.column + cell.columns)] - dx;
        auto &row = rows[cell.row];
        auto basis = row.specified;
        if (cell.id != no_node && cell.end_row == cell.row + usize(1)) {
            const auto &format = style(cell.id);
            constrain(row, format);
            if (format.height.unit == LengthUnit::Percent)
                basis = None();
        }
        auto measured = cell.id == no_node
                            ? flow(row.id == no_node ? row.parent : row.id, {}, right - left, link, depth + 1, row.specified, nullptr, Some(cell.contents.as_slice()))
                            : measure_cell(cell, right - left, basis, link, depth + 1, grid.borders.active() ? &cell.border : nullptr);
        if (measured.is_err())
            return Err(measured.unwrap_err());
        cell.height = measured.unwrap();
        cell.end = mark();
        if (cell.row + usize(1) == cell.end_row)
            row.height = max(row.height, cell.height);
    }
    // Preserve the original line breaks and row heights when removing collapsed tracks.
    Vec<usize> hidden;
    if (grid.collapsed_columns) {
        usize count {};
        hidden.push(usize(count));
        for (usize i {}; i < columns.len(); ++i) {
            const auto &column = columns[i];
            if (column.collapsed)
                ++count;
            hidden.push(usize(count));
            edges[i + usize(1)] = edges[i] + (column.collapsed ? 0. : column.used + dx);
        }
    }
    Vec<usize> spans;
    for (usize i {}; i < cells.len(); ++i) {
        const auto &cell = cells[i];
        if (cell.end_row > cell.row + usize(1)) {
            spans.push(usize(i));
            rows[cell.row].spans = true;
        }
    }
    rstd::slice_::sort_by_key(spans.as_mut_slice().as_mut_ref(), [&](usize i) {
        return cells[i].end_row - cells[i].row;
    });
    for (auto i : spans) {
        const auto &cell = cells[i];
        grid.grow_rows(cell.row, cell.end_row, cell.height, true);
    }
    for (const auto &group : grid.groups)
        if (auto target = block_size(style(group.id), height))
            grid.grow_rows(group.first, group.end, *target, false);
    if (height)
        grid.grow_rows({}, rows.len(), *height - 2 * dy, false);
    Vec<Scalar> tops;
    auto bottom = origin.y + caption_height + dy;
    for (const auto &row : rows) {
        tops.push(Scalar(bottom));
        bottom += row.height + dy;
    }
    tops.push(Scalar(bottom));
    const auto inner = max(0., width - 2 * dx);
    const bool rtl = style(id).direction == Direction::Rtl;
    auto draw = first_column.draws;
    auto index = first_column.boxes;
    auto set_bounds = [&](Rect bounds) {
        auto &box = result_.boxes_[index++];
        box.bounds = bounds;
        box.content_size = { bounds.width, bounds.height };
        draw = update_background(draw, { bounds }, style(box.id));
    };
    for (const auto &column : grid.column_boxes) {
        const auto left = edges[column.first];
        const auto right = max(left, edges[column.end] - dx);
        set_bounds({ origin.x + (rtl ? width - right : left), tops[usize()], right - left, bottom - dy - tops[usize()] });
    }
    for (const auto &group : grid.groups) {
        const auto shift = relative_offset(style(group.id), width, height);
        set_bounds({ origin.x + dx + shift.x, tops[group.first] + shift.y, inner, tops[group.end] - dy - tops[group.first] });
    }
    for (usize i {}; i < rows.len(); ++i)
        if (rows[i].id != no_node)
            set_bounds({ origin.x + dx + rows[i].offset.x, tops[i] + rows[i].offset.y, inner, rows[i].height });
    for (const auto &cell : cells) {
        const auto offset = tops[cell.row];
        const auto end = tops[cell.end_row] - dy;
        const auto growth = max(0.0, end - offset - cell.height);
        const auto first = usize(cell.column), last = first + usize(cell.columns);
        const bool collapsed = grid.collapsed_columns && hidden[first] != hidden[last];
        const auto cell_width = max(0., edges[last] - dx - edges[first]);
        if (cell.id != no_node) {
            const auto &format = style(cell.id);
            auto &box = result_.boxes_[cell.begin.boxes];
            const BoxEdges border { box.border.y, box.trailing.x, box.trailing.y, box.border.x };
            const auto padding = padding_edges(format, cell_width);
            if (collapsed) {
                box.content_size.width = max(0., box.content_size.width - (box.bounds.width - cell_width));
                box.bounds.width = cell_width;
            }
            if (growth > 0 || collapsed) {
                box.bounds.height += growth;
                box.content_size.height += growth;
                update_decoration(cell.begin.draws, box.bounds, border, padding, format, box.shared_borders);
            }
            finish_block(cell.begin, cell.end, cell.flow, border, padding);
        }
        if (collapsed)
            clip_fragments(cell.begin, cell.end, { 0., 0., cell_width, end - offset });
        const auto left = rtl ? width - edges[first] - cell_width : edges[first];
        const auto shift = rows[cell.row].offset;
        translate(cell.begin, cell.end, { origin.x + left + shift.x, offset + shift.y });
    }
    if (grid.borders.active()) {
        const auto end = result_.draws_.len();
        table_rules(grid, origin, width, edges.as_slice(), tops.as_slice(), rtl);
        if (end != result_.draws_.len())
            order_foreground(first_column.draws, first_context);
    }
    return Ok(Scalar(bottom - origin.y - caption_height));
}

void DocumentLayout::order_foreground(usize first, usize first_context) {
    // Block backgrounds and collapsed borders precede replaced and inline content.
    auto &draws = result_.draws_;
    while (first < draws.len() && !draws[first].foreground)
        ++first;
    if (first == draws.len())
        return;
    const auto caret = result_.caret_draw_;
    const bool remap = first_context < contexts_.len() || (caret && *caret >= first);
    Vec<usize> offsets;
    Vec<Layout::Draw> content;
    auto write = first;
    for (auto i = first; i < draws.len(); ++i) {
        if (remap)
            offsets.push(content.len());
        if (draws[i].foreground)
            content.push(rstd::move(draws[i]));
        else
            draws[write++] = rstd::move(draws[i]);
    }
    if (remap) {
        offsets.push(content.len());
        auto translate_index = [&](usize &index) {
            if (index >= first)
                index = write + offsets[index - first];
        };
        if (caret && *caret >= first)
            translate_index(*result_.caret_draw_);
        for (auto i = first_context; i < contexts_.len(); ++i) {
            auto &context = contexts_[i];
            translate_index(context.begin.draws);
            translate_index(context.contents.draws);
            translate_index(context.end.draws);
        }
    }
    for (auto &draw : content)
        draws[write++] = rstd::move(draw);
}

void DocumentLayout::table_rules(const TableGrid &grid, Point origin, Scalar width, slice<Scalar> edges,
                                 slice<Scalar> tops, bool rtl) {
    const auto &borders = grid.borders;
    auto paint = [&](const TableLines &lines, const TableLines &cross, bool horizontal) {
        const auto along = horizontal ? edges : tops;
        const auto across = horizontal ? tops : edges;
        for (usize line {}; line < across.len(); ++line) {
            auto extent = [&](usize point, const TableRule &rule, bool start) {
                const auto first = line == usize() ? line : line - usize(1);
                const auto last = min(line + usize(1), cross.segments);
                const auto half = cross.half_width(point, first, last);
                if (half == 0)
                    return 0.;
                // Only one axis paints the intersection, including at a T junction.
                if (half * 2 > rule.width || (half * 2 == rule.width && !horizontal))
                    return -half;
                if (start ? point > usize() && lines.at(line, point - usize(1)).width > 0
                          : point < lines.segments && lines.at(line, point).width > 0)
                    return 0.;
                return half;
            };
            for (usize next {}; next < lines.segments;) {
                const auto first = next++;
                const auto &rule = lines.at(line, first);
                if (rule.width <= 0 || !rule.color.alpha)
                    continue;
                while (next < lines.segments && lines.at(line, next) == rule && extent(next, rule, false) >= 0)
                    ++next;
                const auto start = along[first] - extent(first, rule, true);
                const auto end = along[next] + extent(next, rule, false);
                if (end <= start)
                    continue;
                const auto offset = across[line] - rule.width / 2;
                Rect bounds = horizontal ? Rect { start, offset, end - start, rule.width }
                                         : Rect { offset, start, rule.width, end - start };
                bounds.x = origin.x + (rtl ? width - bounds.x - bounds.width : bounds.x);
                const auto kind = rule.style == BorderStyle::Dashed ? Layout::Kind::Dashed : rule.style == BorderStyle::Dotted ? Layout::Kind::Dotted
                                                                                                                               : Layout::Kind::Fill;
                result_.draws_.push({ kind, bounds, rule.color });
            }
        }
    };
    paint(borders.horizontal, borders.vertical, true);
    paint(borders.vertical, borders.horizontal, false);
}

auto layout(const Document &document, slice<ComputedStyle> styles, Scalar width, ref<dyn<TextBackend>> text, LayoutOptions options)
    -> Result<Layout, Error> {
    return DocumentLayout(document, styles, text, options).run(width);
}

auto TableCache::layout(const Document &document, const StyleCache &styles, Scalar width, ref<dyn<TextBackend>> text,
                        LayoutOptions options) -> Result<Layout, Error> {
    if (canvas_ != options.canvas_background) {
        clear();
        canvas_ = options.canvas_background;
    }
    auto result = DocumentLayout(document, styles, text, options, *this).run(width);
    for (auto &slot : cells_)
        if (slot && !rstd::exchange((*slot)->used, false))
            slot = None();
    return result;
}

auto RoundedClip::contains(Point point) const -> bool {
    if (!bounds.contains(point))
        return false;
    if (radius <= 0)
        return true;
    const auto x = point.x - bounds.x, y = point.y - bounds.y;
    const auto dx = max(0., radius - min(x, bounds.width - x));
    const auto dy = max(0., radius - min(y, bounds.height - y));
    return dx * dx + dy * dy <= radius * radius;
}

auto Layout::StickyPosition::Axis::offset(Scalar scroll, Scalar inherited) const -> Scalar {
    Scalar local {};
    if (has_start)
        local = max(local, min(maximum, scroll + start - inherited));
    if (has_end)
        local = min(local, max(minimum, scroll + end - inherited));
    return inherited + local;
}

auto clamp_scroll_offset(Point offset, Size content, Size port) -> Point {
    return { max(0., min(offset.x, content.width - port.width)),
             max(0., min(offset.y, content.height - port.height)) };
}

auto Layout::scroll_into_view(const Document &document, slice<ComputedStyle> styles, NodeId target,
                              Size viewport, ScrollIntoView options) const -> Vec<ScrollOffset> {
    Vec<ScrollOffset> changes;
    auto rect = bounds(target);
    if (!rect || styles.len() != document.nodes().len() || !document.contains(target))
        return changes;
    const auto &style = styles[usize(target)];
    const auto &margin = style.scroll_edges().margin;
    auto adjust = [&](NodeId id, const ComputedStyle &container, BoxTransform transform, Point offset, Size content, Size port) {
        const auto local = transform.unmap_rect(*rect);
        const auto &padding = container.scroll_edges().padding;
        auto align = [&](ScrollAlign mode, Scalar origin, Scalar size, Scalar length, const Length &before, const Length &after, const Length &leading, const Length &trailing, bool reverse) {
            const auto first = max(0., before.used(length, container.font_size));
            const auto last = length - max(0., after.used(length, container.font_size));
            const auto start = origin - first - leading.used(0, style.font_size);
            const auto end = origin + size - last + trailing.used(0, style.font_size);
            if (mode == ScrollAlign::CenterIfNeeded) {
                // A partially visible target needs only its nearest edge revealed.
                mode = origin < last && origin + size > first ? ScrollAlign::Nearest : ScrollAlign::Center;
            }
            if (mode == ScrollAlign::Nearest)
                return start > 0 && end > 0 ? min(start, end) : start < 0 && end < 0 ? max(start, end)
                                                                                     : 0.;
            if (mode == ScrollAlign::Center)
                return (start + end) / 2;
            return (mode == ScrollAlign::Start) != reverse ? start : end;
        };
        const auto dx = align(options.inline_axis, local.x, local.width, port.width, padding.left, padding.right, margin.left, margin.right, container.direction == Direction::Rtl);
        const auto dy = align(options.block, local.y, local.height, port.height, padding.top, padding.bottom, margin.top, margin.bottom, false);
        const auto next = clamp_scroll_offset({ offset.x + dx, offset.y + dy }, content, port);
        if (next.x != offset.x || next.y != offset.y) {
            changes.push({ document.handle(id), next.y, next.x });
            // Use the actual inner scroll distance when aligning the same target in the next port.
            rect->x -= (next.x - offset.x) * transform.scale;
            rect->y -= (next.y - offset.y) * transform.scale;
        }
    };
    auto position = style.position;
    for (auto id = target; id != no_node && id != document.root();) {
        const auto parent = document.layout_parent(id);
        if (parent == document.root()) {
            if (position != BoxPosition::Fixed)
                adjust(parent, styles[usize(id)], { root_scroll_ }, root_scroll_, { scroll_width(), scroll_height() }, viewport);
            break;
        }
        if (parent == no_node)
            break;
        id = parent;
        const auto &ancestor = styles[usize(id)];
        if (out_of_flow(position) && !ancestor.transformed && !ancestor.backdrop_blur && !ancestor.contained &&
            (position == BoxPosition::Fixed || ancestor.position == BoxPosition::Static))
            continue;
        position = ancestor.position;
        if (document.layout_parent(id) == document.root() || !is_scroll_container(id, ancestor))
            continue;
        const auto box = geometry(id);
        if (!box || box->scale == 0)
            continue;
        adjust(id, ancestor, box->padding_transform(), { box->scroll_left, box->scroll_top }, { box->scroll_width, box->scroll_height }, box->padding_size);
        if (options.nearest_container)
            break;
    }
    return changes;
}

auto Layout::set_root_scroll(Point offset) -> bool {
    if (!f64(offset.x).is_finite() || !f64(offset.y).is_finite())
        return false;
    if (offset.x == root_scroll_.x && offset.y == root_scroll_.y && (sticky_positions_.is_empty() || layout_on_scroll_))
        return true;
    if (layout_on_scroll_)
        return false;
    root_scroll_ = offset;
    for (auto &sticky : sticky_positions_) {
        const auto inherited = sticky.parent == no_node ? Point {} : sticky_positions_[usize(sticky.parent)].translation;
        sticky.translation = sticky.offset(offset, inherited);
    }
    auto translation = [&](const ScrollPosition &position) {
        return position.sticky == no_node ? offset : sticky_positions_[usize(position.sticky)].translation;
    };
    for (const auto &position : scrolling_boxes_) {
        auto &box = boxes_[position.index];
        position.apply(box.transform.offset, box.clip, translation(position));
        if (box.overflow_clip != no_node)
            rounded_clips_[usize(box.overflow_clip)].shape.bounds = box.geometry().padding_box;
    }
    for (const auto &position : scrolling_draws_) {
        auto &draw = draws_[position.index];
        position.apply(draw.bounds, draw.clip, translation(position));
    }
    for (const auto &position : scrolling_links_) {
        auto &link = links_[position.index];
        position.apply(link.bounds, link.clip, translation(position));
    }
    return true;
}

auto Layout::inside_clips(Index clip, Point point) const -> bool {
    while (clip != no_node) {
        const auto &node = rounded_clips_[usize(clip)];
        if (!node.shape.contains(point))
            return false;
        clip = node.parent;
    }
    return true;
}

auto Layout::link_at(Point point) const -> Option<ref<str>> {
    for (auto i = links_.len(); i > modal_links_;) {
        const auto &link = links_[--i];
        if (link.pointer_events && link.bounds.contains(point) && (!link.clip || link.clip->contains(point)) &&
            inside_clips(link.rounded_clip, point))
            return Some(link.target.as_str());
    }
    return None();
}

void Layout::index_bounds(usize first) {
    for (auto i = first; i < boxes_.len(); ++i) {
        const auto &box = boxes_[i];
        if (usize(box.id) >= bounds_.len())
            continue;
        auto &result = bounds_[usize(box.id)];
        if (!result) {
            result = Some(NodeBounds { box.bounds, i });
            continue;
        }
        auto &bounds = result->layout;
        const auto right = max(bounds.x + bounds.width, box.bounds.x + box.bounds.width);
        const auto bottom = max(bounds.y + bounds.height, box.bounds.y + box.bounds.height);
        bounds.x = min(bounds.x, box.bounds.x);
        bounds.y = min(bounds.y, box.bounds.y);
        bounds.width = right - bounds.x;
        bounds.height = bottom - bounds.y;
    }
}

auto Layout::bounds(NodeId id) const -> Option<Rect> {
    if (usize(id) >= bounds_.len() || !bounds_[usize(id)])
        return None();
    const auto &node = *bounds_[usize(id)];
    return Some(boxes_[node.first].transform.map_rect(node.layout));
}

auto Layout::fragments(NodeId id) const -> Vec<Rect> {
    Vec<Rect> rects;
    for (const auto &box : boxes_)
        if (box.id == id)
            rects.push(box.visual_bounds());
    return rects;
}

auto Layout::padding_origin(NodeId id) const -> Option<Point> {
    if (auto box = geometry(id))
        return Some(Point { box->padding_box.x, box->padding_box.y });
    return None();
}

auto Layout::Box::geometry() const -> BoxGeometry {
    const auto padding = inset(bounds, { border.y, trailing.x, trailing.y, border.x });
    return { transform.map_rect(padding), { bounds.x, bounds.y }, max(padding.height, scroll_height), scroll_top, content_size, content_offset, { bounds.width, bounds.height }, { padding.width, padding.height }, border, transform.scale, max(padding.width, scroll_width), scroll_left };
}

auto Layout::geometry(NodeId id) const -> Option<BoxGeometry> {
    if (usize(id) >= bounds_.len() || !bounds_[usize(id)])
        return None();
    const auto &node = *bounds_[usize(id)];
    const auto &box = boxes_[node.first];
    auto result = box.geometry();
    if (box.viewport_fixed) {
        result.layout_origin.x += root_scroll_.x;
        result.layout_origin.y += root_scroll_.y;
    } else if (box.sticky != no_node) {
        const auto shift = sticky_positions_[usize(box.sticky)].translation;
        result.layout_origin.x += shift.x;
        result.layout_origin.y += shift.y;
    }
    result.border_size = { node.layout.width, node.layout.height };
    return Some(result);
}

auto Layout::collect_hits(Point point, Vec<NodeId> *all) const -> Option<NodeId> {
    auto end = boxes_.len();
    while (end > modal_boxes_) {
        auto first = end - usize(1);
        const auto group = boxes_[first].hit_group;
        if (group != no_node)
            while (first > modal_boxes_ && boxes_[first - usize(1)].hit_group == group)
                --first;
        // A block iframe's content can cover later backgrounds while its padding stays behind them.
        for (int pass = group == no_node ? 0 : 1; pass >= 0; --pass) {
            for (auto i = end; i > first;) {
                const auto &box = boxes_[--i];
                if (!box.pointer_events || !RoundedClip { box.visual_bounds(), box.radius }.contains(point) ||
                    (box.clip && !box.clip->contains(point)) || !inside_clips(box.rounded_clip, point))
                    continue;
                if (group != no_node) {
                    const bool foreground = box.hit_part == Box::HitPart::Foreground ||
                                            (box.hit_part == Box::HitPart::Frame && box.geometry().content_box().contains(point));
                    if (foreground != (pass == 1))
                        continue;
                }
                if (!all)
                    return Some(NodeId(box.id));
                all->push(NodeId(box.id));
            }
        }
        end = first;
    }
    if (modal_ != no_node && (!all || all->is_empty())) {
        if (!all)
            return Some(NodeId(modal_));
        all->push(NodeId(modal_));
    }
    return None();
}

auto Layout::hit_test(Point point) const -> Option<NodeId> {
    return collect_hits(point, nullptr);
}

auto Layout::hit_test_all(Point point) const -> Vec<NodeId> {
    Vec<NodeId> hits;
    collect_hits(point, &hits);
    return hits;
}

auto Layout::caret() const -> Option<Rect> {
    if (caret_draw_)
        return Some(Rect(draws_[*caret_draw_].bounds));
    return None();
}

auto Layout::PasswordMap::display_index(Index source, bool after) const -> Index {
    usize low {}, high = offsets.len() - usize(1);
    while (low < high) {
        const auto mid = (low + high) / usize(2);
        if (offsets[mid] < usize(source))
            low = mid + usize(1);
        else
            high = mid;
    }
    if (!after && offsets[low] > usize(source))
        --low;
    return Index(low.to_primitive()) * mark_bytes;
}

auto Layout::PasswordMap::source_index(Index display) const -> Option<Index> {
    const auto at = usize(display / mark_bytes);
    if (display % mark_bytes || at >= offsets.len())
        return None();
    return Some(Index(offsets[at].to_primitive()));
}

auto Layout::text_offset(NodeId id, Point point) const -> Option<Index> {
    if (auto range = text_range(id, point, false))
        return Some(Index(range->begin));
    return None();
}

auto Layout::text_range(NodeId id, Point point, bool word) const -> Option<TextRange> {
    if (id == no_node)
        return None();
    for (const auto &draw : draws_) {
        if (draw.editor != id || !draw.paragraph || draw.scale == 0)
            continue;
        const auto &line = **draw.paragraph;
        if (!line.hit)
            return Some(TextRange {});
        auto offset = line.hit(line, draw.transform().unmap(point));
        if (!offset)
            return None();
        for (const auto &map : passwords_) {
            if (map.editor != id)
                continue;
            auto source = map.source_index(*offset);
            if (!source)
                return None();
            return Some(TextRange { *source, *source });
        }
        if (word && line.word)
            if (auto range = line.word(line, *offset))
                return range;
        return Some(TextRange { *offset, *offset });
    }
    return None();
}

static auto border_segment(Rect bounds, unsigned side, Scalar start, Scalar end) -> SolidBorder::Segment {
    const auto [x, y, w, h] = bounds;
    const Point tl { x, y }, tr { x + w, y }, br { x + w, y + h }, bl { x, y + h };
    switch (side) {
    case 1:
        return { tl, tr, { br.x - end, br.y }, { bl.x + start, bl.y } };
    case 2:
        return { tr, br, { bl.x, bl.y - end }, { tl.x, tl.y + start } };
    case 4:
        return { br, bl, { tl.x + end, tl.y }, { tr.x - start, tr.y } };
    default:
        return { bl, tl, { tr.x, tr.y + end }, { br.x, br.y - start } };
    }
}

void Layout::paint(ref<dyn<PaintSink>> sink, Option<Rect> viewport, Option<ref<FramePaint>> frames,
                   Option<ref<BorderPaint>> borders, Option<ClipPaint> clips, Option<ref<MaskPaint>> masks,
                   Option<ref<SnapBackground>> snap_background, Option<ref<ShadowPaint>> shadows,
                   Option<ref<BackdropPaint>> backdrops) const {
    Index active = no_node;
    Vec<Index> pending;
    auto set_clip = [&](Index next) {
        if (!clips)
            return;
        // Children are registered before their ancestors. Keep the common stack across draws.
        while (active != next) {
            if (active < next) {
                (*clips->pop)();
                active = rounded_clips_[usize(active)].parent;
            } else {
                pending.push(Index(next));
                next = rounded_clips_[usize(next)].parent;
            }
        }
        while (auto index = pending.pop()) {
            active = *index;
            (*clips->push)(rounded_clips_[usize(active)].shape);
        }
    };
    struct MaskGroup {
        const Draw *image;
        usize end;
    };
    Vec<MaskGroup> groups;
    for (usize i {}; i < draws_.len() || !groups.is_empty();) {
        // Paint a mask after its group contents, including nested stacking contexts.
        const auto end = groups.is_empty() ? draws_.len() : groups[groups.len() - usize(1)].end;
        const bool closing = i == end;
        const auto &draw = closing ? *groups.pop().unwrap().image : draws_[i++];
        const auto visible = [&](Rect area) {
            return draw.opacity > 0 && (!viewport || intersects(area, *viewport)) && (!draw.clip || intersects(area, *draw.clip));
        };
        const auto scale = draw.transform().magnitude();
        if (!scale)
            continue;
        if (draw.kind == Kind::Mask && !closing) {
            const auto count = min(draw.masked_draws, end - i);
            if (!masks || !visible(draw.bounds) || draw.tile.width <= 0 || draw.tile.height <= 0 || count == usize()) {
                i += count;
                continue;
            }
            set_clip(draw.rounded_clip);
            (**masks)(MaskOp::BeginLayer);
            groups.push({ &draw, i + count });
            continue;
        }
        const auto ink = draw.paragraph && (*draw.paragraph)->ink ? draw.transform().map_rect(*(*draw.paragraph)->ink) : draw.bounds;
        if (draw.kind != Kind::Shadow && !visible(ink))
            continue;
        set_clip(draw.rounded_clip);
        if (closing)
            (**masks)(MaskOp::BeginMask);
        const bool round_image = clips && draw.radius > 0 && (draw.kind == Kind::Image || draw.kind == Kind::Frame);
        if (round_image)
            (*clips->push)(RoundedClip { draw.bounds, draw.radius * scale });
        auto fill = [&](Rect bounds, Scalar radius = 0) {
            if (draw.clip)
                bounds = clipped(bounds, *draw.clip);
            auto color = draw.color;
            color.alpha = static_cast<unsigned char>(color.alpha * draw.opacity + 0.5);
            if (bounds.width > 0 && bounds.height > 0)
                sink->fill(bounds, color, radius);
        };
        switch (draw.kind) {
        case Kind::Backdrop:
            if (backdrops)
                (**backdrops)({ { draw.bounds, draw.radius * scale }, draw.clip, draw.backdrop_sigma * scale, draw.opacity });
            break;
        case Kind::Shadow: {
            if (!shadows || !draw.color.alpha)
                break;
            const auto &shadow = **draw.shadow;
            const auto spread = (shadow.inset ? -shadow.spread : shadow.spread) * scale;
            const auto sigma = shadow.blur * scale / 2;
            auto box = draw.bounds;
            Rect caster { box.x + shadow.offset.x * draw.scale - spread, box.y + shadow.offset.y * draw.scale - spread, max(0., box.width + spread * 2), max(0., box.height + spread * 2) };
            if (!shadow.inset && (!caster.width || !caster.height))
                break;
            if (sigma == 0 && !draw.radius && snap_background && draw.rounded_clip == no_node) {
                box = (**snap_background)(box);
                caster = (**snap_background)(caster);
            }
            const auto edge = 3 * sigma;
            const auto ink = shadow.inset ? box : Rect { caster.x - edge, caster.y - edge, caster.width + 2 * edge, caster.height + 2 * edge };
            if (!visible(ink))
                break;
            const auto radius = draw.radius * scale;
            auto extended = radius + spread;
            if (spread > radius) {
                const auto fraction = 1 - radius / spread;
                extended -= spread * fraction * fraction * fraction;
            }
            extended = max(0., min(extended, min(caster.width, caster.height) / 2));
            auto color = draw.color;
            color.alpha = static_cast<unsigned char>(color.alpha * draw.opacity + .5);
            (**shadows)({ { box, radius }, { caster, extended }, ink, draw.clip, color, sigma, shadow.inset });
            break;
        }
        case Kind::Background:
            if (snap_background && !draw.radius && draw.rounded_clip == no_node) {
                fill((**snap_background)(draw.bounds));
                break;
            }
            [[fallthrough]];
        case Kind::Fill:
            if (draw.bounds.width > 0 && draw.bounds.height > 0)
                fill(draw.bounds, draw.radius * scale);
            break;
        case Kind::Segment:
        case Kind::Border: {
            const auto w = draw.border_width * scale;
            const auto bits = draw.border_sides;
            const auto sides = draw.scale < 0 ? ((bits << 2) | (bits >> 2)) & 15u : bits;
            if (borders) {
                auto color = draw.color;
                color.alpha = static_cast<unsigned char>(color.alpha * draw.opacity + 0.5);
                SolidBorder border { draw.bounds, draw.clip, color, w, draw.radius * scale, sides };
                if (draw.kind == Kind::Segment)
                    border.segment = Some(border_segment(draw.bounds, sides, draw.join_start * scale, draw.join_end * scale));
                (**borders)(border);
            } else if (draw.kind == Kind::Segment) {
                fill(draw.bounds);
            } else {
                const BoxEdges edges { w, w, w, w };
                for (unsigned i {}; i < 4; ++i)
                    if (sides & (1u << i))
                        fill(edges.edge(draw.bounds, i));
            }
            break;
        }
        case Kind::Dotted:
        case Kind::Dashed: {
            const auto [x, y, width, height] = draw.bounds;
            if (width <= 0 || height <= 0)
                break;
            const auto extent = max(width, height);
            const bool dotted = draw.kind == Kind::Dotted;
            const auto dash = max((dotted ? 1 : 3) * min(width, height), extent / 4096);
            for (Scalar offset {}; offset < extent; offset += dash * 2) {
                const auto length = min(dash, extent - offset);
                const auto rect = width > height ? Rect { x + offset, y, length, height } : Rect { x, y + offset, width, length };
                if (!viewport || intersects(rect, *viewport))
                    fill(rect, dotted ? min(width, height) / 2 : 0);
            }
            break;
        }
        case Kind::Text: {
            const auto &paragraph = **draw.paragraph;
            if (draw.clip || draw.scale != 1) {
                auto clip = paragraph.clip;
                if (draw.clip) {
                    const auto local = draw.transform().unmap_rect(*draw.clip);
                    clip = Some(clip ? clipped(*clip, local) : Rect(local));
                }
                ParagraphLayout visible { .size = paragraph.size, .data = paragraph.data.clone(), .clip = clip, .paint_scale = draw.scale };
                sink->text(visible, draw.transform().offset);
            } else
                sink->text(paragraph, { draw.bounds.x, draw.bounds.y });
            break;
        }
        case Kind::Frame: {
            auto clip = draw.clip ? clipped(draw.bounds, *draw.clip) : draw.bounds;
            if (viewport)
                clip = clipped(clip, *viewport);
            if (frames && clip.width > 0 && clip.height > 0)
                (**frames)(*draw.local, draw.bounds, clip, draw.opacity);
            break;
        }
        case Kind::Mask:
        case Kind::Image: {
            const auto box = draw.bounds;
            const auto tile = BoxTransform::from_bounds({ 0, 0, box.width, box.height }, draw.scale).map_rect(draw.tile);
            if (!(tile.width > 0 && tile.height > 0))
                break;
            const bool repeat_x = draw.repeat == BackgroundRepeat::Repeat || draw.repeat == BackgroundRepeat::RepeatX;
            const bool repeat_y = draw.repeat == BackgroundRepeat::Repeat || draw.repeat == BackgroundRepeat::RepeatY;
            const auto first = [](Scalar origin, Scalar step, Scalar start) {
                return origin + __builtin_floor((start - origin) / step) * step;
            };
            const auto left = viewport ? max(0.0, viewport->x - box.x) : 0.0;
            const auto top = viewport ? max(0.0, viewport->y - box.y) : 0.0;
            const auto right = viewport ? min(box.width, viewport->x + viewport->width - box.x) : box.width;
            const auto bottom = viewport ? min(box.height, viewport->y + viewport->height - box.y) : box.height;
            const auto start_x = repeat_x ? first(tile.x, tile.width, left) : tile.x;
            const auto start_y = repeat_y ? first(tile.y, tile.height, top) : tile.y;
            if (!(start_x < right && start_y < bottom))
                break;
            unsigned remaining = 16384;
            for (auto y = start_y; y < bottom && remaining; y += tile.height) {
                for (auto x = start_x; x < right && remaining; x += tile.width) {
                    --remaining;
                    const auto x0 = max(0.0, x), y0 = max(0.0, y);
                    const auto x1 = min(box.width, x + tile.width), y1 = min(box.height, y + tile.height);
                    if (x0 < x1 && y0 < y1 && x1 > left && y1 > top) {
                        // Keep crop coordinates local. Subtracting a large page offset after
                        // adding a fractional tile offset can produce a negative source origin.
                        Rect visible { x0, y0, x1 - x0, y1 - y0 };
                        if (draw.clip) {
                            auto clip = *draw.clip;
                            clip.x -= box.x;
                            clip.y -= box.y;
                            visible = clipped(visible, clip);
                        }
                        const Rect crop { (visible.x - x) / tile.width, (visible.y - y) / tile.height, visible.width / tile.width, visible.height / tile.height };
                        visible.x += box.x;
                        visible.y += box.y;
                        if (visible.width > 0 && visible.height > 0) {
                            ImagePaint paint { crop, draw.rendering, draw.opacity, draw.local };
                            paint.mask = closing;
                            if (draw.scale < 0) {
                                paint.reversed = true;
                                paint.crop.x = 1 - crop.x - crop.width;
                                paint.crop.y = 1 - crop.y - crop.height;
                            }
                            if (draw.gradient) {
                                const auto &gradient = **draw.gradient;
                                const auto [dx, dy] = gradient.direction;
                                const auto extent = (f64(dx).abs().to_primitive() * tile.width +
                                                     f64(dy).abs().to_primitive() * tile.height) /
                                                    2;
                                auto cx = box.x + x + tile.width / 2, cy = box.y + y + tile.height / 2;
                                if (paint.reversed) {
                                    cx = 2 * visible.x + visible.width - cx;
                                    cy = 2 * visible.y + visible.height - cy;
                                }
                                const auto end = extent * (2 * gradient.extent - 1);
                                paint.gradient = Some(LinearGradientPaint { { cx - dx * extent, cy - dy * extent },
                                                                            { cx + dx * end, cy + dy * end },
                                                                            gradient.stops.as_slice(),
                                                                            draw.color });
                            }
                            sink->image(draw.source.as_str(), visible, paint);
                        }
                    }
                    if (!repeat_x)
                        break;
                }
                if (!repeat_y)
                    break;
            }
            break;
        }
        }
        if (round_image)
            (*clips->pop)();
        if (closing)
            (**masks)(MaskOp::EndLayer);
    }
    set_clip(no_node);
}
} // namespace veccss
