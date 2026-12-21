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

    static auto token_bits(const IndexMap &map, ref<str> token) -> rstd::uint64_t;
    void index(Candidate candidate);

  public:
    using Observe = dyn<rstd::Fn<void(const Selector &)>>;
    void rebuild(slice<StyleSheet> sheets, Option<Scalar> width, Option<ref<Observe>> observe);
    void match(const Document &document, NodeId id, NodeId shadow, rstd::uint64_t &ancestry,
               Cascade &cascade, RelativeMatches &relative) const;
};

} // namespace veccss::css
