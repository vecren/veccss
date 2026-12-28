module veccss:css.rule_index;
import rstd;
import :model;
import :css;
import :css.selector;
import :css.declaration;
import :css.stylesheet;
import :css.cascade;

using namespace rstd::prelude;

namespace veccss::css {

class RuleIndex {
    struct Candidate {
        const Rule *rule;
        const Selector *selector;
        unsigned origin;
        usize order;
        NodeHandle scope;
        rstd::uint64_t ancestors {};
    };
    using Bucket = Vec<Candidate>;
    using IndexMap = rstd::collections::HashMap<String, Bucket>;
    IndexMap tags, classes, ids;
    Bucket universal;
#if LITO_FEAT_INCREMENTAL_STYLE
    struct Keyframes {
        const rstd::sync::Arc<AnimationRule> *rule;
        NodeHandle scope;
        unsigned origin;
    };
    rstd::collections::HashMap<String, Vec<Keyframes>> keyframes;
#endif

    static auto token_bits(const IndexMap &map, ref<str> token) -> rstd::uint64_t;
    void index(Candidate candidate);

  public:
    using Observe = dyn<rstd::Fn<void(const Selector &)>>;
    void rebuild(slice<StyleSheet> sheets, Option<Scalar> width, Option<ref<Observe>> observe);
#if LITO_FEAT_INCREMENTAL_STYLE
    auto animation_rule(const Document &document, NodeId shadow, const String &name) const -> const rstd::sync::Arc<AnimationRule> *;
#endif
    void match(const Document &document, NodeId id, NodeId shadow, rstd::uint64_t &ancestry,
               Cascade &cascade, RelativeMatches &relative) const;
};

} // namespace veccss::css
