module veccss;
import :html.parser;
import :html;
import :html.syntax;
import :html.events;
import :html.element;
import rstd;

using namespace rstd::prelude;

namespace veccss::html::detail {
void ParserEvents::changed(NodeId target, bool children) {
    if (!pause_scripts_)
        return;
    if (!changes_.is_empty()) {
        const auto &previous = changes_[changes_.len() - usize(1)];
        if (previous.target == target && previous.children == children)
            return;
    }
    changes_.push({ target, children });
}

auto ParserEvents::mutation(NodeId target, bool inert, bool character_data) -> ParserMutation * {
    changed(target, !character_data);
    if (observed_.is_empty() || inert)
        return nullptr;
    ParserMutation event { target };
    event.character_data = character_data;
    bool old_text {};
    // A later token can reparent the target before the next script checkpoint.
    for (auto node = target; node != no_node; node = result_.tree.node(node).parent) {
        const auto entry = observed_.get(node);
        if (!entry)
            continue;
        const auto &config = node == target ? (**entry).direct : (**entry).subtree;
        if (!(character_data ? config.character_data : config.child_list))
            continue;
        event.observed.push(NodeId(node));
        old_text |= character_data && config.old_text;
    }
    if (event.observed.is_empty())
        return nullptr;
    if (mutations_.len() >= max_nodes) {
        failure_ = Some(Error::Limit);
        return nullptr;
    }
    if (old_text) {
        const auto &text = result_.tree.node(target).text;
        old_text_bytes_ += text.len();
        if (old_text_bytes_ > max_input) {
            failure_ = Some(Error::Limit);
            return nullptr;
        }
        event.previous_text = Some(text.clone());
    }
    mutations_.push(rstd::move(event));
    return &mutations_[mutations_.len() - usize(1)];
}

void ParserEvents::child_change(NodeId id, bool inert, bool added, bool appended) {
    if (!recording())
        return;
    auto &tree = result_.tree;
    const auto parent = tree.node(id).parent;
    if (parent == no_node)
        return;
    if (auto record = mutation(parent, inert)) {
        const auto &children = tree.node(parent).children;
        const auto i = appended ? children.len() - usize(1) : position(children, id);
        if (i > usize())
            record->previous = children[i - usize(1)];
        if (i + usize(1) < children.len())
            record->next = children[i + usize(1)];
        (added ? record->added : record->removed).push(NodeId(id));
    }
}

void ParserEvents::character_change(NodeId target, bool inert) {
    mutation(target, inert, true);
}

void ParserEvents::replace_children(NodeId target, bool inert, slice<NodeId> removed) {
    if (auto record = mutation(target, inert)) {
        record->removed = Vec<NodeId>::from(removed);
        record->added = result_.tree.node(target).children.clone();
    }
}

void ParserEvents::remove_children(NodeId target, bool inert) {
    if (!result_.tree.node(target).children.is_empty())
        if (auto record = mutation(target, inert))
            record->removed = result_.tree.node(target).children.clone();
}

void ParserEvents::merge(NodeId id, usize first) {
    if (!pause_scripts_ || result_.tree.node(id).attributes.len() <= first)
        return;
    const auto target = result_.tree.handle(id);
    for (const auto &change : merged_attributes_)
        if (change.target == target)
            return;
    changed(id, false);
    merged_attributes_.push({ target, first });
}

// Reconstruction and the three-identical-elements rule use the token before script mutations.
void ParserEvents::remember_format(NodeId id, const Node &node) {
    if (!pause_scripts_)
        return;
    Node token;
    token.name = node.name.clone();
    for (const auto &attribute : node.attributes)
        token.attributes.push({ attribute.name.clone(), attribute.value.clone() });
    format_tokens_.insert(usize(id), rstd::move(token));
}

auto ParserEvents::format_source(NodeId id) const -> const Node * {
    if (auto original = format_tokens_.get(usize(id)))
        return &**original;
    return nullptr;
}

auto ParserEvents::copy_format(NodeId id) -> NodeId {
    if (auto token = format_tokens_.remove(usize(id))) {
        const auto copy = result_.create_element(token->name.as_str());
        for (const auto &attr : token->attributes)
            result_.tree.set_attribute(copy, attr.name.as_str(), attr.value.as_str());
        update_element(result_.tree, copy);
        format_tokens_.insert(usize(copy), rstd::move(token).unwrap());
        return copy;
    }
    return no_node;
}

void ParserEvents::observe(NodeId target, ParserObservation direct, ParserObservation subtree) {
    if (direct.child_list || direct.character_data || subtree.child_list || subtree.character_data)
        observed_.insert(NodeId(target), Observations { direct, subtree });
    else
        observed_.remove(target);
}
auto ParserEvents::take_changes() -> Vec<ParserChange> { return rstd::exchange(changes_, Vec<ParserChange> {}); }
auto ParserEvents::take_mutations() -> Vec<ParserMutation> {
    old_text_bytes_ = {};
    return rstd::exchange(mutations_, Vec<ParserMutation> {});
}
auto ParserEvents::take_merged_attributes() -> Vec<MergedAttributes> {
    return rstd::exchange(merged_attributes_, Vec<MergedAttributes> {});
}

} // namespace veccss::html::detail
