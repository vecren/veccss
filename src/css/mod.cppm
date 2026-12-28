export module veccss:css;
import :model;
import rstd;
using namespace rstd::prelude;

namespace veccss::css {
class RuleIndex;
class InlineCache;
struct KeyframeBlock;
enum class RuleType : unsigned { Style = 1,
                                 Import = 3,
                                 Media = 4,
                                 FontFace = 5,
                                 Keyframes = 7,
                                 Supports = 12 };
}

export namespace veccss {
enum class StyleOrigin { UserAgent,
                         Author };
enum class Display { None,
                     Contents,
                     Inline,
                     InlineBlock,
                     InlineFlex,
                     InlineGrid,
                     Block,
                     Flex,
                     Grid,
                     ListItem,
                     InlineTable,
                     Table,
                     TableHeaderGroup,
                     TableFooterGroup,
                     TableRowGroup,
                     TableRow,
                     TableCell,
                     TableColumnGroup,
                     TableColumn,
                     TableCaption };
enum class LengthUnit { Px,
                        Em,
                        Rem,
                        Vw,
                        Vh,
                        Cqw,
                        Cqh,
                        Percent,
                        Auto,
                        MinContent,
                        MaxContent,
                        FitContent };
enum class BoxPosition { Static,
                         Relative,
                         Sticky,
                         Absolute,
                         Fixed };

constexpr auto out_of_flow(BoxPosition position) -> bool {
    return position == BoxPosition::Absolute || position == BoxPosition::Fixed;
}
enum class Overflow { Visible,
                      Clip,
                      Hidden,
                      Scroll,
                      Auto };
constexpr auto scrollable(Overflow overflow) -> bool {
    return overflow != Overflow::Visible && overflow != Overflow::Clip;
}
enum class TextOverflow { Clip,
                          Ellipsis };
enum class Visibility { Visible,
                        Hidden,
                        Collapse };
enum class BorderStyle { None,
                         Solid,
                         Dashed,
                         Dotted,
                         Hidden,
                         Inset,
                         Outset };
enum class FloatSide { None,
                       Left,
                       Right };
enum class ClearSide { None,
                       Left,
                       Right,
                       Both,
                       InlineStart,
                       InlineEnd };
enum class FlexDirection { Row,
                           Column,
                           RowReverse,
                           ColumnReverse };
enum class FlexAlign { Start,
                       End,
                       SelfStart,
                       SelfEnd,
                       Center,
                       Stretch,
                       SpaceBetween,
                       SpaceAround,
                       SpaceEvenly };
enum class OverflowWrap { Normal,
                          BreakWord,
                          Anywhere };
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
enum class WritingMode { HorizontalTb,
                         VerticalRl,
                         VerticalLr };
enum class Direction { Auto,
                       Ltr,
                       Rtl };
enum class ContainerType { Normal,
                           InlineSize,
                           Size };
struct WritingDirection {
    WritingMode mode;
    Direction direction;
    auto vertical() const -> bool { return mode != WritingMode::HorizontalTb; }
    auto reversed(bool horizontal) const -> bool {
        return horizontal == vertical() ? mode == WritingMode::VerticalRl : direction == Direction::Rtl;
    }
};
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
enum class ImageRendering { Auto,
                            CrispEdges,
                            Pixelated };
enum class BackgroundRepeat { Repeat,
                              RepeatX,
                              RepeatY,
                              NoRepeat };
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
    struct Expression;
    Scalar value {};
    LengthUnit unit { LengthUnit::Px };

  private:
    // A percentage can carry a pixel offset or an expression requiring its basis.
    using SharedExpression = rstd::sync::Arc<Expression>;
    bool calculated_ {};
    union {
        Scalar offset_;
        SharedExpression expression_;
    };
    explicit Length(SharedExpression expression);
    void copy_expression(const Length &other);
    void drop_expression();
    auto same_expression(const Length &other) const -> bool;
    auto evaluate(Scalar basis, Scalar font) const -> Scalar;

  public:
    constexpr Length(Scalar amount = 0, LengthUnit type = LengthUnit::Px, Scalar offset = 0) : value(amount), unit(type), offset_(offset) {}
    constexpr Length(const Length &other) : value(other.value), unit(other.unit), calculated_(other.calculated_), offset_ {} {
        if (calculated_)
            copy_expression(other);
        else
            offset_ = other.offset_;
    }
    constexpr auto operator=(const Length &other) -> Length & {
        if (this != &other) {
            this->~Length();
            rstd::construct_at(this, other);
        }
        return *this;
    }
    constexpr ~Length() {
        if (calculated_)
            drop_expression();
    }
    auto clone() const -> Length { return *this; }
    auto has_percentage() const -> bool;
    auto computed_value() const -> String;
    auto interpolate(const Length &other, Scalar progress) const -> Length;
    auto combine(const Length &other, Scalar left, Scalar right) const -> Length;
    constexpr auto is_simple() const -> bool { return !calculated_ && offset_ == 0; }
    constexpr auto is_intrinsic() const -> bool { return unit == LengthUnit::MinContent || unit == LengthUnit::MaxContent || unit == LengthUnit::FitContent; }
    constexpr auto operator==(const Length &other) const -> bool {
        return unit == other.unit && value == other.value && calculated_ == other.calculated_ &&
               (calculated_ ? same_expression(other) : offset_ == other.offset_);
    }
    constexpr auto used(Scalar basis, Scalar font, Scalar automatic = 0) const -> Scalar {
        switch (unit) {
        case LengthUnit::Px:
            return value;
        case LengthUnit::Em:
            return value * font;
        case LengthUnit::Rem:
            return value * 16;
        case LengthUnit::Percent:
            return calculated_ ? evaluate(basis, font) : basis * value / 100 + offset_;
        case LengthUnit::Vw:
        case LengthUnit::Vh:
        case LengthUnit::Cqw:
        case LengthUnit::Cqh:
        case LengthUnit::MinContent:
        case LengthUnit::MaxContent:
        case LengthUnit::FitContent:
        case LengthUnit::Auto:
            return automatic;
        }
        return automatic;
    }
};
struct Edges {
    Length top, right, bottom, left;
};
struct ScrollSpacing {
    Edges margin;
    Edges padding { { 0, LengthUnit::Auto }, { 0, LengthUnit::Auto }, { 0, LengthUnit::Auto }, { 0, LengthUnit::Auto } };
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
struct ImageGradient {
    struct Stop {
        Scalar offset;
        Color color;
        bool current {};
        bool pixels {};
    };
    Point direction { 0, 1 };
    Vec<Stop> stops;
    bool needs_size {};
    Scalar extent { 1 };
    Option<ObjectPosition> circle;
    Point center;
    Scalar radius {};
    auto resolve(Size size, Scalar font = 16) const -> ImageGradient;
};
using LinearGradient = ImageGradient;
enum class BackgroundOrigin { BorderBox,
                              PaddingBox,
                              ContentBox,
                              Text };
struct OverflowClipMargin {
    BackgroundOrigin box { BackgroundOrigin::PaddingBox };
    Scalar offset {};
};
struct Containment {
    bool size {}, inline_size {}, layout {}, style {}, paint {};
    explicit operator bool() const { return size || inline_size || layout || style || paint; }
};
struct WillChange {
    String names;
    bool position {}, transform {}, filter {}, stacking {}, z_index {};
};
struct BackgroundLayer {
    BackgroundOrigin origin { BackgroundOrigin::PaddingBox };
    BackgroundOrigin clip { BackgroundOrigin::BorderBox };
    BackgroundRepeat repeat { BackgroundRepeat::Repeat };
    ObjectPosition position { { {} }, { {} } };
    BackgroundSize size;
};
struct BackgroundImage {
    String source;
    Option<rstd::sync::Arc<ImageGradient>> gradient;

    auto clone() const -> BackgroundImage { return { source.clone(), gradient.clone() }; }
    auto has_url() const -> bool { return !gradient && !source.is_empty(); }
};
struct MaskLayer {
    BackgroundImage image;
    BackgroundLayer geometry { BackgroundOrigin::BorderBox };
};
enum class StyleImageUse { Background,
                           Mask };
struct BoxAlignment {
    FlexAlign justify { FlexAlign::Stretch }, align { FlexAlign::Stretch }, align_content { FlexAlign::Stretch };
    Length row_gap, column_gap;
};
struct FlexStyle : BoxAlignment {
    FlexDirection direction { FlexDirection::Row };
    bool wrap {}, wrap_reverse {};
    Option<FlexAlign> align_self;
    auto row() const -> bool {
        return direction == FlexDirection::Row || direction == FlexDirection::RowReverse;
    }
    auto reversed() const -> bool {
        return direction == FlexDirection::RowReverse || direction == FlexDirection::ColumnReverse;
    }
    Scalar grow {}, shrink { 1 };
    Length basis { 0, LengthUnit::Auto };
    bool content_basis {};
};
struct GridTrack {
    enum class Intrinsic { MinContent,
                           MaxContent };
    Length size { 0, LengthUnit::Auto };
    Scalar fraction {};
    Option<Length> maximum;
    bool fixed_minimum {};
    Option<Intrinsic> intrinsic;
    auto clone() const -> GridTrack { return { size, fraction, maximum.clone(), fixed_minimum, intrinsic }; }
};
struct GridRepeat {
    Index first {}, count {};
    bool fit {};
};
struct GridLineNames {
    Index offset;
    rstd::sync::Arc<Vec<String>> names;
    bool repeated {};
};
using GridLineList = Option<rstd::sync::Arc<Vec<GridLineNames>>>;
using GridLineName = Option<rstd::sync::Arc<String>>;
struct GridAutoFlow {
    bool column {}, dense {};
    auto serialize() const -> String;
};
struct GridStyle {
    static constexpr Index track_limit = 16384;
    GridAutoFlow auto_flow;
    Option<FlexAlign> justify_self, justify_items;
    // Negative lines count from the end of the explicit tracks.
    int row {}, row_end {}, column {}, column_end {};
    Index row_start_span {}, row_end_span {};
    Index column_start_span {}, column_end_span {};
    GridLineName row_name, row_end_name, column_name, column_end_name;
    Vec<GridTrack> rows, columns;
    GridRepeat row_repeat, column_repeat;
    GridLineList row_lines, column_lines;
    GridTrack auto_rows;
};
enum class GeneratedPseudo { Before,
                             After };
auto parse_generated_pseudo(ref<str> source) -> Option<GeneratedPseudo>;
struct GeneratedText;
struct GeneratedFloat {
    FloatSide side;
    Length width, height;
    Edges padding, margin;
    bool border_box;
};
struct SvgPaint {
    enum class Kind { Solid,
                      CurrentColor,
                      None };
    Kind kind { Kind::None };
    Color color {};
};
enum class TransitionProperty { All,
                                None,
                                Opacity,
                                Transform,
                                MarginTop,
                                MarginRight,
                                MarginBottom,
                                MarginLeft,
                                Top,
                                Right,
                                Bottom,
                                Left,
                                Width,
                                Height,
                                BackgroundColor,
                                Margin,
                                Inset,
                                Background,
                                Display,
                                Visibility,
                                Filter,
                                Custom,
                                Unsupported };
auto transition_name(TransitionProperty property) -> ref<str>;
enum class TimingFunction { Ease,
                            Linear,
                            EaseIn,
                            EaseOut,
                            EaseInOut,
                            StepStart,
                            StepEnd,
                            CubicBezier,
                            Steps,
                            PiecewiseLinear };

struct Easing {
    struct Point {
        Scalar input, output;
        auto operator==(const Point &) const -> bool = default;
    };
    struct Linear {
        Vec<Point> points;
        String specified;
    };
    enum class Position { End,
                          Start,
                          JumpStart,
                          JumpBoth,
                          JumpNone };
    TimingFunction kind { TimingFunction::Ease };
    Position position { Position::End };
    Scalar arguments[4] {};
    unsigned calculations {};
    Option<rstd::sync::Arc<Linear>> linear;
    Easing() = default;
    explicit Easing(TimingFunction type) : kind(type) {}
    Easing(const Easing &);
    Easing(Easing &&) noexcept = default;
    auto operator=(const Easing &) -> Easing &;
    auto operator=(Easing &&) noexcept -> Easing & = default;
    auto operator==(const Easing &) const -> bool;

    static auto parse(ref<str> input) -> Option<Easing>;
    auto computed() const -> Easing;
    auto serialize(bool specified = false) const -> String;
    auto sample(Scalar progress, bool before = false) const -> Scalar;
};
using EasingList = Option<rstd::sync::Arc<Vec<Easing>>>;

struct AnimationTiming {
    enum class Composite { Replace,
                           Add,
                           Accumulate };
    enum class Timeline { Auto,
                          None,
                          Named,
                          Scroll,
                          View };
    enum class Direction { Normal,
                           Reverse,
                           Alternate,
                           AlternateReverse };
    enum class Fill { None,
                      Forwards,
                      Backwards,
                      Both };
    Scalar duration_ms {}, delay_ms {};
    Option<Scalar> iterations { Some(1.) };
    Direction direction {};
    Fill fill {};
    bool paused {};
    Composite composite {};
    Timeline timeline {};
    Easing easing;
    auto operator==(const AnimationTiming &) const -> bool = default;
    auto direction_name() const -> ref<str>;
    auto fill_name() const -> ref<str>;
    static auto composite_name(Composite value) -> ref<str>;
};

struct AnimationAttachment {
    enum class Range { Normal,
                       Cover,
                       Contain,
                       Entry,
                       Exit,
                       EntryCrossing,
                       ExitCrossing };
    enum class Axis { Block,
                      Inline,
                      X,
                      Y };
    enum class Scroller { Nearest,
                          Root,
                          Self };
    struct Offset {
        Vec<Length> terms;
        String text;
    };
    Range range {};
    Axis axis {};
    Scroller scroller {};
    Offset start, end;
};

struct TimingText {
    String duration, delay, iterations;
};
struct AnimationSettings {
    Option<String> name;
    bool quoted {};
    bool duration_auto { true }, duration_ms_unit {}, delay_ms_unit {};
    AnimationTiming timing;
    Option<Box<TimingText>> math;
    Option<Box<AnimationAttachment>> attachment;
};
using AnimationList = Option<rstd::sync::Arc<Vec<AnimationSettings>>>;
struct AnimationStyle {
    AnimationList names, durations, delays, iterations, directions, fills, states, timelines, range_starts, range_ends, compositions;
    auto default_timeline() const -> bool;
};

#if LITO_FEAT_INCREMENTAL_STYLE
struct AnimationValue {
    struct Data;
    TransitionProperty property;
    rstd::sync::Arc<Data> data;
    AnimationValue(TransitionProperty, rstd::sync::Arc<Data>);
    AnimationValue(AnimationValue &&) noexcept;
    auto operator=(AnimationValue &&) noexcept -> AnimationValue &;
    ~AnimationValue();
    auto clone() const -> AnimationValue;
    auto name() const -> ref<str>;
    auto text() const -> String;
    auto equivalent(const AnimationValue &) const -> bool;
    static auto properties() -> Vec<ref<str>>;
    static auto parse(ref<str> name, ref<str> value) -> Vec<AnimationValue>;
};
#endif

struct AnimationKeyframe {
    Scalar offset;
    Option<Scalar> opacity;
    Option<Easing> easing;
    Option<AnimationTiming::Composite> composite;
#if LITO_FEAT_INCREMENTAL_STYLE
    Vec<AnimationValue> values;
#endif
};
#if LITO_FEAT_CSSOM
class KeyframeRule {
    rstd::sync::Arc<css::KeyframeBlock> block_;
    explicit KeyframeRule(rstd::sync::Arc<css::KeyframeBlock>);
    friend struct css::KeyframeBlock;
    friend struct AnimationRule;
    friend class StyleSheet;

  public:
    KeyframeRule(KeyframeRule &&) noexcept;
    auto operator=(KeyframeRule &&) noexcept -> KeyframeRule &;
    ~KeyframeRule();
    static auto parse(ref<str> text) -> Option<KeyframeRule>;
    auto clone() const -> KeyframeRule;
    auto key_text() const -> String;
    auto set_key_text(ref<str>) -> bool;
    auto css_text() const -> String;
    auto style_text() const -> String;
    void set_style_text(ref<str>);
    auto len() const -> usize;
    auto item(usize index) const -> ref<str>;
    auto property_value(ref<str>) const -> String;
    auto set_property(ref<str> name, ref<str> value) -> bool;
};
#endif
struct AnimationRule {
    String name;
    Vec<AnimationKeyframe> frames;
    bool animates_display {}, animates_variables {};
#if LITO_FEAT_CSSOM
    Vec<KeyframeRule> blocks;
    auto css_text() const -> String;
#endif
    void add(const css::KeyframeBlock &);
};

struct Transition {
    TransitionProperty property { TransitionProperty::All };
    bool discrete {};
    Easing timing;
    Scalar duration_ms {}, delay_ms {};
    auto easing() const -> String;
    auto includes_opacity() const -> bool {
        return property == TransitionProperty::All || property == TransitionProperty::Opacity;
    }
};

struct TransitionItem {
    Transition transition;
    String name;
    bool duration_ms_unit {}, delay_ms_unit {};
    Option<Box<TimingText>> math;
};
using TransitionList = Option<rstd::sync::Arc<Vec<TransitionItem>>>;
struct TransitionLists {
    TransitionList properties, durations, delays, behaviors;
    EasingList curves;
};
struct TransitionStyle : Transition {
    Option<Box<TransitionLists>> lists;
    auto matching(TransitionProperty key) const -> Option<Transition>;
    auto enabled() const -> bool;
};

struct FontFeature {
    Index tag;
    Index value;
    auto operator==(const FontFeature &) const -> bool = default;
};
struct FontVariation {
    Index tag;
    Scalar value;
    auto operator==(const FontVariation &) const -> bool = default;
};
struct Shadow {
    Point offset;
    Scalar blur {}, spread {};
    Option<Color> color;
    bool inset {};
    auto operator==(const Shadow &other) const -> bool {
        return offset.x == other.offset.x && offset.y == other.offset.y && blur == other.blur && spread == other.spread &&
               color == other.color && inset == other.inset;
    }
};
struct FilterOperation {
    enum class Kind { Blur,
                      DropShadow,
                      Brightness };
    Kind kind;
    Scalar sigma {};
    Point offset;
    Option<Color> color;
    Scalar amount { 1 };
    auto shadow_color(Color current) const -> Color { return color ? *color : current; }
    auto operator==(const FilterOperation &other) const -> bool {
        return kind == other.kind && sigma == other.sigma && amount == other.amount && offset.x == other.offset.x &&
               offset.y == other.offset.y && color == other.color;
    }
};
class FilterList {
    using Operations = rstd::sync::Arc<Vec<FilterOperation>>;
    Option<Operations> values_;

  public:
    FilterList() = default;
    explicit FilterList(Vec<FilterOperation> values) {
        if (!values.is_empty())
            values_ = Some(Operations::make(rstd::move(values)));
    }
    auto clone() const -> FilterList {
        FilterList copy;
        copy.values_ = values_.clone();
        return copy;
    }
    auto items() const -> slice<FilterOperation> {
        return values_ ? (**values_).as_slice() : slice<FilterOperation> {};
    }
    auto is_empty() const -> bool { return !values_; }
    auto operator==(const FilterList &other) const -> bool {
        if (values_ && other.values_ && Operations::ptr_eq(*values_, *other.values_))
            return true;
        const auto a = items(), b = other.items();
        if (a.len() != b.len())
            return false;
        for (usize i {}; i < a.len(); ++i)
            if (a[i] != b[i])
                return false;
        return true;
    }
};
struct BorderRadius {
    Length x, y;
    auto operator==(const BorderRadius &) const -> bool = default;
};

struct TransformList {
    LinearTransform linear;
    Length x, y, x_from_y, y_from_x;
    Scalar scale_z { 1 };
    Option<Scalar> rotation;
    auto operator==(const TransformList &) const -> bool = default;
    auto translation(Size box, Scalar em) const -> Point {
        return { x.used(box.width, em) + x_from_y.used(box.height, em),
                 y.used(box.height, em) + y_from_x.used(box.width, em) };
    }
};
struct Translate {
    Length x, y;
};
struct Rotation {
    Scalar degrees;
    LinearTransform linear;
};
struct Scale {
    Scalar x, y, z { 1 };
};
struct ComputedStyle {
    auto writing_direction() const -> WritingDirection { return { writing_mode, direction }; }
    auto overflow_reversed(bool horizontal) const -> bool {
        const auto axes = writing_direction();
        const bool reversed = axes.reversed(horizontal);
        if (!is_flex())
            return reversed;
        const bool main_horizontal = flex.row() != axes.vertical();
        return reversed != (horizontal == main_horizontal ? flex.reversed() : flex.wrap_reverse);
    }
    auto property_value(ref<str> name, Option<Size> reference_box = {}) const -> String;
    auto pseudo_property_value(GeneratedPseudo side, ref<str> name, Option<Size> containing = {}) const -> String;
    auto has_transform() const -> bool { return transform || translate || rotate || scale; }
    auto individual_linear() const -> LinearTransform {
        auto matrix = rotate ? rotate->linear : LinearTransform {};
        if (scale)
            matrix = matrix.compose({ scale->x, 0, 0, scale->y, !scale->z });
        return matrix;
    }
    auto transform_linear() const -> LinearTransform {
        const auto matrix = individual_linear();
        return transform ? matrix.compose((*transform)->linear) : matrix;
    }
    auto translation(Size box) const -> Point {
        Point offset {};
        if (transform)
            offset = individual_linear().map((*transform)->translation(box, font_size));
        if (translate) {
            offset.x += (*translate)->x.used(box.width, font_size);
            offset.y += (*translate)->y.used(box.height, font_size);
        }
        return offset;
    }
    auto transform_origin(Size box) const -> Point {
        return { transform_origin_x.used(box.width, font_size), transform_origin_y.used(box.height, font_size) };
    }
    auto is_table() const -> bool { return display == Display::Table || display == Display::InlineTable; }
    auto is_flex() const -> bool { return display == Display::Flex || display == Display::InlineFlex; }
    auto is_grid() const -> bool { return display == Display::Grid || display == Display::InlineGrid; }
    auto atomic_inline() const -> bool {
        return display == Display::InlineBlock || display == Display::InlineTable ||
               display == Display::InlineFlex || display == Display::InlineGrid;
    }
    auto blockified() const -> Display {
        if (is_table())
            return Display::Table;
        if (is_flex())
            return Display::Flex;
        if (is_grid())
            return Display::Grid;
        return display == Display::Inline || display == Display::InlineBlock ? Display::Block : display;
    }
    Display display { Display::Inline };
    bool border_box {}, border_collapse {}, fixed_table {}, caption_bottom {};
    Size border_spacing {};
    BoxPosition position { BoxPosition::Static };
    bool pointer_events { true };
    bool display_inert {};
    auto allows_pointer() const -> bool { return pointer_events && !display_inert && visibility == Visibility::Visible; }
    Visibility visibility { Visibility::Visible };
    FloatSide floating { FloatSide::None };
    ClearSide clear { ClearSide::None };
    bool clears_floats_after {};
    Edges inset { { 0, LengthUnit::Auto }, { 0, LengthUnit::Auto }, { 0, LengthUnit::Auto }, { 0, LengthUnit::Auto } };
    int order {};
    int z_index {};
    bool z_auto { true };
    Overflow overflow_x { Overflow::Visible }, overflow_y { Overflow::Visible };
    OverflowClipMargin overflow_clip_margin;
    TextOverflow text_overflow { TextOverflow::Clip };
    Index line_clamp {}, webkit_line_clamp {};
    bool webkit_box {}, webkit_vertical {};
    auto max_lines() const -> Index {
        return webkit_box && webkit_vertical && webkit_line_clamp ? webkit_line_clamp : line_clamp;
    }
    Scalar opacity { 1 };
    TransitionStyle transition;
    EasingList animation_timing;
    Option<Box<AnimationStyle>> animation;
    Option<Box<TransformList>> transform;
    Option<Box<Translate>> translate;
    Option<Rotation> rotate;
    Option<Scale> scale;
    Length transform_origin_x { 50, LengthUnit::Percent }, transform_origin_y { 50, LengthUnit::Percent };
    FlexStyle flex;
    GridStyle grid;
    auto alignment() const -> const BoxAlignment & { return flex; }
    Option<Color> text_fill_color;
    Color color { 0, 0, 0, 255 }, background {}, border_color { 0, 0, 0, 255 };
    SvgPaint fill { SvgPaint::Kind::Solid, { 0, 0, 0, 255 } }, stroke;
    String svg_path;
    bool explicit_fill {}, explicit_stroke {}, explicit_color {};
    auto svg_presentation(bool root) const -> String;
    Option<Color> border_side_colors[4];
    auto border_color_at(unsigned side) const -> Color {
        return border_side_colors[side] ? *border_side_colors[side] : border_color;
    }
    Edges margin {}, padding {}, border_width {};
    Option<Box<ScrollSpacing>> scroll_spacing;
    auto scroll_edges() const -> const ScrollSpacing & {
        static constexpr ScrollSpacing initial {};
        return scroll_spacing ? **scroll_spacing : initial;
    }
    BorderStyle border_style[4] {};
    BorderRadius border_radius[4];
    Vec<Shadow> box_shadows, text_shadows;
    Option<Scalar> backdrop_blur;
    FilterList filters;
    auto has_filter_effect() const -> bool { return backdrop_blur || !filters.is_empty(); }
    Length width { 0, LengthUnit::Auto }, height { 0, LengthUnit::Auto };
    Option<Length> max_width, max_height;
    Length min_width { 0, LengthUnit::Auto }, min_height { 0, LengthUnit::Auto };
    Option<Scalar> aspect_ratio;
    bool aspect_ratio_fallback {};
    ObjectFit object_fit { ObjectFit::Fill };
    ObjectPosition object_position;
    ImageRendering image_rendering { ImageRendering::Auto };
    Vec<BackgroundImage> background_images;
    Vec<BackgroundOrigin> background_origins, background_clips;
    Vec<BackgroundRepeat> background_repeats;
    Vec<ObjectPosition> background_positions;
    Vec<BackgroundSize> background_sizes;
    Option<Box<MaskLayer>> mask;
    auto has_mask() const -> bool { return mask && ((*mask)->image.has_url() || (*mask)->image.gradient); }
    auto background_layer(usize index) const -> BackgroundLayer;
    bool focus_outline { true };
    Containment contained;
    Option<rstd::sync::Arc<WillChange>> will_change;
    auto layout_containment() const -> bool { return contained.layout || contained.paint; }
    auto establishes_containing_block(BoxPosition child, bool root = false) const -> bool {
        if (!out_of_flow(child))
            return true;
        if (child == BoxPosition::Absolute && (position != BoxPosition::Static || (will_change && (*will_change)->position)))
            return true;
        if (!root && (has_filter_effect() || (will_change && (*will_change)->filter)))
            return true;
        return has_transform() || layout_containment() || (display != Display::Inline && will_change && (*will_change)->transform);
    }
    auto stacking_hint(bool indexed) const -> bool {
        if (!will_change)
            return false;
        const auto &hint = **will_change;
        return hint.stacking || hint.filter || hint.position || (hint.transform && display != Display::Inline) ||
               (hint.z_index && indexed);
    }
    auto clips_x() const -> bool { return contained.paint || overflow_x != Overflow::Visible; }
    auto clips_y() const -> bool { return contained.paint || overflow_y != Overflow::Visible; }
    auto clips_overflow() const -> bool { return clips_x() || clips_y(); }
    auto has_background_image() const -> bool;
    auto clips_text() const -> bool {
        for (auto box : background_clips)
            if (box == BackgroundOrigin::Text)
                return true;
        return false;
    }
    Length text_indent;
    String font_family;
    Vec<String> font_fallbacks;
    Vec<FontFeature> font_features;
    Vec<FontVariation> font_variations;
    Scalar font_size { 16 }, line_height {};
    Length letter_spacing;
    bool normal_line_height { true };
    unsigned font_weight { 400 };
    bool italic {}, underline {}, strike {};
    bool oblique {};
    Option<float> oblique_angle;
    WhiteSpace white_space { WhiteSpace::Normal };
    OverflowWrap overflow_wrap { OverflowWrap::Normal };
    TextAlign text_align { TextAlign::Start };
    Direction direction { Direction::Auto };
    WritingMode writing_mode { WritingMode::HorizontalTb };
    ContainerType container_type { ContainerType::Normal };
    VerticalAlign vertical_align { VerticalAlign::Baseline };
    Length vertical_shift;
    ListStyle list_style { ListStyle::Disc };
    Option<Box<GeneratedText>> before, after;
    Color progress_track, progress_value;
    Option<Box<GeneratedFloat>> before_float, after_float;

    template <class F>
    void visit_image_urls(F visit) const;
};

struct GeneratedText {
    String text;
    ComputedStyle style;
    bool has_content { true }, participates { true };
    static auto block_level(Display display) -> bool {
        return display == Display::Block || display == Display::Table || display == Display::Flex || display == Display::Grid;
    }
    auto is_flow_block() const -> bool {
        return participates && block_level(style.display) && !out_of_flow(style.position);
    }
    auto is_box() const -> bool {
        return is_flow_block() || (participates && (style.atomic_inline() || out_of_flow(style.position)));
    }
};

template <class F>
void ComputedStyle::visit_image_urls(F visit) const {
    const auto collect = [&](const ComputedStyle &style) {
        for (const auto &image : style.background_images)
            if (image.has_url())
                visit(image.source, StyleImageUse::Background);
        if (style.mask && (*style.mask)->image.has_url())
            visit((*style.mask)->image.source, StyleImageUse::Mask);
    };
    collect(*this);
    if (before && (*before)->is_box())
        collect((*before)->style);
    if (after && (*after)->is_box())
        collect((*after)->style);
}

struct Font {
    String family;
    Scalar size;
    unsigned weight;
    bool italic;
    Vec<String> fallbacks;
};
auto parse_font(ref<str> value) -> Option<Font>;
auto parse_font_sources(ref<str> value) -> Option<Vec<String>>;
enum class RgbSpace { Srgb,
                      DisplayP3 };
struct ColorComponents {
    double red {}, green {}, blue {}, alpha {};
    auto rgba8() const -> Color;
};
auto parse_color_components(ref<str> value, RgbSpace space, Color current = { 0, 0, 0, 255 }) -> Option<ColorComponents>;
auto parse_color(ref<str> value, Color current = { 0, 0, 0, 255 }) -> Option<Color>;

enum class PreferredColorScheme { Light,
                                  Dark };
struct MediaQuery {
    Scalar minimum {}, maximum { 16'777'216 };
    bool conditional {};
    bool light { true }, dark { true };
    bool exclude_minimum {}, exclude_maximum {};

    static auto parse(ref<str> source) -> Option<MediaQuery>;
    auto matches(Option<Scalar> width, PreferredColorScheme scheme = PreferredColorScheme::Light) const -> bool {
        return (scheme == PreferredColorScheme::Light ? light : dark) &&
               (!conditional || (width && (exclude_minimum ? *width > minimum : *width >= minimum) &&
                                 (exclude_maximum ? *width < maximum : *width <= maximum)));
    }
};

struct FontDescriptor {
    String family;
    unsigned weight { 400 };
    bool italic {};
    unsigned weight_end {};
    Scalar width { 100 }, width_end { 100 };
    String stretch;

    struct Distance {
        bool alternate;
        Scalar width;
        unsigned style_weight;
        auto operator<=(const Distance &other) const -> bool {
            if (alternate != other.alternate)
                return !alternate;
            if (width != other.width)
                return width < other.width;
            return style_weight <= other.style_weight;
        }
    };
    auto clone() const -> FontDescriptor {
        return { family.clone(), weight, italic, weight_end, width, width_end, stretch.clone() };
    }
    auto set_weight(ref<str> value) -> bool;
    auto set_stretch(ref<str> value) -> bool;
    auto distance(ref<str> name, unsigned requested, bool slanted, Scalar requested_width = 100) const -> Option<Distance>;
};
struct FontFace {
    FontDescriptor descriptor;
    Vec<String> sources;
    MediaQuery media;
};

class StyleSheet {
    struct State;
    rstd::sync::Arc<State> state_;
    NodeHandle scope_, owner_, import_owner_;
    bool matching_ { true }, disabled_ {};
    rstd::uint64_t association_ {};
    explicit StyleSheet(rstd::sync::Arc<State> state);
#if LITO_FEAT_CSSOM
    void detach_rules();
    void replace_keyframes(usize index, AnimationRule &&animation);
#endif
    friend class css::RuleIndex;
#if LITO_FEAT_INCREMENTAL_STYLE
    friend class StyleCache;
#endif

  public:
    ~StyleSheet();
    StyleSheet(StyleSheet &&) noexcept;
    auto operator=(StyleSheet &&) noexcept -> StyleSheet &;
    using ResolveUrl = dyn<rstd::Fn<Option<String>(ref<str>)>>;
    struct Source {
        String href;
        bool origin_clean;
    };
    static auto parse(ref<str> css, StyleOrigin origin = StyleOrigin::Author, Option<ref<ResolveUrl>> resolve_url = {},
                      Source source = { {}, true }) -> Result<StyleSheet, Error>;
    auto source() const [[clang::lifetimebound]] -> const Source &;
    // Leading, unconditional @import URLs in source order.
    auto imports() const [[clang::lifetimebound]] -> slice<String>;
    auto font_faces() const [[clang::lifetimebound]] -> slice<FontFace>;
#if LITO_FEAT_CSSOM
    // CSSOM type numbers, in source order. Nested rules stay inside their group.
    using RuleType = css::RuleType;
    auto rule_count() const -> usize;
    auto rule_type(usize index) const -> Option<RuleType>;
    auto keyframes(usize index) const [[clang::lifetimebound]] -> const AnimationRule *;
    auto find_keyframe(usize index, ref<str> key) const -> Option<usize>;
    auto set_keyframe(usize index, usize child, const KeyframeRule *rule) -> bool;
    auto set_keyframes_name(usize index, ref<str> name) -> bool;
    auto style_rule_text(usize index) const -> String;
    auto selector_text(usize index) const [[clang::lifetimebound]] -> Option<ref<str>>;
    auto set_selector_text(usize index, ref<str> selector) -> bool;
    enum class RuleError { Syntax,
                           Index,
                           Hierarchy,
                           Unsupported };
    auto insert_rule(usize index, ref<str> text) -> Result<empty, RuleError>;
    auto delete_rule(usize index) -> Result<empty, RuleError>;
#endif
    auto shares_contents(const StyleSheet &other) const -> bool;
    auto share_rules() const -> StyleSheet;
    auto in_shadow(NodeHandle root) const -> StyleSheet;
    auto scope() const -> NodeHandle { return scope_; }
    auto owner() const -> NodeHandle { return owner_; }
    void set_owner(NodeHandle owner) { owner_ = owner; }
    auto import_owner() const -> NodeHandle { return import_owner_; }
    void set_import_owner(NodeHandle owner) { import_owner_ = owner; }
    auto association() const -> rstd::uint64_t { return association_; }
    void associate(NodeHandle owner, NodeHandle scope, rstd::uint64_t association) {
        owner_ = owner;
        scope_ = scope;
        association_ = association;
    }
    auto applies() const -> bool { return matching_ && !disabled_; }
    void set_matching(bool matching) { matching_ = matching; }
    auto disabled() const -> bool { return disabled_; }
    void set_disabled(bool disabled) { disabled_ = disabled; }
};

auto serialize_identifier(slice<u16> identifier) -> Vec<u16>;
auto supports_declaration(ref<str> property, ref<str> value) -> bool;
auto supports_condition(ref<str> condition) -> bool;

#if LITO_FEAT_CSSOM
class StyleDeclaration {
    struct State;
    Box<State> state_;
    explicit StyleDeclaration(ref<str> text);
    friend class css::InlineCache;

  public:
    ~StyleDeclaration();
    StyleDeclaration(StyleDeclaration &&) noexcept;
    auto operator=(StyleDeclaration &&) noexcept -> StyleDeclaration &;
    auto len() const -> usize;
    auto item(usize index) const -> ref<str>;
    auto css_text() const -> String;
    auto property_value(ref<str> name) const -> String;
    auto property_important(ref<str> name) const -> bool;
};

class InlineStyles {
    Box<css::InlineCache> cache_;

  public:
    InlineStyles();
    ~InlineStyles();
    InlineStyles(InlineStyles &&) noexcept;
    auto operator=(InlineStyles &&) noexcept -> InlineStyles &;
    auto inline_style(const Document &, NodeId) -> const StyleDeclaration &;
    void set_inline_text(Document &, NodeId, ref<str> text);
    auto set_inline_property(Document &, NodeId, ref<str> name, ref<str> value, bool important) -> bool;
    auto compute_styles(const Document &, slice<StyleSheet>, Option<Scalar> viewport_width = {},
                        Option<Scalar> viewport_height = {}) -> Result<Vec<ComputedStyle>, Error>;
};
#endif

auto parse_opacity(ref<str> value) -> Option<Scalar>;

struct TransformMatrix {
    Scalar values[16] { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
    bool spatial {};
};
auto parse_transform_matrix(ref<str> source) -> Option<TransformMatrix>;

#if LITO_FEAT_INCREMENTAL_STYLE
// Missing keyframes contribute a fraction of the underlying cascaded value.
struct OpacitySample {
    Scalar underlying {}, value {};
    bool transition {};
    auto operator==(const OpacitySample &) const -> bool = default;
};

struct OpacityChange {
    NodeHandle target;
    Scalar from, to;
    Transition transition;
    bool cancel;
};

struct StyleInterpolation {
    Option<AnimationValue> from, to;
    Scalar progress;
    AnimationTiming::Composite from_composite {}, to_composite {};
};
struct StyleSample {
    TransitionProperty property;
    Vec<StyleInterpolation> stack;
    bool transition {};
    String custom_name;
};
struct TransitionChange {
    NodeHandle target;
    Transition transition;
    Option<AnimationValue> from, to;
};

struct StyleAnimation {
    rstd::sync::Arc<AnimationRule> rule;
    AnimationTiming timing;
    usize index;
};
struct AnimationChange {
    NodeHandle target;
    Option<rstd::sync::Arc<Vec<StyleAnimation>>> animations;
};

class StyleCache {
    struct State;
    Box<State> state_;

  public:
    StyleCache();
    ~StyleCache();
    StyleCache(StyleCache &&) noexcept;
    auto operator=(StyleCache &&) noexcept -> StyleCache &;
    // Invalidate the modified element and its subtree. For existing text nodes
    // this only advances layout revisions, without recomputing styles.
    void invalidate(NodeId id);
    // Notify both old and new parents of child list mutations.
    void children_changed(NodeId parent);
#if LITO_FEAT_CSSOM
    // Mutating inline styles updates the attribute and invalidates the corresponding subtree.
    auto inline_style(const Document &, NodeId) -> const StyleDeclaration &;
    void set_inline_text(Document &, NodeId, ref<str> text);
    auto set_inline_property(Document &, NodeId, ref<str> name, ref<str> value, bool important) -> bool;
#endif
    auto set_animated_opacity(const Document &, NodeId, Option<OpacitySample>) -> bool;
    auto set_animation_sample(const Document &, NodeId, StyleSample) -> bool;
    auto transition_changes() const [[clang::lifetimebound]] -> slice<TransitionChange>;
    auto underlying_value(NodeId id, TransitionProperty property) const -> String;
    auto underlying_opacity(NodeId) const -> Scalar;
    auto opacity_changes() const [[clang::lifetimebound]] -> slice<OpacityChange>;
    auto animation_changes() const [[clang::lifetimebound]] -> slice<AnimationChange>;
    void clear();
    // Returns the number of nodes whose styles were recomputed.
    auto update(const Document &document, slice<StyleSheet> sheets, Option<Scalar> viewport_width = {},
                Option<Scalar> viewport_height = {}) -> Result<usize, Error>;
    auto custom_property(NodeId id, ref<str> name) const [[clang::lifetimebound]] -> Option<ref<str>>;
    // Indexed by NodeId. Only nodes attached to the document have a computed style.
    auto styles() const [[clang::lifetimebound]] -> slice<ComputedStyle>;
    // After update(), tracks style, text and child list changes in an attached subtree.
    auto subtree_revision(NodeId id) const -> rstd::uint64_t;
};
#endif

// Fallible queries distinguish an invalid selector from an empty match.
auto try_query_selector(const Document &document, NodeId scope, ref<str> selector) -> Result<Option<NodeId>, Error>;
auto try_query_selector_all(const Document &document, NodeId scope, ref<str> selector) -> Result<Vec<NodeId>, Error>;
auto try_matches_selector(const Document &document, NodeId id, ref<str> selector) -> Result<bool, Error>;
auto try_closest(const Document &document, NodeId id, ref<str> selector) -> Result<Option<NodeId>, Error>;
auto query_selector(const Document &document, NodeId scope, ref<str> selector) -> Option<NodeId>;
auto query_selector_all(const Document &document, NodeId scope, ref<str> selector) -> Vec<NodeId>;
auto matches_selector(const Document &document, NodeId id, ref<str> selector) -> bool;
auto compute_styles(const Document &document, slice<StyleSheet> sheets, Option<Scalar> viewport_width = {},
                    Option<Scalar> viewport_height = {}) -> Result<Vec<ComputedStyle>, Error>;
} // namespace veccss

export template <>
struct rstd::Impl<rstd::clone::Clone, veccss::GridTrack> : rstd::DefaultInImpl<rstd::clone::Clone, veccss::GridTrack> {
    auto clone() const -> veccss::GridTrack { return this->self().clone(); }
};

export template <>
struct rstd::Impl<rstd::clone::Clone, veccss::Easing> : rstd::DefaultInImpl<rstd::clone::Clone, veccss::Easing> {
    auto clone() const -> veccss::Easing { return this->self(); }
};
