module veccss:css.selector;
import :model;
import :css;
import :css.tokenizer;
import rstd;

using namespace rstd::prelude;

namespace veccss::css {
enum class Match { Tag,
                   Class,
                   Id,
                   Attribute,
                   Exact,
                   Includes,
                   Dash,
                   Prefix,
                   Suffix,
                   Substring,
                   FirstChild,
                   LastChild,
                   Empty,
                   Modal,
                   PopoverOpen,
                   Target,
                   Focus,
                   FocusVisible,
                   FocusWithin,
                   Hover,
                   Active,
                   Checked,
                   Indeterminate,
                   Valid,
                   Invalid,
                   Disabled,
                   Enabled,
                   Root,
                   Scope,
                   NoNamespace,
                   Visited,
                   Link };
enum class Relation { Descendant,
                      Child,
                      Adjacent,
                      Subsequent };
struct Condition {
    Match match;
    String name, value;
    bool any_namespace {};
};
struct Selector;
enum class Function { Is,
                      Where,
                      Not,
                      Has,
                      Nth,
                      Host,
                      HostContext };
struct Predicate {
    Function kind;
    Vec<Selector> arguments;
    int a {}, b { 1 };
    bool from_end {}, of_type {}, only {};
};

struct Compound {
    Vec<Condition> conditions;
    Vec<Predicate> predicates;
    Relation relation { Relation::Descendant };
    bool host {};
};
struct Specificity {
    unsigned ids {}, classes {}, tags {};
    auto operator==(const Specificity &) const -> bool = default;
    auto operator>(const Specificity &other) const -> bool {
        if (ids != other.ids)
            return ids > other.ids;
        if (classes != other.classes)
            return classes > other.classes;
        return tags > other.tags;
    }
};
enum class PseudoElement { Before,
                           After,
                           ProgressBar,
                           ProgressValue,
                           None };
struct Selector {
    Vec<Compound> compounds;
    Specificity weight;
    PseudoElement pseudo { PseudoElement::None };
};

struct RelativeMatch {
    NodeId anchor, shadow;
    bool result;
};
#if LITO_FEAT_INCREMENTAL_STYLE
struct RelativeAnchors {
    struct Test {
        const Selector *selector;
        NodeId shadow;
        bool result;
    };
    struct Dependency {
        Vec<Test> tests;
        rstd::uint64_t checked {};
        bool descendants {}, siblings {}, exhausted {};
    };
    rstd::collections::HashMap<NodeId, Dependency> nodes;
    bool siblings {};

    void observe(NodeId id, const Selector &selector, NodeId shadow, bool result, bool exhausted);
    auto changed(const Document &document, NodeId id, bool sibling, rstd::uint64_t revision) -> bool;
};
#endif
struct RelativeMatches {
#if LITO_FEAT_INCREMENTAL_STYLE
    RelativeAnchors *anchors {};
#endif
    rstd::collections::HashMap<const Selector *, RelativeMatch> cache;
};

auto parse_selector_list(ref<str> source) -> Vec<Selector>;
auto supports_selector(Tokenizer &cursor) -> bool;
auto matches_subject(const Selector &selector, const Document &doc, NodeId id, NodeId shadow,
                     RelativeMatches &relative) -> bool;
#if LITO_FEAT_INCREMENTAL_STYLE
auto could_match_anchor(const Compound &anchor, const Document &document, NodeId id) -> bool;
#endif
auto edge_child(const Document &doc, NodeId parent, bool last) -> NodeId;
auto focus_parent(const Document &doc, NodeId id, bool within) -> NodeId;

} // namespace veccss::css
