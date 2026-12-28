module veccss;
import rstd;
import :model;
import :css;
import :css.selector;
import :css.stylesheet;
import :css.cascade;
import :css.rule_index;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss::css {
auto RuleIndex::token_bits(const IndexMap &map, ref<str> token) -> rstd::uint64_t {
    const auto hash = rstd::hash::hash_one(map.hasher(), token).to_primitive();
    return (rstd::uint64_t(1) << (hash & 63)) | (rstd::uint64_t(1) << ((hash >> 6) & 63));
}

void RuleIndex::index(Candidate candidate) {
    const auto &parts = candidate.selector->compounds;
    // A sibling combinator does not require its left operand to be an ancestor.
    for (usize i { 1 }; i < parts.len(); ++i) {
        if (parts[i].relation != Relation::Child && parts[i].relation != Relation::Descendant)
            continue;
        for (const auto &condition : parts[i - usize(1)].conditions) {
            if (condition.match == Match::Class)
                candidate.ancestors |= token_bits(classes, condition.name.as_str());
            else if (condition.match == Match::Id)
                candidate.ancestors |= token_bits(ids, condition.name.as_str());
            else if (condition.match == Match::Tag) {
                auto tag = condition.name.clone();
                tag.as_mut_str()->make_ascii_lowercase();
                candidate.ancestors |= token_bits(tags, tag.as_str());
            }
        }
    }
    const Condition *key {};
    for (const auto &condition : parts[parts.len() - usize(1)].conditions) {
        if (condition.match == Match::Id || condition.match == Match::Class || condition.match == Match::Tag)
            key = &condition;
        if (condition.match == Match::Id)
            break;
    }
    if (!key) {
        universal.push(rstd::move(candidate));
        return;
    }
    auto &map = key->match == Match::Tag ? tags : key->match == Match::Id ? ids
                                                                          : classes;
    auto name = key->name.clone();
    if (key->match == Match::Tag)
        name.as_mut_str()->make_ascii_lowercase();
    if (auto bucket = map.get_mut(name))
        (*bucket)->push(rstd::move(candidate));
    else {
        Bucket entries;
        entries.push(rstd::move(candidate));
        map.insert(rstd::move(name), rstd::move(entries));
    }
}

void RuleIndex::rebuild(slice<StyleSheet> sheets, Option<Scalar> width, Option<ref<Observe>> observe) {
    tags.clear();
    classes.clear();
    ids.clear();
    universal.clear();
#if LITO_FEAT_INCREMENTAL_STYLE
    keyframes.clear();
#endif
    usize order {};
    for (const auto &sheet : sheets) {
        if (!sheet.applies())
            continue;
        const auto origin = sheet.state_->contents->origin == StyleOrigin::Author ? 2u : 0u;
        sheet.state_->for_each_rule([&](const Rule &rule, const SelectorList &prelude) {
            if (!rule.query.matches(width))
                return;
#if LITO_FEAT_INCREMENTAL_STYLE
            if (rule.keyframes) {
                const auto &key = (**rule.keyframes).name;
                Keyframes entry { &*rule.keyframes, sheet.scope(), origin };
                if (auto bucket = keyframes.get_mut(key)) {
                    for (auto &old : **bucket)
                        if (old.scope == entry.scope) {
                            if (old.origin <= origin)
                                old = entry;
                            return;
                        }
                    (*bucket)->push(rstd::move(entry));
                } else {
                    Vec<Keyframes> entries;
                    entries.push(rstd::move(entry));
                    keyframes.insert(key.clone(), rstd::move(entries));
                }
                return;
            }
#endif
            if (rule.declarations.is_empty())
                return;
            for (const auto &selector : prelude.selectors) {
                if (observe)
                    (**observe)(selector);
                index({ &rule, &selector, origin, order, sheet.scope() });
            }
            ++order;
        });
    }
}

#if LITO_FEAT_INCREMENTAL_STYLE
auto RuleIndex::animation_rule(const Document &document, NodeId shadow, const String &name) const -> const rstd::sync::Arc<AnimationRule> * {
    if (auto bucket = keyframes.get(name))
        for (const auto &entry : **bucket)
            if (entry.scope.id == shadow && (shadow == no_node || document.handle(shadow) == entry.scope))
                return entry.rule;
    return nullptr;
}
#endif

void RuleIndex::match(const Document &document, NodeId id, NodeId shadow, rstd::uint64_t &ancestry,
                      Cascade &cascade, RelativeMatches &relative) const {
    const auto ancestors = ancestry;
    auto consider = [&](const Bucket &bucket) {
        for (const auto &entry : bucket) {
            if ((ancestors & entry.ancestors) != entry.ancestors)
                continue;
            const auto &parts = entry.selector->compounds;
            const bool host = parts.len() == usize(1) && parts[usize()].host;
            if (entry.origin == 0) {
                // The built-in HTML sheet has the HTML default namespace.
                if (!document.node(id).is_html())
                    continue;
            } else {
                const auto root = host ? document.node(id).shadow_root : shadow;
                if (entry.scope.id != root || (root != no_node && document.handle(root) != entry.scope))
                    continue;
            }
            if (matches_subject(*entry.selector, document, id, entry.scope.id, relative))
                offer(cascade, entry.rule->declarations, host ? 3u : entry.origin, entry.selector->weight, false, entry.order, entry.selector->pseudo);
        }
    };
    auto lookup = [&](const IndexMap &map, ref<str> name) {
        ancestry |= token_bits(map, name);
        if (auto bucket = map.get(name))
            consider(**bucket);
    };
    consider(universal);
    const auto &name = document.node(id).name;
    String normalized;
    for (auto byte : name.as_str()->as_bytes())
        if (byte >= u8('A') && byte <= u8('Z')) {
            normalized = name.clone();
            normalized.as_mut_str()->make_ascii_lowercase();
            break;
        }
    lookup(tags, normalized.is_empty() ? name.as_str() : normalized.as_str());
    if (auto identifier = document.unqualified_attribute(id, "id"_str))
        lookup(ids, *identifier);
    if (auto names = document.unqualified_attribute(id, "class"_str)) {
        AttributeTokens tokens(*names);
        while (auto word = tokens.next())
            lookup(classes, *word);
    }
}
} // namespace veccss::css
