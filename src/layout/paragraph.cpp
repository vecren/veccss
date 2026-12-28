module veccss;
import rstd;
import :layout;
import :ascii;
import :layout.geometry;
import :layout.document;

using namespace rstd::prelude;
using namespace rstd::literals;
using rstd::cmp::max;
using rstd::cmp::min;

namespace veccss::layout_detail {
namespace {
auto byte_index(const String &text) -> Index { return static_cast<Index>(text.len().to_primitive()); }

void text_runs(ref<str> source, auto visit) {
    const auto bytes = source->as_bytes();
    for (usize first {}; first < bytes.len();) {
        auto last = first + usize(1);
        const bool whitespace = ascii::space(bytes[first]);
        while (last < bytes.len() && ascii::space(bytes[last]) == whitespace)
            ++last;
        visit(source[Range<usize> { first, last }], whitespace);
        first = last;
    }
}
} // namespace

auto text_style(const ComputedStyle &style) -> TextStyle {
    const auto color = style.visibility == Visibility::Visible ? (style.text_fill_color ? *style.text_fill_color : style.color) : Color {};
    const auto shadows = style.visibility == Visibility::Visible ? style.text_shadows.as_slice() : slice<Shadow> {};
    return { style.font_family.as_str(), color, style.font_size, style.font_weight, style.italic, style.underline, style.strike, style.vertical_align, style.font_fallbacks.as_slice(), style.line_height, shadows, style.letter_spacing.used(style.font_size, style.font_size), style.font_features.as_slice(), style.font_variations.as_slice() };
}

void LinkLabel::append(ref<str> input) {
    text_runs(input, [&](ref<str> run, bool whitespace) {
        if (whitespace) {
            pending_space = true;
        } else {
            if (pending_space && !text.is_empty())
                text.push_ascii(' ');
            pending_space = false;
            text.push_str(run);
        }
    });
}

void Paragraph::add(ref<str> source, TextStyle style, Link link, bool atomic) {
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

void Paragraph::space(bool atomic) {
    if (pending_space && !line_start)
        add(" "_str, pending_style, pending_link, atomic);
    pending_space = false;
}

void Paragraph::append(ref<str> source, const ComputedStyle &style, Link link) {
    append(source, text_style(style), style.white_space, link);
}

void Paragraph::generated(const Option<Box<GeneratedText>> &content, Link link,
                          Scalar width, Option<Scalar> height, InlineContainers containers) {
    if (!content || !(*content)->participates || (*content)->is_flow_block())
        return;
    const auto &style = (*content)->style;
    if ((*content)->is_box()) {
        if (out_of_flow(style.position))
            position({ .id = no_node, .link = link, .generated = &style }, containers.for_child(style.position), containers.paint_parent);
        else
            object(no_node, ""_str, style, generated_size(style, width, height), link, { .relative = relative_offset(style, width, height), .generated = &style });
        return;
    }
    append((*content)->text.as_str(), text_style(style), style.white_space, link);
}

void Paragraph::append(ref<str> source, TextStyle format, WhiteSpace spaces, Link link) {
    if (spaces == WhiteSpace::Pre || spaces == WhiteSpace::PreWrap) {
        space();
        add(source, format, link);
        return;
    }
    text_runs(source, [&](ref<str> run, bool whitespace) {
        if (whitespace) {
            if (!pending_space) {
                pending_style = format;
                pending_link = link;
                pending_space = true;
            }
        } else {
            space();
            add(run, format, link);
        }
    });
}

void Paragraph::line_break(const ComputedStyle &style, Link link) {
    pending_space = false;
    add("\n"_str, text_style(style), link);
}

void Paragraph::position(PositionedChild child, Option<usize> container, Option<usize> paint_parent) {
    // A zero-length range captures the static position without advancing the line.
    const auto offset = byte_index(text);
    positioned.push({ rstd::move(child), inlines.len(), container, paint_parent });
    inlines.push({ { offset, offset }, no_node });
}

void Paragraph::spacing(Scalar advance, const ComputedStyle &style, Link link, InlineEdge edge) {
    if (advance <= 0)
        return;
    space();
    const auto begin = byte_index(text);
    add("\uFFFC"_str, text_style(style), link);
    spaces.push({ { begin, byte_index(text) }, advance, edge });
}

void Paragraph::object(NodeId id, const Node &node, const ComputedStyle &style, Size size, Link link,
                       ObjectPlacement placement, Option<Scalar> baseline) {
    object(id, node.resource.as_str(), style, size, link, rstd::move(placement), baseline);
}

void Paragraph::object(NodeId id, ref<str> source, const ComputedStyle &style, Size size, Link link,
                       ObjectPlacement placement, Option<Scalar> baseline) {
    placement.space_before = pending_space && !line_start;
    space(true);
    const auto begin = byte_index(text);
    if (!placement.box && (placement.relative.x || placement.relative.y || style.has_transform())) {
        // A moved object needs its own hit bounds outside the text run.
        placement.link = link.id;
        link = {};
    }
    const bool edge = style.vertical_align == VerticalAlign::Top || style.vertical_align == VerticalAlign::Bottom;
    needs_atomic_layout |= placement.box.is_some() || edge;
    auto object_style = text_style(style);
    object_style.line_height = 0;
    object_style.underline = false;
    object_style.strike = false;
    add("\uFFFC"_str, object_style, link, edge || style.vertical_align == VerticalAlign::Baseline);
    if (style.vertical_shift != Length {})
        baseline = Some(baseline.unwrap_or(Scalar(size.height)) + style.vertical_shift.used(style.line_height, style.font_size));
    images.push({ { begin, byte_index(text) }, source, size, style.vertical_align, id, baseline });
    placements.push(rstd::move(placement));
}
} // namespace veccss::layout_detail

namespace veccss {
using namespace layout_detail;

auto DocumentLayout::link_index(NodeId id) -> usize {
    if (auto index = link_indices_.get(usize(id)))
        return **index;
    const auto index = result_.link_occurrences_.len();
    link_indices_.insert(usize(id), usize(index));
    result_.link_occurrences_.push({ id, {}, {} });
    return index;
}

auto DocumentLayout::place_link(usize occurrence, ref<str> target, Rect bounds) -> bool {
    if (result_.links_.len() == usize(~Index {}))
        return false;
    auto &link = result_.link_occurrences_[occurrence];
    if (bounds.width > 0 && bounds.height > 0)
        link.boxes.push(static_cast<Index>(result_.links_.len().to_primitive()));
    result_.links_.push({ String::make(target), bounds, link.id, {}, style(link.id).allows_pointer() });
    return true;
}

void DocumentLayout::append_link_label(LinkLabel &label, NodeId id, NodeId owner, Index depth) const {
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

auto DocumentLayout::layout_text(NodeId owner, const TextRequest &request) -> Result<rstd::sync::Arc<ParagraphLayout>, Error> {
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

auto DocumentLayout::measure_paragraph(const Paragraph &source, const ComputedStyle &style, Scalar width,
                                       Option<IntrinsicWidth> intrinsic, NodeId owner, slice<TextLineBand> line_bands)
    -> Result<rstd::sync::Arc<ParagraphLayout>, Error> {
    const auto mode = intrinsic.unwrap_or(IntrinsicWidth::MaxContent);
    const auto space = intrinsic && mode == IntrinsicWidth::MaxContent ? WhiteSpace::NoWrap : style.white_space;
    TextRequest request { source.text.as_str(), text_style(style), width, style.line_height, style.text_indent.used(width, style.font_size), style.text_align, space, style.direction, source.spans.as_slice(), source.images.as_slice(), source.links.as_slice(), source.inlines.as_slice(), source.spaces.as_slice(), intrinsic.is_some() };
    request.language = document_.language(owner);
    request.intrinsic_width = mode;
    request.overflow_wrap = style.overflow_wrap;
    request.line_bands = line_bands;
    if (!intrinsic && source.images.is_empty())
        request.max_lines = style.max_lines();
    if (!request.max_lines && !intrinsic && space == WhiteSpace::NoWrap && style.overflow_x != Overflow::Visible &&
        style.text_overflow == TextOverflow::Ellipsis && source.images.is_empty() && !scroll_offset(owner).x)
        request.text_overflow = style.text_overflow;
    return layout_text(owner, request);
}

void DocumentLayout::paint_generated(const ComputedStyle &format, Rect bounds, Scalar width, Option<usize> group) {
    const auto start = mark();
    const auto border = border_edges(format, width);
    const auto padding = padding_edges(format, width);
    update_decoration(reserve_decoration(border, format), bounds, border, padding, format);
    apply_object_effects(start, mark(), format, bounds);
    if (!group)
        group = paint_group(no_node, &format);
    if (group) {
        foreground(start);
        contexts_[current_context_].children.push(usize(*group));
        auto &context = contexts_[*group];
        context.begin = start;
        context.contents = context.end = mark();
    }
}

auto DocumentLayout::place_object(const Paragraph &source, usize index, Rect bounds, Scalar width) -> Result<empty, Error> {
    const auto &placed = source.images[index];
    const auto &placement = source.placements[index];
    if (const auto &box = placement.box) {
        translate(box->begin, box->end, { bounds.x, bounds.y });
        if (placed.replacement)
            result_.boxes_.push({ .id = placed.id, .bounds = bounds, .content_size = placed.size });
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
    if (node.has_image())
        draw_image(result_.boxes_[start.boxes], content, intrinsic_size(placed.id).size);
    else if (node.role == ContentRole::Frame)
        draw_frame(placed.id, format, content, inner_radius(bounds, content, corner_radius(bounds, format)));
    apply_object_effects(start, mark(), format, bounds);
    return Ok(empty {});
}

auto DocumentLayout::atomic_metrics(const Paragraph &source, const ComputedStyle &style, bool strut_needed)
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

auto DocumentLayout::atomic_lines(const Paragraph &source, const ComputedStyle &style, Point origin, Scalar width,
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
        const auto indent = first == usize() ? style.text_indent.used(width, style.font_size) : 0.;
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

struct DocumentLayout::InlineGeometry {
    Option<Rect> first;
    Rect last {};
    void add(Rect rect) {
        if (!first)
            first = Some(Rect(rect));
        last = rect;
    }
};

auto DocumentLayout::position_inlines(const Paragraph &source, slice<InlineGeometry> geometry, Point origin, Scalar height) -> Result<empty, Error> {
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
        if (entry.paint_parent)
            child.paint_group = paint_group(child.id, child.generated, entry.paint_parent);
        defer_positioned(rstd::move(child));
        if (!entry.container)
            continue;
        const auto &container = style(source.inlines[*entry.container].id);
        Rect bounds { origin.x, origin.y };
        if (!geometry.is_empty()) {
            const auto &fragments = geometry[*entry.container];
            if (fragments.first) {
                const bool rtl = container.direction == Direction::Rtl;
                const auto &start = *fragments.first;
                const auto &end = fragments.last;
                const auto x = rtl ? end.x : start.x;
                const auto right = rtl ? start.x + start.width : end.x + end.width;
                bounds = { x, start.y, max(0., right - x), max(0., end.y + end.height - start.y) };
            }
        }
        auto placed = place_positioned(index, bounds, container.establishes_containing_block(BoxPosition::Fixed) ? ContainingBlock::Transformed : ContainingBlock::Positioned);
        if (!placed)
            return Err(placed.unwrap_err());
    }
    return Ok(empty {});
}

auto DocumentLayout::paragraph(Paragraph &source, const ComputedStyle &style, Point origin, Scalar width, NodeId owner,
                               Option<Scalar> *last_baseline, slice<TextLineBand> line_bands)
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
        const auto content = inset(inset(bounds, border), padding);
        result_.boxes_.push({ .id = id,
                              .bounds = bounds,
                              .border = { border.left, border.top },
                              .trailing = { border.right, border.bottom },
                              .content_size = { content.width, content.height },
                              .content_offset = { padding.left, padding.top } });
        const auto first_draw = reserve_decoration(border, format);
        if (format.clips_text()) {
            const Layout::GlyphRun run { result->clone(), { origin } };
            update_decoration(first_draw, bounds, border, padding, format, false, &run);
        } else
            update_decoration(first_draw, bounds, border, padding, format);
    }
    // A transparent paragraph can supply the glyph mask for an ancestor's background.
    bool keep_text = source.has_visible_text || style.clips_text();
    for (auto id = owner; !keep_text && id != no_node;) {
        id = document_.layout_parent(id);
        keep_text = id != no_node && this->style(id).clips_text();
    }
    if (keep_text) {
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

auto DocumentLayout::inline_content(Paragraph &paragraph, NodeId id, Scalar width, Link inherited_link, Index depth,
                                    Option<Scalar> height, Option<IntrinsicWidth> intrinsic, InlineContainers containers)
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
    if (!node.is_text() && options_.inline_measure) {
        auto measure = *options_.inline_measure;
        if (auto content = (*measure)(id, text_style(format), width)) {
            using Kind = InlineContent::Kind;
            auto &value = content->value;
            if (value.is<Kind::Text>()) {
                paragraph.append(content->text, format, link);
                return Ok(empty {});
            }
            Size size;
            Option<Scalar> baseline;
            const auto begin = mark();
            if (value.is<Kind::Placeholder>()) {
                const auto &box = value.as<Kind::Placeholder>();
                size = box.size;
                if (!valid_extent(box.baseline) || box.baseline > size.height)
                    return Err(Error::Backend);
                baseline = Some(Scalar(box.baseline));
            } else {
                auto &line = value.as<Kind::Paragraph>();
                size = line->size;
                baseline = line->last_baseline;
                if (!intrinsic)
                    result_.draws_.push({ .kind = Layout::Kind::Text,
                                          .bounds = { 0, 0, size.width, size.height },
                                          .paragraph = Some(rstd::move(line)) });
            }
            if (!valid_extent(size.width) || !valid_extent(size.height))
                return Err(Error::Backend);
            paragraph.object(id, content->text, format, size, link, { Some(Paragraph::AtomicBox { begin, mark() }) }, baseline);
            paragraph.images[paragraph.images.len() - usize(1)].replacement = true;
            // Keep the text run even for a standalone object so it remains selectable.
            paragraph.atomic_only = false;
            return Ok(empty {});
        }
    }
    if (node.is_text())
        paragraph.append(node.text.as_str(), format, link);
    else if (node.role == ContentRole::LineBreak)
        paragraph.line_break(format, link);
    else if (const bool replaced = node.has_image() || node.role == ContentRole::Frame;
             replaced || (node.role == ContentRole::Image && node.children.is_empty() && node.attribute("alt"_str).unwrap_or(""_str)->is_empty())) {
        if (!replaced && !format.atomic_inline() && format.width.unit == LengthUnit::Auto && format.height.unit == LengthUnit::Auto)
            return Ok(empty {});
        const auto size = inline_replaced_size(id, format, width, height);
        if (!valid_extent(size.width) || !valid_extent(size.height))
            return Err(Error::Limit);
        if (replaced || size.width || size.height)
            paragraph.object(id, node, format, size, link, { .relative = relative_offset(format, width, height) });
    } else if (node.is_replaced_control() || (format.atomic_inline() && node.role == ContentRole::Normal)) {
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
        const bool positioned = format.establishes_containing_block(BoxPosition::Absolute);
        const bool track = options_.inline_boxes || positioned || format.clips_text();
        if (positioned)
            containers.positioned = Some(usize(index));
        if (format.establishes_containing_block(BoxPosition::Fixed))
            containers.fixed = Some(usize(index));
        // Inline descendants may paint in a different stacking context from their containing block.
        const auto enclosing = current_context_;
        if (!intrinsic) {
            if (auto group = paint_group(id)) {
                current_context_ = *group;
                containers.paint_parent = group;
                contexts_[enclosing].children.push(usize(*group));
                contexts_[*group].begin = contexts_[*group].contents = mark();
            }
        }
        if (track) {
            paragraph.spacing(margin.left, format, inherited_link, InlineEdge::Start);
            const auto begin = byte_index(paragraph.text) + (paragraph.pending_space && !paragraph.line_start ? 1u : 0u);
            paragraph.inlines.push({ { begin, begin }, id });
            paragraph.spacing(padding.left + border.left, format, link, InlineEdge::Start);
        }
        paragraph.generated(format.before, link, width, height, containers);
        if (node.role == ContentRole::Image && node.children.is_empty())
            paragraph.append(node.attribute("alt"_str).unwrap_or(""_str), format, link);
        for (Vec<NodeId> flat; auto child : box_children(id, flat)) {
            const auto &child_style = style(child);
            if (out_of_flow(child_style.position)) {
                if (!intrinsic && item_kind(document_.node(child), child_style) == ItemKind::Positioned)
                    paragraph.position({ child, {}, link, depth + 1 }, containers.for_child(child_style.position), containers.paint_parent);
                continue;
            }
            auto visited = inline_content(paragraph, child, width, link, depth + 1, height, intrinsic, containers);
            if (visited.is_err())
                return Err(visited.unwrap_err());
        }
        paragraph.generated(format.after, link, width, height, containers);
        if (current_context_ != enclosing) {
            contexts_[current_context_].end = mark();
            current_context_ = enclosing;
        }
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
} // namespace veccss
