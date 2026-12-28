module veccss;
import :model;
import :css;
import :css.tokenizer;
import :css.property;
import rstd;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss::css {
namespace table {
constexpr Keyword<Property> properties[] {
    { "display"_str, P::Display },
    { "content"_str, P::Content },
    { "clear"_str, P::Clear },
    { "box-sizing"_str, P::BoxSizing },
    { "border-collapse"_str, P::BorderCollapse },
    { "caption-side"_str, P::CaptionSide },
    { "table-layout"_str, P::TableLayout },
    { "border-spacing"_str, P::BorderSpacing },
    { "position"_str, P::Position },
    { "pointer-events"_str, P::PointerEvents },
    { "visibility"_str, P::Visibility },
    { "float"_str, P::Float },
    { "min-width"_str, P::MinWidth },
    { "min-height"_str, P::MinHeight },
    { "top"_str, P::Top },
    { "right"_str, P::Right },
    { "bottom"_str, P::Bottom },
    { "left"_str, P::Left },
    { "order"_str, P::Order },
    { "z-index"_str, P::ZIndex },
    { "overflow-x"_str, P::OverflowX },
    { "overflow-y"_str, P::OverflowY },
    { "overflow-clip-margin"_str, P::OverflowClipMargin },
    { "text-overflow"_str, P::TextOverflow },
    { "line-clamp"_str, P::LineClamp },
    { "-webkit-line-clamp"_str, P::WebkitLineClamp },
    { "-webkit-box-orient"_str, P::WebkitBoxOrient },
    { "translate"_str, P::Translate },
    { "rotate"_str, P::Rotate },
    { "scale"_str, P::Scale },
    { "transform"_str, P::Transform },
    { "transform-origin"_str, P::TransformOrigin },
    { "opacity"_str, P::Opacity },
    { "transition-property"_str, P::TransitionProperty },
    { "transition-duration"_str, P::TransitionDuration },
    { "transition-delay"_str, P::TransitionDelay },
    { "transition-behavior"_str, P::TransitionBehavior },
    { "transition-timing-function"_str, P::TransitionTimingFunction },
    { "animation-name"_str, P::AnimationName },
    { "animation-duration"_str, P::AnimationDuration },
    { "animation-delay"_str, P::AnimationDelay },
    { "animation-iteration-count"_str, P::AnimationIterationCount },
    { "animation-direction"_str, P::AnimationDirection },
    { "animation-fill-mode"_str, P::AnimationFillMode },
    { "animation-play-state"_str, P::AnimationPlayState },
    { "animation-timeline"_str, P::AnimationTimeline },
    { "animation-range-start"_str, P::AnimationRangeStart },
    { "animation-range-end"_str, P::AnimationRangeEnd },
    { "animation-composition"_str, P::AnimationComposition },
    { "animation-timing-function"_str, P::AnimationTimingFunction },
    { "flex-direction"_str, P::FlexDirection },
    { "flex-wrap"_str, P::FlexWrap },
    { "flex-grow"_str, P::FlexGrow },
    { "flex-shrink"_str, P::FlexShrink },
    { "flex-basis"_str, P::FlexBasis },
    { "grid-row-start"_str, P::GridRow },
    { "grid-row-end"_str, P::GridRowEnd },
    { "grid-column-start"_str, P::GridColumn },
    { "grid-column-end"_str, P::GridColumnEnd },
    { "grid-auto-flow"_str, P::GridAutoFlow },
    { "grid-auto-rows"_str, P::GridAutoRows },
    { "grid-template-rows"_str, P::GridTemplateRows },
    { "grid-template-columns"_str, P::GridTemplateColumns },
    { "justify-content"_str, P::JustifyContent },
    { "justify-items"_str, P::JustifyItems },
    { "justify-self"_str, P::JustifySelf },
    { "align-items"_str, P::AlignItems },
    { "align-content"_str, P::AlignContent },
    { "align-self"_str, P::AlignSelf },
    { "row-gap"_str, P::RowGap },
    { "column-gap"_str, P::ColumnGap },
    { "grid-row-gap"_str, P::RowGap },
    { "grid-column-gap"_str, P::ColumnGap },
    { "color"_str, P::Color },
    { "-webkit-text-fill-color"_str, P::TextFillColor },
    { "fill"_str, P::Fill },
    { "stroke"_str, P::Stroke },
    { "d"_str, P::PathData },
    { "background-color"_str, P::Background },
    { "border-top-color"_str, P::BorderTopColor },
    { "border-right-color"_str, P::BorderRightColor },
    { "border-bottom-color"_str, P::BorderBottomColor },
    { "border-left-color"_str, P::BorderLeftColor },
    { "border-top-left-radius"_str, P::BorderTopLeftRadius },
    { "border-top-right-radius"_str, P::BorderTopRightRadius },
    { "border-bottom-right-radius"_str, P::BorderBottomRightRadius },
    { "border-bottom-left-radius"_str, P::BorderBottomLeftRadius },
    { "backdrop-filter"_str, P::BackdropFilter },
    { "filter"_str, P::Filter },
    { "-webkit-filter"_str, P::Filter },
    { "box-shadow"_str, P::BoxShadow },
    { "text-shadow"_str, P::TextShadow },
    { "width"_str, P::Width },
    { "height"_str, P::Height },
    { "max-width"_str, P::MaxWidth },
    { "max-height"_str, P::MaxHeight },
    { "aspect-ratio"_str, P::AspectRatio },
    { "object-fit"_str, P::ObjectFit },
    { "object-position"_str, P::ObjectPosition },
    { "image-rendering"_str, P::ImageRendering },
    { "contain"_str, P::Contain },
    { "will-change"_str, P::WillChange },
    { "outline-style"_str, P::OutlineStyle },
    { "background-origin"_str, P::BackgroundOrigin },
    { "background-clip"_str, P::BackgroundClip },
    { "-webkit-background-clip"_str, P::BackgroundClip },
    { "background-image"_str, P::BackgroundImage },
    { "background-repeat"_str, P::BackgroundRepeat },
    { "background-position"_str, P::BackgroundPosition },
    { "background-size"_str, P::BackgroundSize },
    { "mask-origin"_str, P::MaskOrigin },
    { "mask-clip"_str, P::MaskClip },
    { "mask-image"_str, P::MaskImage },
    { "mask-repeat"_str, P::MaskRepeat },
    { "mask-position"_str, P::MaskPosition },
    { "mask-size"_str, P::MaskSize },
    { "-webkit-mask-origin"_str, P::MaskOrigin },
    { "-webkit-mask-clip"_str, P::MaskClip },
    { "-webkit-mask-image"_str, P::MaskImage },
    { "-webkit-mask-repeat"_str, P::MaskRepeat },
    { "-webkit-mask-position"_str, P::MaskPosition },
    { "-webkit-mask-size"_str, P::MaskSize },
    { "text-indent"_str, P::Indent },
    { "scroll-margin-top"_str, P::ScrollMarginTop },
    { "scroll-margin-right"_str, P::ScrollMarginRight },
    { "scroll-margin-bottom"_str, P::ScrollMarginBottom },
    { "scroll-margin-left"_str, P::ScrollMarginLeft },
    { "scroll-padding-top"_str, P::ScrollPaddingTop },
    { "scroll-padding-right"_str, P::ScrollPaddingRight },
    { "scroll-padding-bottom"_str, P::ScrollPaddingBottom },
    { "scroll-padding-left"_str, P::ScrollPaddingLeft },
    { "margin-top"_str, P::MarginTop },
    { "margin-right"_str, P::MarginRight },
    { "margin-bottom"_str, P::MarginBottom },
    { "margin-left"_str, P::MarginLeft },
    { "padding-top"_str, P::PaddingTop },
    { "padding-right"_str, P::PaddingRight },
    { "padding-bottom"_str, P::PaddingBottom },
    { "padding-left"_str, P::PaddingLeft },
    { "border-top-width"_str, P::BorderTop },
    { "border-right-width"_str, P::BorderRight },
    { "border-bottom-width"_str, P::BorderBottom },
    { "border-left-width"_str, P::BorderLeft },
    { "border-top-style"_str, P::BorderTopStyle },
    { "border-right-style"_str, P::BorderRightStyle },
    { "border-bottom-style"_str, P::BorderBottomStyle },
    { "border-left-style"_str, P::BorderLeftStyle },
    { "inline-size"_str, P::InlineSize },
    { "block-size"_str, P::BlockSize },
    { "min-inline-size"_str, P::MinInlineSize },
    { "min-block-size"_str, P::MinBlockSize },
    { "max-inline-size"_str, P::MaxInlineSize },
    { "max-block-size"_str, P::MaxBlockSize },
    { "overflow-inline"_str, P::OverflowInline },
    { "overflow-block"_str, P::OverflowBlock },
    { "margin-inline-start"_str, P::MarginInlineStart },
    { "margin-inline-end"_str, P::MarginInlineEnd },
    { "margin-block-start"_str, P::MarginBlockStart },
    { "margin-block-end"_str, P::MarginBlockEnd },
    { "padding-inline-start"_str, P::PaddingInlineStart },
    { "padding-inline-end"_str, P::PaddingInlineEnd },
    { "padding-block-start"_str, P::PaddingBlockStart },
    { "padding-block-end"_str, P::PaddingBlockEnd },
    { "border-inline-start-width"_str, P::BorderInlineStartWidth },
    { "border-inline-end-width"_str, P::BorderInlineEndWidth },
    { "border-block-start-width"_str, P::BorderBlockStartWidth },
    { "border-block-end-width"_str, P::BorderBlockEndWidth },
    { "border-inline-start-style"_str, P::BorderInlineStartStyle },
    { "border-inline-end-style"_str, P::BorderInlineEndStyle },
    { "border-block-start-style"_str, P::BorderBlockStartStyle },
    { "border-block-end-style"_str, P::BorderBlockEndStyle },
    { "border-inline-start-color"_str, P::BorderInlineStartColor },
    { "border-inline-end-color"_str, P::BorderInlineEndColor },
    { "border-block-start-color"_str, P::BorderBlockStartColor },
    { "border-block-end-color"_str, P::BorderBlockEndColor },
    { "font-family"_str, P::Family },
    { "font-feature-settings"_str, P::FeatureSettings },
    { "font-variation-settings"_str, P::VariationSettings },
    { "font-size"_str, P::Size },
    { "font-weight"_str, P::Weight },
    { "font-style"_str, P::Italic },
    { "line-height"_str, P::LineHeight },
    { "letter-spacing"_str, P::LetterSpacing },
    { "white-space"_str, P::WhiteSpace },
    { "overflow-wrap"_str, P::OverflowWrap },
    { "word-wrap"_str, P::OverflowWrap },
    { "text-align"_str, P::Align },
    { "direction"_str, P::Direction },
    { "writing-mode"_str, P::WritingMode },
    { "container-type"_str, P::ContainerType },
    { "vertical-align"_str, P::VerticalAlign },
    { "text-decoration"_str, P::Decoration },
    { "list-style-type"_str, P::ListStyle },
};
constexpr Keyword<Display> displays[] {
    { "none"_str, Display::None },
    { "contents"_str, Display::Contents },
    { "inline"_str, Display::Inline },
    { "inline-block"_str, Display::InlineBlock },
    { "block"_str, Display::Block },
    { "-webkit-box"_str, Display::Block },
    { "-webkit-inline-box"_str, Display::InlineBlock },
    { "flex"_str, Display::Flex },
    { "inline-flex"_str, Display::InlineFlex },
    { "grid"_str, Display::Grid },
    { "inline-grid"_str, Display::InlineGrid },
    { "list-item"_str, Display::ListItem },
    { "table"_str, Display::Table },
    { "inline-table"_str, Display::InlineTable },
    { "table-row"_str, Display::TableRow },
    { "table-column-group"_str, Display::TableColumnGroup },
    { "table-column"_str, Display::TableColumn },
    { "table-cell"_str, Display::TableCell },
    { "table-row-group"_str, Display::TableRowGroup },
    { "table-header-group"_str, Display::TableHeaderGroup },
    { "table-footer-group"_str, Display::TableFooterGroup },
    { "table-caption"_str, Display::TableCaption },
};
constexpr Keyword<bool> border_collapse[] {
    { "separate"_str, false },
    { "collapse"_str, true },
};
constexpr Keyword<bool> caption_side[] {
    { "top"_str, false },
    { "bottom"_str, true },
};
constexpr Keyword<bool> table_layout[] {
    { "auto"_str, false },
    { "fixed"_str, true },
};
constexpr Keyword<bool> box_sizing[] {
    { "border-box"_str, true },
    { "content-box"_str, false },
};
constexpr Keyword<BoxPosition> positions[] {
    { "static"_str, BoxPosition::Static },
    { "relative"_str, BoxPosition::Relative },
    { "sticky"_str, BoxPosition::Sticky },
    { "absolute"_str, BoxPosition::Absolute },
    { "fixed"_str, BoxPosition::Fixed },
};
constexpr Keyword<FloatSide> float_sides[] {
    { "none"_str, FloatSide::None },
    { "left"_str, FloatSide::Left },
    { "right"_str, FloatSide::Right },
};
constexpr Keyword<ClearSide> clear_sides[] {
    { "none"_str, ClearSide::None },
    { "left"_str, ClearSide::Left },
    { "right"_str, ClearSide::Right },
    { "both"_str, ClearSide::Both },
    { "inline-start"_str, ClearSide::InlineStart },
    { "inline-end"_str, ClearSide::InlineEnd },
};
constexpr Keyword<Visibility> visibilities[] {
    { "visible"_str, Visibility::Visible },
    { "hidden"_str, Visibility::Hidden },
    { "collapse"_str, Visibility::Collapse },
};
constexpr Keyword<Overflow> overflows[] {
    { "visible"_str, Overflow::Visible },
    { "hidden"_str, Overflow::Hidden },
    { "clip"_str, Overflow::Clip },
    { "scroll"_str, Overflow::Scroll },
    { "auto"_str, Overflow::Auto },
    { "overlay"_str, Overflow::Auto },
};
constexpr Keyword<TextOverflow> text_overflows[] {
    { "clip"_str, TextOverflow::Clip },
    { "ellipsis"_str, TextOverflow::Ellipsis },
};
constexpr Keyword<TransitionProperty> transition_properties[] {
    { "all"_str, TransitionProperty::All },
    { "none"_str, TransitionProperty::None },
    { "opacity"_str, TransitionProperty::Opacity },
    { "transform"_str, TransitionProperty::Transform },
    { "margin-top"_str, TransitionProperty::MarginTop },
    { "margin-right"_str, TransitionProperty::MarginRight },
    { "margin-bottom"_str, TransitionProperty::MarginBottom },
    { "margin-left"_str, TransitionProperty::MarginLeft },
    { "top"_str, TransitionProperty::Top },
    { "right"_str, TransitionProperty::Right },
    { "bottom"_str, TransitionProperty::Bottom },
    { "left"_str, TransitionProperty::Left },
    { "width"_str, TransitionProperty::Width },
    { "height"_str, TransitionProperty::Height },
    { "background-color"_str, TransitionProperty::BackgroundColor },
    { "background"_str, TransitionProperty::Background },
    { "margin"_str, TransitionProperty::Margin },
    { "inset"_str, TransitionProperty::Inset },
    { "display"_str, TransitionProperty::Display },
    { "visibility"_str, TransitionProperty::Visibility },
    { "filter"_str, TransitionProperty::Filter },
    { "-webkit-filter"_str, TransitionProperty::Filter },
    { "-webkit-transform"_str, TransitionProperty::Transform },
};
constexpr Keyword<TimingFunction> timing_functions[] {
    { "ease"_str, TimingFunction::Ease },
    { "linear"_str, TimingFunction::Linear },
    { "ease-in"_str, TimingFunction::EaseIn },
    { "ease-out"_str, TimingFunction::EaseOut },
    { "ease-in-out"_str, TimingFunction::EaseInOut },
    { "step-start"_str, TimingFunction::StepStart },
    { "step-end"_str, TimingFunction::StepEnd },
};
constexpr Keyword<FlexDirection> flex_directions[] {
    { "row"_str, FlexDirection::Row },
    { "column"_str, FlexDirection::Column },
    { "row-reverse"_str, FlexDirection::RowReverse },
    { "column-reverse"_str, FlexDirection::ColumnReverse },
};
constexpr Keyword<Wrap> flex_wrap[] {
    { "nowrap"_str, Wrap::None },
    { "wrap"_str, Wrap::Forward },
    { "wrap-reverse"_str, Wrap::Reverse },
};
constexpr Keyword<FlexAlign> align_items[] {
    { "self-start"_str, FlexAlign::SelfStart },
    { "self-end"_str, FlexAlign::SelfEnd },
    { "start"_str, FlexAlign::Start },
    { "flex-start"_str, FlexAlign::Start },
    { "end"_str, FlexAlign::End },
    { "flex-end"_str, FlexAlign::End },
    { "center"_str, FlexAlign::Center },
    { "stretch"_str, FlexAlign::Stretch },
    { "normal"_str, FlexAlign::Stretch },
};
constexpr Keyword<FlexAlign> justify_contents[] {
    { "start"_str, FlexAlign::Start },
    { "flex-start"_str, FlexAlign::Start },
    { "end"_str, FlexAlign::End },
    { "flex-end"_str, FlexAlign::End },
    { "normal"_str, FlexAlign::Stretch },
    { "stretch"_str, FlexAlign::Stretch },
    { "center"_str, FlexAlign::Center },
    { "space-between"_str, FlexAlign::SpaceBetween },
    { "space-around"_str, FlexAlign::SpaceAround },
    { "space-evenly"_str, FlexAlign::SpaceEvenly },
};
constexpr Keyword<OverflowWrap> overflow_wrap_modes[] {
    { "normal"_str, OverflowWrap::Normal },
    { "break-word"_str, OverflowWrap::BreakWord },
    { "anywhere"_str, OverflowWrap::Anywhere },
};
constexpr Keyword<WhiteSpace> whitespace_modes[] {
    { "normal"_str, WhiteSpace::Normal },
    { "pre"_str, WhiteSpace::Pre },
    { "nowrap"_str, WhiteSpace::NoWrap },
    { "pre-wrap"_str, WhiteSpace::PreWrap },
};
constexpr Keyword<ObjectFit> object_fits[] {
    { "fill"_str, ObjectFit::Fill },
    { "contain"_str, ObjectFit::Contain },
    { "cover"_str, ObjectFit::Cover },
    { "none"_str, ObjectFit::None },
    { "scale-down"_str, ObjectFit::ScaleDown },
};
constexpr Keyword<ImageRendering> image_renderings[] {
    { "auto"_str, ImageRendering::Auto },
    { "crisp-edges"_str, ImageRendering::CrispEdges },
    { "pixelated"_str, ImageRendering::Pixelated },
};
constexpr Keyword<BackgroundOrigin> background_boxes[] {
    { "border-box"_str, BackgroundOrigin::BorderBox },
    { "padding-box"_str, BackgroundOrigin::PaddingBox },
    { "content-box"_str, BackgroundOrigin::ContentBox },
    { "text"_str, BackgroundOrigin::Text },
};
constexpr Keyword<BackgroundRepeat> repeat_keywords[] {
    { "repeat"_str, BackgroundRepeat::Repeat },
    { "repeat-x"_str, BackgroundRepeat::RepeatX },
    { "repeat-y"_str, BackgroundRepeat::RepeatY },
    { "no-repeat"_str, BackgroundRepeat::NoRepeat },
};
constexpr Keyword<TextAlign> alignments[] {
    { "start"_str, TextAlign::Start },
    { "end"_str, TextAlign::End },
    { "left"_str, TextAlign::Left },
    { "right"_str, TextAlign::Right },
    { "center"_str, TextAlign::Center },
    { "justify"_str, TextAlign::Justify },
};
constexpr Keyword<ContainerType> container_types[] {
    { "normal"_str, ContainerType::Normal },
    { "inline-size"_str, ContainerType::InlineSize },
    { "size"_str, ContainerType::Size },
};
constexpr Keyword<WritingMode> writing_modes[] {
    { "horizontal-tb"_str, WritingMode::HorizontalTb },
    { "vertical-rl"_str, WritingMode::VerticalRl },
    { "vertical-lr"_str, WritingMode::VerticalLr },
};
constexpr Keyword<Direction> directions[] {
    { "auto"_str, Direction::Auto },
    { "ltr"_str, Direction::Ltr },
    { "rtl"_str, Direction::Rtl },
};
constexpr Keyword<VerticalAlign> verticals[] {
    { "baseline"_str, VerticalAlign::Baseline },
    { "middle"_str, VerticalAlign::Middle },
    { "top"_str, VerticalAlign::Top },
    { "bottom"_str, VerticalAlign::Bottom },
    { "sub"_str, VerticalAlign::Sub },
    { "super"_str, VerticalAlign::Super },
};
constexpr Keyword<ListStyle> marker_styles[] {
    { "none"_str, ListStyle::None },
    { "disc"_str, ListStyle::Disc },
    { "circle"_str, ListStyle::Circle },
    { "square"_str, ListStyle::Square },
    { "decimal"_str, ListStyle::Decimal },
    { "lower-alpha"_str, ListStyle::LowerAlpha },
    { "upper-alpha"_str, ListStyle::UpperAlpha },
    { "lower-latin"_str, ListStyle::LowerAlpha },
    { "upper-latin"_str, ListStyle::UpperAlpha },
    { "lower-roman"_str, ListStyle::LowerRoman },
    { "upper-roman"_str, ListStyle::UpperRoman },
};
constexpr Keyword<bool> italic_values[] {
    { "normal"_str, false },
    { "italic"_str, true },
    { "oblique"_str, true },
};
constexpr Keyword<BorderStyle> border_styles[] {
    { "none"_str, BorderStyle::None },
    { "hidden"_str, BorderStyle::Hidden },
    { "inset"_str, BorderStyle::Inset },
    { "outset"_str, BorderStyle::Outset },
    { "solid"_str, BorderStyle::Solid },
    { "dashed"_str, BorderStyle::Dashed },
    { "dotted"_str, BorderStyle::Dotted },
};
constexpr Keyword<Scalar> font_sizes[] {
    { "xx-small"_str, 9 },
    { "x-small"_str, 10 },
    { "small"_str, 13 },
    { "medium"_str, 16 },
    { "large"_str, 18 },
    { "x-large"_str, 24 },
    { "xx-large"_str, 32 },
};
constexpr Keyword<Scalar> border_widths[] { { "thin"_str, 1 }, { "medium"_str, 3 }, { "thick"_str, 5 } };
constexpr Keyword<Scalar> physical_units[] {
    { "px"_str, 1 },
    { "in"_str, 96 },
    { "cm"_str, 96.0 / 2.54 },
    { "mm"_str, 96.0 / 25.4 },
    { "pt"_str, 96.0 / 72 },
    { "pc"_str, 16 },
};

} // namespace table

constinit const slice<Keyword<Property>> properties = slice<Keyword<Property>>::from_array(table::properties);
constinit const slice<Keyword<Display>> displays = slice<Keyword<Display>>::from_array(table::displays);
constinit const slice<Keyword<bool>> border_collapse = slice<Keyword<bool>>::from_array(table::border_collapse);
constinit const slice<Keyword<bool>> caption_side = slice<Keyword<bool>>::from_array(table::caption_side);
constinit const slice<Keyword<bool>> table_layout = slice<Keyword<bool>>::from_array(table::table_layout);
constinit const slice<Keyword<bool>> box_sizing = slice<Keyword<bool>>::from_array(table::box_sizing);
constinit const slice<Keyword<BoxPosition>> positions = slice<Keyword<BoxPosition>>::from_array(table::positions);
constinit const slice<Keyword<FloatSide>> float_sides = slice<Keyword<FloatSide>>::from_array(table::float_sides);
constinit const slice<Keyword<ClearSide>> clear_sides = slice<Keyword<ClearSide>>::from_array(table::clear_sides);
constinit const slice<Keyword<Visibility>> visibilities = slice<Keyword<Visibility>>::from_array(table::visibilities);
constinit const slice<Keyword<Overflow>> overflows = slice<Keyword<Overflow>>::from_array(table::overflows);
constinit const slice<Keyword<TextOverflow>> text_overflows = slice<Keyword<TextOverflow>>::from_array(table::text_overflows);
constinit const slice<Keyword<TransitionProperty>> transition_properties = slice<Keyword<TransitionProperty>>::from_array(table::transition_properties);
constinit const slice<Keyword<TimingFunction>> timing_functions = slice<Keyword<TimingFunction>>::from_array(table::timing_functions);
constinit const slice<Keyword<FlexDirection>> flex_directions = slice<Keyword<FlexDirection>>::from_array(table::flex_directions);
constinit const slice<Keyword<Wrap>> flex_wrap = slice<Keyword<Wrap>>::from_array(table::flex_wrap);
constinit const slice<Keyword<FlexAlign>> align_items = slice<Keyword<FlexAlign>>::from_array(table::align_items);
constinit const slice<Keyword<FlexAlign>> justify_contents = slice<Keyword<FlexAlign>>::from_array(table::justify_contents);
constinit const slice<Keyword<OverflowWrap>> overflow_wrap_modes = slice<Keyword<OverflowWrap>>::from_array(table::overflow_wrap_modes);
constinit const slice<Keyword<WhiteSpace>> whitespace_modes = slice<Keyword<WhiteSpace>>::from_array(table::whitespace_modes);
constinit const slice<Keyword<ObjectFit>> object_fits = slice<Keyword<ObjectFit>>::from_array(table::object_fits);
constinit const slice<Keyword<ImageRendering>> image_renderings = slice<Keyword<ImageRendering>>::from_array(table::image_renderings);
constinit const slice<Keyword<BackgroundOrigin>> background_boxes = slice<Keyword<BackgroundOrigin>>::from_array(table::background_boxes);
constinit const slice<Keyword<BackgroundRepeat>> repeat_keywords = slice<Keyword<BackgroundRepeat>>::from_array(table::repeat_keywords);
constinit const slice<Keyword<TextAlign>> alignments = slice<Keyword<TextAlign>>::from_array(table::alignments);
constinit const slice<Keyword<WritingMode>> writing_modes = slice<Keyword<WritingMode>>::from_array(table::writing_modes);
constinit const slice<Keyword<ContainerType>> container_types = slice<Keyword<ContainerType>>::from_array(table::container_types);
constinit const slice<Keyword<Direction>> directions = slice<Keyword<Direction>>::from_array(table::directions);
constinit const slice<Keyword<VerticalAlign>> verticals = slice<Keyword<VerticalAlign>>::from_array(table::verticals);
constinit const slice<Keyword<ListStyle>> marker_styles = slice<Keyword<ListStyle>>::from_array(table::marker_styles);
constinit const slice<Keyword<bool>> italic_values = slice<Keyword<bool>>::from_array(table::italic_values);
constinit const slice<Keyword<BorderStyle>> border_styles = slice<Keyword<BorderStyle>>::from_array(table::border_styles);
constinit const slice<Keyword<Scalar>> font_sizes = slice<Keyword<Scalar>>::from_array(table::font_sizes);
constinit const slice<Keyword<Scalar>> border_widths = slice<Keyword<Scalar>>::from_array(table::border_widths);
constinit const slice<Keyword<Scalar>> physical_units = slice<Keyword<Scalar>>::from_array(table::physical_units);

auto physical_property(Property property, WritingMode mode, Direction direction) -> Property {
    if (property < P::InlineSize || property >= P::Count)
        return property;
    const WritingDirection axes { mode, direction };
    const bool vertical = axes.vertical();
    if (property < P::MarginInlineStart) {
        constexpr Property axes[] { P::Width, P::Height, P::MinWidth, P::MinHeight, P::MaxWidth, P::MaxHeight, P::OverflowX, P::OverflowY };
        return axes[(unsigned(property) - unsigned(P::InlineSize)) ^ unsigned(vertical)];
    }
    constexpr Property edges[] { P::MarginTop, P::PaddingTop, P::BorderTop, P::BorderTopStyle, P::BorderTopColor };
    const auto offset = unsigned(property) - unsigned(P::MarginInlineStart);
    const bool block = (offset & 2) != 0, end = (offset & 1) != 0;
    const bool reverse = axes.reversed(block == vertical);
    const auto side = block == vertical ? (end != reverse ? 1u : 3u) : (end != reverse ? 2u : 0u);
    return Property(unsigned(edges[offset / 4]) + side);
}

auto inherited(Property property) -> bool {
    return property == P::Color || property == P::TextFillColor || property == P::Fill || property == P::Stroke || property == P::TextShadow ||
           property == P::ImageRendering || property == P::PointerEvents ||
           property == P::Visibility || property == P::BorderCollapse || property == P::BorderSpacing || property == P::CaptionSide ||
           (property >= P::Family && property != P::VerticalAlign && property != P::Decoration);
}

auto containment_text(Containment value, bool compress) -> String {
    if (!value)
        return String::make("none"_str);
    if (compress && value.layout && value.style && value.paint && !value.inline_size)
        return String::make(value.size ? "strict"_str : "content"_str);
    String result;
    const auto add = [&](bool set, ref<str> name) {
        if (set) {
            if (!result.is_empty())
                result.push_ascii(' ');
            result.push_str(name);
        }
    };
    add(value.size, "size"_str);
    add(value.inline_size, "inline-size"_str);
    add(value.layout, "layout"_str);
    add(value.style, "style"_str);
    add(value.paint, "paint"_str);
    return result;
}

auto clip_margin_text(BackgroundOrigin box, ref<str> offset) -> String {
    if (box == BackgroundOrigin::PaddingBox)
        return String::make(offset);
    const auto name = box == BackgroundOrigin::ContentBox ? "content-box"_str : "border-box"_str;
    return offset == "0px"_str ? String::make(name) : rstd::format("{} {}", name, offset);
}

auto property_name(Property property) -> ref<str> {
    for (const auto &entry : properties)
        if (property == entry.value)
            return entry.name;
    return ""_str;
}

void serialize_quoted(String &result, ref<str> value) {
    result.push_ascii('"');
    auto chars = value->chars();
    while (auto item = chars.next()) {
        const auto ch = item->to_primitive();
        if (ch == '\n' || ch == '\r' || ch == '\f') {
            result.push_str(ch == '\n' ? "\\a "_str : ch == '\r' ? "\\d "_str
                                                                 : "\\c "_str);
            continue;
        }
        if (ch == '"' || ch == '\\')
            result.push_ascii('\\');
        result.push(char32_t(ch));
    }
    result.push_ascii('"');
}

static void serialize_settings(String &result, auto features, bool omit_one) {
    if (features.is_empty())
        return result.push_str("normal"_str);
    for (usize i {}; i < features.len(); ++i) {
        if (i != usize())
            result.push_str(", "_str);
        const auto &feature = features[i];
        String tag;
        for (int shift = 24; shift >= 0; shift -= 8)
            tag.push_ascii((feature.tag >> shift) & 255);
        serialize_quoted(result, tag.as_str());
        if (!omit_one || feature.value != 1)
            result.push_str(rstd::format(" {}", feature.value).as_str());
    }
}

void serialize_features(String &result, slice<FontFeature> features) {
    serialize_settings(result, features, true);
}

void serialize_variations(String &result, slice<FontVariation> variations) {
    serialize_settings(result, variations, false);
}

auto grid_edge_text(int number, Index span, const GridLineName &name) -> String {
    String result;
    if (span)
        result = span == 1 && name ? String::make("span"_str) : rstd::format("span {}", span);
    else if (number)
        result = rstd::format("{}", number);
    else if (!name)
        return String::make("auto"_str);
    if (name) {
        if (!result.is_empty())
            result.push_ascii(' ');
        result.push_str(css::serialize_identifier((*name)->as_str()).as_str());
    }
    return result;
}

auto grid_placement(ref<str> name) -> bool {
    return same_keyword(name, "grid-column"_str) || same_keyword(name, "grid-row"_str) || same_keyword(name, "grid-area"_str);
}

} // namespace veccss::css

namespace veccss {
using namespace css;

auto GridAutoFlow::serialize() const -> String {
    if (column)
        return String::make(dense ? "column dense"_str : "column"_str);
    return String::make(dense ? "dense"_str : "row"_str);
}

auto ComputedStyle::background_layer(usize index) const -> BackgroundLayer {
    BackgroundLayer result;
    const auto select = [&](auto &field, const auto &values) {
        if (!values.is_empty())
            field = values[index % values.len()];
    };
    select(result.origin, background_origins);
    select(result.clip, background_clips);
    select(result.repeat, background_repeats);
    select(result.position, background_positions);
    select(result.size, background_sizes);
    return result;
}

auto ComputedStyle::has_background_image() const -> bool {
    for (const auto &image : background_images)
        if (image.gradient || image.has_url())
            return true;
    return false;
}

auto ComputedStyle::svg_presentation(bool root) const -> String {
    String declarations;
    const auto append = [&](ref<str> name, const SvgPaint &paint) {
        declarations.push_str(name);
        declarations.push_ascii(':');
        if (paint.kind == SvgPaint::Kind::CurrentColor)
            declarations.push_str("currentColor"_str);
        else
            declarations.push_str(property_value(name).as_str());
        declarations.push_ascii(';');
    };
    if (explicit_color || (root && color != Color { 0, 0, 0, 255 }))
        declarations = rstd::format("color:{};", property_value("color"_str));
    if (explicit_fill || (root && (fill.kind != SvgPaint::Kind::Solid || fill.color != Color { 0, 0, 0, 255 })))
        append("fill"_str, fill);
    if (explicit_stroke || (root && stroke.kind != SvgPaint::Kind::None))
        append("stroke"_str, stroke);
    return declarations;
}

namespace {
auto keyword(const auto &table, auto value) -> String {
    for (const auto &entry : table)
        if (entry.value == value)
            return String::make(entry.name);
    return {};
}
} // namespace

auto Transition::easing() const -> String { return timing.serialize(); }

auto ComputedStyle::pseudo_property_value(GeneratedPseudo side, ref<str> name, Option<Size> containing) const -> String {
    const auto &pseudo = side == GeneratedPseudo::After ? after : before;
    if (name == "content"_str) {
        if (!pseudo || !(*pseudo)->has_content)
            return String::make("none"_str);
        String result;
        serialize_quoted(result, (*pseudo)->text.as_str());
        return result;
    }
    const auto *box = pseudo ? &(*pseudo)->style : nullptr;
    if (!box) {
        if (auto p = lookup(name, properties); p && inherited(*p))
            return property_value(name);
        if (name == "display"_str && (is_grid() || is_flex()))
            return String::make("block"_str);
        return ComputedStyle {}.property_value(name);
    }
    if (name == "display"_str && (is_flex() || is_grid() || out_of_flow(box->position) || box->floating != FloatSide::None))
        return keyword(displays, box->blockified());
    if (containing && (*pseudo)->has_content && box->display != Display::None &&
        (name == "width"_str || name == "height"_str)) {
        const bool horizontal = name == "width"_str;
        const auto &size = horizontal ? box->width : box->height;
        if (size.unit == LengthUnit::Percent)
            return rstd::format("{}px", size.used(horizontal ? containing->width : containing->height, box->font_size));
    }
    return box->property_value(name);
}

auto ComputedStyle::property_value(ref<str> name, Option<Size> reference_box) const -> String {
    if (name == "content"_str)
        return String::make("normal"_str);
    if (name->starts_with("grid-"_str)) {
        if (name == "grid-auto-flow"_str)
            return grid.auto_flow.serialize();
        struct Edge {
            int number;
            Index span;
            const GridLineName &name;
        };
        const Edge edges[] { { grid.row, grid.row_start_span, grid.row_name },
                             { grid.column, grid.column_start_span, grid.column_name },
                             { grid.row_end, grid.row_end_span, grid.row_end_name },
                             { grid.column_end, grid.column_end_span, grid.column_end_name } };
        const ref<str> properties[] { "grid-row-start"_str, "grid-column-start"_str, "grid-row-end"_str, "grid-column-end"_str };
        for (unsigned i {}; i < 4; ++i)
            if (name == properties[i])
                return grid_edge_text(edges[i].number, edges[i].span, edges[i].name);
        if (grid_placement(name)) {
            const bool area = name == "grid-area"_str;
            const auto count = area ? usize(4) : usize(2);
            const auto edge = [&](usize i) -> const Edge & {
                return edges[area ? i.to_primitive() : i.to_primitive() * 2 + (name == "grid-column"_str)];
            };
            String values[4];
            for (usize i {}; i < count; ++i)
                values[i.to_primitive()] = grid_edge_text(edge(i).number, edge(i).span, edge(i).name);
            return grid_shorthand_text(count, [&](usize i) {
                return values[i.to_primitive()].as_str();
            },
                                       [&](usize i) {
                                           return edge(i).name && !edge(i).span && !edge(i).number;
                                       });
        }
    }
    const auto keywords = [&](const auto &table, const auto &values, auto initial) {
        if (values.is_empty())
            return keyword(table, initial);
        String result;
        for (const auto value : values) {
            if (!result.is_empty())
                result.push_str(", "_str);
            result.push_str(keyword(table, value).as_str());
        }
        return result;
    };
    if (name == "writing-mode"_str)
        return keyword(writing_modes, writing_mode);
    if (name == "container-type"_str)
        return keyword(container_types, container_type);
    if (name == "float"_str)
        return keyword(float_sides, floating);
    if (name == "clear"_str)
        return keyword(clear_sides, clear);
    if (name == "background-clip"_str || name == "-webkit-background-clip"_str)
        return keywords(background_boxes, background_clips, BackgroundOrigin::BorderBox);
    if (name == "background-origin"_str)
        return keywords(background_boxes, background_origins, BackgroundOrigin::PaddingBox);
    if (name == "background-repeat"_str)
        return keywords(repeat_keywords, background_repeats, BackgroundRepeat::Repeat);
    if (name == "display"_str && webkit_box)
        return String::make(display == Display::InlineBlock ? "-webkit-inline-box"_str : "-webkit-box"_str);
    if (name == "display"_str)
        return keyword(displays, display);
    if (name == "line-clamp"_str || name == "-webkit-line-clamp"_str) {
        const auto limit = name == "line-clamp"_str ? line_clamp : webkit_line_clamp;
        return limit ? rstd::format("{}", limit) : String::make("none"_str);
    }
    if (name == "-webkit-box-orient"_str)
        return String::make(webkit_vertical ? "vertical"_str : "horizontal"_str);
    if (name == "position"_str)
        return keyword(positions, position);
    if (name == "box-sizing"_str)
        return keyword(box_sizing, border_box);
    if (name == "border-collapse"_str)
        return String::make(border_collapse ? "collapse"_str : "separate"_str);
    if (name == "caption-side"_str)
        return keyword(caption_side, caption_bottom);
    if (name == "table-layout"_str)
        return String::make(fixed_table ? "fixed"_str : "auto"_str);
    if (name == "border-spacing"_str)
        return border_spacing.width == border_spacing.height ? rstd::format("{}px", border_spacing.width)
                                                             : rstd::format("{}px {}px", border_spacing.width, border_spacing.height);
    if (name == "text-align"_str)
        return keyword(alignments, text_align);
    auto dimension = [](const Length &value) {
        return value.computed_value();
    };
    if (name == "vertical-align"_str)
        return vertical_shift != Length {} ? dimension(vertical_shift) : keyword(verticals, vertical_align);
    if (name == "text-indent"_str)
        return dimension(text_indent);
    if (name == "font-feature-settings"_str) {
        String result;
        serialize_features(result, font_features.as_slice());
        return result;
    }
    if (name == "font-variation-settings"_str) {
        String result;
        serialize_variations(result, font_variations.as_slice());
        return result;
    }
    if (name == "letter-spacing"_str)
        return letter_spacing == Length {} ? String::make("normal"_str) : dimension(letter_spacing);
    if (name == "translate"_str) {
        if (!translate)
            return String::make("none"_str);
        const auto &offset = **translate;
        if (offset.y == Length {})
            return dimension(offset.x);
        return rstd::format("{} {}", dimension(offset.x).as_str(), dimension(offset.y).as_str());
    }
    if (name == "rotate"_str)
        return rotate ? rstd::format("{}deg", rotate->degrees) : String::make("none"_str);
    if (name == "scale"_str) {
        if (!scale)
            return String::make("none"_str);
        if (scale->z != 1)
            return rstd::format("{} {} {}", scale->x, scale->y, scale->z);
        return scale->x == scale->y ? rstd::format("{}", scale->x) : rstd::format("{} {}", scale->x, scale->y);
    }
    if (name == "transform"_str) {
        if (!transform || !reference_box)
            return String::make("none"_str);
        const auto &linear = (*transform)->linear;
        const auto offset = (*transform)->translation(*reference_box, font_size);
        if ((*transform)->scale_z != 1)
            return rstd::format("matrix3d({}, {}, 0, 0, {}, {}, 0, 0, 0, 0, {}, 0, {}, {}, 0, 1)", linear.a, linear.b, linear.c, linear.d, (*transform)->scale_z, offset.x, offset.y);
        return rstd::format("matrix({}, {}, {}, {}, {}, {})", linear.a, linear.b, linear.c, linear.d, offset.x, offset.y);
    }
    if (name == "transform-origin"_str) {
        if (reference_box) {
            const auto origin = transform_origin(*reference_box);
            return rstd::format("{}px {}px", origin.x, origin.y);
        }
        return rstd::format("{} {}", dimension(transform_origin_x).as_str(), dimension(transform_origin_y).as_str());
    }
    auto sides = [&](const auto &values, auto serialize) -> String {
        const auto count = shorthand_count(usize(4), [&](unsigned i, unsigned j) {
            return values[i] == values[j];
        });
        String output;
        for (unsigned i {}; i < count.to_primitive(); ++i) {
            auto value = serialize(values[i]);
            if (value.is_empty())
                return {};
            if (i)
                output.push_ascii(' ');
            output.push_str(value.as_str());
        }
        return output;
    };
    if (name == "border-radius"_str) {
        String axes[4][2];
        for (unsigned i {}; i < 4; ++i) {
            axes[i][0] = dimension(border_radius[i].x);
            axes[i][1] = dimension(border_radius[i].y);
        }
        return radius_shorthand([&](unsigned i, bool vertical) {
            return axes[i][vertical].as_str();
        });
    }
    if (name == "border-style"_str)
        return sides(border_style, [&](BorderStyle value) {
            return keyword(border_styles, value);
        });
    if (name == "scroll-margin"_str || name == "scroll-padding"_str) {
        const auto &edges = name == "scroll-margin"_str ? scroll_edges().margin : scroll_edges().padding;
        const Length values[] { edges.top, edges.right, edges.bottom, edges.left };
        return sides(values, dimension);
    }
    if (name == "inset"_str) {
        const Length values[] { inset.top, inset.right, inset.bottom, inset.left };
        return sides(values, dimension);
    }
    if (name == "padding"_str || name == "border-width"_str || name == "margin"_str) {
        const auto &edges = name == "padding"_str ? padding : name == "margin"_str ? margin
                                                                                   : border_width;
        const Length values[] { edges.top, edges.right, edges.bottom, edges.left };
        return sides(values, dimension);
    }
    const auto p = lookup(name, properties);
    if (p && *p >= P::Top && *p <= P::Left) {
        const Length values[] { inset.top, inset.right, inset.bottom, inset.left };
        return dimension(values[unsigned(*p) - unsigned(P::Top)]);
    }
    if (p && *p >= P::BorderTopLeftRadius && *p <= P::BorderBottomLeftRadius) {
        const auto &radius = border_radius[unsigned(*p) - unsigned(P::BorderTopLeftRadius)];
        auto text = dimension(radius.x);
        if (radius.x != radius.y) {
            text.push_ascii(' ');
            text.push_str(dimension(radius.y).as_str());
        }
        return text;
    }
    if (p && *p >= P::InlineSize)
        return property_value(property_name(physical_property(*p, writing_mode, direction)), reference_box);
    if (p && *p == P::OverflowWrap)
        return keyword(overflow_wrap_modes, overflow_wrap);
    if (p && (*p == P::Width || *p == P::Height)) {
        const bool horizontal = *p == P::Width;
        if (reference_box)
            return rstd::format("{}px", horizontal ? reference_box->width : reference_box->height);
        return dimension(horizontal ? width : height);
    }
    if (p && *p >= P::ScrollMarginTop && *p <= P::ScrollPaddingLeft)
        return dimension(scroll_edge(scroll_edges(), *p));
    if (p && *p >= P::MaskOrigin && *p <= P::MaskSize) {
        const MaskLayer initial;
        const auto &layer = mask ? **mask : initial;
        if (*p == P::MaskImage) {
            if (!layer.image.has_url())
                return layer.image.gradient ? layer.image.source.clone() : String::make("none"_str);
            String result = String::make("url("_str);
            serialize_quoted(result, layer.image.source.as_str());
            result.push_ascii(')');
            return result;
        }
        if (*p == P::MaskOrigin || *p == P::MaskClip)
            return keyword(background_boxes, *p == P::MaskOrigin ? layer.geometry.origin : layer.geometry.clip);
        if (*p == P::MaskRepeat)
            return keyword(repeat_keywords, layer.geometry.repeat);
        if (*p == P::MaskSize) {
            const auto &size = layer.geometry.size;
            if (size.fit != ObjectFit::None)
                return keyword(object_fits, size.fit);
            if (size.height.unit == LengthUnit::Auto)
                return dimension(size.width);
            return rstd::format("{} {}", dimension(size.width), dimension(size.height));
        }
        const auto position = [&](ObjectPosition::Axis axis) {
            if (axis.from_end)
                return axis.offset == Length {} ? String::make("100%"_str) : rstd::format("calc(100% - {})", dimension(axis.offset));
            return axis.offset == Length {} ? String::make("0%"_str) : dimension(axis.offset);
        };
        return rstd::format("{} {}", position(layer.geometry.position.x), position(layer.geometry.position.y));
    }
    if (p && *p >= P::MarginTop && *p <= P::BorderLeftStyle) {
        if (*p >= P::BorderTopStyle)
            return keyword(border_styles, border_style[border_index(*p)]);
        const auto &edges = *p >= P::BorderTop ? border_width : *p >= P::PaddingTop ? padding
                                                                                    : margin;
        const Length values[] { edges.top, edges.right, edges.bottom, edges.left };
        return dimension(values[(unsigned(*p) - unsigned(P::MarginTop)) % 4]);
    }
    if (name == "overflow"_str) {
        auto value = keyword(overflows, overflow_x);
        if (overflow_x != overflow_y) {
            value.push_ascii(' ');
            value.push_str(keyword(overflows, overflow_y).as_str());
        }
        return value;
    }
    if (name == "overflow-x"_str || name == "overflow-y"_str)
        return keyword(overflows, name == "overflow-x"_str ? overflow_x : overflow_y);
    if (name == "overflow-clip-margin"_str)
        return clip_margin_text(overflow_clip_margin.box, Length(overflow_clip_margin.offset).computed_value().as_str());
    if (name == "contain"_str)
        return containment_text(contained, true);
    if (name == "will-change"_str)
        return will_change ? (*will_change)->names.clone() : String::make("auto"_str);
    if (name == "text-overflow"_str)
        return keyword(text_overflows, text_overflow);
    if (name == "visibility"_str)
        return keyword(visibilities, visibility);
    if (name == "pointer-events"_str)
        return String::make(pointer_events ? "auto"_str : "none"_str);
    if (name == "object-fit"_str)
        return keyword(object_fits, object_fit);
    if (name == "white-space"_str)
        return keyword(whitespace_modes, white_space);
    if (name == "flex-direction"_str)
        return keyword(flex_directions, flex.direction);
    if (name == "justify-self"_str)
        return grid.justify_self ? keyword(align_items, *grid.justify_self) : String::make("auto"_str);
    if (name == "justify-items"_str)
        return grid.justify_items ? keyword(align_items, *grid.justify_items) : String::make("legacy"_str);
    if (name == "font-size"_str)
        return rstd::format("{}px", font_size);
    if (name == "line-height"_str)
        return normal_line_height ? String::make("normal"_str) : rstd::format("{}px", line_height);
    if (name == "font-family"_str) {
        String result;
        auto append = [&](ref<str> family) {
            if (family.contains(","_str) || family.contains("\""_str) || family.contains("\\"_str))
                serialize_quoted(result, family);
            else
                result.push_str(family);
        };
        append(font_family.as_str());
        for (const auto &fallback : font_fallbacks) {
            result.push_str(", "_str);
            append(fallback.as_str());
        }
        return result;
    }
    if (name == "font-style"_str) {
        if (!italic)
            return String::make("normal"_str);
        if (oblique_angle)
            return rstd::format("oblique {}deg", double(*oblique_angle));
        return String::make(oblique ? "oblique"_str : "italic"_str);
    }
    if (name == "font-weight"_str)
        return rstd::format("{}", font_weight);
    if (name == "opacity"_str)
        return rstd::format("{}", opacity);
    if (name == "transition"_str)
        return transition.lists ? transition_shorthand(transition, **transition.lists, false) : transition_shorthand(transition, {}, false);
    if (transition.lists && name->starts_with("transition-"_str)) {
        const auto &lists = **transition.lists;
        auto property = lookup(name, properties);
        if (property && *property >= P::TransitionProperty && *property <= P::TransitionBehavior) {
            const auto &values = lists.*transition_member(*property);
            if (values)
                return transition_value(*property, values);
        }
        if (name == "transition-timing-function"_str && lists.curves) {
            String text;
            for (const auto &curve : **lists.curves) {
                if (!text.is_empty())
                    text.push_str(", "_str);
                text.push_str(curve.serialize().as_str());
            }
            return text;
        }
    }
    if (name == "transition-property"_str)
        return keyword(transition_properties, transition.property);
    if (name == "transition-behavior"_str)
        return String::make(transition.discrete ? "allow-discrete"_str : "normal"_str);
    if (name == "transition-timing-function"_str)
        return transition.easing();
    if (name == "animation"_str)
        return animation ? animation_shorthand(**animation, animation_timing, false) : animation_shorthand({}, animation_timing, false);
    if (name->starts_with("animation-"_str)) {
        if (name == "animation-range"_str)
            return animation ? animation_range((**animation).range_starts, (**animation).range_ends) : String::make("normal"_str);
        if (auto property = lookup(name, properties); property && ((*property >= P::AnimationName && *property <= P::AnimationRangeEnd) || *property == P::AnimationComposition))
            return animation ? animation_value(*property, (**animation).*animation_member(*property), false, !(**animation).default_timeline()) : animation_value(*property, {});
    }
    if (name == "animation-timing-function"_str) {
        if (!animation_timing)
            return String::make("ease"_str);
        String text;
        for (const auto &easing : **animation_timing) {
            if (!text.is_empty())
                text.push_str(", "_str);
            text.push_str(easing.serialize().as_str());
        }
        return text;
    }
    if (name == "transition-duration"_str || name == "transition-delay"_str)
        return rstd::format("{}s", (name == "transition-duration"_str ? transition.duration_ms : transition.delay_ms) / 1000);
    if (name == "order"_str)
        return rstd::format("{}", order);
    if (name == "z-index"_str)
        return z_auto ? String::make("auto"_str) : rstd::format("{}", z_index);
    auto serialize_color = [](Color c) -> String {
        if (c.alpha == 255)
            return rstd::format("rgb({}, {}, {})", unsigned(c.red), unsigned(c.green), unsigned(c.blue));
        auto a = double((unsigned(c.alpha) * 1000 + 127) / 255) / 1000;
        return rstd::format("rgba({}, {}, {}, {})", unsigned(c.red), unsigned(c.green), unsigned(c.blue), a);
    };
    if (name == "-webkit-text-fill-color"_str)
        return serialize_color(text_fill_color ? *text_fill_color : color);
    if (name == "color"_str || name == "background-color"_str)
        return serialize_color(name == "color"_str ? color : background);
    if (name == "backdrop-filter"_str)
        return backdrop_blur ? rstd::format("blur({}px)", *backdrop_blur) : String::make("none"_str);
    if (name == "filter"_str || name == "-webkit-filter"_str) {
        if (filters.is_empty())
            return String::make("none"_str);
        String result;
        for (const auto &op : filters.items()) {
            if (!result.is_empty())
                result.push_ascii(' ');
            if (op.kind == FilterOperation::Kind::Blur)
                result.push_str(rstd::format("blur({}px)", op.sigma).as_str());
            else if (op.kind == FilterOperation::Kind::Brightness)
                result.push_str(rstd::format("brightness({})", op.amount).as_str());
            else
                result.push_str(rstd::format("drop-shadow({} {}px {}px {}px)", serialize_color(op.shadow_color(color)), op.offset.x, op.offset.y, op.sigma).as_str());
        }
        return result;
    }
    if (name == "box-shadow"_str || name == "text-shadow"_str) {
        const bool box = name == "box-shadow"_str;
        const auto &shadows = box ? box_shadows : text_shadows;
        if (shadows.is_empty())
            return String::make("none"_str);
        String result;
        for (const auto &shadow : shadows) {
            if (!result.is_empty())
                result.push_str(", "_str);
            result.push_str(serialize_color(shadow.color ? *shadow.color : color).as_str());
            result.push_str(rstd::format(" {}px {}px {}px", shadow.offset.x, shadow.offset.y, shadow.blur).as_str());
            if (box)
                result.push_str(rstd::format(" {}px", shadow.spread).as_str());
            if (shadow.inset)
                result.push_str(" inset"_str);
        }
        return result;
    }
    if (name == "d"_str) {
        if (svg_path.is_empty())
            return String::make("none"_str);
        auto path = String::make("path("_str);
        serialize_quoted(path, svg_path.as_str());
        path.push_ascii(')');
        return path;
    }
    if (name == "fill"_str || name == "stroke"_str) {
        const auto &paint = name == "fill"_str ? fill : stroke;
        if (paint.kind == SvgPaint::Kind::None)
            return String::make("none"_str);
        return serialize_color(paint.kind == SvgPaint::Kind::CurrentColor ? color : paint.color);
    }
    if (p && *p >= P::BorderTopColor && *p <= P::BorderLeftColor)
        return serialize_color(border_color_at(unsigned(*p) - unsigned(P::BorderTopColor)));
    if (name == "border-color"_str) {
        const Color values[] { border_color_at(0), border_color_at(1), border_color_at(2), border_color_at(3) };
        return sides(values, serialize_color);
    }
    return {};
}

} // namespace veccss
