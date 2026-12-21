module veccss:css.stylesheet;
import :model;
import :css;
import :css.selector;
import :css.declaration;
import rstd;

using namespace rstd::prelude;

namespace veccss::css {
struct SelectorList {
    Vec<Selector> selectors;
    String text;
};

struct Rule {
    SelectorList prelude;
    Vec<Declaration> declarations;
    MediaQuery query;
};
struct SheetRule {
    StyleSheet::RuleType type;
    usize style_index {};
    usize count {};
    Option<rstd::sync::Arc<Rule>> inserted;
    Option<rstd::sync::Arc<SelectorList>> edited;

    auto rule(slice<Rule> source, usize offset = {}) const -> const Rule & {
        return inserted ? **inserted : source[style_index + offset];
    }
    auto prelude(const Rule &rule) const -> const SelectorList & {
        return edited ? **edited : rule.prelude;
    }
};

} // namespace veccss::css

namespace veccss {
struct StyleSheet::State {
    struct Contents {
        StyleOrigin origin;
        Source source;
        Vec<css::Rule> rules;
        Vec<String> imports;
        Vec<FontFace> faces;
    };
    rstd::sync::Arc<Contents> contents;
    Vec<css::SheetRule> order;

    auto collect_insertions(const State &before, Vec<const css::Selector *> &added) const -> bool;
};
} // namespace veccss
