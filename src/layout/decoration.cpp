module veccss;
import rstd;
import :layout;
import :layout.geometry;
import :layout.document;

using namespace rstd::prelude;
using namespace rstd::literals;
using rstd::cmp::max;
using rstd::cmp::min;

namespace veccss {
using namespace layout_detail;

auto DocumentLayout::BackgroundBoxes::area(BackgroundOrigin box) const -> Rect {
    if (box == BackgroundOrigin::BorderBox || box == BackgroundOrigin::Text)
        return bounds;
    const auto inner = inset(bounds, border);
    return box == BackgroundOrigin::ContentBox ? inset(inner, padding) : inner;
}

auto DocumentLayout::intrinsic_size(ref<str> source) -> Option<Size> {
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

auto DocumentLayout::intrinsic_size(NodeId id) -> ImageDimensions {
    const auto &node = document_.node(id);
    if (node.is_svg_viewport()) {
        if (options_.svg_size) {
            auto lookup = *options_.svg_size;
            auto dimensions = (*lookup)(id);
            const auto &size = dimensions.size;
            if (size && valid_extent(size->width) && valid_extent(size->height) && size->width > 0 && size->height > 0)
                return dimensions;
        }
        return {};
    }
    if (node.image_broken && node.attribute("alt"_str))
        return { Some(Size {}) };
    if (node.local_image)
        return { node.local_image };
    auto size = intrinsic_size(node.resource.as_str());
    if (size)
        *size = node.density_corrected_size(*size);
    return { size };
}

auto DocumentLayout::inline_replaced_size(NodeId id, const ComputedStyle &format, Scalar width, Option<Scalar> height_basis,
                                          bool stretch) -> Size {
    const auto &node = document_.node(id);
    const auto border = border_edges(format, width);
    const auto padding = padding_edges(format, width);
    const auto margin = resolve_edges(format.margin, width, format.font_size);
    const auto horizontal = border.horizontal() + padding.horizontal();
    const auto vertical = border.vertical() + padding.vertical();
    const ImageSize image { node.has_image() ? intrinsic_size(id) : ImageDimensions {}, format };
    const auto definite = content_height_basis(format, height_basis, vertical, margin.vertical(), stretch);
    const bool embedded = node.role == ContentRole::Frame || node.is_svg_viewport();
    const auto fallback = node.role == ContentRole::Image && !node.has_image() ? 0. : definite ? *definite
                                                                                               : format.font_size;
    const auto vertical_limits = height_limits(format, height_basis, vertical);
    const auto desired = format.width.unit == LengthUnit::Auto || format.width.is_intrinsic()
                             ? image.automatic_width(definite, vertical_limits, embedded ? 300.0 : fallback, width - horizontal - margin.horizontal())
                             : content_size(format.width, width, format.font_size, horizontal, format.border_box);
    const auto advance = width_limits(format, width, horizontal).clamp(desired);
    const auto height = vertical_limits.clamp(definite ? *definite : image.automatic_height(advance, embedded ? 150.0 : fallback));
    return { max(0.0, advance + horizontal + margin.horizontal()), max(0.0, height + vertical + margin.vertical()) };
}

auto DocumentLayout::image_tile(Rect box, Option<Size> natural, ObjectFit fit, ObjectPosition position, Scalar font,
                                BackgroundSize size) const -> Rect {
    Size object { box.width, box.height };
    if (!natural && fit == ObjectFit::None) {
        object.width = size.width.used(box.width, font, box.width);
        object.height = size.height.used(box.height, font, box.height);
    } else if (natural && fit == ObjectFit::None) {
        const auto ratio = natural->width / natural->height;
        object.width = size.width.used(box.width, font, natural->width);
        object.height = size.height.used(box.height, font, object.width / ratio);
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
        const auto amount = axis.offset.used(spare, font);
        return axis.from_end ? spare - amount : amount;
    };
    return { offset(position.x, box.width - object.width), offset(position.y, box.height - object.height), object.width, object.height };
}

void DocumentLayout::draw_frame(NodeId id, const ComputedStyle &format, Rect box, CornerRadii radius) {
    if (format.visibility == Visibility::Visible && box.width > 0 && box.height > 0)
        result_.draws_.push({ .kind = Layout::Kind::Frame, .bounds = box, .radius = radius, .local = Some(document_.handle(id)), .foreground = true });
}

void DocumentLayout::draw_image(const Layout::Box &owner, Rect box, Option<Size> natural) {
    const auto id = owner.id;
    const auto &format = style(id);
    if (format.visibility != Visibility::Visible || (natural && (!natural->width || !natural->height)))
        return;
    const auto &node = document_.node(id);
    auto tile = image_tile(box, natural, format.object_fit, format.object_position, format.font_size);
    auto radius = inner_radius(owner.bounds, box, corner_radius(owner.bounds, format));
    if (node.is_svg_viewport()) {
        const auto port = inset(owner.bounds, { owner.border.y, owner.trailing.x, owner.trailing.y, owner.border.x });
        const auto edge = overflow_clip_edge(format, owner.bounds, port, box, false);
        tile.x += box.x - edge.x;
        tile.y += box.y - edge.y;
        radius = inner_radius(port, edge, inner_radius(owner.bounds, port, corner_radius(owner.bounds, format)));
        result_.draws_.push({ .kind = Layout::Kind::InlineSvg, .bounds = edge, .tile = tile, .radius = radius, .local = Some(document_.handle(id)) });
        return;
    }
    result_.draws_.push({ .kind = Layout::Kind::Image, .bounds = box, .source = node.resource.clone(), .tile = tile, .rendering = format.image_rendering, .radius = radius, .local = node.local_image ? Some(document_.handle(id)) : None<NodeHandle>() });
}

template <class F>
void DocumentLayout::background_images(const ComputedStyle &style, F visit) const {
    for (auto i = style.background_images.len(); i != usize();) {
        const auto &image = style.background_images[--i];
        if (image.gradient || (image.has_url() && (options_.image_size || options_.image_sizing || options_.image_without_natural_size)))
            visit(i, image);
    }
}

void DocumentLayout::reserve_background(const ComputedStyle &style) {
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

auto DocumentLayout::image_sizing(ref<str> source) -> ImageSizing {
    if (options_.image_sizing)
        return (**options_.image_sizing)(source);
    if (options_.image_without_natural_size && (**options_.image_without_natural_size)(source))
        return ImageSizing::DefaultObject;
    return ImageSizing::Natural;
}

void DocumentLayout::position_layer(Layout::Draw &draw, const BackgroundLayer &layer, ref<str> source, Rect area, Scalar font) {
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
            draw.gradient = Some(rstd::sync::Arc<ImageGradient>::make((*draw.gradient)->resolve({ draw.tile.width, draw.tile.height }, font)));
    }
    draw.tile.x += area.x - draw.bounds.x;
    draw.tile.y += area.y - draw.bounds.y;
}

auto DocumentLayout::update_background(usize index, const BackgroundBoxes &boxes, const ComputedStyle &style, CornerRadii radius, Option<Rect> canvas) -> usize {
    if (style.visibility != Visibility::Visible)
        return index;
    const auto clip = [&](auto &draw, BackgroundOrigin box) {
        draw.bounds = canvas ? *canvas : boxes.area(box);
        draw.radius = canvas ? CornerRadii {} : inner_radius(boxes.bounds, draw.bounds, radius);
        if (box != BackgroundOrigin::Text || draw.text_clip)
            return;
        Vec<Layout::GlyphRun> runs;
        const auto append = [&](const auto &paragraph, BoxTransform transform) {
            transform.offset.x -= draw.bounds.x;
            transform.offset.y -= draw.bounds.y;
            runs.push({ paragraph.clone(), transform });
        };
        if (boxes.inline_run)
            append(boxes.inline_run->paragraph, boxes.inline_run->transform);
        else
            for (auto i = index; i < result_.draws_.len(); ++i) {
                const auto &child = result_.draws_[i];
                if (child.kind == Layout::Kind::Text && child.paragraph)
                    append(*child.paragraph, child.transform());
            }
        draw.text_clip = Some(rstd::sync::Arc<Vec<Layout::GlyphRun>>::make(rstd::move(runs)));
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

auto DocumentLayout::rounded_border(BoxEdges border, const ComputedStyle &style) -> bool {
    if (collapsed_table(style))
        return false;
    const Scalar widths[] { border.top, border.right, border.bottom, border.left };
    Scalar width {};
    bool rounded {};
    for (unsigned i {}; i < 4; ++i) {
        rounded |= style.border_radius[i] != BorderRadius {};
        if (widths[i] <= 0)
            continue;
        if (style.border_style[i] != BorderStyle::Solid || (width && width != widths[i]))
            return false;
        width = widths[i];
    }
    return rounded && width > 0;
}

void DocumentLayout::reserve_shadows(const ComputedStyle &style, bool inner) {
    for (auto i = style.box_shadows.len(); i != usize();) {
        const auto &shadow = style.box_shadows[--i];
        if (shadow.inset == inner)
            result_.draws_.push({ .kind = Layout::Kind::Shadow, .color = shadow.color ? *shadow.color : style.color, .shadow = Some(rstd::sync::Arc<Shadow>::make(Shadow(shadow))) });
    }
}

auto DocumentLayout::reserve_decoration(BoxEdges border, const ComputedStyle &style, bool shared) -> usize {
    const auto first = result_.draws_.len();
    if (style.visibility == Visibility::Visible && style.has_mask()) {
        const auto &mask = **style.mask;
        result_.draws_.push({ .kind = Layout::Kind::Mask, .color = style.color, .source = mask.image.source.clone(), .repeat = mask.geometry.repeat, .rendering = style.image_rendering, .gradient = mask.image.gradient.clone() });
    }
    if (!style.filters.is_empty())
        result_.draws_.push({ .kind = Layout::Kind::Filter, .color = style.color, .filters = style.filters.clone() });
    if (style.visibility != Visibility::Visible)
        return first;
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
    group_effects(result_.draws_, first, result_.draws_.len(), effect_count(style));
    return first;
}

void DocumentLayout::update_decoration(usize first_draw, Rect bounds, BoxEdges border, BoxEdges padding, const ComputedStyle &style,
                                       bool shared, const Layout::GlyphRun *inline_run) {
    auto index = first_draw;
    const bool rounded = !shared && rounded_border(border, style);
    const auto radius = corner_radius(bounds, style);
    if (style.visibility == Visibility::Visible && style.has_mask()) {
        auto &mask = result_.draws_[index++];
        const auto &layer = (*style.mask)->geometry;
        const BackgroundBoxes boxes { bounds, border, padding };
        mask.bounds = boxes.area(layer.clip);
        position_layer(mask, layer, (*style.mask)->image.source.as_str(), boxes.area(layer.origin), style.font_size);
    }
    if (!style.filters.is_empty())
        result_.draws_[index++].bounds = bounds;
    if (style.visibility != Visibility::Visible)
        return;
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
        index = update_background(index, { bounds, border, padding, inline_run }, style, radius);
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
            draw.border_width = widths[i];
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
} // namespace veccss
