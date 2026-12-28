module veccss:css.resolver;
import rstd;
import :model;
import :css;
import :css.selector;
import :css.values;
import :css.declaration;
import :css.cascade;
import :css.rule_index;

using namespace rstd::prelude;

namespace veccss::css {
class StyleEffects;

struct StylePass {
    RelativeMatches relative;
    rstd::collections::HashMap<String, Vec<Declaration>> shared_hints;
    InlineCache *inline_cache {};
    Vec<Declaration> local_style;
#if LITO_FEAT_INCREMENTAL_STYLE
    StyleEffects *effects {};
    bool parent_rendered {};
    bool track_transitions {};
    Option<ComputedStyle> previous;
#endif

    auto inline_style(NodeId id, Option<ref<str>> value) -> const Vec<Declaration> *;
};

class StyleResolver {
    struct Variable {
        String name;
        Option<String> value;
        enum { Pending,
               Visiting,
               Done,
               Cyclic } state { Pending };
    };
    struct Metadata {
        LineHeight line;
        Size container;
        Vec<Variable> variables;
        NodeId variable_parent { no_node }, box_parent { no_node };
        rstd::uint64_t ancestry {};
        NodeId shadow { no_node };
    };
    struct Substitution;
    RuleIndex rules;
    Vec<Metadata> metadata_;
    ComputedStyle defaults;
    Vec<Declaration> svg_viewport_defaults;
    Scalar root_em { defaults.font_size };
    bool has_root {};
    Size viewport;

    auto compute(Winners &cascade, ComputedStyle &style, LineHeight &metadata,
                 const ComputedStyle &parent, const LineHeight &parent_flags, NodeId variable_parent,
                 Vec<Variable> &variables, const Computation &context, bool root = false) -> Option<String>;
    auto generated(Option<Box<Winners>> &winners, NodeId host, bool after, const Computation &context) -> Option<Box<GeneratedText>>;

  public:
    struct Resolved {
        bool displayed, accepts_opacity;
        bool accepts_display {}, exiting {};
    };

    Vec<ComputedStyle> styles;
    StyleResolver();
    void resize(usize count);
    void prepare(const Document &document, slice<StyleSheet> sheets, Option<Scalar> width,
                 Option<Scalar> height, Option<ref<RuleIndex::Observe>> observe = {});
    void reset_root();
    auto resolve(const Document &document, NodeId id, StylePass &pass) -> Resolved;
#if LITO_FEAT_INCREMENTAL_STYLE
    auto substitute(NodeId, const Declaration &) const -> Vec<Declaration>;
    auto animation_rule(const Document &document, NodeId id, const String &name) const -> const rstd::sync::Arc<AnimationRule> * {
        return rules.animation_rule(document, metadata_[usize(id)].shadow, name);
    }
#endif
    auto variable(NodeId id, ref<str> name) const -> Option<ref<str>>;
};

} // namespace veccss::css
