export module veccss:layout;
import rstd;
import :model;
import :css;
using namespace rstd::prelude;
using namespace rstd::literals;

export namespace veccss {
struct TextStyle {
    ref<str> font_family { ""_str };
    Color color;
    Scalar font_size { 16 };
    unsigned font_weight { 400 };
    bool italic {}, underline {}, strike {};
    VerticalAlign vertical_align { VerticalAlign::Baseline };
    slice<String> font_fallbacks;
    Scalar line_height {};
    slice<Shadow> shadows;
    Scalar letter_spacing {};
    slice<FontFeature> font_features;
    slice<FontVariation> font_variations;
    auto operator==(const TextStyle &) const -> bool = default;
};
struct TextSpan {
    TextRange range;
    TextStyle style;
    auto operator==(const TextSpan &) const -> bool = default;
};
struct LinkRange {
    TextRange range;
    ref<str> target;
    NodeId id { no_node };
    auto operator==(const LinkRange &) const -> bool = default;
};
struct InlineRange {
    TextRange range;
    NodeId id { no_node };
    auto operator==(const InlineRange &) const -> bool = default;
};
enum class InlineEdge { Start,
                        End };
struct InlineSpace {
    TextRange range;
    Scalar advance;
    InlineEdge edge;
    auto operator==(const InlineSpace &) const -> bool = default;
};
struct InlineImage {
    TextRange range;
    ref<str> source;
    Size size;
    VerticalAlign vertical_align { VerticalAlign::Baseline };
    NodeId id { no_node };
    Option<Scalar> baseline;
    bool replacement {};
    auto ascent() const -> Scalar { return baseline ? *baseline : size.height; }
    auto operator==(const InlineImage &) const -> bool = default;
};
enum class LineAlignment { Left,
                           Right,
                           Center };
inline constexpr auto line_alignment(TextAlign align, Direction direction, bool overflow) -> LineAlignment {
    const bool rtl = direction == Direction::Rtl;
    if (overflow || align == TextAlign::Start || align == TextAlign::Justify)
        return rtl ? LineAlignment::Right : LineAlignment::Left;
    if (align == TextAlign::End)
        return rtl ? LineAlignment::Left : LineAlignment::Right;
    if (align == TextAlign::Center)
        return LineAlignment::Center;
    return align == TextAlign::Right ? LineAlignment::Right : LineAlignment::Left;
}
enum class IntrinsicWidth { MinContent,
                            MaxContent };
struct TextLineBand {
    Scalar bottom, left, right;
    auto operator==(const TextLineBand &) const -> bool = default;
};
struct TextRequest {
    ref<str> text;
    TextStyle style;
    Scalar width {}, line_height {}, text_indent {};
    TextAlign alignment { TextAlign::Start };
    WhiteSpace white_space { WhiteSpace::Normal };
    Direction direction { Direction::Auto };
    slice<TextSpan> spans;
    slice<InlineImage> images;
    slice<LinkRange> links;
    slice<InlineRange> inlines;
    slice<InlineSpace> spaces;
    bool intrinsic {};
    bool editable {};
    Index cursor {};
    TextRange selection;
    IntrinsicWidth intrinsic_width { IntrinsicWidth::MaxContent };
    TextOverflow text_overflow { TextOverflow::Clip };
    bool primary_font_metrics {};
    slice<TextLineBand> line_bands;
    OverflowWrap overflow_wrap { OverflowWrap::Normal };
    bool trailing_empty_line {};
    Index max_lines {};
    ref<str> language { "und"_str };

    auto emergency_wrap() const -> bool {
        return overflow_wrap == OverflowWrap::Anywhere ||
               (overflow_wrap == OverflowWrap::BreakWord && !intrinsic);
    }
    auto operator==(const TextRequest &) const -> bool = default;
};
struct TextBox {
    Index index;
    Rect bounds;
};
struct ParagraphLayout {
    Size size;
    Option<rstd::sync::Arc<dyn<rstd::any::Any>>> data;
    Vec<TextBox> images, links, inlines;
    // Paragraph-local coordinates. The backend returns a UTF-8 grapheme boundary.
    auto (*hit)(const ParagraphLayout &, Point) -> Option<Index> {};
    auto (*word)(const ParagraphLayout &, Index) -> Option<TextRange> {};
    Option<Rect> caret;
    Vec<Rect> selection;
    Option<Rect> clip;
    Option<Scalar> last_baseline;
    // Size, clip and the backend data stay in paragraph coordinates.
    Scalar paint_scale { 1 };
    Scalar average_char_width {}, max_char_width {}, zero_width {};
    Option<Rect> ink;
    bool glyph_mask {};
};

struct TextBackend {
    template <class Self, class Delegate = void>
    struct Api {
        using Trait = TextBackend;
        auto layout(const TextRequest &request) const -> Result<ParagraphLayout, Error> {
            return rstd::trait_call<0>(this, request);
        }
    };
    template <class T>
    using Funcs = rstd::TraitFuncs<&T::layout>;
};

struct ImageGradientPaint {
    Point start, end;
    slice<ImageGradient::Stop> stops;
    Color current;
    Scalar radius {};
};
using LinearGradientPaint = ImageGradientPaint;
struct ImagePaint {
    // Normalized source rectangle, relative to the decoded image.
    Rect crop { 0, 0, 1, 1 };
    ImageRendering rendering { ImageRendering::Auto };
    Scalar opacity { 1 };
    Option<NodeHandle> local;
    Option<ImageGradientPaint> gradient;
    bool mask {};
    bool reversed {};
    Option<Rect> vector_viewport;
};

struct CornerRadius {
    Scalar x, y;
    constexpr CornerRadius(Scalar both = 0) : x(both), y(both) {}
    constexpr CornerRadius(Scalar x, Scalar y) : x(x), y(y) {}
    auto operator==(const CornerRadius &) const -> bool = default;
    explicit operator bool() const { return x > 0 && y > 0; }
    auto scaled(Scalar factor) const -> CornerRadius { return { x * factor, y * factor }; }
};

struct CornerRadii {
    CornerRadius top_left, top_right, bottom_right, bottom_left;
    constexpr CornerRadii(Scalar all = 0) : CornerRadii(all, all, all, all) {}
    constexpr CornerRadii(CornerRadius tl, CornerRadius tr, CornerRadius br, CornerRadius bl)
        : top_left(tl), top_right(tr), bottom_right(br), bottom_left(bl) {}
    auto operator==(const CornerRadii &) const -> bool = default;
    explicit operator bool() const { return top_left || top_right || bottom_right || bottom_left; }
    auto circular() const -> bool {
        return top_left.x == top_left.y && top_right.x == top_right.y && bottom_right.x == bottom_right.y && bottom_left.x == bottom_left.y;
    }
    auto uniform() const -> bool { return *this == CornerRadii(top_left.x); }
    auto scaled(Scalar scale) const -> CornerRadii {
        if (scale < 0)
            return { bottom_right.scaled(-scale), bottom_left.scaled(-scale), top_left.scaled(-scale), top_right.scaled(-scale) };
        return { top_left.scaled(scale), top_right.scaled(scale), bottom_right.scaled(scale), bottom_left.scaled(scale) };
    }
    auto normalized(Rect bounds) const -> CornerRadii;
    auto spread(Size size, Scalar left, Scalar top, Scalar right, Scalar bottom) const -> CornerRadii;
    auto inner(Rect box, Rect inside) const -> CornerRadii;
};

struct SolidBorder {
    struct Segment {
        Point outer_start, outer_end, inner_end, inner_start;
    };
    Rect bounds;
    Option<Rect> clip;
    Color color;
    Scalar width;
    CornerRadii radius;
    unsigned sides; // Clockwise bits starting at the top.
    Option<Segment> segment;
};
using RoundedBorder = SolidBorder;
struct BoxTransform {
    Point offset;
    LinearTransform linear;
    static auto from_bounds(Rect bounds, Scalar scale) -> BoxTransform {
        return { scale < 0 ? Point { bounds.x + bounds.width, bounds.y + bounds.height } : Point { bounds.x, bounds.y },
                 { scale, 0, 0, scale } };
    }
    auto identity() const -> bool { return !offset.x && !offset.y && linear.identity(); }
    auto invertible() const -> bool { return linear.invertible(); }
    auto magnitude() const -> Scalar { return f64(linear.determinant()).abs().sqrt().to_primitive(); }
    auto map(Point p) const -> Point {
        const auto v = linear.map(p);
        return { offset.x + v.x, offset.y + v.y };
    }
    auto inverse() const -> BoxTransform;
    auto unmap(Point p) const -> Point {
        const auto x = p.x - offset.x, y = p.y - offset.y;
        if (linear.uniform() && linear.a)
            return { x / linear.a, y / linear.a };
        const auto det = linear.determinant();
        if (!linear.invertible())
            return {};
        return { (linear.d * x - linear.c * y) / det, (linear.a * y - linear.b * x) / det };
    }
    auto map_rect(Rect r) const -> Rect;
    auto unmap_rect(Rect r) const -> Rect { return inverse().map_rect(r); }
    auto compose(BoxTransform inner) const -> BoxTransform { return { map(inner.offset), linear.compose(inner.linear) }; }
};
struct TransformedRect {
    Rect local;
    BoxTransform mapping;
    void translate(Point delta) {
        mapping.offset.x += delta.x;
        mapping.offset.y += delta.y;
    }
};
struct RoundedClip {
    Rect bounds;
    CornerRadii radius;
    BoxTransform mapping {};
    auto contains(Point point) const -> bool;
};
struct PaintedBackdrop {
    RoundedClip box;
    Option<Rect> clip;
    Scalar sigma;
    Scalar opacity;
};
struct PaintedFilters {
    slice<FilterOperation> operations;
    LinearTransform linear;
    Color current;
    Option<Rect> clip;
};
struct PaintedShadow {
    RoundedClip box, caster;
    Rect ink;
    Option<Rect> clip;
    Color color;
    Scalar sigma;
    bool inset;
};
struct PaintSink {
    template <class Self, class Delegate = void>
    struct Api {
        using Trait = PaintSink;
        void fill(Rect rect, Color color, Scalar radius = 0) const { rstd::trait_call<0>(this, rect, color, radius); }
        void text(const ParagraphLayout &paragraph, Point point) const { rstd::trait_call<1>(this, paragraph, point); }
        void image(ref<str> source, Rect rect, ImagePaint paint) const { rstd::trait_call<2>(this, source, rect, paint); }
    };
    template <class T>
    using Funcs = rstd::TraitFuncs<&T::fill, &T::text, &T::image>;
};

struct LinkBox {
    String target;
    Rect bounds;
    NodeId id { no_node };
    Option<Rect> clip;
    bool pointer_events { true };
    Index rounded_clip { no_node };
    Option<Box<TransformedRect>> transformed;
};
struct ScrollOffset {
    NodeHandle node;
    Scalar top;
    Scalar left {};
};
enum class ScrollAlign { Start,
                         Center,
                         End,
                         Nearest,
                         CenterIfNeeded };
struct ScrollIntoView {
    ScrollAlign block { ScrollAlign::Start }, inline_axis { ScrollAlign::Nearest };
    bool nearest_container {};
};
auto clamp_scroll_offset(Point offset, Size content, Size port) -> Point;
auto clamp_scroll_offset(Point offset, Size content, Size port, const ComputedStyle &style) -> Point;
struct BoxGeometry {
    // The padding box is visual. Layout dimensions and scroll offsets are unscaled.
    Rect padding_box;
    Point layout_origin;
    Scalar scroll_height, scroll_top;
    Size content_size;
    Point content_offset;
    Size border_size, padding_size;
    Point border;
    BoxTransform padding_mapping;
    Scalar scroll_width {}, scroll_left {};
    auto padding_transform() const -> BoxTransform { return padding_mapping; }
    auto content_transform() const -> BoxTransform { return padding_mapping.compose({ content_offset }); }
    auto content_box() const -> Rect {
        return content_transform().map_rect({ 0, 0, content_size.width, content_size.height });
    }
};
struct LinkOccurrence {
    NodeId id;
    String label;
    Vec<Index> boxes; // Indices into Layout::links().
};
class Layout {
    struct Box {
        NodeId id;
        Rect bounds;
        Point border {};
        Point trailing {};
        BoxTransform transform {};
        Size content_size {};
        Point content_offset {};
        Scalar scroll_height {}, scroll_top {}, scroll_width {}, scroll_left {};
        Option<Rect> clip;
        bool pointer_events { true };
        bool shared_borders {};
        bool viewport_fixed {};
        Index sticky { no_node };
        Option<Scalar> last_baseline;
        Option<Scalar> first_baseline;
        enum class HitPart { Background,
                             Foreground,
                             Frame };
        HitPart hit_part { HitPart::Background };
        NodeId hit_group { no_node };
        auto visual_bounds() const -> Rect { return transform.map_rect(bounds); }
        auto geometry() const -> BoxGeometry;
        CornerRadii radius;
        Index rounded_clip { no_node }, overflow_clip { no_node };
        Scalar summary_height {};
    };
    enum class Kind { Fill,
                      Shadow,
                      Backdrop,
                      Filter,
                      Background,
                      Border,
                      Segment,
                      Dashed,
                      Dotted,
                      Text,
                      Image,
                      InlineSvg,
                      Mask,
                      Frame };
    struct GlyphRun {
        rstd::sync::Arc<ParagraphLayout> paragraph;
        BoxTransform transform;
    };
    struct Draw {
        Kind kind;
        Rect bounds;
        Color color;
        Option<rstd::sync::Arc<ParagraphLayout>> paragraph;
        String source;
        Rect tile;
        BackgroundRepeat repeat { BackgroundRepeat::NoRepeat };
        ImageRendering rendering { ImageRendering::Auto };
        CornerRadii radius;
        NodeId editor { no_node };
        Option<Rect> clip;
        Scalar opacity { 1 };
        Option<NodeHandle> local;
        Option<rstd::sync::Arc<ImageGradient>> gradient;
        bool foreground {};
        unsigned border_sides {};
        Scalar border_width {}, join_start {}, join_end {};
        Scalar scale { 1 };
        Index rounded_clip { no_node };
        usize grouped_draws {};
        Option<rstd::sync::Arc<Shadow>> shadow;
        Scalar backdrop_sigma {};
        Option<rstd::sync::Arc<Vec<GlyphRun>>> text_clip;
        Option<rstd::prelude::Box<TransformedRect>> transformed;
        FilterList filters;
        auto local_transform() const -> BoxTransform { return BoxTransform::from_bounds(transformed ? (*transformed)->local : bounds, scale); }
        auto transform() const -> BoxTransform {
            const auto local = local_transform();
            return transformed ? (*transformed)->mapping.compose(local) : local;
        }
#if LITO_FEAT_INCREMENTAL_STYLE
        auto clone() const -> Draw;
#endif
    };
    Size size_;
#if LITO_FEAT_INTERACTIVE_CONTROLS
    struct PasswordMap {
        NodeId editor;
        Vec<usize> offsets;
        auto display_index(Index source, bool after) const -> Index;
        auto source_index(Index display) const -> Option<Index>;
    };
    Vec<PasswordMap> passwords_;
    Option<usize> caret_draw_;
#endif
    Vec<Draw> draws_;
    Vec<Box> boxes_;
    struct ClipNode {
        RoundedClip shape;
        Index parent { no_node };
    };
    Vec<ClipNode> rounded_clips_;
    auto inside_clips(Index clip, Point point) const -> bool;
    struct StickyPosition {
        struct Axis {
            Scalar start, end, minimum, maximum;
            bool has_start, has_end;
            auto offset(Scalar scroll, Scalar inherited) const -> Scalar;
        };
        Axis x, y;
        Index parent { no_node };
        Point translation {};
        auto offset(Point scroll, Point inherited = {}) const -> Point {
            return { x.offset(scroll.x, inherited.x), y.offset(scroll.y, inherited.y) };
        }
    };
    Vec<StickyPosition> sticky_positions_;
    struct ScrollPosition {
        usize index;
        Point origin, clip;
        Index sticky;
        ScrollPosition(usize index, const auto &position, const Option<Rect> &rect, Index sticky)
            : index(index), origin { position.x, position.y }, clip(rect ? Point { rect->x, rect->y } : Point {}), sticky(sticky) {}
        void apply(auto &position, Option<Rect> &rect, Point scroll) const;
    };
    Vec<ScrollPosition> scrolling_boxes_, scrolling_draws_, scrolling_links_;
    Point root_scroll_ {};
    NodeId viewport_overflow_ { no_node };
    Overflow viewport_overflow_y_ { Overflow::Auto };
    bool layout_on_scroll_ {};
    bool has_fixed_ {};
    Point scroll_extent_ {};
    NodeId modal_ { no_node };
    usize modal_boxes_ {}, modal_links_ {};
    struct NodeBounds {
        Rect layout;
        usize first;
    };
    Vec<Option<NodeBounds>> bounds_;
    usize text_layouts_ {}, paragraph_cache_hits_ {}, measured_cells_ {}, reused_cells_ {};
    void index_bounds(usize first);
    Vec<LinkBox> links_;
    Vec<LinkOccurrence> link_occurrences_;
    auto collect_hits(Point point, Vec<NodeId> *all) const -> Option<NodeId>;
    friend class DocumentLayout;
#if LITO_FEAT_INCREMENTAL_STYLE
    friend class TableCache;
#endif

  public:
    auto is_scroll_container(NodeId id, const ComputedStyle &style) const -> bool {
        return id != viewport_overflow_ && (scrollable(style.overflow_x) || scrollable(style.overflow_y));
    }
    auto allows_vertical_scroll() const -> bool { return viewport_overflow_y_ != Overflow::Hidden && viewport_overflow_y_ != Overflow::Clip; }
    auto scroll_width() const -> Scalar { return scroll_extent_.x; }
    auto scroll_height() const -> Scalar { return scroll_extent_.y; }
    auto has_fixed() const -> bool { return has_fixed_; }
    // Takes the clamped absolute root offset. False leaves the layout unchanged and requires relayout.
    auto set_root_scroll(Point offset) -> bool;
    auto scroll_into_view(const Document &document, slice<ComputedStyle> styles, NodeId target,
                          Size viewport, ScrollIntoView options = {}) const -> Vec<ScrollOffset>;
    auto size() const -> Size { return size_; }
    auto text_layouts() const -> usize { return text_layouts_; }
    auto paragraph_cache_hits() const -> usize { return paragraph_cache_hits_; }
    auto measured_cells() const -> usize { return measured_cells_; }
    auto reused_cells() const -> usize { return reused_cells_; }
    auto links() const [[clang::lifetimebound]] -> slice<LinkBox> { return links_.as_slice(); }
    auto link_occurrences() const [[clang::lifetimebound]] -> slice<LinkOccurrence> {
        return link_occurrences_.as_slice();
    }
    auto link_at(Point point) const [[clang::lifetimebound]] -> Option<ref<str>>;
    // Union of the node's fragments, in document coordinates.
    auto bounds(NodeId id) const -> Option<Rect>;
    auto fragments(NodeId id) const -> Vec<Rect>;
    // Origin of the first fragment's padding edge, in document coordinates.
    auto padding_origin(NodeId id) const -> Option<Point>;
    auto geometry(NodeId id) const -> Option<BoxGeometry>;
    auto overflow_clip_bounds(NodeId id) const -> Option<Rect>;
    auto hit_test(Point point) const -> Option<NodeId>;
    auto hits_default_summary(NodeId id, Point point) const -> bool;
    auto hit_test_all(Point point) const -> Vec<NodeId>;
#if LITO_FEAT_INTERACTIVE_CONTROLS
    auto text_offset(NodeId id, Point point) const -> Option<Index>;
    auto text_range(NodeId id, Point point, bool word) const -> Option<TextRange>;
    auto caret() const -> Option<Rect>;
#endif
    // Content box, visible clip and cumulative opacity in parent document coordinates.
    using FramePaint = dyn<rstd::Fn<void(NodeHandle, Rect, Rect, Scalar)>>;
    using BorderPaint = dyn<rstd::Fn<void(const SolidBorder &)>>;
    using BackdropPaint = dyn<rstd::Fn<void(const PaintedBackdrop &)>>;
    using ShadowPaint = dyn<rstd::Fn<void(const PaintedShadow &)>>;
    using SnapBackground = dyn<rstd::Fn<Rect(Rect)>>;
    enum class MaskOp { BeginLayer,
                        BeginMask,
                        EndLayer };
    using MaskPaint = dyn<rstd::Fn<void(MaskOp)>>;
    struct FilterPaint {
        using Push = dyn<rstd::Fn<void(const PaintedFilters &)>>;
        using Pop = dyn<rstd::Fn<void()>>;
        ref<Push> push;
        ref<Pop> pop;
    };
    struct ClipPaint {
        using Push = dyn<rstd::Fn<void(const RoundedClip &)>>;
        using Pop = dyn<rstd::Fn<void()>>;
        using PushTransform = dyn<rstd::Fn<void(const BoxTransform &, Option<Rect>)>>;
        ref<Push> push;
        ref<Pop> pop;
        Option<ref<PushTransform>> push_transform;
    };
    void paint(ref<dyn<PaintSink>> sink, Option<Rect> viewport = {}, Option<ref<FramePaint>> frames = {},
               Option<ref<BorderPaint>> borders = {}, Option<ClipPaint> clips = {}, Option<ref<MaskPaint>> masks = {},
               Option<ref<SnapBackground>> snap_background = {}, Option<ref<ShadowPaint>> shadows = {},
               Option<ref<BackdropPaint>> backdrops = {}, Option<FilterPaint> filters = {}) const;
};

// Retains paragraph measurements from the last layout. Clear when fonts or the text backend change.
class ParagraphCache {
    struct Entry {
        TextRequest request;
        Vec<String> strings;
        Vec<TextSpan> spans;
        Vec<Vec<Shadow>> shadows;
        Vec<Vec<FontFeature>> font_features;
        Vec<Vec<FontVariation>> font_variations;
        Vec<InlineImage> images;
        Vec<LinkRange> links;
        Vec<InlineRange> inlines;
        Vec<InlineSpace> spaces;
        Vec<TextLineBand> line_bands;
        rstd::sync::Arc<ParagraphLayout> result;
        usize bytes;
        bool used { true };
        Entry(const TextRequest &, const rstd::sync::Arc<ParagraphLayout> &, usize, usize);
    };
    using Variants = Vec<Box<Entry>>;
    rstd::collections::HashMap<NodeId, Variants> entries_;
    usize bytes_ {};
    auto lookup(NodeId, const TextRequest &) -> Option<rstd::sync::Arc<ParagraphLayout>>;
    void remember(NodeId, const TextRequest &, const rstd::sync::Arc<ParagraphLayout> &);
#if LITO_FEAT_INCREMENTAL_STYLE
    void keep(NodeId);
#endif
    void finish();
    friend class DocumentLayout;

  public:
    void clear();
};

enum class ImageSizing { Natural,
                         DefaultObject,
                         RatioOnly };

struct ImageDimensions {
    Option<Size> size;
    ImageSizing sizing { ImageSizing::Natural };
};

struct InlinePlaceholder {
    Size size;
    Scalar baseline;
};

// A placeholder reserves Layout::bounds for a child painted by the host.
struct InlineContent {
    enum class Kind { Text,
                      Placeholder,
                      Paragraph };
    using Value = rstd::Choice<rstd::choice_case<Kind::Text, void>,
                               rstd::choice_case<Kind::Placeholder, InlinePlaceholder>,
                               rstd::choice_case<Kind::Paragraph, rstd::sync::Arc<ParagraphLayout>>>;
    ref<str> text;
    Value value;

    explicit InlineContent(ref<str> text) : text(text), value(Value::with<Kind::Text>()) {}
    InlineContent(ref<str> text, InlinePlaceholder box)
        : text(text), value(Value::with<Kind::Placeholder>(box)) {}
    InlineContent(ref<str> text, rstd::sync::Arc<ParagraphLayout> paragraph)
        : text(text), value(Value::with<Kind::Paragraph>(rstd::move(paragraph))) {}
};

struct LayoutOptions {
    using InlineMeasure = dyn<rstd::Fn<Option<InlineContent>(NodeId, const TextStyle &, Scalar)>>;
    using ImageSize = dyn<rstd::Fn<Option<Size>(ref<str>)>>;
    using SvgSize = dyn<rstd::Fn<ImageDimensions(NodeId)>>;
    using ImageWithoutNaturalSize = dyn<rstd::Fn<bool(ref<str>)>>;
    using ImageSizingQuery = dyn<rstd::Fn<ImageSizing(ref<str>)>>;
    Option<ref<ImageSize>> image_size;
    Option<ref<ImageWithoutNaturalSize>> image_without_natural_size;
    Option<ref<ImageSizingQuery>> image_sizing;
    Option<ref<SvgSize>> svg_size;
    bool inline_boxes { true };
    // Suppress editing geometry and popups even in a build with interactive controls.
    bool static_controls {};
    Scalar viewport_height {};
    NodeId canvas_background { no_node };
    NodeId viewport_overflow { no_node };
    NodeId focus { no_node };
#if LITO_FEAT_INTERACTIVE_CONTROLS
    TextRange selection;
    NodeId open_select { no_node };
    NodeId highlighted_option { no_node };
#endif
    Scalar scroll_y {};
#if LITO_FEAT_INTERACTIVE_CONTROLS
    Option<ref<str>> editing_text;
#endif
    ParagraphCache *paragraphs {};
    slice<ScrollOffset> scroll_offsets {};
    Scalar scroll_x {};
    Option<ref<InlineMeasure>> inline_measure;
};

#if LITO_FEAT_INCREMENTAL_STYLE
// Retains local table cell fragments. Clear when fonts or the text backend change.
class TableCache {
    struct Cell {
        NodeHandle handle;
        rstd::uint64_t revision;
        Scalar width, height;
        Option<Scalar> containing_height;
        Index depth;
        bool inline_boxes, used;
        Scalar natural_height;
        usize decoration_count;
        Vec<Layout::Box> boxes;
        Vec<Layout::Draw> draws;
    };
    NodeId canvas_ { no_node };
    Vec<Option<Box<Cell>>> cells_;
    friend class DocumentLayout;

  public:
    void clear();
    // Call StyleCache::update first, including invalidate() for changed text nodes.
    auto layout(const Document &document, const StyleCache &styles, Scalar width, ref<dyn<TextBackend>> text,
                LayoutOptions options = {}) -> Result<Layout, Error>;
};
#endif

auto layout(const Document &document, slice<ComputedStyle> styles, Scalar width, ref<dyn<TextBackend>> text,
            LayoutOptions options = {})
    -> Result<Layout, Error>;
} // namespace veccss
