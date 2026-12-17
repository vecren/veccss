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
struct InlineImage {
    TextRange range;
    ref<str> source;
    Size size;
    VerticalAlign vertical_align { VerticalAlign::Baseline };
    NodeId id { no_node };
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
};
struct TextBox {
    Index index;
    Rect bounds;
};
struct ParagraphLayout {
    Size size;
    Option<rstd::sync::Arc<dyn<rstd::any::Any>>> data;
    Vec<TextBox> images, links;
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

struct PaintSink {
    template <class Self, class Delegate = void>
    struct Api {
        using Trait = PaintSink;
        void fill(Rect rect, Color color) const { rstd::trait_call<0>(this, rect, color); }
        void text(const ParagraphLayout &paragraph, Point point) const { rstd::trait_call<1>(this, paragraph, point); }
        void image(ref<str> source, Rect rect) const { rstd::trait_call<2>(this, source, rect); }
    };
    template <class T>
    using Funcs = rstd::TraitFuncs<&T::fill, &T::text, &T::image>;
};

struct LinkBox {
    String target;
    Rect bounds;
    NodeId id { no_node };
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
    };
    enum class Kind { Fill,
                      Text,
                      Image };
    struct Draw {
        Kind kind;
        Rect bounds;
        Color color;
        Option<ParagraphLayout> paragraph;
        String source;
    };
    Size size_;
    Vec<Draw> draws_;
    Vec<Box> boxes_;
    Vec<LinkBox> links_;
    Vec<LinkOccurrence> link_occurrences_;
    friend class DocumentLayout;

  public:
    auto size() const -> Size { return size_; }
    auto links() const [[clang::lifetimebound]] -> slice<LinkBox> { return links_.as_slice(); }
    auto link_occurrences() const [[clang::lifetimebound]] -> slice<LinkOccurrence> {
        return link_occurrences_.as_slice();
    }
    auto link_at(Point point) const [[clang::lifetimebound]] -> Option<ref<str>>;
    // Border boxes of block elements and placed images, in document coordinates.
    auto bounds(NodeId id) const -> Option<Rect>;
    auto hit_test(Point point) const -> Option<NodeId>;
    void paint(ref<dyn<PaintSink>> sink, Option<Rect> viewport = {}) const;
};

auto layout(const Document &document, slice<ComputedStyle> styles, Scalar width, ref<dyn<TextBackend>> text)
    -> Result<Layout, Error>;
} // namespace veccss
