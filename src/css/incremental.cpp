module veccss;
import rstd;
import :model;
import :css;
import :css.resolver;
import :css.rule_index;
import :css.selector;
import :css.inline_cache;
import :css.stylesheet;
import :css.effects;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss {

using namespace css;

struct StyleCache::State {
    StyleResolver resolver;
    InlineCache inline_styles;
    using Sheet = rstd::sync::Arc<StyleSheet::State>;
    // Keep the indexed selectors alive even when an edited sheet detaches.
    struct Source {
        Sheet state;
        NodeHandle scope;
        bool applies;

        auto matches(const StyleSheet &sheet) const -> bool {
            return scope == sheet.scope() && applies == sheet.applies();
        }
    };
    struct Flags {
        rstd::uint64_t generation {}, parent_version {}, children_version {}, subtree_revision {}, removal_revision {};
        NodeId parent { no_node }, previous { no_node };
        bool last {}, dirty {}, siblings {}, children_changed {}, new_text {}, checked_radio {}, indeterminate {};
        Option<bool> validity;
        Scalar base_opacity { 1 };
        bool rendered {};
    };
    const Document *owner {};
    rstd::uint64_t radio_revision {}, removal_revision {};
    rstd::uint64_t revision {};
    Option<Scalar> width, height;
    Vec<Source> sources;
    unsigned adjacent {};
    bool first_child {}, last_child {}, empty_selector {};
    bool validity_selector {}, indeterminate_selector {};
    bool target_selector {}, focus_selector {}, within_selector {}, hover_selector {}, active_selector {}, focus_visible {};
    NodeHandle previous_target {};
    Vec<NodeHandle> focus_chain, within_chain, hover_chain, active_chain;
    Vec<const Compound *> forward_siblings, reverse_siblings, filtered_siblings;
    RelativeAnchors anchors;
    Vec<OpacityChange> opacity_changes;
    StyleEffects effects;
    Vec<AnimationChange> animation_changes;
    rstd::collections::HashMap<NodeId, AnimationChange> active_animations;
    struct OpacityEffect {
        const Document *owner;
        NodeHandle target;
        OpacitySample sample;
        Scalar base { 1 };
    };
    rstd::collections::HashMap<NodeId, OpacityEffect> opacity_effects;
    Vec<Flags> flags;
    Vec<NodeId> pending, groups_changed;

    auto current(slice<StyleSheet> sheets) const -> bool {
        if (sources.len() != sheets.len())
            return false;
        for (usize i {}; i < sheets.len(); ++i)
            if (!Sheet::ptr_eq(sources[i].state, sheets[i].state_) || !sources[i].matches(sheets[i]))
                return false;
        return true;
    }

    void dependencies(const Selector &selector, bool nested = false) {
        unsigned chain {};
        for (const auto &part : selector.compounds) {
            chain = part.relation == Relation::Adjacent ? chain + 1 : 0;
            if (part.relation == Relation::Subsequent || (nested && chain))
                adjacent = ~0u;
            adjacent = rstd::cmp::max(adjacent, chain);
            for (const auto &condition : part.conditions) {
                first_child |= condition.match == Match::FirstChild;
                last_child |= condition.match == Match::LastChild;
                empty_selector |= condition.match == Match::Empty;
                target_selector |= condition.match == Match::Target;
                focus_selector |= condition.match == Match::Focus || condition.match == Match::FocusVisible;
                within_selector |= condition.match == Match::FocusWithin;
                hover_selector |= condition.match == Match::Hover;
                active_selector |= condition.match == Match::Active;
                validity_selector |= condition.match == Match::Valid || condition.match == Match::Invalid;
                indeterminate_selector |= condition.match == Match::Indeterminate;
            }
            for (const auto &predicate : part.predicates) {
                if (predicate.kind == Function::Nth) {
                    (predicate.from_end || predicate.only ? reverse_siblings : forward_siblings).push(&part);
                    if (!predicate.arguments.is_empty())
                        filtered_siblings.push(&part);
                }
                for (const auto &argument : predicate.arguments)
                    dependencies(argument, true);
            }
        }
    }

#if LITO_FEAT_CSSOM
    auto collect_insertions(slice<StyleSheet> sheets, Vec<const Selector *> &added) const -> bool {
        if (sheets.len() != sources.len())
            return false;
        for (usize i {}; i < sheets.len(); ++i) {
            const auto &sheet = sheets[i];
            if (!sources[i].matches(sheet))
                return false;
            if (!sheet.applies() || Sheet::ptr_eq(sources[i].state, sheet.state_))
                continue;
            if (sheet.scope().id != no_node || !sheet.state_->collect_insertions(*sources[i].state, added))
                return false;
        }
        return true;
    }

    void invalidate_insertions(const Document &document, slice<const Selector *> added) {
        if (added.is_empty())
            return;
        RelativeMatches relative { &anchors };
        auto cursor = document.subtree(document.root());
        while (auto id = cursor.next()) {
            if (document.node(*id).kind != NodeKind::Element)
                continue;
            for (const auto *selector : added)
                if (matches_subject(*selector, document, *id, no_node, relative)) {
                    invalidate(*id);
                    break;
                }
        }
    }
#endif

    void update_rules(const Document &document, slice<StyleSheet> sheets, Option<Scalar> viewport_width, Option<Scalar> viewport_height) {
        const bool same_view = owner == &document && width == viewport_width && height == viewport_height;
        if (same_view && current(sheets))
            return;
#if LITO_FEAT_CSSOM
        Vec<const Selector *> added;
        const bool inserted = same_view && !flags[usize(document.root())].dirty && collect_insertions(sheets, added);
        const bool tracked_last = last_child;
#endif
        owner = &document;
        width = viewport_width;
        height = viewport_height;
        sources.clear();
        adjacent = 0;
        first_child = last_child = empty_selector = false;
        indeterminate_selector = false;
        validity_selector = target_selector = focus_selector = within_selector = hover_selector = active_selector = false;
        forward_siblings.clear();
        reverse_siblings.clear();
        filtered_siblings.clear();
        for (const auto &sheet : sheets)
            sources.push({ sheet.state_.clone(), sheet.scope(), sheet.applies() });
        const auto observe = [this](const Selector &selector) {
            dependencies(selector);
        };
        resolver.prepare(document, sheets, width, height, Some(RuleIndex::Observe::from_ref(observe).as_ref()));
#if LITO_FEAT_CSSOM
        if (inserted && (!last_child || tracked_last)) {
            invalidate_insertions(document, added.as_slice());
            return;
        }
#endif
        previous_target = {};
        focus_chain.clear();
        within_chain.clear();
        hover_chain.clear();
        active_chain.clear();
        invalidate(document.root());
    }

    static auto animation_timing(const AnimationStyle &style, const EasingList &curves, usize index) -> AnimationTiming {
        AnimationTiming timing;
        const auto copy = [&](const AnimationList &values, auto member) {
            if (values)
                timing.*member = (**values)[index % (**values).len()].timing.*member;
        };
        copy(style.durations, &AnimationTiming::duration_ms);
        copy(style.delays, &AnimationTiming::delay_ms);
        copy(style.iterations, &AnimationTiming::iterations);
        copy(style.directions, &AnimationTiming::direction);
        copy(style.fills, &AnimationTiming::fill);
        copy(style.states, &AnimationTiming::paused);
        copy(style.compositions, &AnimationTiming::composite);
        copy(style.timelines, &AnimationTiming::timeline);
        if (curves)
            timing.easing = (**curves)[index % (**curves).len()];
        return timing;
    }

    void update_animations(const Document &document, NodeId id, const ComputedStyle &style,
                           bool parent_rendered, const StyleResolver::Resolved &result) {
        const auto target = document.handle(id);
        const auto old = active_animations.get(id);
        const auto previous = old && (*old)->target == target ? (**(*old)->animations).as_slice() : slice<StyleAnimation> {};
        Vec<StyleAnimation> next;
        usize count {};
        const auto copy_previous = [&] {
            while (next.len() < count) {
                const auto &item = previous[next.len()];
                next.push({ item.rule.clone(), item.timing, item.index });
            }
        };
        if (parent_rendered && style.animation && (**style.animation).names) {
            const auto &lists = **style.animation;
            const auto &names = **lists.names;
            for (usize i {}; i < names.len(); ++i) {
                if (!names[i].name)
                    continue;
                const auto *rule = resolver.animation_rule(document, id, *names[i].name);
                if (!rule)
                    continue;
                if (!result.displayed && !result.exiting && !(result.accepts_display && (**rule).animates_display) &&
                    !((**rule).animates_variables && !previous.is_empty()))
                    continue;
                const auto timing = animation_timing(lists, style.animation_timing, i);
                // Opacity sampling itself invalidates style. Share the old list until the first actual change.
                if (!next.is_empty() || count >= previous.len() || previous[count].index != i ||
                    &*previous[count].rule != &**rule || previous[count].timing != timing) {
                    copy_previous();
                    next.push({ rule->clone(), timing, i });
                }
                ++count;
            }
        }
        if (next.is_empty() && previous.len() == count)
            return;
        if (count == usize()) {
            active_animations.remove(id);
            animation_changes.push({ target, {} });
            return;
        }
        copy_previous();
        auto animations = Some(rstd::sync::Arc<Vec<StyleAnimation>>::make(rstd::move(next)));
        animation_changes.push({ target, animations.clone() });
        active_animations.insert(NodeId(id), { target, rstd::move(animations) });
    }

    void resolve(const Document &document, NodeId id, StylePass &pass) {
        auto &style = resolver.styles[usize(id)];
        auto &info = flags[usize(id)];
        const auto &node = document.node(id);
        const auto before = style.opacity;
        const auto parent = document.layout_parent(id);
        pass.parent_rendered = parent != no_node && flags[usize(parent)].rendered;
        pass.track_transitions = node.kind == NodeKind::Element && info.rendered && info.generation == node.generation &&
                                 !document.removed_since(id, info.removal_revision);
        const auto result = resolver.resolve(document, id, pass);
        info.removal_revision = document.removal_revision();
        const bool rendered = node.kind == NodeKind::Document ||
                              (pass.parent_rendered && (style.display != Display::None || result.exiting));
        if (pass.previous) {
            const auto old = pass.previous->transition.matching(TransitionProperty::Opacity);
            const bool had_transition = old && old->duration_ms + old->delay_ms > 0;
            const auto transition = style.transition.matching(TransitionProperty::Opacity);
            const bool allowed = rendered && transition && transition->duration_ms + transition->delay_ms > 0;
            if (info.base_opacity != style.opacity || (had_transition && !allowed)) {
                const bool start = allowed && before != style.opacity;
                if (start || had_transition)
                    opacity_changes.push({ document.handle(id), before, style.opacity, start ? *transition : *old, !start });
            }
        }
        if (node.kind == NodeKind::Element && (style.animation || !active_animations.is_empty()))
            update_animations(document, id, style, pass.parent_rendered, result);
        info.base_opacity = style.opacity;
        info.rendered = rendered;
        if (!opacity_effects.is_empty()) {
            auto effect = opacity_effects.get_mut(id);
            if (effect && (*effect)->owner == &document && (*effect)->target == document.handle(id)) {
                (*effect)->base = style.opacity;
                if (result.accepts_opacity || (*effect)->sample.transition) {
                    const auto sample = (*effect)->sample;
                    const auto value = sample.underlying * style.opacity + sample.value;
                    style.opacity = rstd::cmp::min(1., rstd::cmp::max(0., value));
                }
            }
        }
    }

    void invalidate(NodeId id) {
        if (usize(id) < flags.len() && !flags[usize(id)].dirty) {
            flags[usize(id)].dirty = true;
            pending.push(NodeId(id));
        }
    }

    void children_changed(NodeId parent) {
        if (usize(parent) < flags.len() && !flags[usize(parent)].children_changed) {
            flags[usize(parent)].children_changed = true;
            groups_changed.push(NodeId(parent));
        }
    }

    void track_children(const Document &document, NodeId parent, bool compare) {
        const auto &children = document.node(parent).children;
        auto &version = flags[usize(parent)].children_version;
        // A child missing from this pass keeps its old version and cannot reuse its style on reattachment.
        const auto old_version = version++;
        const auto last = last_child ? edge_child(document, parent, true) : no_node;
        auto previous = no_node;
        unsigned remaining {};
        for (auto id : children) {
            const auto &node = document.node(id);
            auto &info = flags[usize(id)];
            const bool added = info.parent != parent || info.parent_version != old_version ||
                               info.generation != node.generation;
            if (compare && added) {
                invalidate(id);
                info.new_text = node.is_text();
            }
            if (node.kind == NodeKind::Element) {
                const bool edge_changed = (first_child && (info.previous == no_node) != (previous == no_node)) ||
                                          info.last != (last == id);
                if (compare) {
                    if (added || edge_changed) {
                        invalidate(id);
                        remaining = adjacent;
                    } else {
                        if (info.previous != previous)
                            remaining = adjacent;
                        if (remaining) {
                            invalidate(id);
                            --remaining;
                        }
                    }
                }
                info.previous = previous;
                info.last = last == id;
                previous = id;
            }
            if (info.generation != node.generation)
                info.rendered = false;
            info.parent = parent;
            info.parent_version = version;
            info.generation = node.generation;
        }
    }

    auto uncovered(const Document &document, NodeId id) const -> bool {
        auto parent = document.node(id).parent_or_host();
        while (parent != no_node && parent != document.root() && !flags[usize(parent)].dirty)
            parent = document.node(parent).parent_or_host();
        return parent == document.root();
    }

    void invalidate_anchor(const Document &document, NodeId id, const Vec<const Compound *> &anchors) {
        if (document.node(id).kind != NodeKind::Element || flags[usize(id)].dirty)
            return;
        for (const auto *anchor : anchors) {
            if (could_match_anchor(*anchor, document, id)) {
                invalidate(id);
                return;
            }
        }
    }

    void check_relative(const Document &document, NodeId id, bool sibling) {
        if (!flags[usize(id)].dirty && anchors.changed(document, id, sibling, revision))
            invalidate(id);
    }

    // A relative selector can change on ancestors or on preceding siblings of the changed branch.
    void invalidate_relatives(const Document &document, NodeId changed, bool structure) {
        if (anchors.nodes.is_empty() || !document.contains(changed))
            return;
        auto child = structure ? no_node : changed;
        auto parent = structure ? changed : document.node(changed).parent;
        while (parent != no_node) {
            check_relative(document, parent, false);
            if (anchors.siblings) {
                for (auto sibling : document.node(parent).children) {
                    if (sibling == child)
                        break;
                    check_relative(document, sibling, true);
                }
            }
            child = parent;
            parent = document.node(parent).parent;
        }
    }

    void expand(const Document &document) {
        const auto count = pending.len();
        for (usize i {}; i < count; ++i)
            invalidate_relatives(document, pending[i], false);
        for (auto parent : groups_changed) {
            if (!document.contains(parent))
                continue;
            invalidate_relatives(document, parent, true);
            if (empty_selector || parent == document.root() || document.node(parent).name.as_str() == "fieldset"_str) {
                const auto host = document.node(parent).host;
                invalidate(host == no_node ? parent : host);
            } else if (!forward_siblings.is_empty() || !reverse_siblings.is_empty()) {
                // An append preserves forward positions throughout the unchanged prefix.
                NodeId previous = no_node;
                bool shifted = false;
                for (auto child : document.node(parent).children) {
                    const auto &node = document.node(child);
                    if (node.kind != NodeKind::Element)
                        continue;
                    const auto &info = flags[usize(child)];
                    shifted |= info.parent != parent || info.previous != previous || info.generation != node.generation ||
                               info.parent_version != flags[usize(parent)].children_version;
                    previous = child;
                    if (shifted)
                        invalidate_anchor(document, child, forward_siblings);
                    invalidate_anchor(document, child, reverse_siblings);
                }
            }
            for (auto p = parent; p != no_node; p = document.node(p).parent)
                if (document.node(p).role == ContentRole::Select)
                    invalidate(p);
        }
        if (flags[usize(document.root())].dirty)
            return;
        Vec<NodeId> groups;
        for (usize i {}; i < pending.len(); ++i) {
            const auto id = pending[i];
            if (!document.contains(id))
                continue;
            const auto parent = document.node(id).parent;
            if (document.node(id).kind != NodeKind::Element) {
                if (empty_selector && document.node(id).is_text() && parent != no_node)
                    invalidate(parent);
                continue;
            }
            if (parent == no_node)
                continue;
            // Changes to the document element can affect rem units anywhere.
            if (parent == document.root()) {
                invalidate(parent);
                break;
            }
            if ((adjacent || !filtered_siblings.is_empty()) && !flags[usize(parent)].siblings) {
                groups.push(NodeId(parent));
                flags[usize(parent)].siblings = true;
            }
            // Changing an option can change a different option's :checked state.
            for (auto p = parent; p != no_node; p = document.node(p).parent) {
                if (document.node(p).role == ContentRole::Select)
                    invalidate(p);
                if (flags[usize(p)].dirty)
                    break;
            }
        }
        for (auto parent : groups) {
            flags[usize(parent)].siblings = false;
            if (flags[usize(parent)].dirty)
                continue;
            unsigned remaining {};
            for (auto child : document.node(parent).children) {
                if (document.node(child).kind != NodeKind::Element)
                    continue;
                if (!filtered_siblings.is_empty())
                    invalidate_anchor(document, child, filtered_siblings);
                if (flags[usize(child)].dirty)
                    remaining = adjacent;
                else if (remaining) {
                    --remaining;
                    invalidate(child);
                }
            }
        }
        if (document.has_slots()) {
            // Light children inherit through assigned slots outside their DOM ancestry.
            auto invalidate_host = [&](NodeId id) {
                if (document.contains(id))
                    invalidate(document.node(document.tree_root(id)).host);
            };
            for (auto parent : groups_changed)
                invalidate_host(parent);
            for (usize i {}; i < pending.len(); ++i)
                invalidate_host(pending[i]);
        }
        for (auto parent : groups_changed) {
            if (document.contains(parent) && !flags[usize(parent)].dirty && uncovered(document, parent))
                track_children(document, parent, true);
        }
    }

    void update_focus(const Document &document, Vec<NodeHandle> &previous, bool within) {
        Vec<NodeHandle> current;
        for (auto id = document.focused_element(); id != no_node && document.node(id).kind == NodeKind::Element;
             id = focus_parent(document, id, within))
            current.push(document.handle(id));
        update_chain(document, previous, rstd::move(current), within || focus_visible == document.focus_visible());
    }

    void update_chain(const Document &document, Vec<NodeHandle> &previous, Vec<NodeHandle> current, bool shared) {
        auto old_end = previous.len(), new_end = current.len();
        if (shared) {
            while (old_end > usize() && new_end > usize() && previous[old_end - usize(1)] == current[new_end - usize(1)]) {
                --old_end;
                --new_end;
            }
        }
        for (usize i {}; i < old_end; ++i)
            if (document.handle(previous[i].id) == previous[i])
                invalidate(previous[i].id);
        for (usize i {}; i < new_end; ++i)
            invalidate(current[i].id);
        previous = rstd::move(current);
    }

    void mark_changed(const Document &document, NodeId id) {
        while (document.contains(id)) {
            auto &stamp = flags[usize(id)].subtree_revision;
            if (stamp == revision)
                break;
            stamp = revision;
            id = document.node(id).parent_or_host();
        }
    }

    auto update(const Document &document, slice<StyleSheet> sheets, Option<Scalar> viewport_width,
                Option<Scalar> viewport_height) -> usize {
        opacity_changes.clear();
        effects.begin(document, removal_revision);
        if (!opacity_effects.is_empty())
            opacity_effects.retain([&](NodeId id, const OpacityEffect &entry) {
                if (entry.owner != &document || document.handle(id) != entry.target)
                    return false;
                if (entry.sample.transition && document.removed_since(id, removal_revision))
                    opacity_changes.push({ entry.target, 0, 0, { TransitionProperty::Opacity }, true });
                return true;
            });
        animation_changes.clear();
        if (owner != &document)
            active_animations.clear();
        else if (!active_animations.is_empty())
            active_animations.retain([&](NodeId id, const AnimationChange &change) {
                if (!document.contains(id) || document.handle(id) != change.target)
                    return false;
                if (!document.removed_since(id, removal_revision))
                    return true;
                animation_changes.push({ change.target, {} });
                invalidate(id);
                return false;
            });
        removal_revision = document.removal_revision();
        // A retained layout can outlive the StyleCache that produced it.
        static rstd::sync::atomic::Atomic<u64> next { u64(1) };
        revision = next.fetch_add(u64(1), rstd::sync::atomic::Ordering::Relaxed).to_primitive();
        const auto nodes = document.nodes();
        resolver.resize(nodes.len());
        flags.resize_with(nodes.len(), [] {
            return Flags {};
        });
        update_rules(document, sheets, viewport_width, viewport_height);
        // A form and its radio groups can span otherwise unrelated branches.
        if ((validity_selector || indeterminate_selector) && !flags[usize(document.root())].dirty &&
            (!pending.is_empty() || !groups_changed.is_empty())) {
            for (usize i {}; i < nodes.len(); ++i) {
                const auto id = NodeId(i.to_primitive());
                if (nodes[i].is_html() && ((validity_selector && flags[i].validity != document.validity(id)) ||
                                           (indeterminate_selector && flags[i].indeterminate != document.matches_indeterminate(id))))
                    invalidate(id);
            }
        }
        if (target_selector) {
            const auto current = document.handle(document.target_element());
            if (previous_target != current) {
                if (previous_target.id != no_node && previous_target == document.handle(previous_target.id))
                    invalidate(previous_target.id);
                if (current.id != no_node)
                    invalidate(current.id);
                previous_target = current;
            }
        }
        if (focus_selector)
            update_focus(document, focus_chain, false);
        if (within_selector)
            update_focus(document, within_chain, true);
        auto update_pointer = [&](slice<NodeId> targets, Vec<NodeHandle> &chain) {
            Vec<NodeHandle> current;
            for (auto id : targets)
                current.push(document.handle(id));
            update_chain(document, chain, rstd::move(current), true);
        };
        if (hover_selector)
            update_pointer(document.hovered_elements(), hover_chain);
        if (active_selector)
            update_pointer(document.pressed_elements(), active_chain);
        focus_visible = document.focus_visible();
        // Selecting one radio can silently clear :checked on a different branch.
        if (!flags[usize(document.root())].dirty && radio_revision != document.radio_revision()) {
            for (usize i {}; i < nodes.len(); ++i) {
                const auto id = NodeId(i.to_primitive());
                if (flags[i].checked_radio && document.contains(id) && !document.control_checked(id))
                    invalidate(id);
            }
        }
        radio_revision = document.radio_revision();
        if (!flags[usize(document.root())].dirty)
            expand(document);
        usize computed {};
        if (flags[usize(document.root())].dirty)
            anchors = {};
        StylePass pass { .relative = { &anchors }, .inline_cache = &inline_styles, .effects = &effects };
        auto resolve_subtree = [&](NodeId start) {
            auto cursor = document.shadow_including_subtree(start);
            while (auto id = cursor.next()) {
                resolve(document, *id, pass);
                if (validity_selector)
                    flags[usize(*id)].validity = document.validity(*id);
                if (indeterminate_selector)
                    flags[usize(*id)].indeterminate = document.matches_indeterminate(*id);
                flags[usize(*id)].checked_radio = document.control_kind(*id) == ControlKind::Radio && document.control_checked(*id);
                flags[usize(*id)].subtree_revision = revision;
                track_children(document, *id, false);
                ++computed;
            }
        };
        if (flags[usize(document.root())].dirty) {
            resolver.reset_root();
            resolve_subtree(document.root());
        } else {
            for (auto parent : groups_changed)
                mark_changed(document, parent);
            for (auto id : pending) {
                mark_changed(document, id);
                if (!document.contains(id) || (document.node(id).kind != NodeKind::Element && !flags[usize(id)].new_text))
                    continue;
                if (uncovered(document, id))
                    resolve_subtree(id);
            }
        }
        for (auto id : pending)
            if (usize(id) < flags.len())
                flags[usize(id)].dirty = flags[usize(id)].new_text = false;
        pending.clear();
        for (auto parent : groups_changed)
            if (usize(parent) < flags.len())
                flags[usize(parent)].children_changed = false;
        groups_changed.clear();
        return computed;
    }
};

StyleCache::StyleCache() : state_(Box<State>::make()) {}
StyleCache::~StyleCache() = default;
StyleCache::StyleCache(StyleCache &&) noexcept = default;
auto StyleCache::operator=(StyleCache &&) noexcept -> StyleCache & = default;
void StyleCache::clear() { state_ = Box<State>::make(); }
void StyleCache::invalidate(NodeId id) { state_->invalidate(id); }
void StyleCache::children_changed(NodeId parent) { state_->children_changed(parent); }
#if LITO_FEAT_CSSOM
auto StyleCache::inline_style(const Document &document, NodeId id) -> const StyleDeclaration & {
    return state_->inline_styles.inline_style(document, id);
}
void StyleCache::set_inline_text(Document &document, NodeId id, ref<str> text) {
    state_->inline_styles.set_inline_text(document, id, text);
    invalidate(id);
}
auto StyleCache::set_inline_property(Document &document, NodeId id, ref<str> name, ref<str> value, bool important) -> bool {
    if (!state_->inline_styles.set_inline_property(document, id, name, value, important))
        return false;
    invalidate(id);
    return true;
}
#endif
auto StyleCache::set_animated_opacity(const Document &document, NodeId id, Option<OpacitySample> sample) -> bool {
    if (!document.contains(id))
        return false;
    auto &effects = state_->opacity_effects;
    const auto handle = document.handle(id);
    if (sample) {
        auto old = effects.get(id);
        if (old && (*old)->owner == &document && (*old)->target == handle && (*old)->sample == *sample)
            return false;
        effects.insert(NodeId(id), State::OpacityEffect { &document, handle, *sample });
    } else if (!effects.remove(id)) {
        return false;
    }
    invalidate(id);
    return true;
}
auto StyleCache::opacity_changes() const -> slice<OpacityChange> { return state_->opacity_changes.as_slice(); }
auto StyleCache::transition_changes() const -> slice<TransitionChange> { return state_->effects.changes.as_slice(); }
auto StyleCache::set_animation_sample(const Document &document, NodeId id, StyleSample sample) -> bool {
    if (!state_->effects.set(document, id, rstd::move(sample)))
        return false;
    invalidate(id);
    return true;
}
auto StyleCache::underlying_value(NodeId id, TransitionProperty property) const -> String {
    if (const auto *base = state_->effects.underlying(id, property))
        return base->text(property);
    return StyleEndpoint::read(state_->resolver.styles[usize(id)], property).text(property);
}
auto StyleCache::animation_changes() const -> slice<AnimationChange> { return state_->animation_changes.as_slice(); }

auto StyleCache::underlying_opacity(NodeId id) const -> Scalar {
    if (auto effect = state_->opacity_effects.get(id);
        effect && state_->owner == (*effect)->owner && state_->owner->handle(id) == (*effect)->target)
        return (*effect)->base;
    return state_->resolver.styles[usize(id)].opacity;
}
auto StyleCache::styles() const -> slice<ComputedStyle> { return state_->resolver.styles.as_slice(); }
auto StyleCache::subtree_revision(NodeId id) const -> rstd::uint64_t {
    return usize(id) < state_->flags.len() ? state_->flags[usize(id)].subtree_revision : 0;
}
auto StyleCache::custom_property(NodeId id, ref<str> name) const -> Option<ref<str>> {
    return usize(id) < state_->flags.len() ? state_->resolver.variable(id, name) : None<ref<str>>();
}
auto StyleCache::update(const Document &document, slice<StyleSheet> sheets, Option<Scalar> viewport_width,
                        Option<Scalar> viewport_height) -> Result<usize, Error> {
    return Ok(state_->update(document, sheets, viewport_width, viewport_height));
}
} // namespace veccss
