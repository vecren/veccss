export module veccss:css;
import :model;
using namespace rstd::prelude;

export namespace veccss {
enum class StyleOrigin { UserAgent,
                         Author };
enum class Display { None,
                     Inline,
                     Block,
                     Flex,
                     ListItem,
                     Table,
                     TableRowGroup,
                     TableRow,
                     TableCell,
                     TableCaption };
enum class LengthUnit { Px,
                        Em,
                        Rem,
                        Percent,
                        Auto };
enum class BoxPosition { Static, Relative, Absolute };
enum class BorderStyle { None, Solid, Dashed };
enum class FloatSide { None, Left, Right };
enum class FlexDirection { Row, Column };
enum class FlexAlign { Start, End, Center, Stretch, SpaceBetween, SpaceAround, SpaceEvenly };
enum class WhiteSpace { Normal,
                        Pre,
                        NoWrap,
                        PreWrap };
enum class TextAlign { Start,
                       End,
                       Left,
                       Right,
                       Center,
                       Justify };
enum class Direction { Auto,
                       Ltr,
                       Rtl };
enum class VerticalAlign { Baseline,
                           Middle,
                           Top,
                           Bottom,
                           Sub,
                           Super };
enum class ObjectFit { Fill,
                       Contain,
                       Cover,
                       None,
                       ScaleDown };
enum class ImageRendering { Auto, CrispEdges, Pixelated };
enum class BackgroundRepeat { Repeat, RepeatX, RepeatY, NoRepeat };
enum class ListStyle { None,
                       Disc,
                       Circle,
                       Square,
                       Decimal,
                       LowerAlpha,
                       UpperAlpha,
                       LowerRoman,
                       UpperRoman };

struct Length {
    Scalar value {};
    LengthUnit unit { LengthUnit::Px };
    auto operator==(const Length &) const -> bool = default;
};
struct Edges {
    Length top, right, bottom, left;
};
struct ObjectPosition {
    struct Axis {
        Length offset { 50, LengthUnit::Percent };
        bool from_end {};
    };
    Axis x, y;
};
struct BackgroundSize {
    ObjectFit fit { ObjectFit::None };
    Length width { 0, LengthUnit::Auto }, height { 0, LengthUnit::Auto };
};
struct FlexStyle {
    FlexDirection direction { FlexDirection::Row };
    bool wrap {};
    FlexAlign justify { FlexAlign::Start }, align { FlexAlign::Stretch };
    Length row_gap, column_gap;
    Scalar grow {}, shrink { 1 };
    Length basis { 0, LengthUnit::Auto };
};
struct ComputedStyle {
    Display display { Display::Inline };
    bool border_box {};
    BoxPosition position { BoxPosition::Static };
    FloatSide floating { FloatSide::None };
    Edges inset { { 0, LengthUnit::Auto }, { 0, LengthUnit::Auto }, { 0, LengthUnit::Auto }, { 0, LengthUnit::Auto } };
    int z_index {};
    FlexStyle flex;
    Color color { 0, 0, 0, 255 }, background {}, border_color { 0, 0, 0, 255 };
    Edges margin {}, padding {}, border_width {};
    BorderStyle border_style[4] {};
    Length border_radius;
    Length width { 0, LengthUnit::Auto }, height { 0, LengthUnit::Auto };
    Option<Length> max_width;
    Length min_height;
    Option<Scalar> aspect_ratio;
    ObjectFit object_fit { ObjectFit::Fill };
    ObjectPosition object_position;
    ImageRendering image_rendering { ImageRendering::Auto };
    String background_image;
    BackgroundSize background_size;
    ObjectPosition background_position { { {} }, { {} } };
    BackgroundRepeat background_repeat { BackgroundRepeat::Repeat };
    Length text_indent;
    String font_family;
    Scalar font_size { 16 }, line_height {};
    unsigned font_weight { 400 };
    bool italic {}, underline {}, strike {};
    WhiteSpace white_space { WhiteSpace::Normal };
    TextAlign text_align { TextAlign::Start };
    Direction direction { Direction::Auto };
    VerticalAlign vertical_align { VerticalAlign::Baseline };
    ListStyle list_style { ListStyle::Disc };
};

class StyleSheet {
    struct State;
    Box<State> state_;
    explicit StyleSheet(Box<State> state);
    friend auto compute_styles(const Document &, slice<StyleSheet>, Option<Scalar>) -> Result<Vec<ComputedStyle>, Error>;

  public:
    ~StyleSheet();
    StyleSheet(StyleSheet &&) noexcept;
    auto operator=(StyleSheet &&) noexcept -> StyleSheet &;
    using ResolveUrl = dyn<rstd::Fn<Option<String>(ref<str>)>>;
    static auto parse(ref<str> css, StyleOrigin origin = StyleOrigin::Author, Option<ref<ResolveUrl>> resolve_url = {})
        -> Result<StyleSheet, Error>;
};

auto query_selector(const Document &document, NodeId scope, ref<str> selector) -> Option<NodeId>;
auto query_selector_all(const Document &document, NodeId scope, ref<str> selector) -> Vec<NodeId>;
auto matches_selector(const Document &document, NodeId id, ref<str> selector) -> bool;
auto compute_styles(const Document &document, slice<StyleSheet> sheets, Option<Scalar> viewport_width = {}) -> Result<Vec<ComputedStyle>, Error>;
} // namespace veccss
