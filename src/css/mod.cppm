export module veccss:css;
import :model;
using namespace rstd::prelude;

export namespace veccss {
enum class StyleOrigin { UserAgent,
                         Author };
enum class Display { None,
                     Inline,
                     Block,
                     ListItem,
                     Table,
                     TableRowGroup,
                     TableRow,
                     TableCell,
                     TableCaption };
enum class LengthUnit { Px,
                        Em,
                        Percent,
                        Auto };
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
struct ComputedStyle {
    Display display { Display::Inline };
    Color color { 0, 0, 0, 255 }, background {}, border_color { 0, 0, 0, 255 };
    Edges margin {}, padding {}, border_width {};
    Length width { 0, LengthUnit::Auto }, height { 0, LengthUnit::Auto };
    Option<Length> max_width;
    Option<Scalar> aspect_ratio;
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
    friend auto compute_styles(const Document &, slice<StyleSheet>) -> Result<Vec<ComputedStyle>, Error>;

  public:
    ~StyleSheet();
    StyleSheet(StyleSheet &&) noexcept;
    auto operator=(StyleSheet &&) noexcept -> StyleSheet &;
    static auto parse(ref<str> css, StyleOrigin origin = StyleOrigin::Author) -> Result<StyleSheet, Error>;
};

auto query_selector(const Document &document, NodeId scope, ref<str> selector) -> Option<NodeId>;
auto compute_styles(const Document &document, slice<StyleSheet> sheets) -> Result<Vec<ComputedStyle>, Error>;
} // namespace veccss
