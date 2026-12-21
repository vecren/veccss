module veccss;
import rstd;
import :layout;
import :layout.geometry;
import :layout.document;
import liunicode;

using namespace rstd::prelude;
using namespace rstd::literals;
using rstd::cmp::max;
using rstd::cmp::min;

namespace veccss {
using namespace layout_detail;

namespace {
constexpr auto password_mark = "\u2022"_str;
constexpr auto mark_bytes = Index(password_mark->len().to_primitive());

constexpr Scalar scrollbar_width = 15;
constexpr BoxEdges select_insets { 1, scrollbar_width + 1, 1, 4 };

constexpr Color accent_ { 33, 103, 196, 255 };
constexpr Color disabled_ { 128, 128, 128, 255 };
} // namespace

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

void DocumentLayout::fill(Rect bounds, Color color, Scalar radius) {
    result_.draws_.push({ .kind = Layout::Kind::Fill, .bounds = bounds, .color = color, .radius = radius });
}

auto DocumentLayout::control_metrics(NodeId id, bool measure_width, bool prepare) -> Result<ControlMetrics, Error> {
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

auto DocumentLayout::shape_control_line(TextRequest request, NodeId editor) -> Result<ControlLine, Error> {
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

void DocumentLayout::draw_control_line(ControlLine text, Point origin, Scalar width, Scalar extent, Scalar line_height) {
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

auto DocumentLayout::prepare_control_text(NodeId id, Option<Scalar> width) -> Result<ControlLine, Error> {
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

auto DocumentLayout::control(NodeId id, Point origin, Scalar width, Scalar extent, ControlMetrics &metrics) -> Result<Scalar, Error> {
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

auto DocumentLayout::controls(Scalar width) -> Result<empty, Error> {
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
} // namespace veccss
