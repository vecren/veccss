export module veccss:layout;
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
    auto operator==(const TextStyle &) const -> bool = default;
};
struct TextSpan {
    TextRange range;
    TextStyle style;
};
struct LinkRange {
    TextRange range;
    ref<str> target;
    NodeId id { no_node };
};
struct InlineRange {
    TextRange range;
    NodeId id { no_node };
};
struct InlineSpace {
    TextRange range;
    Scalar advance;
};
struct InlineImage {
    TextRange range;
    ref<str> source;
    Size size;
    VerticalAlign vertical_align { VerticalAlign::Baseline };
    NodeId id { no_node };
    Option<Scalar> baseline;
    auto ascent() const -> Scalar { return baseline ? *baseline : size.height; }
};
enum class LineAlignment { Left, Right, Center };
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
enum class IntrinsicWidth { MinContent, MaxContent };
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

struct LinearGradientPaint {
    Point start, end;
    slice<LinearGradient::Stop> stops;
    Color current;
};
struct ImagePaint {
    // Normalized source rectangle, relative to the decoded image.
    Rect crop { 0, 0, 1, 1 };
    ImageRendering rendering { ImageRendering::Auto };
    Scalar opacity { 1 };
    Option<NodeHandle> local;
    Option<LinearGradientPaint> gradient;
};

struct RoundedBorder {
    Rect bounds;
    Option<Rect> clip;
    Color color;
    Scalar width, radius;
    unsigned sides; // Clockwise bits starting at the top.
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
};
struct ScrollOffset {
    NodeHandle node;
    Scalar top;
};
struct BoxGeometry {
    Rect padding_box;
    Point layout_origin;
    Scalar scroll_height, scroll_top;
    Size content_size;
    Point content_offset;
    auto content_box() const -> Rect {
        return { padding_box.x + content_offset.x, padding_box.y + content_offset.y, content_size.width, content_size.height };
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
        Point trailing {}, visual_offset {};
        Size content_size {};
        Point content_offset {};
        Scalar scroll_height {}, scroll_top {};
        Option<Rect> clip;
        bool pointer_events { true };
        bool shared_borders {};
        Option<Scalar> last_baseline;
        enum class HitPart { Background, Foreground, Frame };
        HitPart hit_part { HitPart::Background };
        NodeId hit_group { no_node };
        auto geometry() const -> BoxGeometry;
    };
    enum class Kind { Fill,
                      Border,
                      Dashed,
                      Dotted,
                      Text,
                      Image,
                      Frame };
    struct Draw {
        Kind kind;
        Rect bounds;
        Color color;
        Option<rstd::sync::Arc<ParagraphLayout>> paragraph;
        String source;
        Rect tile;
        BackgroundRepeat repeat { BackgroundRepeat::NoRepeat };
        ImageRendering rendering { ImageRendering::Auto };
        Scalar radius {};
        NodeId editor { no_node };
        Option<Rect> clip;
        Scalar opacity { 1 };
        Option<NodeHandle> local;
        Option<rstd::sync::Arc<LinearGradient>> gradient;
        bool foreground {};
        unsigned border_sides {};
        Scalar border_width {};
        auto clone() const -> Draw {
            return { kind, bounds, color, paragraph.clone(), source.clone(), tile, repeat, rendering, radius, editor, clip, opacity,
                     local, gradient.clone(), foreground, border_sides, border_width };
        }
    };
    Size size_;
    struct PasswordMap {
        NodeId editor;
        Vec<usize> offsets;
        auto display_index(Index source, bool after) const -> Index;
        auto source_index(Index display) const -> Option<Index>;
    };
    Vec<PasswordMap> passwords_;
    Vec<Draw> draws_;
    Vec<Box> boxes_;
    bool has_fixed_ {};
    Scalar scroll_height_ {};
    NodeId modal_ { no_node };
    usize modal_boxes_ {}, modal_links_ {};
    Vec<Option<Rect>> bounds_;
    usize text_layouts_ {}, measured_cells_ {}, reused_cells_ {};
    void index_bounds(usize first);
    Vec<LinkBox> links_;
    Vec<LinkOccurrence> link_occurrences_;
    Option<usize> caret_draw_;
    auto collect_hits(Point point, Vec<NodeId> *all) const -> Option<NodeId>;
    friend class DocumentLayout;
    friend class TableCache;

  public:
    auto scroll_height() const -> Scalar { return scroll_height_; }
    auto has_fixed() const -> bool { return has_fixed_; }
    auto size() const -> Size { return size_; }
    auto text_layouts() const -> usize { return text_layouts_; }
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
    auto hit_test(Point point) const -> Option<NodeId>;
    auto hit_test_all(Point point) const -> Vec<NodeId>;
    auto text_offset(NodeId id, Point point) const -> Option<Index>;
    auto text_range(NodeId id, Point point, bool word) const -> Option<TextRange>;
    auto caret() const -> Option<Rect>;
    // Content box, visible clip and cumulative opacity in parent document coordinates.
    using FramePaint = dyn<rstd::Fn<void(NodeHandle, Rect, Rect, Scalar)>>;
    using BorderPaint = dyn<rstd::Fn<void(const RoundedBorder &)>>;
    void paint(ref<dyn<PaintSink>> sink, Option<Rect> viewport = {}, Option<ref<FramePaint>> frames = {},
               Option<ref<BorderPaint>> borders = {}) const;
};

// Retains plain paragraphs from the last layout. Clear when fonts or the text backend change.
class ParagraphCache {
    struct Entry {
        String text, family;
        Vec<String> fallbacks;
        TextStyle style;
        Scalar width, line_height, indent;
        TextAlign alignment;
        WhiteSpace white_space;
        Direction direction;
        Size size;
        Option<rstd::sync::Arc<dyn<rstd::any::Any>>> data;
        bool used;
        Option<Scalar> last_baseline;
    };
    rstd::collections::HashMap<usize, Entry> entries_;
    friend class DocumentLayout;

  public:
    void clear() { entries_.clear(); }
};

struct LayoutOptions {
    using ImageSize = dyn<rstd::Fn<Option<Size>(ref<str>)>>;
    using SvgSize = dyn<rstd::Fn<Option<Size>(NodeId)>>;
    using ImageWithoutNaturalSize = dyn<rstd::Fn<bool(ref<str>)>>;
    Option<ref<ImageSize>> image_size;
    Option<ref<ImageWithoutNaturalSize>> image_without_natural_size;
    Option<ref<SvgSize>> svg_size;
    bool inline_boxes { true };
    Scalar viewport_height {};
    NodeId canvas_background { no_node };
    NodeId focus { no_node };
    TextRange selection;
    NodeId open_select { no_node };
    NodeId highlighted_option { no_node };
    Scalar scroll_y {};
    Option<ref<str>> editing_text;
    ParagraphCache *paragraphs {};
    slice<ScrollOffset> scroll_offsets {};
};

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
    void clear() { cells_.clear(); }
    // Call StyleCache::update first, including invalidate() for changed text nodes.
    auto layout(const Document &document, const StyleCache &styles, Scalar width, ref<dyn<TextBackend>> text,
                LayoutOptions options = {}) -> Result<Layout, Error>;
};

auto layout(const Document &document, slice<ComputedStyle> styles, Scalar width, ref<dyn<TextBackend>> text,
            LayoutOptions options = {})
    -> Result<Layout, Error>;
} // namespace veccss
