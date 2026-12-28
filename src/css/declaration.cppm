module veccss:css.declaration;
import :model;
import :css;
import :css.tokenizer;
import :css.property;
import :css.values;
import rstd;

using namespace rstd::prelude;

namespace veccss::css {
using BackgroundLayers = rstd::sync::Arc<Vec<BackgroundLayer>>;

struct SpecifiedShadow {
    Length lengths[4];
    Option<Color> color;
    bool inset {};
};

struct SpecifiedFilter {
    FilterOperation::Kind kind;
    Length sigma, x, y;
    Option<Color> color;
    Scalar amount { 1 };
};

struct Declaration {
    Property property;
    String value;
    bool important {};
    Resolution resolved { resolution(value.as_str()) };
    int grid_line {};
    Index grid_span {};
    GridAutoFlow grid_flow;
    GridLineName grid_name;
    GridRepeat grid_repeat;
    GridLineList grid_lines;
    Vec<GridTrack> tracks;
    Vec<Length> terms;
    Index radius_split {};
    Option<Scalar> number;
    Vec<DeferredNumber> numbers;
    Option<Box<Transform>> transform;
    AspectRatio ratio;
    bool quoted {};
    BackgroundOrigin clip_box { BackgroundOrigin::PaddingBox };
    Containment containment;
    Option<rstd::sync::Arc<WillChange>> will_change;
    String name;
    Vec<BackgroundImage> images;
    Option<BackgroundLayers> layers;
    Vec<SpecifiedShadow> shadows;
    Option<Box<Vec<SpecifiedFilter>>> filters;
    Vec<FontFeature> features;
    Vec<FontVariation> variations;
    EasingList easing;
    AnimationList animation;
    TransitionList transitions;

    auto radius_axis(bool vertical) const -> ref<str> {
        const auto text = value.as_str();
        if (!radius_split)
            return text;
        return vertical ? part(text, usize(radius_split) + usize(1), text->len()) : part(text, {}, usize(radius_split));
    }

    auto same_property(const Declaration &other) const -> bool {
        return property == other.property && (property != P::Custom || name == other.name);
    }
};

struct VariableUse {
    usize start;
    bool environment;
};

struct TimingNumbers {
    Vec<DeferredNumber> durations, delays, counts;
    auto read(Option<Box<TimingText>> &text, Property property, usize index, ref<str> input,
              Option<Calculation> &formula) -> Option<Scalar>;
    auto take(Property property) -> Vec<DeferredNumber>;
};

void assign_fixed(Vec<Declaration> &output, ref<str> name, ref<str> value, bool important);
void declare_timing(Vec<Declaration> &output, Property property, Vec<Easing> values, bool important, Vec<DeferredNumber> numbers, ref<str> specified);
void animation_declarations(Vec<Declaration> &output, Option<Property> property, ref<str> value, bool important);
void attachment_declarations(Vec<Declaration> &output, Option<Property> property, ref<str> value, bool important);
auto computed_attachments(const AnimationList &, Scalar em_size, Scalar root_em, const Computation &) -> AnimationList;
void transition_declarations(Vec<Declaration> &output, Option<Property> property, ref<str> value, bool important);
auto keyframes_name(ref<str> value, bool &quoted) -> Option<String>;
auto custom_name(ref<str> name) -> bool;
auto next_variable(Tokenizer &cursor) -> Option<VariableUse>;
auto environment_value(ref<str> name) -> Option<ref<str>>;
void assign(Vec<Declaration> &output, ref<str> name, ref<str> value, bool important);
auto property_declarations(ref<str> name, ref<str> value, bool important) -> Vec<Declaration>;
auto feature_condition(Tokenizer &cursor, unsigned depth, bool allow_declaration) -> Option<bool>;
auto declarations(Tokenizer &cursor, bool in_rule) -> Vec<Declaration>;
auto inline_declarations(ref<str> source) -> Vec<Declaration>;
auto inline_properties(ref<str> text) -> Vec<Declaration>;
auto put_property(Vec<Declaration> &entries, Declaration &&entry, bool replace) -> bool;

#if LITO_FEAT_CSSOM
auto serialize_declarations(slice<rstd::sync::Arc<Declaration>> entries) -> String;
auto property_value(slice<rstd::sync::Arc<Declaration>> entries, ref<str> name) -> String;
auto grid_implicit_edge(const Declaration &edge) -> bool;
auto serialize_declarations(slice<Declaration> entries) -> String;
#endif

} // namespace veccss::css

#if LITO_FEAT_CSSOM
namespace veccss {
struct StyleDeclaration::State {
    String source;
    Vec<css::Declaration> entries;

    explicit State(ref<str> text);
    auto edit(ref<str> name, ref<str> value, bool important) -> bool;
    auto read(ref<str> name, String *value) const -> bool;
};
} // namespace veccss
#endif
