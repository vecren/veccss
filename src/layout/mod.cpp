module veccss;
import :layout;

using namespace rstd::prelude;
using namespace rstd::literals;
using rstd::cmp::max;
using rstd::cmp::min;

namespace veccss {
namespace {
constexpr Scalar max_extent = 16777216;
constexpr Index max_depth = 256, max_table_columns = 256;

auto valid_extent(Scalar value) -> bool { return __builtin_isfinite(value) && value >= 0 && value <= max_extent; }

auto used(Length length, Scalar basis, Scalar font, Scalar automatic = 0) -> Scalar {
    switch (length.unit) {
    case LengthUnit::Px:
        return length.value;
    case LengthUnit::Em:
        return length.value * font;
    case LengthUnit::Percent:
        return basis * length.value / 100;
    case LengthUnit::Auto:
        return automatic;
    }
    return automatic;
}

struct BoxEdges {
    Scalar top {}, right {}, bottom {}, left {};
    auto horizontal() const -> Scalar { return left + right; }
    auto vertical() const -> Scalar { return top + bottom; }
};

auto resolve_edges(Edges edges, Scalar width, Scalar font) -> BoxEdges {
    return { used(edges.top, width, font), used(edges.right, width, font), used(edges.bottom, width, font), used(edges.left, width, font) };
}

auto text_style(const ComputedStyle &style) -> TextStyle {
    return { style.font_family.as_str(), style.color, style.font_size, style.font_weight, style.italic, style.underline, style.strike, style.vertical_align };
}

auto byte_index(const String &text) -> Index { return static_cast<Index>(text.len().to_primitive()); }

auto white(u8 byte) -> bool {
    return byte == u8(' ') || byte == u8('\t') || byte == u8('\n') || byte == u8('\r') || byte == u8('\f');
}

struct Link {
    NodeId id { no_node };
    ref<str> target { ""_str };
};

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
    String text;
    Vec<TextSpan> spans;
    Vec<InlineImage> images;
    Vec<LinkRange> links;
    bool pending_space {}, line_start { true };
    TextStyle pending_style;
    Link pending_link;

    void add(ref<str> source, TextStyle style, Link link) {
        if (source->is_empty())
            return;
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

    void space() {
        if (pending_space && !line_start)
            add(" "_str, pending_style, pending_link);
        pending_space = false;
    }

    void append(ref<str> source, const ComputedStyle &style, Link link) {
        const auto format = text_style(style);
        if (style.white_space == WhiteSpace::Pre || style.white_space == WhiteSpace::PreWrap) {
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

    void image(NodeId id, const Node &node, const ComputedStyle &style, Scalar width, Link link) {
        space();
        const auto begin = byte_index(text);
        add("\uFFFC"_str, text_style(style), link);
        const auto height = max(0.0, used(style.height, width, style.font_size, style.font_size));
        const auto advance = max(0.0, used(style.width, width, style.font_size, height));
        images.push({ { begin, byte_index(text) }, node.resource.as_str(), { advance, height }, style.vertical_align, id });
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
} // namespace

class DocumentLayout {
    const Document &document_;
    slice<ComputedStyle> styles_;
    ref<dyn<TextBackend>> text_;
    Layout result_;
    rstd::collections::HashMap<usize, usize> link_indices_;

    auto style(NodeId id) const -> const ComputedStyle & { return styles_[usize(id)]; }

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
        result_.links_.push({ String::make(target), bounds, link.id });
        return true;
    }

    void append_link_label(LinkLabel &label, NodeId id, NodeId owner, Index depth) const {
        const auto display = style(id).display;
        const auto &node = document_.node(id);
        if (depth > max_depth || display == Display::None || (id != owner && !node.link.is_empty()))
            return;
        if (node.kind == NodeKind::Text) {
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
        if (display != Display::Inline)
            label.pending_space = true;
        for (auto child : node.children)
            append_link_label(label, child, owner, depth + 1);
        if (display != Display::Inline)
            label.pending_space = true;
    }

    auto paragraph(Paragraph &source, const ComputedStyle &style, Point origin, Scalar width)
        -> Result<Scalar, Error> {
        if (source.text.is_empty())
            return Ok(Scalar {});
        auto result = text_->layout({ source.text.as_str(), text_style(style), width, style.line_height, used(style.text_indent, width, style.font_size), style.text_align, style.white_space, style.direction, source.spans.as_slice(), source.images.as_slice(), source.links.as_slice() });
        if (result.is_err())
            return Err(result.unwrap_err());
        auto paragraph = rstd::move(result).unwrap();
        const auto size = paragraph.size;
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
        result_.draws_.push({ .kind = Layout::Kind::Text,
                              .bounds = { origin.x, origin.y, max(size.width, width), size.height },
                              .paragraph = Some(rstd::move(paragraph)) });
        // Use the placements from the same layout retained by the text operation.
        const auto index = result_.draws_.len() - usize(1);
        const auto count = result_.draws_[index].paragraph->images.len();
        for (usize i {}; i < count; ++i) {
            const auto image = result_.draws_[index].paragraph->images[i];
            if (usize(image.index) >= source.images.len() || !valid_extent(image.bounds.width) ||
                !valid_extent(image.bounds.height) || !__builtin_isfinite(image.bounds.x) || !__builtin_isfinite(image.bounds.y))
                return Err(Error::Backend);
            auto bounds = image.bounds;
            bounds.x += origin.x;
            bounds.y += origin.y;
            const auto &placed = source.images[usize(image.index)];
            result_.boxes_.push({ placed.id, bounds });
            result_.draws_.push({ .kind = Layout::Kind::Image, .bounds = bounds, .source = String::make(placed.source) });
        }
        return Ok(Scalar(size.height));
    }

    auto inline_content(Paragraph &paragraph, NodeId id, Scalar width, Link inherited_link, Index depth)
        -> Result<empty, Error> {
        if (depth > max_depth)
            return Err(Error::Limit);
        const auto &node = document_.node(id);
        const auto &format = style(id);
        if (format.display == Display::None)
            return Ok(empty {});
        const auto link = node.link.is_empty() ? inherited_link : Link { id, node.link.as_str() };
        if (node.kind == NodeKind::Text)
            paragraph.append(node.text.as_str(), format, link);
        else if (node.role == ContentRole::LineBreak)
            paragraph.line_break(format, link);
        else if (node.role == ContentRole::Image && !node.resource.is_empty())
            paragraph.image(id, node, format, width, link);
        else if (node.role == ContentRole::Image && node.children.is_empty())
            paragraph.append(node.attribute("alt"_str).unwrap_or(""_str), format, link);
        else
            for (auto child : node.children) {
                auto visited = inline_content(paragraph, child, width, link, depth + 1);
                if (visited.is_err())
                    return Err(visited.unwrap_err());
            }
        return Ok(empty {});
    }

    auto block(NodeId id, Point origin, Scalar width, Link link, Index depth, int list_number = 1,
               bool force_width = false) -> Result<Scalar, Error>;

    auto table(NodeId id, Point origin, Scalar width, Link link, Index depth) -> Result<Scalar, Error>;

    auto flow(NodeId id, Point origin, Scalar width, Link link, Index depth) -> Result<Scalar, Error> {
        const auto &parent = document_.node(id);
        const auto &format = style(id);
        Paragraph text;
        auto y = origin.y;
        auto list_number = parent.list_start;
        Scalar previous_margin {};
        auto flush = [&]() -> Result<empty, Error> {
            if (text.text.is_empty())
                return Ok(empty {});
            auto laid_out = paragraph(text, format, { origin.x, y }, width);
            if (laid_out.is_err())
                return Err(laid_out.unwrap_err());
            y += laid_out.unwrap();
            text = Paragraph {};
            previous_margin = 0;
            return Ok(empty {});
        };
        for (auto child : parent.children) {
            const auto &child_style = style(child);
            if (child_style.display == Display::None)
                continue;
            if (child_style.display == Display::Inline || document_.node(child).kind == NodeKind::Text) {
                auto appended = inline_content(text, child, width, link, depth + 1);
                if (appended.is_err())
                    return Err(appended.unwrap_err());
                continue;
            }
            auto flushed = flush();
            if (flushed.is_err())
                return Err(flushed.unwrap_err());
            const auto margin = resolve_edges(child_style.margin, width, child_style.font_size);
            const auto positive = max(0.0, max(previous_margin, margin.top));
            const auto negative = min(0.0, min(previous_margin, margin.top));
            y += positive + negative - previous_margin - margin.top;
            const auto list_item = child_style.display == Display::ListItem;
            if (list_item && document_.node(child).list_value)
                list_number = *document_.node(child).list_value;
            auto laid_out = block(child, { origin.x, y }, width, link, depth + 1, list_number);
            if (laid_out.is_err())
                return Err(laid_out.unwrap_err());
            y += laid_out.unwrap();
            previous_margin = margin.bottom;
            if (list_item && list_number < 2147483647)
                ++list_number;
        }
        auto flushed = flush();
        if (flushed.is_err())
            return Err(flushed.unwrap_err());
        return Ok(Scalar(max(0.0, y - origin.y)));
    }

  public:
    DocumentLayout(const Document &document, slice<ComputedStyle> styles, ref<dyn<TextBackend>> text)
        : document_(document), styles_(styles), text_(text) {}

    auto run(Scalar width) -> Result<Layout, Error> {
        if (!valid_extent(width) || styles_.len() != document_.nodes().len())
            return Err(Error::InvalidInput);
        auto height = flow(document_.root(), {}, width, {}, 0);
        if (height.is_err())
            return Err(height.unwrap_err());
        if (!valid_extent(height.unwrap()))
            return Err(Error::Limit);
        result_.link_occurrences_.retain([](const LinkOccurrence &link) {
            return !link.boxes.is_empty();
        });
        for (auto &link : result_.link_occurrences_) {
            LinkLabel label;
            append_link_label(label, link.id, link.id, 0);
            link.label = label.text.is_empty() ? String::make(document_.node(link.id).link.as_str()) : rstd::move(label.text);
        }
        result_.size_ = { width, height.unwrap() };
        return Ok(rstd::move(result_));
    }
};

auto DocumentLayout::block(NodeId id, Point origin, Scalar width, Link inherited_link, Index depth,
                           int list_number, bool force_width) -> Result<Scalar, Error> {
    if (depth > max_depth)
        return Err(Error::Limit);
    const auto &node = document_.node(id);
    const auto &format = style(id);
    const auto link = node.link.is_empty() ? inherited_link : Link { id, node.link.as_str() };
    auto margin = resolve_edges(format.margin, width, format.font_size);
    const auto border = resolve_edges(format.border_width, width, format.font_size);
    const auto padding = resolve_edges(format.padding, width, format.font_size);
    const auto available = max(0.0, width - margin.horizontal() - border.horizontal() - padding.horizontal());
    auto content_width = force_width ? available : used(format.width, width, format.font_size, available);
    if (!force_width && format.max_width)
        content_width = min(content_width, used(*format.max_width, width, format.font_size));
    if (!valid_extent(content_width))
        return Err(Error::Limit);
    const bool auto_left = format.margin.left.unit == LengthUnit::Auto;
    const bool auto_right = format.margin.right.unit == LengthUnit::Auto;
    if (auto_left)
        margin.left = max(0.0, available - content_width) / (auto_right ? 2 : 1);
    const auto x = origin.x + margin.left;
    const auto y = origin.y + margin.top;
    const auto box_width = content_width + border.horizontal() + padding.horizontal();
    const Point content { x + border.left + padding.left, y + border.top + padding.top };
    const auto box = result_.boxes_.len();
    result_.boxes_.push({ id, {} });
    const auto first_draw = result_.draws_.len();
    const bool has_background = format.background.alpha != 0;
    const bool has_border = format.border_color.alpha && (border.vertical() > 0 || border.horizontal() > 0);
    if (has_background)
        result_.draws_.push({ Layout::Kind::Fill, {}, format.background });
    if (has_border)
        for (unsigned i {}; i != 4; ++i)
            result_.draws_.push({ Layout::Kind::Fill, {}, format.border_color });

    if (format.display == Display::ListItem && format.list_style != ListStyle::None) {
        Paragraph marker;
        auto label = marker_text(format.list_style, list_number);
        marker.add(label.as_str(), text_style(format), {});
        const auto marker_width = format.font_size * 2;
        auto painted = paragraph(marker, format, { content.x - marker_width, content.y }, marker_width);
        if (painted.is_err())
            return Err(painted.unwrap_err());
    }
    const bool image = node.role == ContentRole::Image && !node.resource.is_empty();
    auto layout_content = [&]() -> Result<Scalar, Error> {
        if (image)
            return Ok(Scalar(format.font_size));
        if (format.display == Display::Table)
            return table(id, content, content_width, link, depth);
        if (node.role != ContentRole::Normal) {
            Paragraph inline_only;
            auto appended = inline_content(inline_only, id, content_width, link, depth);
            if (appended.is_err())
                return Err(appended.unwrap_err());
            return paragraph(inline_only, format, content, content_width);
        }
        return flow(id, content, content_width, link, depth);
    };
    auto laid_out = layout_content();
    if (laid_out.is_err())
        return Err(laid_out.unwrap_err());
    // Percentage heights in ordinary flow need a definite containing block height.
    auto content_height = format.height.unit == LengthUnit::Percent
                              ? laid_out.unwrap()
                              : used(format.height, 0, format.font_size, laid_out.unwrap());
    if (node.role == ContentRole::Image && format.height.unit == LengthUnit::Auto && format.aspect_ratio)
        content_height = content_width / *format.aspect_ratio;
    if (!valid_extent(content_height))
        return Err(Error::Limit);
    const auto height = content_height + padding.vertical() + border.vertical();
    result_.boxes_[box].bounds = { x, y, box_width, height };
    if (image) {
        const Rect bounds { content.x, content.y, content_width, content_height };
        result_.draws_.push({ .kind = Layout::Kind::Image, .bounds = bounds, .source = node.resource.clone() });
        if (link.id != no_node && !place_link(link_index(link.id), link.target, bounds))
            return Err(Error::Limit);
    }
    auto index = first_draw;
    if (has_background)
        result_.draws_[index++].bounds = { x + border.left, y + border.top, box_width - border.horizontal(), height - border.vertical() };
    if (has_border) {
        result_.draws_[index++].bounds = { x, y, box_width, border.top };
        result_.draws_[index++].bounds = { x, y + height - border.bottom, box_width, border.bottom };
        result_.draws_[index++].bounds = { x, y + border.top, border.left, height - border.vertical() };
        result_.draws_[index].bounds = { x + box_width - border.right, y + border.top, border.right, height - border.vertical() };
    }
    return Ok(Scalar(height + margin.vertical()));
}

auto DocumentLayout::table(NodeId id, Point origin, Scalar width, Link link, Index depth)
    -> Result<Scalar, Error> {
    Vec<NodeId> rows, captions;
    for (auto child : document_.node(id).children) {
        switch (style(child).display) {
        case Display::TableCaption:
            captions.push(NodeId(child));
            break;
        case Display::TableRow:
            rows.push(NodeId(child));
            break;
        case Display::TableRowGroup:
            for (auto row : document_.node(child).children)
                if (style(row).display == Display::TableRow)
                    rows.push(NodeId(row));
            break;
        default:
            break;
        }
    }
    if (rows.is_empty())
        return flow(id, origin, width, link, depth);
    Scalar caption_height {};
    for (auto child : captions) {
        auto caption = block(child, { origin.x, origin.y + caption_height }, width, link, depth + 1);
        if (caption.is_err())
            return Err(caption.unwrap_err());
        caption_height += caption.unwrap();
    }

    struct Cell {
        NodeId id;
        Index column, columns;
        usize row, end_row;
        usize draw_begin {}, draw_end {}, link_begin {}, link_end {}, box_begin {}, box_end {};
        Scalar height {};
    };
    Vec<Cell> cells;
    Vec<usize> occupied;
    for (usize row {}; row < rows.len(); ++row) {
        Index column {};
        for (auto child : document_.node(rows[row]).children) {
            if (style(child).display != Display::TableCell)
                continue;
            const auto &node = document_.node(child);
            const auto columns = max(1u, node.column_span);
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
            const auto remaining_rows = rows.len() - row;
            const auto end_row = row + min(remaining_rows, usize(max(1u, node.row_span)));
            if (usize(column + columns) > occupied.len())
                occupied.resize(usize(column + columns), usize {});
            for (Index i {}; i != columns; ++i)
                occupied[usize(column + i)] = end_row;
            cells.push({ child, column, columns, row, end_row });
            column += columns;
        }
    }
    if (occupied.is_empty())
        return Ok(Scalar(caption_height));

    Vec<Scalar> columns;
    columns.resize(occupied.len(), Scalar {});
    for (const auto &cell : cells) {
        const auto &format = style(cell.id);
        if (format.width.unit == LengthUnit::Auto)
            continue;
        const auto hint = max(0.0, used(format.width, width, format.font_size)) +
                          resolve_edges(format.padding, width, format.font_size).horizontal() +
                          resolve_edges(format.border_width, width, format.font_size).horizontal();
        for (Index i {}; i < cell.columns; ++i) {
            auto &column = columns[usize(cell.column + i)];
            column = max(column, hint / cell.columns);
        }
    }
    Scalar assigned {};
    usize automatic {};
    for (auto column : columns) {
        assigned += column;
        if (column == 0)
            ++automatic;
    }
    Vec<Scalar> edges;
    edges.push(Scalar {});
    const auto equal_share = width / Scalar(columns.len().to_primitive());
    const auto leftover = (width - assigned) / Scalar((automatic != usize() ? automatic : columns.len()).to_primitive());
    for (auto column : columns) {
        const auto size = assigned > width || !__builtin_isfinite(assigned)
                              ? equal_share
                              : column + ((automatic == usize() || column == 0) ? leftover : 0);
        edges.push(edges[edges.len() - usize(1)] + size);
    }
    Vec<Scalar> heights;
    heights.resize(rows.len(), Scalar {});
    for (auto &cell : cells) {
        cell.draw_begin = result_.draws_.len();
        cell.link_begin = result_.links_.len();
        cell.box_begin = result_.boxes_.len();
        const auto left = edges[usize(cell.column)], right = edges[usize(cell.column + cell.columns)];
        auto measured = block(cell.id, { origin.x + left, 0 }, right - left, link, depth + 1, 1, true);
        if (measured.is_err())
            return Err(measured.unwrap_err());
        cell.height = measured.unwrap();
        cell.draw_end = result_.draws_.len();
        cell.link_end = result_.links_.len();
        cell.box_end = result_.boxes_.len();
        if (cell.row + usize(1) == cell.end_row)
            heights[cell.row] = max(heights[cell.row], cell.height);
    }
    for (const auto &cell : cells) {
        Scalar actual {};
        for (auto i = cell.row; i < cell.end_row; ++i)
            actual += heights[i];
        if (cell.height > actual)
            heights[cell.end_row - usize(1)] += cell.height - actual;
    }
    Vec<Scalar> tops;
    auto bottom = origin.y + caption_height;
    for (auto height : heights) {
        tops.push(Scalar(bottom));
        bottom += height;
    }
    for (const auto &cell : cells) {
        const auto offset = tops[cell.row];
        const auto end = cell.end_row < tops.len() ? tops[cell.end_row] : bottom;
        const auto growth = max(0.0, end - offset - cell.height);
        const auto &format = style(cell.id);
        auto decoration = cell.draw_begin;
        if (format.background.alpha)
            result_.draws_[decoration++].bounds.height += growth;
        if (decoration + usize(4) <= cell.draw_end) {
            const auto border = resolve_edges(format.border_width, width, format.font_size);
            if (format.border_color.alpha && (border.vertical() > 0 || border.horizontal() > 0)) {
                result_.draws_[decoration + usize(1)].bounds.y += growth;
                result_.draws_[decoration + usize(2)].bounds.height += growth;
                result_.draws_[decoration + usize(3)].bounds.height += growth;
            }
        }
        for (auto i = cell.draw_begin; i < cell.draw_end; ++i)
            result_.draws_[i].bounds.y += offset;
        for (auto i = cell.link_begin; i < cell.link_end; ++i)
            result_.links_[i].bounds.y += offset;
        result_.boxes_[cell.box_begin].bounds.height += growth;
        for (auto i = cell.box_begin; i < cell.box_end; ++i)
            result_.boxes_[i].bounds.y += offset;
    }
    return Ok(Scalar(bottom - origin.y));
}

auto layout(const Document &document, slice<ComputedStyle> styles, Scalar width, ref<dyn<TextBackend>> text)
    -> Result<Layout, Error> {
    return DocumentLayout(document, styles, text).run(width);
}

auto Layout::link_at(Point point) const -> Option<ref<str>> {
    for (auto i = links_.len(); i != usize();) {
        --i;
        if (links_[i].bounds.contains(point))
            return Some(links_[i].target.as_str());
    }
    return None();
}

auto Layout::bounds(NodeId id) const -> Option<Rect> {
    for (const auto &box : boxes_)
        if (box.id == id)
            return Some(Rect(box.bounds));
    return None();
}

auto Layout::hit_test(Point point) const -> Option<NodeId> {
    for (auto i = boxes_.len(); i != usize();) {
        const auto &box = boxes_[--i];
        if (box.bounds.contains(point))
            return Some(NodeId(box.id));
    }
    return None();
}

void Layout::paint(ref<dyn<PaintSink>> sink, Option<Rect> viewport) const {
    for (const auto &draw : draws_) {
        if (viewport && !intersects(draw.bounds, *viewport))
            continue;
        switch (draw.kind) {
        case Kind::Fill:
            if (draw.bounds.width > 0 && draw.bounds.height > 0)
                sink->fill(draw.bounds, draw.color);
            break;
        case Kind::Text:
            sink->text(*draw.paragraph, { draw.bounds.x, draw.bounds.y });
            break;
        case Kind::Image:
            sink->image(draw.source.as_str(), draw.bounds);
            break;
        }
    }
}
} // namespace veccss
