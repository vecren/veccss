module veccss;
import rstd;
import :layout;
import :layout.geometry;
import :layout.document;

using namespace rstd::prelude;

namespace veccss {
using namespace layout_detail;

auto Layout::Draw::clone() const -> Draw {
    return { kind, bounds, color, paragraph.clone(), source.clone(), tile, repeat, rendering, radius, editor, clip, opacity, local, gradient.clone(), foreground, border_sides, border_width, join_start, join_end, scale, rounded_clip, masked_draws, shadow.clone(), backdrop_sigma, text_clip.clone(), transformed.clone() };
}

void ParagraphCache::keep(NodeId owner) {
    if (auto entries = entries_.get_mut(owner))
        for (auto &entry : **entries)
            entry->used = true;
}

DocumentLayout::DocumentLayout(const Document &document, const StyleCache &styles, ref<dyn<TextBackend>> text, LayoutOptions options, TableCache &tables)
    : document_(document), styles_(styles.styles()), text_(text), options_(options), tables_(&tables), style_cache_(&styles) {}

auto DocumentLayout::cached_cell(TableGrid::Cell &part, Scalar width, Option<Scalar> height, Index depth, const BoxEdges *shared,
                                 rstd::uint64_t revision) -> Result<Scalar, Error> {
    const auto id = part.id;
    const auto handle = document_.handle(id);
    if (tables_->cells_.len() < styles_.len())
        tables_->cells_.resize_with(styles_.len(), [] {
            return None<Box<TableCache::Cell>>();
        });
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

    const auto start = mark();
    const auto groups = contexts_.len();
    auto measured = layout_cell(part, width, height, {}, depth, shared);
    // A cell snapshot only owns boxes and draws. Replaying it cannot restore a stacking group.
    if (!measured || contexts_.len() != groups)
        return measured;

    // Links, controls, image sizes and absolute positioning can depend on state outside the cell.
    auto walk = document_.shadow_including_subtree(id);
    while (auto child = walk.next()) {
        const auto &node = document_.node(*child);
        const auto &format = style(*child);
        if ((node.role != ContentRole::Normal && node.role != ContentRole::LineBreak) ||
            !node.link.is_empty() || out_of_flow(format.position) || format.position == BoxPosition::Sticky || !format.z_auto ||
            format.has_transform() || format.backdrop_blur || format.opacity < 1 ||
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

void TableCache::clear() { cells_.clear(); }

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
} // namespace veccss
