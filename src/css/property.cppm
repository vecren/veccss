module veccss:css.property;
import :model;
import :css;
import :css.tokenizer;
import rstd;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss::css {
enum class Property {
    Display,
    Content,
    Clear,
    BoxSizing,
    BorderCollapse,
    CaptionSide,
    TableLayout,
    BorderSpacing,
    Position,
    PointerEvents,
    Visibility,
    Float,
    MinWidth,
    MinHeight,
    Top,
    Right,
    Bottom,
    Left,
    Order,
    ZIndex,
    OverflowX,
    OverflowY,
    OverflowClipMargin,
    TextOverflow,
    LineClamp,
    WebkitLineClamp,
    WebkitBoxOrient,
    Translate,
    Rotate,
    Scale,
    Transform,
    TransformOrigin,
    Opacity,
    TransitionProperty,
    TransitionDuration,
    TransitionDelay,
    TransitionBehavior,
    TransitionTimingFunction,
    AnimationName,
    AnimationDuration,
    AnimationDelay,
    AnimationIterationCount,
    AnimationDirection,
    AnimationFillMode,
    AnimationPlayState,
    AnimationTimeline,
    AnimationRangeStart,
    AnimationRangeEnd,
    AnimationTimingFunction,
    AnimationComposition,
    FlexDirection,
    FlexWrap,
    FlexGrow,
    FlexShrink,
    FlexBasis,
    GridRow,
    GridRowEnd,
    GridColumn,
    GridColumnEnd,
    GridAutoFlow,
    GridAutoRows,
    GridTemplateRows,
    GridTemplateColumns,
    JustifyContent,
    JustifyItems,
    JustifySelf,
    AlignItems,
    AlignContent,
    AlignSelf,
    RowGap,
    ColumnGap,
    Color,
    TextFillColor,
    Fill,
    Stroke,
    PathData,
    Background,
    BorderTopColor,
    BorderRightColor,
    BorderBottomColor,
    BorderLeftColor,
    BorderTopLeftRadius,
    BorderTopRightRadius,
    BorderBottomRightRadius,
    BorderBottomLeftRadius,
    BoxShadow,
    TextShadow,
    BackdropFilter,
    Filter,
    Width,
    Height,
    MaxWidth,
    MaxHeight,
    AspectRatio,
    ObjectFit,
    ObjectPosition,
    ImageRendering,
    Contain,
    WillChange,
    OutlineStyle,
    BackgroundOrigin,
    BackgroundClip,
    BackgroundImage,
    BackgroundRepeat,
    BackgroundPosition,
    BackgroundSize,
    MaskOrigin,
    MaskClip,
    MaskImage,
    MaskRepeat,
    MaskPosition,
    MaskSize,
    Indent,
    ScrollMarginTop,
    ScrollMarginRight,
    ScrollMarginBottom,
    ScrollMarginLeft,
    ScrollPaddingTop,
    ScrollPaddingRight,
    ScrollPaddingBottom,
    ScrollPaddingLeft,
    MarginTop,
    MarginRight,
    MarginBottom,
    MarginLeft,
    PaddingTop,
    PaddingRight,
    PaddingBottom,
    PaddingLeft,
    BorderTop,
    BorderRight,
    BorderBottom,
    BorderLeft,
    BorderTopStyle,
    BorderRightStyle,
    BorderBottomStyle,
    BorderLeftStyle,
    Family,
    FeatureSettings,
    VariationSettings,
    Size,
    Weight,
    Italic,
    LineHeight,
    LetterSpacing,
    WhiteSpace,
    OverflowWrap,
    Align,
    Direction,
    WritingMode,
    ContainerType,
    VerticalAlign,
    Decoration,
    ListStyle,
    InlineSize,
    BlockSize,
    MinInlineSize,
    MinBlockSize,
    MaxInlineSize,
    MaxBlockSize,
    OverflowInline,
    OverflowBlock,
    MarginInlineStart,
    MarginInlineEnd,
    MarginBlockStart,
    MarginBlockEnd,
    PaddingInlineStart,
    PaddingInlineEnd,
    PaddingBlockStart,
    PaddingBlockEnd,
    BorderInlineStartWidth,
    BorderInlineEndWidth,
    BorderBlockStartWidth,
    BorderBlockEndWidth,
    BorderInlineStartStyle,
    BorderInlineEndStyle,
    BorderBlockStartStyle,
    BorderBlockEndStyle,
    BorderInlineStartColor,
    BorderInlineEndColor,
    BorderBlockStartColor,
    BorderBlockEndColor,
    Count,
    Custom,
};
using P = Property;
constexpr unsigned property_count = static_cast<unsigned>(P::Count);

auto physical_property(Property property, WritingMode mode, Direction direction) -> Property;
auto property_name(Property property) -> ref<str>;
auto clip_margin_text(BackgroundOrigin box, ref<str> offset) -> String;
auto containment_text(Containment value, bool compress) -> String;
auto inherited(Property property) -> bool;

enum class Wrap { None,
                  Forward,
                  Reverse };

template <class T>
struct Keyword {
    ref<str> name;
    T value;
};
template <class T>
auto lookup(ref<str> text, slice<Keyword<T>> table) -> Option<T> {
    for (const auto &entry : table)
        if (same_keyword(text, entry.name))
            return Some(T(entry.value));
    return None();
}

extern const slice<Keyword<Property>> properties;
extern const slice<Keyword<Display>> displays;
extern const slice<Keyword<bool>> border_collapse;
extern const slice<Keyword<bool>> caption_side;
extern const slice<Keyword<bool>> table_layout;
extern const slice<Keyword<bool>> box_sizing;
extern const slice<Keyword<BoxPosition>> positions;
extern const slice<Keyword<FloatSide>> float_sides;
extern const slice<Keyword<ClearSide>> clear_sides;
extern const slice<Keyword<Visibility>> visibilities;
extern const slice<Keyword<Overflow>> overflows;
extern const slice<Keyword<TextOverflow>> text_overflows;
extern const slice<Keyword<TransitionProperty>> transition_properties;
extern const slice<Keyword<TimingFunction>> timing_functions;
extern const slice<Keyword<FlexDirection>> flex_directions;
extern const slice<Keyword<Wrap>> flex_wrap;
extern const slice<Keyword<FlexAlign>> align_items;
extern const slice<Keyword<FlexAlign>> justify_contents;
extern const slice<Keyword<OverflowWrap>> overflow_wrap_modes;
extern const slice<Keyword<WhiteSpace>> whitespace_modes;
extern const slice<Keyword<ObjectFit>> object_fits;
extern const slice<Keyword<ImageRendering>> image_renderings;
extern const slice<Keyword<BackgroundOrigin>> background_boxes;
extern const slice<Keyword<BackgroundRepeat>> repeat_keywords;
extern const slice<Keyword<TextAlign>> alignments;
extern const slice<Keyword<WritingMode>> writing_modes;
extern const slice<Keyword<ContainerType>> container_types;
extern const slice<Keyword<Direction>> directions;
extern const slice<Keyword<VerticalAlign>> verticals;
extern const slice<Keyword<ListStyle>> marker_styles;
extern const slice<Keyword<bool>> italic_values;
extern const slice<Keyword<BorderStyle>> border_styles;
extern const slice<Keyword<Scalar>> font_sizes;
extern const slice<Keyword<Scalar>> border_widths;
extern const slice<Keyword<Scalar>> physical_units;

auto grid_edge_text(int number, Index span, const GridLineName &name) -> String;
auto grid_placement(ref<str> name) -> bool;
void serialize_quoted(String &result, ref<str> value);
auto animation_member(Property property) -> AnimationList AnimationStyle::*;
auto animation_value(Property property, const AnimationList &list, bool specified = false, bool preserve_auto = false) -> String;
auto animation_range(const AnimationList &start, const AnimationList &end) -> String;
auto attachment_value(Property property, const AnimationSettings &) -> String;
auto animation_shorthand(const AnimationStyle &style, const EasingList &curves, bool specified) -> String;
auto transition_member(Property property) -> TransitionList TransitionLists::*;
auto transition_value(Property property, const TransitionList &list, bool specified = false) -> String;
auto transition_shorthand(const Transition &value, const TransitionLists &lists, bool specified) -> String;
void serialize_features(String &result, slice<FontFeature> features);
void serialize_variations(String &result, slice<FontVariation> variations);

auto grid_shorthand_text(usize count, auto text, auto implicit_edge) -> String {
    while (count > usize(1)) {
        const auto first = count == usize(4) ? usize(1) : usize();
        if (text(count - usize(1)) != (implicit_edge(first) ? text(first) : "auto"_str))
            break;
        --count;
    }
    String result;
    for (usize i {}; i < count; ++i) {
        if (i != usize())
            result.push_str(" / "_str);
        result.push_str(text(i));
    }
    return result;
}

auto shorthand_count(usize count, auto equal) -> usize {
    if (count == usize(4) && equal(1, 3)) {
        count = usize(3);
        if (equal(0, 2))
            count = usize(2);
    }
    if (count == usize(2) && equal(0, 1))
        count = usize(1);
    return count;
}

auto radius_shorthand(auto axis) -> String {
    const auto sides = [&](bool vertical) {
        const auto count = shorthand_count(usize(4), [&](unsigned i, unsigned j) {
            return axis(i, vertical) == axis(j, vertical);
        });
        String result;
        for (unsigned i {}; i < count.to_primitive(); ++i) {
            const auto part = axis(i, vertical);
            if (part->is_empty())
                return String {};
            if (i)
                result.push_ascii(' ');
            result.push_str(part);
        }
        return result;
    };
    auto x = sides(false);
    const auto y = sides(true);
    if (x.is_empty() || y.is_empty())
        return {};
    if (x != y) {
        x.push_str(" / "_str);
        x.push_str(y.as_str());
    }
    return x;
}

auto border_index(Property property) -> unsigned {
    return static_cast<unsigned>(property) - static_cast<unsigned>(P::BorderTopStyle);
}

auto scroll_edge(auto &spacing, Property property) -> auto & {
    auto &edges = property >= P::ScrollPaddingTop ? spacing.padding : spacing.margin;
    constexpr Length Edges::*sides[] { &Edges::top, &Edges::right, &Edges::bottom, &Edges::left };
    return edges.*sides[(unsigned(property) - unsigned(P::ScrollMarginTop)) % 4];
}

} // namespace veccss::css
