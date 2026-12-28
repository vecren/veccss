module veccss:layout.document;
import rstd;
import :model;
import :css;
import :layout;
import :layout.geometry;
import :layout.table;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss::layout_detail {
inline constexpr Index max_depth = 256;

inline constexpr auto password_mark = "\u2022"_str;
inline constexpr auto mark_bytes = Index(password_mark->len().to_primitive());

inline constexpr Color control_accent { 33, 103, 196, 255 };
inline constexpr Color disabled_text_color { 128, 128, 128, 255 };

struct GridLayout;

struct ClearedSides {
    bool left, right;
};
constexpr auto cleared_sides(ClearSide side, Direction direction) -> ClearedSides {
    switch (side) {
    case ClearSide::Left:
        return { true, false };
    case ClearSide::Right:
        return { false, true };
    case ClearSide::InlineStart:
        return { direction != Direction::Rtl, direction == Direction::Rtl };
    case ClearSide::InlineEnd:
        return { direction == Direction::Rtl, direction != Direction::Rtl };
    case ClearSide::Both:
        return { true, true };
    case ClearSide::None:
        return {};
    }
    return {};
}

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
    void update_bottom(Exclusion &item);
    void translate(Mark start, Scalar dy, usize end);
    auto row(Scalar x, Scalar y, Scalar width) const -> Row;
    auto line_bands(Point origin, Scalar width) const -> Vec<TextLineBand>;
    auto place(bool to_left, Point origin, Scalar width, Scalar extent, Scalar height) -> Point;
    auto clearance(ClearSide side, Direction direction) const -> Scalar;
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
    void append(Scalar value);
    void append(MarginStrut other);
    auto sum() const -> Scalar { return positive + negative; }
};

struct MarginAnchor {
    Scalar base {}, clearance { -max_extent };
    MarginStrut pending;
    bool joins_start {};
    auto position(MarginStrut before) const -> Scalar;
};

struct BlockMargins {
    MarginStrut before, after;
    MarginAnchor anchor;
    Scalar shift {};
    bool open_start {}, open_end {}, through {}, overlap {};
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
    bool fit_width {};
    bool reverse_x {};
};

auto text_style(const ComputedStyle &style) -> TextStyle;

enum class ItemKind { Skip,
                      Positioned,
                      Item };

inline auto participates(const Node &node) -> bool { return node.kind == NodeKind::Element || node.is_text(); }

auto item_kind(const Node &node, const ComputedStyle &format) -> ItemKind;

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

struct LinkLabel {
    String text;
    bool pending_space {};
    void append(ref<str> input);
};

struct InlineContainers {
    Option<usize> positioned, fixed, paint_parent;
    auto for_child(BoxPosition position) const -> Option<usize> {
        return position == BoxPosition::Fixed ? fixed : positioned;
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
        Option<usize> container, paint_parent;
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
    void add(ref<str> source, TextStyle style, Link link, bool atomic = false);
    void space(bool atomic = false);
    void append(ref<str> source, const ComputedStyle &style, Link link);
    void generated(const Option<Box<GeneratedText>> &content, Link link,
                   Scalar width, Option<Scalar> height, InlineContainers containers = {});
    void append(ref<str> source, TextStyle format, WhiteSpace spaces, Link link);
    void line_break(const ComputedStyle &style, Link link);
    void position(PositionedChild child, Option<usize> container = {}, Option<usize> paint_parent = {});
    void spacing(Scalar advance, const ComputedStyle &style, Link link, InlineEdge edge);
    void object(NodeId id, const Node &node, const ComputedStyle &style, Size size, Link link,
                ObjectPlacement placement, Option<Scalar> baseline = {});
    void object(NodeId id, ref<str> source, const ComputedStyle &style, Size size, Link link,
                ObjectPlacement placement, Option<Scalar> baseline = {});
};
} // namespace veccss::layout_detail

namespace veccss {
using namespace layout_detail;

class DocumentLayout {
    const Document &document_;
    slice<ComputedStyle> styles_;
    ref<dyn<TextBackend>> text_;
    LayoutOptions options_;
#if LITO_FEAT_INCREMENTAL_STYLE
    TableCache *tables_ {};
    const StyleCache *style_cache_ {};
#endif
    const ComputedStyle *canvas_background_ {};

    struct BackgroundBoxes {
        Rect bounds;
        BoxEdges border {}, padding {};
        const Layout::GlyphRun *inline_run {};
        auto area(BackgroundOrigin box) const -> Rect;
    };
    Option<BackgroundBoxes> canvas_origin_;
    Layout result_;
    Vec<PositionedChild> positioned_;
    struct OverflowFragment {
        Rect local;
        usize boxes_end, draws_begin, draws_end;
    };
    Vec<OverflowFragment> overflow_;

    struct PaintGroup {
        FragmentMark begin, contents, end;
        Option<int> level;
        bool isolated {};
        Vec<usize> children;
        Vec<usize> layers;
        bool viewport_fixed {};
        Index sticky { no_node };
        unsigned effects {};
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

    auto layout_document(Scalar width) -> Result<Layout, Error>;
    auto style(NodeId id) const -> const ComputedStyle & { return styles_[usize(id)]; }
    auto box_children(NodeId id, Vec<NodeId> &buffer) const -> slice<NodeId>;
    auto ordered_children(NodeId id, Vec<NodeId> &buffer) const -> slice<NodeId>;
    auto link_for(NodeId id, Link inherited) const -> Link;

    auto mark() const -> FragmentMark;
    void foreground(FragmentMark first);
    void order_foreground(usize first, usize first_context);
    auto paint_group(NodeId id, const ComputedStyle *generated = nullptr, Option<usize> parent_group = {}) -> Option<usize>;
    static auto effect_count(const ComputedStyle &) -> unsigned;
    static void group_effects(Vec<Layout::Draw> &, usize first, usize end, unsigned count);
    void defer_positioned(PositionedChild child);
    auto sticky_limits(const StickyBox &item, Rect port, Option<usize> scroller) const -> Layout::StickyPosition;
    void stack(Scalar width, Scalar height);

    enum class Mapping { Placement,
                         Scroll,
                         Transform };
    void map_fragments(FragmentMark first, FragmentMark end, BoxTransform mapping, Mapping reason);
    void translate(FragmentMark first, FragmentMark end, Point delta);
    void apply_transform(FragmentMark start, FragmentMark end, const ComputedStyle &format, Rect box);
    void apply_object_effects(FragmentMark start, FragmentMark end, const ComputedStyle &format, Rect box);
    auto scroll_extent(FragmentMark first, FragmentMark end, Point edge) const -> Point;
    auto overflow_bounds(FragmentMark first, FragmentMark end, Rect port, BoxEdges padding = {}, Rect *measured = nullptr, bool item_margins = false) const -> Rect;
    auto scroll_offset(NodeId id) const -> Point;
    void apply_overflow(Layout::Box &owner, Rect port, FragmentMark contents, FragmentMark end);
    void clip_overflow(Layout::Box &owner, FragmentMark contents, FragmentMark end, Rect border_box, Rect base, Rect port);
    void clip_fragments(FragmentMark contents, FragmentMark end, Rect port, Index rounded = no_node);
    void finish_block(FragmentMark start, FragmentMark end, const BlockFlow &flow, BoxEdges border, BoxEdges padding);

    auto intrinsic_size(ref<str> source) -> Option<Size>;
    auto intrinsic_size(NodeId id) -> ImageDimensions;
    auto inline_replaced_size(NodeId id, const ComputedStyle &format, Scalar width, Option<Scalar> height_basis,
                              bool stretch = false) -> Size;
    auto image_tile(Rect box, Option<Size> natural, ObjectFit fit, ObjectPosition position, Scalar font,
                    BackgroundSize size = {}) const -> Rect;
    void draw_frame(NodeId id, const ComputedStyle &format, Rect box, CornerRadii radius);
    static auto overflow_clip_edge(const ComputedStyle &format, Rect border, Rect port, Rect content, bool scroller) -> Rect;
    void draw_image(const Layout::Box &owner, Rect content, Option<Size> natural);

    template <class F>
    void background_images(const ComputedStyle &style, F visit) const;
    void reserve_background(const ComputedStyle &style);
    auto image_sizing(ref<str> source) -> ImageSizing;
    void position_layer(Layout::Draw &draw, const BackgroundLayer &layer, ref<str> source, Rect area, Scalar font);
    auto update_background(usize index, const BackgroundBoxes &boxes, const ComputedStyle &style, CornerRadii radius = {}, Option<Rect> canvas = {}) -> usize;
    static auto rounded_border(BoxEdges border, const ComputedStyle &style) -> bool;
    void reserve_shadows(const ComputedStyle &style, bool inner);
    auto reserve_decoration(BoxEdges border, const ComputedStyle &style, bool shared = false) -> usize;
    void update_decoration(usize first_draw, Rect bounds, BoxEdges border, BoxEdges padding, const ComputedStyle &style,
                           bool shared = false, const Layout::GlyphRun *inline_run = nullptr);

    auto link_index(NodeId id) -> usize;
    auto place_link(usize occurrence, ref<str> target, Rect bounds) -> bool;
    void append_link_label(LinkLabel &label, NodeId id, NodeId owner, Index depth) const;
    auto layout_text(NodeId owner, const TextRequest &request) -> Result<rstd::sync::Arc<ParagraphLayout>, Error>;
    auto measure_paragraph(const Paragraph &source, const ComputedStyle &style, Scalar width,
                           Option<IntrinsicWidth> intrinsic = {}, NodeId owner = no_node, slice<TextLineBand> line_bands = {})
        -> Result<rstd::sync::Arc<ParagraphLayout>, Error>;
    void paint_generated(const ComputedStyle &format, Rect bounds, Scalar width, Option<usize> group = {});
    auto place_object(const Paragraph &source, usize index, Rect bounds, Scalar width) -> Result<empty, Error>;

    struct AtomicMetrics {
        Scalar ascent {}, descent {}, space {};
    };
    auto atomic_metrics(const Paragraph &source, const ComputedStyle &style, bool strut_needed)
        -> Result<AtomicMetrics, Error>;
    auto atomic_lines(const Paragraph &source, const ComputedStyle &style, Point origin, Scalar width,
                      Option<Scalar> *last_baseline, slice<TextLineBand> line_bands)
        -> Result<Scalar, Error>;

    struct InlineGeometry;
    auto position_inlines(const Paragraph &source, slice<InlineGeometry> geometry, Point origin, Scalar height) -> Result<empty, Error>;
    auto inline_content(Paragraph &paragraph, NodeId id, Scalar width, Link inherited_link, Index depth,
                        Option<Scalar> height, Option<IntrinsicWidth> intrinsic = {}, InlineContainers containers = {})
        -> Result<empty, Error>;
    auto paragraph(Paragraph &source, const ComputedStyle &style, Point origin, Scalar width, NodeId owner = no_node,
                   Option<Scalar> *last_baseline = nullptr, slice<TextLineBand> line_bands = {})
        -> Result<Scalar, Error>;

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
    void fill(Rect bounds, Color color, Scalar radius = 0);

    auto control_metrics(NodeId id, bool measure_width, bool prepare = false) -> Result<ControlMetrics, Error>;
    auto shape_control_line(TextRequest request, NodeId editor = no_node) -> Result<ControlLine, Error>;
    void draw_control_line(ControlLine text, Rect area, Scalar line_height);
    auto prepare_control_text(NodeId id, Option<Scalar> width) -> Result<ControlLine, Error>;
    auto control(NodeId id, Point origin, Scalar width, Scalar extent, ControlMetrics &metrics) -> Result<Scalar, Error>;
    void emit_control_line(ControlLine &&text, Rect area, Scalar top, Scalar scroll);
    void focus_outline();
#if LITO_FEAT_INTERACTIVE_CONTROLS
    void prepare_editor(NodeId id, TextRequest &request, bool &placeholder) const;
    void map_password(NodeId id, TextRequest &request, Vec<usize> offsets);
    void draw_focused_control(ControlLine &&text, Rect area, Scalar line_height, bool multiline, Scalar top, Scalar scroll);
    auto select_popup(Scalar width) -> Result<empty, Error>;
#endif

    auto block(NodeId id, Point origin, Scalar width, Link link, Index depth, int list_number = 1,
               Placement placement = {}, BlockFlow *deferred = nullptr) -> Result<Scalar, Error>;
    auto flex(NodeId id, Point origin, Scalar width, Option<Scalar> height, SizeLimits limits, Link link, Index depth) -> Result<Scalar, Error>;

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
        -> Result<Scalar, Error>;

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
        Scalar caption_top {}, caption_bottom {};
        FragmentMark bottom_begin {}, grid_begin {};
        Size spacing {};
        Vec<Cell> cells;
        table::Columns columns;
        Scalar caption_minimum {};
        bool collapsed_columns {};
        TableBorders borders;
        BoxEdges border {};

        auto horizontal_spacing() const -> Scalar;
        auto minimum(Scalar insets) const -> Scalar;
        auto assign_columns(Scalar width) -> Scalar;

        void grow_rows(usize first, usize end, Scalar extent, bool spanning);
    };
    rstd::collections::HashMap<NodeId, TableGrid> nested_tables_;
    auto measure_cell(TableGrid::Cell &part, Scalar width, Option<Scalar> height, Link link, Index depth, const BoxEdges *shared)
        -> Result<Scalar, Error>;
    auto layout_cell(TableGrid::Cell &part, Scalar width, Option<Scalar> height, Link link, Index depth, const BoxEdges *shared)
        -> Result<Scalar, Error>;
#if LITO_FEAT_INCREMENTAL_STYLE
    auto cached_cell(TableGrid::Cell &part, Scalar width, Option<Scalar> height, Index depth, const BoxEdges *shared,
                     rstd::uint64_t revision) -> Result<Scalar, Error>;
#endif
    auto table_grid(NodeId id, Index depth) -> Result<TableGrid, Error>;
    auto table_captions(TableGrid &grid, Point origin, Scalar width, Link link, Index depth) -> Result<empty, Error>;
    auto measure_columns(TableGrid &grid, Index depth) -> Result<empty, Error>;
    void collapse_borders(NodeId id, TableGrid &grid);
    void table_rules(const TableGrid &grid, Point origin, Scalar width, slice<Scalar> edges, slice<Scalar> tops, bool rtl);
    auto table(NodeId id, Point origin, Scalar width, Option<Scalar> height, Link link, Index depth, TableGrid &grid)
        -> Result<Scalar, Error>;

    struct FlowItem {
        NodeId id;
        Link link;
        Index depth;
        Point shift;
    };
    auto flow_items(NodeId id, Link link, Index depth, Scalar width, Option<Scalar> height, Option<slice<NodeId>> contents)
        -> Result<Vec<FlowItem>, Error>;
    auto append_flow_item(Vec<FlowItem> &items, FlowItem item, Scalar width, Option<Scalar> height) -> Result<bool, Error>;
    auto flow(NodeId id, Point origin, Scalar width, Link link, Index depth, Option<Scalar> height = {},
              FloatContext *inherited = nullptr, Option<slice<NodeId>> contents = {},
              Option<Scalar> *last_baseline = nullptr, BlockMargins *margins = nullptr) -> Result<Scalar, Error>;

  public:
    DocumentLayout(const Document &document, slice<ComputedStyle> styles, ref<dyn<TextBackend>> text, LayoutOptions options);
#if LITO_FEAT_INCREMENTAL_STYLE
    DocumentLayout(const Document &document, const StyleCache &styles, ref<dyn<TextBackend>> text, LayoutOptions options, TableCache &tables);
#endif
    auto run(Scalar width) -> Result<Layout, Error>;
};
} // namespace veccss
