module veccss:css.stylesheet;
import :model;
import :css;
import :css.selector;
import :css.tokenizer;
import :css.declaration;
import rstd;

using namespace rstd::prelude;

namespace veccss::css {
struct SelectorList {
    Vec<Selector> selectors;
#if LITO_FEAT_CSSOM
    String text;
#endif
};

struct Rule {
    SelectorList prelude;
    Vec<Declaration> declarations;
    MediaQuery query;
    Option<rstd::sync::Arc<AnimationRule>> keyframes;
};

struct KeyframeBlock {
    Vec<Scalar> offsets;
    Vec<rstd::sync::Arc<Declaration>> entries;
    static auto selectors(ref<str>) -> Vec<Scalar>;
    static auto read(Tokenizer &) -> Option<KeyframeBlock>;
    void set_declarations(Vec<Declaration> &&);
#if LITO_FEAT_CSSOM
    auto into_rule() && -> KeyframeRule;
#endif
};

auto read_style_rule(Tokenizer &cursor, ref<str> prelude, MediaQuery query) -> Option<Rule>;
auto read_keyframes(ref<str> name, ref<str> content, MediaQuery query) -> Option<Rule>;

#if LITO_FEAT_CSSOM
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
#endif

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
#if LITO_FEAT_CSSOM
    Vec<css::SheetRule> order;
#endif

    void for_each_rule(const auto &visit) const {
#if LITO_FEAT_CSSOM
        for (const auto &entry : order) {
            for (usize i {}; i < entry.count; ++i) {
                const auto &rule = entry.rule(contents->rules.as_slice(), i);
                visit(rule, entry.prelude(rule));
            }
        }
#else
        for (const auto &rule : contents->rules)
            visit(rule, rule.prelude);
#endif
    }

#if LITO_FEAT_CSSOM && LITO_FEAT_INCREMENTAL_STYLE
    auto collect_insertions(const State &before, Vec<const css::Selector *> &added) const -> bool;
#endif
};
} // namespace veccss
