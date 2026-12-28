module veccss;
import rstd;
import :layout;
import :layout.geometry;
import :layout.document;

using namespace rstd::prelude;
using rstd::cmp::max;
using rstd::cmp::min;

namespace veccss {
using namespace layout_detail;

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

void DocumentLayout::prepare_editor(NodeId id, TextRequest &request, bool &placeholder) const {
    const bool focused = id == options_.focus;
    if (focused && options_.editing_text) {
        request.text = *options_.editing_text;
        placeholder = false;
    }
    if (placeholder || request.text->is_empty())
        return;
    request.editable = true;
    if (!focused)
        return;
    const auto length = static_cast<Index>(request.text->len().to_primitive());
    const auto start = min(length, options_.selection.begin);
    const auto end = min(length, options_.selection.end);
    request.cursor = end;
    request.selection = { min(start, end), max(start, end) };
}

void DocumentLayout::map_password(NodeId id, TextRequest &request, Vec<usize> offsets) {
    Layout::PasswordMap map { id, rstd::move(offsets) };
    request.cursor = map.display_index(request.cursor, true);
    request.selection = request.selection.begin == request.selection.end
                            ? TextRange { request.cursor, request.cursor }
                            : TextRange { map.display_index(request.selection.begin, false),
                                          map.display_index(request.selection.end, true) };
    result_.passwords_.push(rstd::move(map));
}

void DocumentLayout::draw_focused_control(ControlLine &&text, Rect area, Scalar line_height, bool multiline, Scalar top, Scalar scroll) {
    const auto &line = text.layout;
    const auto width = area.width, extent = area.height;
    Rect caret { 0, 0, 1, multiline ? min(line_height, line.size.height) : line.size.height };
    if (line.caret)
        caret = { line.caret->x, line.caret->y, 1, line.caret->height };
    if (multiline)
        top = min(0., extent - caret.y - caret.height);
    scroll = max(scroll, caret.x + caret.width - width);
    for (const auto &box : line.selection) {
        const auto left = max(0., box.x - scroll), right = min(width, box.x + box.width - scroll);
        const auto start = max(0., top + box.y), bottom = min(extent, top + box.y + box.height);
        if (right > left && bottom > start)
            fill({ area.x + left, area.y + start, right - left, bottom - start }, { 78, 145, 238, 128 });
    }
    const auto color = text.caret_color;
    emit_control_line(rstd::move(text), area, top, scroll);
    if (width > 0 && extent > 0) {
        const auto y = max(0., top + caret.y);
        const auto bottom = min(extent, top + caret.y + caret.height);
        result_.caret_draw_ = Some(result_.draws_.len());
        fill({ area.x + max(0., caret.x - scroll), area.y + y, min(1., width), max(0., bottom - y) }, color);
    }
}

auto DocumentLayout::select_popup(Scalar width) -> Result<empty, Error> {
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
        fill(bounds, highlight ? control_accent : Color { 255, 255, 255, 255 });
        auto font = text_style(format);
        font.color = document_.control_disabled(option) ? disabled_text_color
                     : highlight                        ? Color { 255, 255, 255, 255 }
                                                        : Color { 0, 0, 0, 255 };
        auto line = shape_control_line({ .text = document_.option_label(option), .style = font, .width = max(0., w - 12), .white_space = WhiteSpace::NoWrap, .direction = format.direction, .language = document_.language(option) });
        if (!line)
            return Err(line.unwrap_err());
        draw_control_line(line.unwrap(), { x + 6, y, max(0., w - 12), row }, row);
    }
    return Ok(empty {});
}

auto Layout::caret() const -> Option<Rect> {
    if (caret_draw_)
        return Some(Rect(draws_[*caret_draw_].bounds));
    return None();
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
        if (draw.editor != id || !draw.paragraph || !draw.transform().invertible())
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
} // namespace veccss
