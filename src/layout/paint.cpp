module veccss;
import rstd;
import :layout;
import :layout.geometry;

using namespace rstd::prelude;
using rstd::cmp::max;
using rstd::cmp::min;

namespace veccss {
using namespace layout_detail;

namespace {
auto intersects(Rect a, Rect b) -> bool {
    return a.x + a.width > b.x && b.x + b.width > a.x && a.y + a.height > b.y && b.y + b.height > a.y;
}

auto border_segment(Rect bounds, unsigned side, Scalar start, Scalar end) -> SolidBorder::Segment {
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
} // namespace

void Layout::paint(ref<dyn<PaintSink>> sink, Option<Rect> view, Option<ref<FramePaint>> frames,
                   Option<ref<BorderPaint>> borders, Option<ClipPaint> clips, Option<ref<MaskPaint>> masks,
                   Option<ref<SnapBackground>> snap_background, Option<ref<ShadowPaint>> shadows,
                   Option<ref<BackdropPaint>> backdrops, Option<FilterPaint> filters) const {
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
            const auto &shape = rounded_clips_[usize(active)].shape;
            if (shape.mapping.linear.uniform())
                (*clips->push)({ shape.mapping.map_rect(shape.bounds), shape.radius.scaled(shape.mapping.linear.a) });
            else
                (*clips->push)(shape);
        }
    };
    struct PaintGroup {
        const Draw *image;
        usize end;
        Option<Rect> outer_view;
        Option<Rect> outer_clip;
    };
    Option<Rect> fallback_clip;
    Vec<PaintGroup> groups;
    for (usize i {}; i < draws_.len() || !groups.is_empty();) {
        const auto end = groups.is_empty() ? draws_.len() : groups[groups.len() - usize(1)].end;
        const bool closing = i == end;
        if (closing) {
            view = groups[groups.len() - usize(1)].outer_view;
            fallback_clip = groups[groups.len() - usize(1)].outer_clip;
        }
        const auto &draw = closing ? *groups.pop().unwrap().image : draws_[i++];
        auto clip = draw.clip;
        if (fallback_clip)
            clip = clip ? Some(clipped(*clip, *fallback_clip)) : fallback_clip;
        if (draw.kind == Kind::Filter) {
            if (closing) {
                if (filters) {
                    set_clip(draw.rounded_clip);
                    (*filters->pop)();
                }
                continue;
            }
            const auto count = min(draw.grouped_draws, end - i);
            const auto linear = draw.transform().linear;
            if (count == usize() || !linear.invertible()) {
                i += count;
                continue;
            }
            groups.push({ &draw, i + count, view, fallback_clip });
            if (!filters) {
                fallback_clip = clip;
                continue;
            }
            set_clip(draw.rounded_clip);
            if (view) {
                const auto x = f64(linear.a).abs().to_primitive() + f64(linear.c).abs().to_primitive();
                const auto y = f64(linear.b).abs().to_primitive() + f64(linear.d).abs().to_primitive();
                for (const auto &op : draw.filters.items()) {
                    const Point sigma { x * op.sigma, y * op.sigma };
                    const auto offset = linear.map(op.offset);
                    // Samples outside the viewport can still contribute to the filtered result.
                    const auto left = max(0., 3 * sigma.x + offset.x);
                    const auto top = max(0., 3 * sigma.y + offset.y);
                    view->x -= left;
                    view->y -= top;
                    view->width += left + max(0., 3 * sigma.x - offset.x);
                    view->height += top + max(0., 3 * sigma.y - offset.y);
                }
            }
            (*filters->push)({ draw.filters.items(), linear, draw.color, clip });
            continue;
        }
        const auto *space = draw.transformed ? &**draw.transformed : nullptr;
        const bool mapped = space && draw.kind != Kind::Frame && clips && clips->push_transform;
        const auto area = mapped ? space->local : draw.bounds;
        const auto clip_rect = mapped ? None<Rect>() : clip;
        const auto viewport = mapped && view ? Some(space->mapping.unmap_rect(*view)) : view;
        const auto visible = [&](Rect local) {
            const auto ink = mapped ? space->mapping.map_rect(local) : local;
            return draw.opacity > 0 && (!view || intersects(ink, *view)) && (!clip || intersects(ink, *clip));
        };
        const auto scale = draw.local_transform().magnitude();
        if (!scale || (space && !space->mapping.invertible())) {
            if (draw.kind == Kind::Mask && !closing)
                i += min(draw.grouped_draws, end - i);
            continue;
        }
        if (draw.kind == Kind::Mask && !closing) {
            const auto count = min(draw.grouped_draws, end - i);
            if (!masks || !visible(area) || draw.tile.width <= 0 || draw.tile.height <= 0 || count == usize()) {
                i += count;
                continue;
            }
            set_clip(draw.rounded_clip);
            (**masks)(MaskOp::BeginLayer);
            groups.push({ &draw, i + count, view, fallback_clip });
            continue;
        }
        const auto ink = draw.paragraph && (*draw.paragraph)->ink ? draw.local_transform().map_rect(*(*draw.paragraph)->ink) : area;
        if (draw.kind != Kind::Shadow && !visible(ink))
            continue;
        if (draw.text_clip && (!masks || (*draw.text_clip)->is_empty()))
            continue;
        set_clip(draw.rounded_clip);
        if (draw.text_clip)
            (**masks)(MaskOp::BeginLayer);
        if (closing)
            (**masks)(MaskOp::BeginMask);
        if (mapped)
            (**clips->push_transform)(space->mapping, clip);
        const auto corners = draw.radius.scaled(draw.scale);
        const bool clip_corners = clips && corners && (draw.kind == Kind::Image || draw.kind == Kind::InlineSvg || draw.kind == Kind::Frame || ((draw.kind == Kind::Background || draw.kind == Kind::Fill) && (!corners.uniform() || clip_rect)));
        if (clip_corners)
            (*clips->push)(space &&draw.kind == Kind::Frame ? RoundedClip { space->local, corners, space->mapping }
                                                            : RoundedClip { area, corners });
        auto fill = [&](Rect bounds, Scalar radius = 0) {
            if (clip_rect)
                bounds = clipped(bounds, *clip_rect);
            auto color = draw.color;
            color.alpha = static_cast<unsigned char>(color.alpha * draw.opacity + 0.5);
            if (bounds.width > 0 && bounds.height > 0)
                sink->fill(bounds, color, radius);
        };
        switch (draw.kind) {
        case Kind::Filter:
            break;
        case Kind::Backdrop:
            if (backdrops)
                (**backdrops)({ { area, corners }, clip_rect, draw.backdrop_sigma * scale, draw.opacity });
            break;
        case Kind::Shadow: {
            if (!shadows || !draw.color.alpha)
                break;
            const auto &shadow = **draw.shadow;
            const auto spread = (shadow.inset ? -shadow.spread : shadow.spread) * scale;
            const auto sigma = shadow.blur * scale / 2;
            auto box = area;
            Rect caster { box.x + shadow.offset.x * draw.scale - spread, box.y + shadow.offset.y * draw.scale - spread, max(0., box.width + spread * 2), max(0., box.height + spread * 2) };
            if (!shadow.inset && (!caster.width || !caster.height))
                break;
            if (sigma == 0 && !draw.radius && !mapped && snap_background && draw.rounded_clip == no_node) {
                box = (**snap_background)(box);
                caster = (**snap_background)(caster);
            }
            const auto edge = 3 * sigma;
            const auto ink = shadow.inset ? box : Rect { caster.x - edge, caster.y - edge, caster.width + 2 * edge, caster.height + 2 * edge };
            if (!visible(ink))
                break;
            const auto extended = corners.spread({ box.width, box.height }, spread, spread, spread, spread);
            auto color = draw.color;
            color.alpha = static_cast<unsigned char>(color.alpha * draw.opacity + .5);
            (**shadows)({ { box, corners }, { caster, extended.normalized(caster) }, ink, clip_rect, color, sigma, shadow.inset });
            break;
        }
        case Kind::Background:
            if (!mapped && snap_background && !draw.radius && draw.rounded_clip == no_node) {
                fill((**snap_background)(area));
                break;
            }
            [[fallthrough]];
        case Kind::Fill:
            if (area.width > 0 && area.height > 0)
                fill(area, !clip_corners && corners.uniform() ? corners.top_left.x : 0.);
            break;
        case Kind::Segment:
        case Kind::Border: {
            const auto w = draw.border_width * scale;
            const auto bits = draw.border_sides;
            const auto sides = draw.scale < 0 ? ((bits << 2) | (bits >> 2)) & 15u : bits;
            if (borders) {
                auto color = draw.color;
                color.alpha = static_cast<unsigned char>(color.alpha * draw.opacity + 0.5);
                SolidBorder border { area, clip_rect, color, w, corners, sides };
                if (draw.kind == Kind::Segment)
                    border.segment = Some(border_segment(area, sides, draw.join_start * scale, draw.join_end * scale));
                (**borders)(border);
            } else if (draw.kind == Kind::Segment) {
                fill(area);
            } else {
                const BoxEdges edges { w, w, w, w };
                for (unsigned i {}; i < 4; ++i)
                    if (sides & (1u << i))
                        fill(edges.edge(area, i));
            }
            break;
        }
        case Kind::Dotted:
        case Kind::Dashed: {
            const auto [x, y, width, height] = area;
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
            if (clip_rect || draw.scale != 1) {
                auto clip = paragraph.clip;
                if (clip_rect) {
                    const auto local = draw.local_transform().unmap_rect(*clip_rect);
                    clip = Some(clip ? clipped(*clip, local) : Rect(local));
                }
                ParagraphLayout visible { .size = paragraph.size, .data = paragraph.data.clone(), .clip = clip, .paint_scale = draw.scale };
                sink->text(visible, draw.local_transform().offset);
            } else
                sink->text(paragraph, { area.x, area.y });
            break;
        }
        case Kind::Frame: {
            auto clip = clip_rect ? clipped(area, *clip_rect) : area;
            if (viewport)
                clip = clipped(clip, *viewport);
            if (frames && clip.width > 0 && clip.height > 0)
                (**frames)(*draw.local, area, clip, draw.opacity);
            break;
        }
        case Kind::InlineSvg: {
            const auto edge = clip_rect ? clipped(area, *clip_rect) : area;
            if (edge.width > 0 && edge.height > 0 && draw.tile.width > 0 && draw.tile.height > 0) {
                ImagePaint paint { .opacity = draw.opacity, .local = draw.local };
                paint.vector_viewport = Some(BoxTransform::from_bounds(area, draw.scale).map_rect(draw.tile));
                sink->image(draw.source.as_str(), edge, paint);
            }
            break;
        }
        case Kind::Mask:
        case Kind::Image: {
            const auto box = area;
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
                        if (clip_rect) {
                            auto clip = *clip_rect;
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
                                auto cx = box.x + x + (gradient.radius > 0 ? gradient.center.x : tile.width / 2);
                                auto cy = box.y + y + (gradient.radius > 0 ? gradient.center.y : tile.height / 2);
                                if (paint.reversed) {
                                    cx = 2 * visible.x + visible.width - cx;
                                    cy = 2 * visible.y + visible.height - cy;
                                }
                                const auto end = extent * (2 * gradient.extent - 1);
                                ImageGradientPaint image { { cx, cy }, { cx, cy }, gradient.stops.as_slice(), draw.color, gradient.radius * gradient.extent };
                                if (gradient.radius == 0) {
                                    image.start = { cx - dx * extent, cy - dy * extent };
                                    image.end = { cx + dx * end, cy + dy * end };
                                }
                                paint.gradient = Some(image);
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
        if (clip_corners)
            (*clips->pop)();
        if (mapped)
            (*clips->pop)();
        if (draw.text_clip) {
            (**masks)(MaskOp::BeginMask);
            if (mapped)
                (**clips->push_transform)(space->mapping, clip);
            for (const auto &run : **draw.text_clip) {
                const auto &paragraph = *run.paragraph;
                const auto transform = draw.local_transform().compose(run.transform);
                if (!transform.invertible())
                    continue;
                const bool rotated = !transform.linear.uniform() && clips && clips->push_transform;
                if (rotated)
                    (**clips->push_transform)(transform, {});
                ParagraphLayout mask { .size = paragraph.size, .data = paragraph.data.clone(), .clip = paragraph.clip, .paint_scale = rotated ? 1. : transform.linear.a, .glyph_mask = true };
                sink->text(mask, rotated ? Point {} : transform.offset);
                if (rotated)
                    (*clips->pop)();
            }
            if (mapped)
                (*clips->pop)();
            (**masks)(MaskOp::EndLayer);
        }
        if (closing)
            (**masks)(MaskOp::EndLayer);
    }
    set_clip(no_node);
}
} // namespace veccss
