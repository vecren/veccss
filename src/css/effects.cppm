module veccss:css.effects;
import rstd;
import :model;
import :css;
import :css.property;
import :css.values;
import :css.declaration;
import :css.cascade;

using namespace rstd::prelude;

namespace veccss::css {
class StyleResolver;
struct StyleEndpoint {
    Option<TransformList> transform;
    Length length;
    Color color;
    Display display {};
    Visibility visibility {};
    FilterList filters;
    auto clone() const -> StyleEndpoint {
        return { transform ? Some(TransformList(*transform)) : Option<TransformList> {}, length, color, display, visibility, filters.clone() };
    }
    auto operator==(const StyleEndpoint &) const -> bool = default;
    static auto read(const ComputedStyle &, TransitionProperty) -> StyleEndpoint;
    void write(ComputedStyle &, TransitionProperty) const;
    auto text(TransitionProperty) const -> String;
    auto compose(TransitionProperty, StyleEndpoint value, AnimationTiming::Composite mode) const -> StyleEndpoint;
    auto interpolate(TransitionProperty, const StyleEndpoint &to, Scalar progress) const -> StyleEndpoint;
};

auto animation_property(Property property) -> Option<TransitionProperty>;
auto specified_frame(TransitionProperty property, rstd::sync::Arc<Declaration> entry) -> AnimationValue;
auto important_properties(const Cascade &cascade) -> unsigned;

class StyleEffects {
    struct Track {
        StyleSample sample;
        Option<StyleEndpoint> base;
    };
    struct Element {
        const Document *owner;
        NodeHandle target;
        Vec<Track> tracks;
    };
    rstd::collections::HashMap<NodeId, Element> active;

  public:
    Vec<TransitionChange> changes;
    void begin(const Document &document, rstd::uint64_t removal_revision);
    auto set(const Document &, NodeId, StyleSample) -> bool;
    void apply_variables(NodeId, Cascade &) const;
    auto resolve(const StyleResolver &, const Document &, NodeId, const ComputedStyle *previous, ComputedStyle &style,
                 bool parent_rendered, unsigned important, Scalar root_em, const Computation &context) -> bool;
    auto underlying(NodeId id, TransitionProperty property) const -> const StyleEndpoint *;
};
} // namespace veccss::css

namespace veccss {
struct AnimationValue::Data {
    css::StyleEndpoint value;
    Option<rstd::sync::Arc<css::Declaration>> declaration;
};
} // namespace veccss
