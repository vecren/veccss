module veccss;
import :model;
using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss {
auto namespace_uri(Namespace ns) -> ref<str> {
    switch (ns) {
    case Namespace::Html:
        return "http://www.w3.org/1999/xhtml"_str;
    case Namespace::Svg:
        return "http://www.w3.org/2000/svg"_str;
    case Namespace::MathML:
        return "http://www.w3.org/1998/Math/MathML"_str;
    case Namespace::XLink:
        return "http://www.w3.org/1999/xlink"_str;
    case Namespace::Xml:
        return "http://www.w3.org/XML/1998/namespace"_str;
    case Namespace::Xmlns:
        return "http://www.w3.org/2000/xmlns/"_str;
    case Namespace::None:
        return ""_str;
    }
}

auto namespace_from_uri(ref<str> uri) -> Option<Namespace> {
    for (auto ns : { Namespace::None, Namespace::Html, Namespace::Svg, Namespace::MathML, Namespace::XLink, Namespace::Xml, Namespace::Xmlns })
        if (namespace_uri(ns) == uri)
            return Some(ns);
    return None();
}

namespace {
auto name_part(ref<str> name, bool attribute = false) -> bool {
    if (name->is_empty())
        return false;
    for (auto c : name->as_bytes())
        if (c == u8(0) || c == u8(' ') || c == u8(9) || c == u8(10) || c == u8(12) || c == u8(13) ||
            c == u8('/') || c == u8('>') || (attribute && c == u8('=')))
            return false;
    return true;
}

auto ascii_case(ref<str> name, bool upper) -> String {
    String result;
    auto chars = name->chars();
    while (auto ch = chars.next()) {
        auto c = ch->to_primitive();
        if (upper && c >= 'a' && c <= 'z')
            c -= 'a' - 'A';
        else if (!upper && c >= 'A' && c <= 'Z')
            c += 'a' - 'A';
        result.push(char32_t(c));
    }
    return result;
}
} // namespace

auto valid_element_name(ref<str> name) -> bool {
    if (name->is_empty())
        return false;
    const auto first = name[usize()];
    if (rstd::ascii::is_alpha(first))
        return name_part(name);
    if (first != u8(':') && first != u8('_') && first < u8(128))
        return false;
    for (auto c : name->as_bytes())
        if (c < u8(128) && !rstd::ascii::is_alnum(c) && c != u8('-') && c != u8('.') && c != u8(':') && c != u8('_'))
            return false;
    return true;
}

auto parse_qualified_name(ref<str> uri, ref<str> name, NameKind kind) -> Result<QualifiedName, NameError> {
    auto prefix = ""_str;
    auto local = name;
    if (auto parts = name.split_once(":"_str)) {
        prefix = parts->get<0>();
        local = parts->get<1>();
        if (!name_part(prefix))
            return Err(NameError::InvalidCharacter);
    }
    if (kind == NameKind::Element ? !valid_element_name(local) : !name_part(local, true))
        return Err(NameError::InvalidCharacter);
    auto ns = namespace_from_uri(uri);
    if ((!prefix->is_empty() && uri->is_empty()) ||
        (prefix == "xml"_str && uri != namespace_uri(Namespace::Xml)) ||
        ((name == "xmlns"_str || prefix == "xmlns"_str) != (uri == namespace_uri(Namespace::Xmlns))))
        return Err(NameError::Namespace);
    return Ok(QualifiedName { ns ? *ns : Namespace::None, local, prefix, ns ? ""_str : uri });
}

auto Node::namespace_uri() const -> ref<str> {
    return ns == Namespace::None && element_namespace ? (*element_namespace)->uri.as_str() : veccss::namespace_uri(ns);
}

auto Node::qualified_name() const -> ref<str> {
    return element_namespace && (*element_namespace)->prefix_length != usize()
               ? (*element_namespace)->qualified.as_str()
               : name.as_str();
}

auto Node::prefix() const -> ref<str> {
    if (!element_namespace)
        return ""_str;
    return (*element_namespace)->qualified.as_str().get(usize(), (*element_namespace)->prefix_length).unwrap();
}

auto Node::element_name() const -> QualifiedName {
    return { ns, name.as_str(), prefix(), ns == Namespace::None ? namespace_uri() : ""_str };
}

auto Node::same_element_type(const Node &other) const -> bool {
    return ns == other.ns && name == other.name && (ns != Namespace::None || namespace_uri() == other.namespace_uri());
}

auto Attribute::namespace_uri() const -> ref<str> {
    return custom_uri ? (*custom_uri)->as_str() : veccss::namespace_uri(ns);
}

auto Attribute::local_name() const -> ref<str> {
    if (ns != Namespace::None || custom_uri)
        if (auto parts = name.as_str().split_once(":"_str))
            return parts->get<1>();
    return name.as_str();
}

auto Node::public_id() const -> ref<str> {
    return document_type_ids ? (*document_type_ids)->public_id.as_str() : ""_str;
}

auto Node::system_id() const -> ref<str> {
    return document_type_ids ? (*document_type_ids)->system_id.as_str() : ""_str;
}

auto Node::attribute(ref<str> name) const -> Option<ref<str>> {
    for (const auto &attribute : attributes)
        if (attribute.name.as_str() == name)
            return Some(attribute.value.as_str());
    return None();
}

Document::Document(NameCase names) : names_(names) {
    nodes_.push(Node { .format = names == NameCase::AsciiInsensitive ? DocumentFormat::Html : DocumentFormat::Xml });
}

auto Document::names_equal(ref<str> a, ref<str> b) const -> bool {
    if (names_ == NameCase::Sensitive)
        return a == b;
    const auto left = a->as_bytes(), right = b->as_bytes();
    if (left.len() != right.len())
        return false;
    auto lower = [](u8 value) {
        return value >= u8('A') && value <= u8('Z') ? value + u8('a' - 'A') : value;
    };
    for (usize i {}; i < left.len(); ++i)
        if (lower(left[i]) != lower(right[i]))
            return false;
    return true;
}

auto Document::names_equal(NodeId id, ref<str> a, ref<str> b) const -> bool {
    return node(id).is_html() && is_html_document(id) ? names_equal(a, b) : a == b;
}

auto Document::matches_name(NodeId id, ref<str> name) const -> bool {
    return node(id).kind == NodeKind::Element && names_equal(id, node(id).name.as_str(), name);
}

auto Document::tag_name(NodeId id) const -> String {
    const auto &item = node(id);
    const auto name = item.qualified_name();
    return item.is_html() && is_html_document(id) ? ascii_case(name, true) : String::make(name);
}

auto AttributeTokens::next() -> Option<ref<str>> {
    const auto bytes = input_->as_bytes();
    auto space = [](u8 ch) {
        return ch == u8(' ') || ch == u8('\t') || ch == u8('\n') || ch == u8('\r') || ch == u8('\f');
    };
    while (position_ < bytes.len() && space(bytes[position_]))
        ++position_;
    const auto start = position_;
    while (position_ < bytes.len() && !space(bytes[position_]))
        ++position_;
    if (position_ == start)
        return None();
    return Some(input_[Range<usize> { start, position_ }]);
}

auto Document::elements_by_class(NodeId root, ref<str> names) const -> Vec<NodeId> {
    Vec<NodeId> result;
    Vec<ref<str>> required;
    AttributeTokens query(names);
    while (auto token = query.next())
        required.push(rstd::move(token).unwrap());
    if (required.is_empty())
        return result;
    const bool quirks = compatibility_mode(root) == CompatibilityMode::Quirks;
    auto contains = [&](ref<str> value, ref<str> name) {
        AttributeTokens classes(value);
        while (auto word = classes.next())
            if (quirks ? names_equal(*word, name) : *word == name)
                return true;
        return false;
    };
    auto walk = subtree(root);
    while (auto id = walk.next()) {
        if (*id == root || node(*id).kind != NodeKind::Element)
            continue;
        auto attr = unqualified_attribute(*id, "class"_str);
        if (!attr)
            continue;
        bool matches = true;
        for (auto name : required)
            if (!contains(*attr, name)) {
                matches = false;
                break;
            }
        if (matches)
            result.push(NodeId(*id));
    }
    return result;
}

auto Document::elements_by_tag(NodeId root, ref<str> name, Option<ref<str>> uri) const -> Vec<NodeId> {
    Vec<NodeId> result;
    const bool html = !uri && is_html_document(root);
    const auto lower = html ? ascii_case(name, false) : String {};
    auto walk = subtree(root);
    while (auto id = walk.next()) {
        const auto &item = node(*id);
        if (*id == root || item.kind != NodeKind::Element)
            continue;
        if (uri) {
            if ((*uri != "*"_str && *uri != item.namespace_uri()) ||
                (name != "*"_str && name != item.name.as_str()))
                continue;
        } else if (name != "*"_str && item.qualified_name() != (html && item.is_html() ? lower.as_str() : name)) {
            continue;
        }
        result.push(NodeId(*id));
    }
    return result;
}

auto Document::attribute(NodeId id, ref<str> name) const -> Option<ref<str>> {
    for (const auto &attribute : node(id).attributes)
        if (names_equal(id, attribute.name.as_str(), name))
            return Some(attribute.value.as_str());
    return None();
}

auto Document::unqualified_attribute(NodeId id, ref<str> name) const -> Option<ref<str>> {
    for (const auto &attribute : node(id).attributes)
        if (attribute.namespace_uri()->is_empty() && names_equal(id, attribute.name.as_str(), name))
            return Some(attribute.value.as_str());
    return None();
}

auto Document::attribute_ns(NodeId id, ref<str> uri, ref<str> local_name) const -> Option<ref<str>> {
    for (const auto &attribute : node(id).attributes)
        if (attribute.namespace_uri() == uri && attribute.local_name() == local_name)
            return Some(attribute.value.as_str());
    return None();
}

auto Document::equal_node(NodeId id, const Document &other, NodeId other_id) const -> bool {
    if (!contains(id) || !other.contains(other_id))
        return false;
    if (this == &other && id == other_id)
        return true;
    auto left = subtree(id);
    auto right = other.subtree(other_id);
    while (auto l = left.next()) {
        auto r = right.next();
        if (!r)
            return false;
        const auto &a = node(*l);
        const auto &b = other.node(*r);
        if (a.kind != b.kind || a.children.len() != b.children.len())
            return false;
        if (a.kind == NodeKind::Element) {
            if (a.name != b.name || a.prefix() != b.prefix() || a.namespace_uri() != b.namespace_uri() ||
                a.attributes.len() != b.attributes.len())
                return false;
            for (const auto &attr : a.attributes) {
                auto value = other.attribute_ns(*r, attr.namespace_uri(), attr.local_name());
                if (!value || *value != attr.value.as_str())
                    return false;
            }
        } else if (a.kind == NodeKind::DocumentType) {
            if (a.name != b.name || a.public_id() != b.public_id() || a.system_id() != b.system_id())
                return false;
        } else if (a.is_character_data()) {
            if (a.text != b.text || (a.kind == NodeKind::ProcessingInstruction && a.name != b.name))
                return false;
        }
    }
    return right.next().is_none();
}

auto Document::subtree(NodeId start, bool include_templates) const -> TreeCursor {
    return TreeCursor(*this, contains(start) ? start : no_node, false, include_templates);
}

auto Document::shadow_including_subtree(NodeId start) const -> TreeCursor {
    return TreeCursor(*this, contains(start) ? start : no_node, true);
}

auto Document::sibling(NodeId id, bool previous, bool elements) const -> NodeId {
    const auto parent = contains(id) ? node(id).parent : no_node;
    if (parent == no_node)
        return no_node;
    const auto &children = node(parent).children;
    bool found {};
    for (usize i {}; i < children.len(); ++i) {
        const auto item = children[previous ? children.len() - usize(1) - i : i];
        if (found && (!elements || node(item).kind == NodeKind::Element))
            return item;
        found |= item == id;
    }
    return no_node;
}

namespace {
auto after_subtree(const Document &tree, NodeId root, NodeId node) -> NodeId {
    while (node != root && node != no_node) {
        const auto sibling = tree.sibling(node, false);
        if (sibling != no_node)
            return sibling;
        node = tree.node(node).parent;
    }
    return no_node;
}

auto preceding_node(const Document &tree, NodeId node) -> NodeId {
    auto previous = tree.sibling(node, true);
    if (previous == no_node)
        return tree.node(node).parent;
    for (;;) {
        const auto &children = tree.node(previous).children;
        if (children.is_empty())
            return previous;
        previous = children[children.len() - usize(1)];
    }
}
}

NodeIterator::NodeIterator(NodeHandle root)
    : position_(rstd::rc::make_rc<Position>(Position { root, { root.id, true }, {} })) {}

void NodeIterator::begin() {
    position_->candidate = Some(Pointer(position_->reference));
}

auto NodeIterator::advance(const Document &tree, bool forward) -> NodeId {
    const auto root = position_->root.id;
    if (!position_->candidate || tree.handle(root) != position_->root || root == no_node)
        return no_node;
    auto &pointer = *position_->candidate;
    auto next = pointer.node;
    if (forward && !pointer.before) {
        const auto &children = tree.node(next).children;
        next = children.is_empty() ? after_subtree(tree, root, next) : children[usize()];
    } else if (!forward && pointer.before) {
        next = next == root ? no_node : preceding_node(tree, next);
    }
    if (next != no_node)
        pointer = { next, !forward };
    return next;
}

void NodeIterator::finish(bool accepted) {
    if (accepted && position_->candidate)
        position_->reference = *position_->candidate;
    position_->candidate = None();
}

auto Document::node_iterator(NodeId root) -> NodeIterator {
    if (iterators_.len() >= prune_iterators_) {
        for (auto i = iterators_.len(); i > usize();) {
            if (iterators_[--i].strong_count() == usize())
                iterators_.remove(i);
        }
        prune_iterators_ = iterators_.len() * usize(2) + usize(32);
    }
    NodeIterator result(handle(root));
    iterators_.push(result.position_.downgrade());
    return result;
}

void Document::before_removal(NodeId parent, NodeId child) {
    if (iterators_.is_empty())
        return;
    auto inclusive = [&](NodeId ancestor, NodeId id) {
        for (; id != no_node; id = node(id).parent)
            if (id == ancestor)
                return true;
        return false;
    };
    for (auto i = iterators_.len(); i > usize();) {
        auto item = iterators_[--i].upgrade();
        if (!item) {
            iterators_.remove(i);
            continue;
        }
        const auto &state = **item;
        const auto root = state.root.id;
        if (handle(root) != state.root || !inclusive(root, parent))
            continue;
        auto adjust = [&](NodeIterator::Pointer &pointer) {
            const auto all = child == no_node;
            if (pointer.node == parent || !inclusive(all ? parent : child, pointer.node))
                return;
            if (pointer.before) {
                const auto next = after_subtree(*this, root, all ? parent : child);
                if (next != no_node) {
                    pointer.node = next;
                    return;
                }
            }
            pointer = { all ? parent : preceding_node(*this, child), false };
        };
        adjust(state.reference);
        if (state.candidate)
            adjust(*state.candidate);
    }
}

auto Document::tree_root(NodeId start, bool composed) const -> NodeId {
    if (!contains(start))
        return no_node;
    for (;;) {
        const auto &current = node(start);
        const auto parent = composed ? current.parent_or_host() : current.parent;
        if (parent == no_node)
            return start;
        start = parent;
    }
}

auto Document::retarget(NodeId target, NodeId against) const -> NodeId {
    while (contains(target)) {
        const auto root = tree_root(target);
        if (node(root).host == no_node || host_including_contains(root, against))
            return target;
        target = node(root).host;
    }
    return no_node;
}

auto Document::host_including_contains(NodeId ancestor, NodeId descendant) const -> bool {
    if (!contains(descendant))
        return false;
    for (auto id = descendant; id != no_node; id = node(id).storage_parent())
        if (id == ancestor)
            return true;
    return false;
}

void Document::invalidate_children(NodeId parent) {
    hover_path_.clear();
    if (slots_.is_empty())
        return;
    slots_dirty_ = true;
    if (auto slot = slots_.get_mut(parent); slot && node(tree_root(parent)).host != no_node)
        (*slot)->fallback_changed = true;
}

void Document::update_slots() const {
    if (!slots_dirty_)
        return;
    slots_dirty_ = false;
    assignments_.clear();
    rstd::collections::HashSet<NodeId> roots;
    auto update = [&](NodeId id, Slot &slot, Vec<NodeId> assigned) {
        const bool changed = slot.assigned.as_slice() != assigned.as_slice() ||
                             (slot.fallback_changed && assigned.is_empty()) ||
                             (slot.manual_changed && slot.root != no_node && node(slot.root).shadow_options.manual_slot_assignment);
        slot.fallback_changed = slot.manual_changed = false;
        if (changed && !slot.signaled) {
            slot.signaled = true;
            signaled_slots_.push(NodeId(id));
        }
        slot.assigned = rstd::move(assigned);
        for (auto child : slot.assigned)
            assignments_.insert(NodeId(child), NodeId(id));
    };
    for (auto [id, slot] : slots_.iter_mut()) {
        const auto root = tree_root(*id);
        if (node(root).host == no_node) {
            slot->root = no_node;
            update(*id, *slot, {});
        } else {
            slot->root = root;
            roots.insert(NodeId(root));
        }
    }
    for (auto item : roots.iter()) {
        const auto root = *item;
        const auto host = node(root).host;
        const bool manual = node(root).shadow_options.manual_slot_assignment;
        rstd::collections::HashMap<String, Vec<NodeId>> named;
        if (!manual) {
            for (auto id : node(host).children) {
                if (!node(id).is_slottable())
                    continue;
                auto name = unqualified_attribute(id, "slot"_str).unwrap_or(""_str);
                if (!named.contains_key(name))
                    named.insert(String::make(name), Vec<NodeId> {});
                named.get_mut(name).unwrap()->push(NodeId(id));
            }
        }
        auto cursor = subtree(root);
        while (auto id = cursor.next()) {
            auto slot = slots_.get_mut(*id);
            if (!slot)
                continue;
            Vec<NodeId> assigned;
            if (manual) {
                for (auto child : (*slot)->manual)
                    if (handle(child.id) == child && node(child.id).parent == host)
                        assigned.push(NodeId(child.id));
            } else {
                // Only the first slot with a given name receives the matching children.
                auto name = unqualified_attribute(*id, "name"_str).unwrap_or(""_str);
                if (auto children = named.remove(name))
                    assigned = rstd::move(children).unwrap();
            }
            update(*id, **slot, rstd::move(assigned));
        }
    }
}

auto Document::assign_slot(NodeId id, slice<NodeId> nodes) -> bool {
    if (!slots_.contains_key(id))
        return false;
    rstd::collections::HashSet<NodeId> seen;
    Vec<NodeHandle> next;
    for (auto child : nodes) {
        if (!contains(child) || !node(child).is_slottable())
            return false;
        if (seen.insert(NodeId(child)))
            next.push(handle(child));
    }
    for (auto [other, slot] : slots_.iter_mut()) {
        if (*other == id) {
            slot->manual_changed |= slot->manual.as_slice() != next.as_slice();
            slot->manual = rstd::move(next);
        } else {
            const auto previous = slot->manual.len();
            slot->manual.retain([&](NodeHandle child) {
                return !seen.contains(child.id) && handle(child.id) == child;
            });
            slot->manual_changed |= slot->manual.len() != previous;
        }
    }
    slots_dirty_ = true;
    hover_path_.clear();
    return true;
}

auto Document::assigned_slot(NodeId id, bool open_only) const -> NodeId {
    update_slots();
    auto slot = assignments_.get(id);
    if (!slot || (open_only && node(tree_root(**slot)).mode == ShadowMode::Closed))
        return no_node;
    return **slot;
}

auto Document::assigned_nodes(NodeId id, bool flatten) const -> Vec<NodeId> {
    update_slots();
    auto slot = slots_.get(id);
    if (!slot || (*slot)->root == no_node)
        return {};
    if (!flatten)
        return (*slot)->assigned.clone();
    Vec<NodeId> result, pending;
    pending.push(NodeId(id));
    while (auto next = pending.pop()) {
        auto current = slots_.get(*next);
        if (!current || (*current)->root == no_node) {
            result.push(NodeId(*next));
            continue;
        }
        const auto &children = (*current)->assigned.is_empty() ? node(*next).children : (*current)->assigned;
        for (auto i = children.len(); i > usize();) {
            const auto child = children[--i];
            if (node(child).is_slottable())
                pending.push(NodeId(child));
        }
    }
    return result;
}

auto Document::take_slot_changes() -> Vec<NodeId> {
    update_slots();
    for (auto id : signaled_slots_)
        slots_.get_mut(id).unwrap()->signaled = false;
    return rstd::exchange(signaled_slots_, Vec<NodeId> {});
}

auto Document::layout_children(NodeId id) const -> slice<NodeId> {
    const auto shadow = node(id).shadow_root;
    if (shadow != no_node)
        return node(shadow).children.as_slice();
    update_slots();
    if (auto slot = slots_.get(id); slot && !(*slot)->assigned.is_empty())
        return (*slot)->assigned.as_slice();
    return node(id).children.as_slice();
}

auto Document::layout_parent(NodeId id) const -> NodeId {
    const auto parent = node(id).parent;
    if (parent == no_node)
        return no_node;
    if (node(parent).shadow_root != no_node)
        return assigned_slot(id);
    update_slots();
    if (auto slot = slots_.get(parent); slot && !(*slot)->assigned.is_empty())
        return no_node;
    const auto host = node(parent).host;
    return host == no_node ? parent : host;
}

auto TreeCursor::next() -> Option<NodeId> {
    if (pending_ == no_node)
        return None();
    const auto id = pending_;
    const auto &node = document_->node(id);
    if (!node.children.is_empty())
        path_.push({ id });
    if (include_shadow_ && node.shadow_root != no_node) {
        pending_ = node.shadow_root;
        return Some(NodeId(id));
    }
    if (include_templates_ && node.template_contents != no_node) {
        pending_ = node.template_contents;
        return Some(NodeId(id));
    }
    pending_ = no_node;
    while (!path_.is_empty()) {
        auto &frame = path_[path_.len() - usize(1)];
        const auto &children = document_->node(frame.id).children;
        if (frame.next < children.len()) {
            pending_ = children[frame.next++];
            break;
        }
        path_.pop_back();
    }
    return Some(NodeId(id));
}

auto Document::release_detached(slice<NodeId> roots) -> usize {
    auto before = free_.len();
    for (auto id : roots) {
        if (id == root() || !contains(id) || node(id).storage_parent() != no_node)
            continue;
        const auto start = free_.len();
        auto cursor = TreeCursor(*this, id, true, true);
        while (auto item = cursor.next())
            free_.push(NodeId(*item));
        for (auto i = start; i < free_.len(); ++i) {
            option_texts_.remove(free_[i]);
            if (slots_.remove(free_[i]))
                slots_dirty_ = true;
            auto &slot = nodes_[usize(free_[i])];
            if (slot.pending_script)
                --pending_scripts_;
            slot = Node { .kind = NodeKind::Vacant, .generation = slot.generation + 1 };
        }
    }
    if (before != free_.len()) {
        signaled_slots_.retain([&](NodeId id) {
            return contains(id);
        });
        shadow_roots_.retain([&](NodeId id) {
            return contains(id);
        });
        for (auto &item : nodes_)
            if (item.control_selection && *item.control_selection != no_node && !contains(*item.control_selection))
                item.control_selection = None();
    }
    return free_.len() - before;
}

void Document::set_pending_script(NodeId script, bool pending) {
    auto &item = nodes_[usize(script)];
    if (!item.is_html() || item.name.as_str() != "script"_str || item.pending_script == pending)
        return;
    item.pending_script = pending;
    if (pending) {
        item.force_async = !attribute(script, "async"_str);
        ++pending_scripts_;
    } else
        --pending_scripts_;
}

auto Document::append(NodeId parent, Node value) -> NodeId {
    auto id = static_cast<NodeId>(nodes_.len().to_primitive());
    value.parent = parent;
    if (value.is_html() && value.name.as_str() == "selectedcontent"_str)
        has_selected_content_ = true;
    if (value.is_html() && value.name.as_str() == "iframe"_str)
        has_iframes_ = true;
    if (parent != no_node)
        value.document = node(parent).document;
    if (auto slot = free_.pop()) {
        id = *slot;
        value.generation = nodes_[usize(id)].generation;
        nodes_[usize(id)] = rstd::move(value);
    } else {
        nodes_.push(rstd::move(value));
    }
    if (node(id).is_html() && node(id).name.as_str() == "slot"_str)
        slots_.insert(NodeId(id), Slot {});
    if (parent != no_node) {
        nodes_[usize(parent)].children.push(NodeId(id));
        invalidate_children(parent);
    }
    return id;
}

void Document::set_compatibility_mode(NodeId document, CompatibilityMode mode) {
    if (contains(document) && node(document).kind == NodeKind::Document)
        nodes_[usize(document)].compatibility = mode;
}

auto Document::create_document(DocumentFormat format) -> NodeId {
    const auto id = append(no_node, { .format = format });
    nodes_[usize(id)].document = id;
    return id;
}

auto Document::create_document_type(NodeId document, ref<str> name, ref<str> public_id, ref<str> system_id) -> NodeId {
    Node node { .kind = NodeKind::DocumentType, .document = document, .name = String::make(name) };
    if (!public_id->is_empty() || !system_id->is_empty())
        node.document_type_ids = Some(Box<DocumentTypeIds>::make(DocumentTypeIds { String::make(public_id), String::make(system_id) }));
    return append(no_node, rstd::move(node));
}

auto Document::create_cdata_section(ref<str> text, NodeId document) -> NodeId {
    return append(no_node, { .kind = NodeKind::CDataSection, .document = document, .text = String::make(text) });
}

auto Document::create_comment(ref<str> text, NodeId document) -> NodeId {
    return append(no_node, { .kind = NodeKind::Comment, .document = document, .text = String::make(text) });
}

auto Document::create_processing_instruction(ref<str> target, ref<str> data, NodeId document) -> NodeId {
    return append(no_node, { .kind = NodeKind::ProcessingInstruction, .document = document, .name = String::make(target), .text = String::make(data) });
}

auto Document::create_element(ref<str> name, ContentRole role, NodeId document, Namespace ns) -> NodeId {
    return append(no_node, { .kind = NodeKind::Element, .ns = ns, .document = document, .name = String::make(name), .role = role });
}

auto Document::create_element_ns(QualifiedName name, ContentRole role, NodeId document) -> NodeId {
    if (name.prefix->is_empty() && name.custom_uri->is_empty())
        return create_element(name.local, role, document, name.ns);
    Node item { .kind = NodeKind::Element, .ns = name.ns, .document = document, .name = String::make(name.local), .role = role };
    ElementNamespace binding { String::make(name.custom_uri), {}, name.prefix->len() };
    if (!name.prefix->is_empty()) {
        binding.qualified.push_str(name.prefix);
        binding.qualified.push_ascii(':');
        binding.qualified.push_str(name.local);
    }
    item.element_namespace = Some(Box<ElementNamespace>::make(rstd::move(binding)));
    return append(no_node, rstd::move(item));
}

auto Document::create_text(ref<str> text, NodeId document) -> NodeId {
    return append(no_node, { .kind = NodeKind::Text, .document = document, .text = String::make(text) });
}

auto Document::create_fragment(NodeId document) -> NodeId {
    return append(no_node, { .kind = NodeKind::DocumentFragment, .document = document });
}

auto Document::ensure_template_contents(NodeId id, bool transfer_children) -> NodeId {
    if (!contains(id) || !node(id).is_html() || node(id).name.as_str() != "template"_str ||
        node(id).shadow_root != no_node)
        return no_node;
    if (node(id).template_contents == no_node) {
        const auto fragment = create_fragment(node(id).document);
        if (transfer_children && !move_children(id, fragment))
            return no_node;
        nodes_[usize(fragment)].template_owner = id;
        nodes_[usize(id)].template_contents = fragment;
    }
    return node(id).template_contents;
}

auto Document::attach_shadow(NodeId host, ShadowMode mode, ShadowOptions options) -> Option<NodeId> {
    if (!contains(host) || !node(host).is_html() || node(host).template_contents != no_node)
        return None();
    if (const auto root = node(host).shadow_root; root != no_node) {
        auto &current = nodes_[usize(root)];
        if (options.declarative || !current.shadow_options.declarative || current.mode != mode)
            return None();
        current.shadow_options.declarative = false;
        detach_children(root);
        return Some(NodeId(root));
    }
    const auto id = append(no_node, { .kind = NodeKind::DocumentFragment, .document = node(host).document, .host = host, .mode = mode, .shadow_options = options });
    nodes_[usize(host)].shadow_root = id;
    hover_path_.clear();
    shadow_roots_.push(NodeId(id));
    return Some(NodeId(id));
}

auto Document::set_top_layer(NodeId id, TopLayerKind kind) -> bool {
    if (!contains(id) || node(id).kind != NodeKind::Element)
        return false;
    if (kind != TopLayerKind::None && tree_root(id, true) != root())
        return false;
    auto &current = nodes_[usize(id)].top_layer;
    if (current == kind)
        return true;
    if (current != TopLayerKind::None)
        top_layer_.retain([&](NodeId item) {
            return item != id;
        });
    current = kind;
    hover_path_.clear();
    if (kind != TopLayerKind::None)
        top_layer_.push(NodeId(id));
    return true;
}

auto Document::interaction_parent(NodeId id) const -> NodeId {
    return node(id).top_layer == TopLayerKind::None ? layout_parent(id) : no_node;
}

auto Document::set_hovered_element(NodeId id) -> bool {
    if (hovered_ == id || (id != no_node && (!contains(id) || node(id).kind != NodeKind::Element ||
                                             tree_root(id, true) != root())))
        return false;
    hovered_ = id;
    hover_path_.clear();
    return true;
}

void Document::interaction_path(NodeId target, Vec<NodeId> &path) const {
    for (auto id = target; id != no_node && node(id).kind == NodeKind::Element; id = interaction_parent(id)) {
        path.push(NodeId(id));
        // A label also matches its control without designating that control's ancestors.
        if (const auto control = label_control(id); control != no_node)
            path.push(NodeId(control));
    }
}

auto Document::hovered_elements() const -> slice<NodeId> {
    if (hover_path_.is_empty())
        interaction_path(hovered_, hover_path_);
    return hover_path_.as_slice();
}

auto Document::set_pressed_element(NodeId id) -> bool {
    if (id == no_node) {
        if (pressed_path_.is_empty())
            return false;
        pressed_path_.clear();
    } else {
        // The active chain stays on the initial target while the pointer moves.
        if (!pressed_path_.is_empty() || !contains(id) || node(id).kind != NodeKind::Element || tree_root(id, true) != root())
            return false;
        interaction_path(id, pressed_path_);
    }
    return true;
}

void Document::set_focused_element(NodeId id, bool visible) {
    if (id != no_node && (!contains(id) || node(id).kind != NodeKind::Element || tree_root(id, true) != root()))
        return;
    focused_ = id;
    focus_visible_ = visible && id != no_node;
}

void Document::clear_interaction_state(NodeId subtree) {
    if (hovered_ != no_node && host_including_contains(subtree, hovered_))
        set_hovered_element(no_node);
    if (!pressed_path_.is_empty()) {
        if (host_including_contains(subtree, pressed_path_[usize()]))
            set_pressed_element(no_node);
        else
            pressed_path_.retain([&](NodeId id) {
                return !host_including_contains(subtree, id);
            });
    }
    if (focused_ != no_node && host_including_contains(subtree, focused_))
        set_focused_element(no_node, false);
    if (top_layer_.is_empty())
        return;
    top_layer_.retain([&](NodeId item) {
        if (!host_including_contains(subtree, item))
            return true;
        nodes_[usize(item)].top_layer = TopLayerKind::None;
        return false;
    });
}

auto Document::adopt_node(NodeId document, NodeId child) -> bool {
    if (!contains(document) || node(document).kind != NodeKind::Document || !contains(child) ||
        node(child).kind == NodeKind::Document || node(child).host != no_node)
        return false;
    const auto parent = node(child).parent;
    if (parent != no_node && !remove_child(parent, child))
        return false;
    adopt(child, document);
    return true;
}

void Document::adopt(NodeId id, NodeId document) {
    if (node(id).document == document)
        return;
    auto cursor = TreeCursor(*this, id, true, true);
    while (auto child = cursor.next())
        nodes_[usize(*child)].document = document;
}

void Document::reparent(NodeId parent, NodeId child, NodeId reference, bool moving) {
    if (child == reference)
        return;
    const auto previous = node(child).parent;
    if (previous != no_node)
        detach_child(previous, child, moving);
    adopt(child, node(parent).document);
    auto &children = nodes_[usize(parent)].children;
    if (reference == no_node)
        children.push(NodeId(child));
    else {
        auto i = children.len() - usize(1);
        while (children[i] != reference)
            --i;
        children.insert(i, NodeId(child));
    }
    nodes_[usize(child)].parent = parent;
    invalidate_children(parent);
    update_text_controls(parent);
    reconcile_inserted(child);
}

auto Document::pre_insert(NodeId parent, NodeId child, NodeId reference) -> Result<empty, InsertionError> {
    return insert_nodes(parent, child, reference, Insertion::Insert);
}

auto Document::replace_child(NodeId parent, NodeId child, NodeId old) -> Result<empty, InsertionError> {
    return insert_nodes(parent, child, old, Insertion::Replace);
}

auto Document::replace_children(NodeId parent, NodeId child) -> Result<empty, InsertionError> {
    return insert_nodes(parent, child, no_node, Insertion::ReplaceAll);
}

auto Document::validate_insertion(NodeId parent, NodeId child, NodeId reference, Insertion mode) const
    -> Result<empty, InsertionError> {
    if (!contains(parent))
        return Err(InsertionError::Hierarchy);
    const auto target = node(parent).kind;
    if (target != NodeKind::Document && target != NodeKind::Element && target != NodeKind::DocumentFragment)
        return Err(InsertionError::Hierarchy);
    if (mode == Insertion::ReplaceAll && child == no_node)
        return Ok(empty {});
    if (!contains(child) || host_including_contains(child, parent))
        return Err(InsertionError::Hierarchy);
    if (mode == Insertion::Move && tree_root(child, true) != tree_root(parent, true))
        return Err(InsertionError::Hierarchy);
    const bool replacing = mode == Insertion::Replace;
    if ((replacing || reference != no_node) && (!contains(reference) || node(reference).parent != parent))
        return Err(InsertionError::NotFound);
    const auto kind = node(child).kind;
    if (kind == NodeKind::Document || (kind == NodeKind::DocumentType && target != NodeKind::Document))
        return Err(InsertionError::Hierarchy);
    if (mode == Insertion::Move && kind != NodeKind::Element && !node(child).is_character_data())
        return Err(InsertionError::Hierarchy);
    const bool fragment = kind == NodeKind::DocumentFragment;
    bool element = kind == NodeKind::Element;
    if (target == NodeKind::Document) {
        if (node(child).is_text())
            return Err(InsertionError::Hierarchy);
        if (fragment) {
            for (auto id : node(child).children) {
                if (node(id).is_text() || (element && node(id).kind == NodeKind::Element))
                    return Err(InsertionError::Hierarchy);
                element |= node(id).kind == NodeKind::Element;
            }
        }
    }
    const bool doctype = kind == NodeKind::DocumentType;
    if (mode != Insertion::ReplaceAll && target == NodeKind::Document && (element || doctype)) {
        bool before = true;
        for (auto sibling : node(parent).children) {
            if (sibling == reference) {
                before = false;
                if (replacing)
                    continue;
            }
            const auto existing = node(sibling).kind;
            if ((existing == NodeKind::DocumentType && (doctype || !before)) ||
                (existing == NodeKind::Element && (!doctype || before)))
                return Err(InsertionError::Hierarchy);
        }
    }
    return Ok(empty {});
}

auto Document::insert_nodes(NodeId parent, NodeId child, NodeId reference, Insertion mode) -> Result<empty, InsertionError> {
    if (auto valid = validate_insertion(parent, child, reference, mode); !valid)
        return Err(valid.unwrap_err());
    const bool replacing = mode == Insertion::Replace;
    if (replacing && child == reference)
        return Ok(empty {});
    if (mode == Insertion::ReplaceAll) {
        detach_children(parent);
        if (child == no_node)
            return Ok(empty {});
    }
    if (node(child).kind == NodeKind::DocumentFragment) {
        before_removal(child);
        const auto moved = rstd::move(nodes_[usize(child)].children);
        for (auto item : moved) {
            nodes_[usize(item)].parent = no_node;
            reparent(parent, item, reference);
        }
    } else {
        reparent(parent, child, reference);
    }
    if (replacing)
        remove_child(parent, reference);
    return Ok(empty {});
}

auto Document::insert_before(NodeId parent, NodeId child, NodeId reference) -> bool {
    if (!contains(parent) || !contains(child) || node(child).kind == NodeKind::Document ||
        node(parent).is_character_data() || node(parent).kind == NodeKind::DocumentType ||
        node(child).kind == NodeKind::DocumentFragment ||
        (node(child).kind == NodeKind::DocumentType && node(parent).kind != NodeKind::Document))
        return false;
    if (reference != no_node && (!contains(reference) || node(reference).parent != parent))
        return false;
    if (host_including_contains(child, parent))
        return false;
    reparent(parent, child, reference);
    return true;
}

auto Document::append_child(NodeId parent, NodeId child) -> bool {
    return insert_before(parent, child, no_node);
}

auto Document::remove_child(NodeId parent, NodeId child) -> bool {
    return detach_child(parent, child, false);
}

auto Document::detach_child(NodeId parent, NodeId child, bool moving) -> bool {
    if (usize(parent) >= nodes_.len() || usize(child) >= nodes_.len() || node(child).parent != parent)
        return false;
    auto &children = nodes_[usize(parent)].children;
    for (usize i {}; i < children.len(); ++i) {
        if (children[i] != child)
            continue;
        before_removal(parent, child);
        if (!moving) {
            options_removed(parent, child);
            clear_interaction_state(child);
        }
        children.remove(i);
        nodes_[usize(child)].parent = no_node;
        invalidate_children(parent);
        update_text_controls(parent);
        return true;
    }
    return false;
}

auto Document::move_children(NodeId from, NodeId to) -> bool {
    if (!contains(from) || !contains(to) ||
        node(from).is_character_data() || node(to).is_character_data() ||
        node(from).kind == NodeKind::DocumentType || node(to).kind == NodeKind::DocumentType)
        return false;
    if (host_including_contains(from, to))
        return false;
    auto &children = nodes_[usize(from)].children;
    if (node(to).kind != NodeKind::Document)
        for (auto child : children)
            if (node(child).kind == NodeKind::DocumentType)
                return false;
    auto &destination = nodes_[usize(to)].children;
    destination.reserve(children.len());
    before_removal(from);
    for (auto child : children) {
        options_removed(from, child);
        clear_interaction_state(child);
        adopt(child, node(to).document);
        nodes_[usize(child)].parent = to;
        destination.push(NodeId(child));
    }
    children.clear();
    invalidate_children(from);
    invalidate_children(to);
    update_text_controls(from);
    update_text_controls(to);
    reconcile_inserted(to);
    return true;
}

auto Document::append_element(NodeId parent, ref<str> name, ContentRole role, Namespace ns) -> NodeId {
    return append(parent, { .kind = NodeKind::Element, .ns = ns, .name = String::make(name), .role = role });
}

auto Document::append_text(NodeId parent, ref<str> text) -> NodeId {
    const auto id = append(parent, { .kind = NodeKind::Text, .text = String::make(text) });
    update_text_controls(parent);
    return id;
}

auto Document::append_text_data(NodeId text, ref<str> value) -> bool {
    if (usize(text) >= nodes_.len() || !node(text).is_character_data())
        return false;
    nodes_[usize(text)].text.push_str(value);
    update_text_controls(node(text).parent);
    return true;
}

void Document::detach_children(NodeId parent) {
    auto &children = nodes_[usize(parent)].children;
    before_removal(parent);
    for (auto child : children) {
        options_removed(parent, child);
        clear_interaction_state(child);
        nodes_[usize(child)].parent = no_node;
    }
    if (!children.is_empty())
        invalidate_children(parent);
    children.clear();
    update_text_controls(parent);
}

void Document::set_text_content(NodeId id, ref<str> text) {
    auto &target = nodes_[usize(id)];
    if (target.is_character_data()) {
        target.text = String::make(text);
        update_text_controls(target.parent);
    } else if (target.kind == NodeKind::Element || target.kind == NodeKind::DocumentFragment) {
        detach_children(id);
        if (!text->is_empty())
            append_text(id, text);
    }
}

void Document::set_attribute(NodeId id, ref<str> name, ref<str> value, Namespace ns) {
    if (ns != Namespace::None)
        return set_attribute_ns(id, namespace_uri(ns), name, value);
    auto &attributes = nodes_[usize(id)].attributes;
    for (auto &attribute : attributes) {
        if (!names_equal(id, attribute.name.as_str(), name))
            continue;
        auto previous = rstd::exchange(attribute.value, String::make(value));
        if (attribute.namespace_uri()->is_empty())
            attribute_changed(id, name, previous.as_str());
        return;
    }
    attributes.push({ String::make(name), String::make(value) });
    attribute_changed(id, name);
}

void Document::set_attribute_ns(NodeId id, ref<str> uri, ref<str> name, ref<str> value) {
    auto &attributes = nodes_[usize(id)].attributes;
    const auto ns = namespace_from_uri(uri);
    Attribute incoming { String::make(name), String::make(value), ns ? *ns : Namespace::None };
    if (!ns)
        incoming.custom_uri = Some(Box<String>::make(String::make(uri)));
    for (auto &attribute : attributes) {
        if (attribute.namespace_uri() != uri || attribute.local_name() != incoming.local_name())
            continue;
        auto previous = rstd::exchange(attribute, rstd::move(incoming));
        if (attribute.namespace_uri()->is_empty())
            attribute_changed(id, attribute.name.as_str(), previous.value.as_str());
        return;
    }
    attributes.push(rstd::move(incoming));
    if (uri->is_empty())
        attribute_changed(id, attributes[attributes.len() - usize(1)].name.as_str());
}

void Document::erase_attribute(NodeId id, usize index) {
    auto removed = nodes_[usize(id)].attributes.remove(index);
    if (!removed.namespace_uri()->is_empty())
        return;
    const auto role = node(id).top_layer;
    const auto name = removed.name.as_str();
    if ((role == TopLayerKind::Modal && names_equal(id, name, "open"_str)) ||
        (role == TopLayerKind::Popover && names_equal(id, name, "popover"_str)))
        set_top_layer(id, TopLayerKind::None);
    attribute_changed(id, name, removed.value.as_str());
}

auto Document::remove_attribute(NodeId id, ref<str> name) -> bool {
    const auto &attributes = node(id).attributes;
    for (usize i {}; i < attributes.len(); ++i) {
        if (names_equal(id, attributes[i].name.as_str(), name)) {
            erase_attribute(id, i);
            return true;
        }
    }
    return false;
}

auto Document::remove_attribute_ns(NodeId id, ref<str> uri, ref<str> local_name) -> bool {
    const auto &attributes = node(id).attributes;
    for (usize i {}; i < attributes.len(); ++i) {
        if (attributes[i].namespace_uri() == uri && attributes[i].local_name() == local_name) {
            erase_attribute(id, i);
            return true;
        }
    }
    return false;
}

namespace {
auto normalized_lines(ref<str> value, bool multiline) -> String {
    String text;
    const auto bytes = value->as_bytes();
    usize start {};
    for (usize i {}; i < bytes.len(); ++i) {
        if (bytes[i] != u8('\n') && bytes[i] != u8('\r'))
            continue;
        text.push_str(value[Range<usize> { start, i }]);
        if (multiline) {
            text.push(U'\n');
            if (bytes[i] == u8('\r') && i + usize(1) < bytes.len() && bytes[i + usize(1)] == u8('\n'))
                ++i;
        }
        start = i + usize(1);
    }
    text.push_str(value[Range<usize> { start, bytes.len() }]);
    return text;
}

auto html_space(u8 c) -> bool {
    return c == u8(' ') || c == u8('\t') || c == u8('\n') || c == u8('\r') || c == u8('\f');
}

auto strip_html_space(ref<str> value) -> ref<str> {
    const auto bytes = value->as_bytes();
    usize start {}, end = bytes.len();
    while (start < end && html_space(bytes[start]))
        ++start;
    while (end > start && html_space(bytes[end - usize(1)]))
        --end;
    return value[Range<usize> { start, end }];
}

auto progress_number(ref<str> value, Scalar fallback) -> Scalar {
    const auto text = strip_html_space(value);
    const auto bytes = text->as_bytes();
    usize cursor {};
    auto take = [&](char c) {
        if (cursor == bytes.len() || bytes[cursor] != u8(c))
            return false;
        ++cursor;
        return true;
    };
    auto digits = [&] {
        const auto start = cursor;
        while (cursor < bytes.len() && bytes[cursor] >= u8('0') && bytes[cursor] <= u8('9'))
            ++cursor;
        return cursor != start;
    };
    take('+');
    const bool integer = digits();
    const bool fraction = take('.') && digits();
    if (!integer && !fraction)
        return fallback;
    const auto exponent = cursor;
    if (take('e') || take('E')) {
        if (!take('+'))
            take('-');
        if (!digits())
            cursor = exponent;
    }
    auto number = rstd::from_str<f64>(text[Range<usize> { {}, cursor }]);
    if (!number)
        return fallback;
    const auto result = number.unwrap();
    return result.is_finite() && result.to_primitive() > 0 ? result.to_primitive() : fallback;
}

auto listed_control(const Node &node) -> bool {
    if (!node.is_html())
        return false;
    const auto name = node.name.as_str();
    return node.form_associated || name == "button"_str || name == "fieldset"_str || name == "input"_str || name == "object"_str ||
           name == "output"_str || name == "select"_str || name == "textarea"_str;
}

auto in_datalist(const Document &tree, NodeId id) -> bool {
    for (auto p = tree.node(id).parent; p != no_node; p = tree.node(p).parent)
        if (tree.node(p).is_html() && tree.node(p).name.as_str() == "datalist"_str)
            return true;
    return false;
}

auto image_button(const Document &tree, NodeId id) -> bool {
    return tree.node(id).role == ContentRole::TextInput &&
           tree.names_equal(tree.unqualified_attribute(id, "type"_str).unwrap_or(""_str), "image"_str);
}

auto is_option(const Node &node) -> bool {
    return node.is_html() && node.name.as_str() == "option"_str;
}
} // namespace

auto Document::control_kind(NodeId id) const -> ControlKind {
    if (usize(id) >= nodes_.len())
        return ControlKind::None;
    const auto &target = node(id);
    if (target.role == ContentRole::TextArea)
        return ControlKind::Text;
    if (target.role == ContentRole::Select)
        return ControlKind::Select;
    if (target.role == ContentRole::TextInput) {
        const auto type = unqualified_attribute(id, "type"_str).unwrap_or(""_str);
        if (names_equal(type, "checkbox"_str))
            return ControlKind::Checkbox;
        if (names_equal(type, "radio"_str))
            return ControlKind::Radio;
        if (names_equal(type, "hidden"_str))
            return ControlKind::Hidden;
        if (names_equal(type, "button"_str) || names_equal(type, "submit"_str) || names_equal(type, "reset"_str) ||
            names_equal(type, "image"_str))
            return ControlKind::Button;
        return ControlKind::Text;
    }
    return target.is_html() && target.name.as_str() == "button"_str ? ControlKind::Button : ControlKind::None;
}

auto Document::is_password(NodeId id) const -> bool {
    return node(id).role == ContentRole::TextInput &&
           names_equal(unqualified_attribute(id, "type"_str).unwrap_or(""_str), "password"_str);
}

auto Document::supports_selection_type(ref<str> type) const -> bool {
    for (auto excluded : { "hidden"_str, "email"_str, "date"_str, "month"_str, "week"_str, "time"_str, "datetime-local"_str, "number"_str, "range"_str, "color"_str, "checkbox"_str, "radio"_str, "file"_str, "submit"_str, "image"_str, "reset"_str, "button"_str })
        if (names_equal(type, excluded))
            return false;
    return true;
}

auto Document::supports_text_selection(NodeId id) const -> bool {
    return node(id).role == ContentRole::TextArea ||
           (node(id).role == ContentRole::TextInput && supports_selection_type(unqualified_attribute(id, "type"_str).unwrap_or(""_str)));
}

auto Document::control_disabled(NodeId id) const -> bool {
    if (usize(id) >= nodes_.len())
        return false;
    if (unqualified_attribute(id, "disabled"_str))
        return true;
    if (is_option(node(id))) {
        for (auto parent = node(id).parent; parent != no_node; parent = node(parent).parent) {
            if (node(parent).is_html() && node(parent).name.as_str() == "optgroup"_str)
                return unqualified_attribute(parent, "disabled"_str).is_some();
            if (node(parent).role == ContentRole::Select)
                break;
        }
        return false;
    }
    for (auto child = id; node(child).parent != no_node; child = node(child).parent) {
        const auto parent = node(child).parent;
        if (!node(parent).is_html() || node(parent).name.as_str() != "fieldset"_str || !unqualified_attribute(parent, "disabled"_str))
            continue;
        auto legend = no_node;
        for (auto item : node(parent).children) {
            if (node(item).is_html() && node(item).name.as_str() == "legend"_str) {
                legend = item;
                break;
            }
        }
        if (child != legend)
            return true;
    }
    return false;
}

auto Document::control_checked(NodeId id) const -> bool {
    const auto &current = node(id).control_checked;
    return current ? *current : unqualified_attribute(id, "checked"_str).is_some();
}

void Document::update_text_controls(NodeId id) {
    if (!option_texts_.is_empty()) {
        for (auto p = id; p != no_node; p = node(p).parent)
            if (is_option(node(p)))
                option_texts_.remove(p);
    }
    if (id == no_node || node(id).role != ContentRole::TextArea)
        return;
    String text;
    for (auto child : node(id).children)
        if (node(child).is_text())
            text.push_str(node(child).text.as_str());
    auto &field = nodes_[usize(id)];
    field.text = normalized_lines(text.as_str(), true);
    if (!field.control_value)
        set_text_selection(id, field.text_selection.directed(), field.text_selection.backward);
}

void Document::set_form_associated(NodeId id, bool associated) {
    nodes_[usize(id)].form_associated = associated;
    hover_path_.clear();
}

auto Document::element_by_id(NodeId root, ref<str> name, bool include_root) const -> NodeId {
    if (name->is_empty())
        return no_node;
    auto cursor = subtree(root);
    while (auto candidate = cursor.next())
        if ((include_root || *candidate != root) && unqualified_attribute(*candidate, "id"_str).unwrap_or(""_str) == name)
            return *candidate;
    return no_node;
}

namespace {
auto form_by_id(const Document &tree, NodeId root, ref<str> name) -> NodeId {
    const auto id = tree.element_by_id(root, name, true);
    return id != no_node && tree.node(id).is_html() && tree.node(id).name.as_str() == "form"_str ? id : no_node;
}

auto resolve_form(const Document &tree, NodeId id, const auto &lookup) -> NodeId {
    if (!tree.contains(id) || !listed_control(tree.node(id)))
        return no_node;
    if (auto form = tree.unqualified_attribute(id, "form"_str);
        form && tree.node(tree.tree_root(id, true)).kind == NodeKind::Document)
        return lookup(*form);
    for (auto p = tree.node(id).parent; p != no_node; p = tree.node(p).parent)
        if (tree.node(p).is_html() && tree.node(p).name.as_str() == "form"_str)
            return p;
    return no_node;
}
} // namespace

auto Document::label_control(NodeId id) const -> NodeId {
    if (!contains(id) || !node(id).is_html() || node(id).name.as_str() != "label"_str)
        return no_node;
    const auto labelable = [&](NodeId candidate) {
        if (candidate == no_node || !node(candidate).is_html())
            return false;
        const auto kind = control_kind(candidate);
        const auto name = node(candidate).name.as_str();
        return (kind != ControlKind::None && kind != ControlKind::Hidden) || node(candidate).form_associated ||
               name == "meter"_str || name == "output"_str || name == "progress"_str;
    };
    if (auto name = unqualified_attribute(id, "for"_str)) {
        const auto target = element_by_id(tree_root(id), *name, true);
        return labelable(target) ? target : no_node;
    }
    auto cursor = subtree(id);
    while (auto child = cursor.next())
        if (labelable(*child))
            return *child;
    return no_node;
}

auto Document::form_owner(NodeId id) const -> NodeId {
    return resolve_form(*this, id, [&](ref<str> name) {
        return form_by_id(*this, tree_root(id), name);
    });
}

auto Document::form_controls(NodeId form) const -> Vec<NodeId> {
    Vec<NodeId> result;
    if (!contains(form) || !node(form).is_html() || node(form).name.as_str() != "form"_str)
        return result;
    const auto root = tree_root(form);
    const auto name = unqualified_attribute(form, "id"_str).unwrap_or(""_str);
    Option<NodeId> first;
    auto lookup = [&](ref<str> target) {
        if (target != name)
            return no_node;
        if (!first)
            first = Some(form_by_id(*this, root, name));
        return *first;
    };
    auto cursor = subtree(root);
    while (auto item = cursor.next())
        if (resolve_form(*this, *item, lookup) == form)
            result.push(NodeId(*item));
    return result;
}

auto Document::form_elements(NodeId container) const -> Vec<NodeId> {
    Vec<NodeId> result;
    if (!contains(container) || !node(container).is_html())
        return result;
    if (node(container).name.as_str() == "fieldset"_str) {
        auto cursor = subtree(container);
        cursor.next();
        while (auto id = cursor.next())
            if (listed_control(node(*id)))
                result.push(NodeId(*id));
    } else {
        for (auto id : form_controls(container))
            if (!image_button(*this, id))
                result.push(NodeId(id));
    }
    return result;
}

auto Document::submit_button(NodeId id) const -> bool {
    if (control_kind(id) != ControlKind::Button)
        return false;
    const auto type = unqualified_attribute(id, "type"_str).unwrap_or(""_str);
    if (node(id).role == ContentRole::TextInput)
        return names_equal(type, "submit"_str) || names_equal(type, "image"_str);
    return !names_equal(type, "button"_str) && !names_equal(type, "reset"_str);
}

auto Document::will_validate(NodeId id) const -> bool {
    const auto kind = control_kind(id);
    if (kind == ControlKind::None || kind == ControlKind::Hidden || control_disabled(id) || in_datalist(*this, id))
        return false;
    if (kind == ControlKind::Button)
        return submit_button(id);
    return kind != ControlKind::Text || !unqualified_attribute(id, "readonly"_str);
}

auto Document::value_missing(NodeId id) const -> bool {
    const auto kind = control_kind(id);
    if (kind == ControlKind::Radio) {
        bool required {};
        for (auto peer : radio_group(id)) {
            if (control_checked(peer))
                return false;
            required |= unqualified_attribute(peer, "required"_str).is_some();
        }
        return required;
    }
    if (!unqualified_attribute(id, "required"_str))
        return false;
    if (kind == ControlKind::Checkbox)
        return !control_checked(id) && !control_disabled(id);
    if (kind == ControlKind::Select) {
        const auto selected = selected_option(id);
        if (selected == no_node)
            return true;
        if (unqualified_attribute(id, "multiple"_str) || select_size(id) > 1 || node(selected).parent != id)
            return false;
        const auto options = select_options(id);
        return !options.is_empty() && options[usize()] == selected && control_value(selected)->is_empty();
    }
    if (kind != ControlKind::Text || !will_validate(id))
        return false;
    const auto type = unqualified_attribute(id, "type"_str).unwrap_or(""_str);
    return !names_equal(type, "color"_str) && !names_equal(type, "range"_str) && control_value(id)->is_empty();
}

auto Document::validity(NodeId id) const -> Option<bool> {
    if (!contains(id) || !node(id).is_html())
        return None();
    const auto name = node(id).name.as_str();
    if (name == "form"_str || name == "fieldset"_str) {
        const auto controls = name == "form"_str ? form_controls(id) : form_elements(id);
        for (auto child : controls)
            if (will_validate(child) && (node(child).custom_validity || value_missing(child)))
                return Some(false);
        return Some(true);
    }
    if (!will_validate(id))
        return None();
    return Some(!node(id).custom_validity && !value_missing(id));
}

void Document::set_custom_validity(NodeId id, ref<str> message) {
    auto &text = nodes_[usize(id)].custom_validity;
    if (message->is_empty())
        text = None();
    else
        text = Some(Box<String>::make(String::make(message)));
}

auto Document::form_entries(NodeId form, NodeId submitter) const -> Result<Vec<FormEntry>, Error> {
    if (submitter != no_node && (!submit_button(submitter) || form_owner(submitter) != form))
        return Err(Error::InvalidInput);
    Vec<FormEntry> entries;
    usize bytes {};
    auto append = [&](ref<str> key, ref<str> value, bool file = false) {
        bytes += key->len() + value->len();
        if (bytes > usize(16 * 1024 * 1024))
            return false;
        entries.push({ String::make(key), String::make(value), file });
        return true;
    };
    for (auto id : form_controls(form)) {
        const auto kind = control_kind(id);
        if (kind == ControlKind::None || control_disabled(id) || in_datalist(*this, id) ||
            (kind == ControlKind::Button && id != submitter) ||
            ((kind == ControlKind::Radio || kind == ControlKind::Checkbox) && !control_checked(id)))
            continue;
        const auto name = unqualified_attribute(id, "name"_str).unwrap_or(""_str);
        if (image_button(*this, id)) {
            for (auto axis : { "x"_str, "y"_str }) {
                auto key = String::make(name);
                if (!key.is_empty())
                    key.push_ascii('.');
                key.push_str(axis);
                if (!append(key.as_str(), "0"_str))
                    return Err(Error::Limit);
            }
            continue;
        }
        if (name->is_empty())
            continue;
        if (kind == ControlKind::Select) {
            if (!unqualified_attribute(id, "multiple"_str) || node(id).control_selection) {
                const auto option = selected_option(id);
                if (option != no_node && !control_disabled(option) && !append(name, control_value(option)))
                    return Err(Error::Limit);
            } else {
                for (auto option : select_options(id))
                    if (option_selected(option) && !control_disabled(option) && !append(name, control_value(option)))
                        return Err(Error::Limit);
            }
            continue;
        }
        const auto type = unqualified_attribute(id, "type"_str).unwrap_or(""_str);
        const bool file = node(id).role == ContentRole::TextInput && names_equal(type, "file"_str);
        const bool charset = kind == ControlKind::Hidden && names_equal(name, "_charset_"_str);
        if (!append(name, charset ? "UTF-8"_str : control_value(id), file))
            return Err(Error::Limit);
        if (kind == ControlKind::Text) {
            auto dir = unqualified_attribute(id, "dirname"_str);
            if (!dir || (*dir)->is_empty())
                continue;
            auto direction = "ltr"_str;
            for (auto parent = id; parent != no_node; parent = node(parent).parent) {
                const auto attr = unqualified_attribute(parent, "dir"_str).unwrap_or(""_str);
                if (names_equal(attr, "rtl"_str) || names_equal(attr, "ltr"_str)) {
                    direction = names_equal(attr, "rtl"_str) ? "rtl"_str : "ltr"_str;
                    break;
                }
            }
            if (!append(*dir, direction))
                return Err(Error::Limit);
        }
    }
    return Ok(rstd::move(entries));
}

void Document::reset_control(NodeId id) {
    auto &item = nodes_[usize(id)];
    item.control_value = None();
    if (control_kind(id) == ControlKind::Text)
        set_text_selection(id, item.text_selection.directed(), item.text_selection.backward);
    item.control_checked = None();
    item.dirty_checked = false;
    item.control_selection = None();
    reconcile_radio(id);
}

auto Document::radio_group(NodeId id) const -> Vec<NodeId> {
    Vec<NodeId> result;
    if (control_kind(id) != ControlKind::Radio)
        return result;
    const auto name = unqualified_attribute(id, "name"_str).unwrap_or(""_str);
    if (name->is_empty()) {
        result.push(NodeId(id));
        return result;
    }
    const auto form = form_owner(id);
    auto cursor = subtree(tree_root(id));
    while (auto item = cursor.next()) {
        if (control_kind(*item) == ControlKind::Radio && unqualified_attribute(*item, "name"_str).unwrap_or(""_str) == name &&
            form_owner(*item) == form)
            result.push(NodeId(*item));
    }
    return result;
}

void Document::attribute_changed(NodeId id, ref<str> name, ref<str> previous) {
    hover_path_.clear();
    if (!slots_.is_empty() && (names_equal(id, name, "slot"_str) ||
                               (slots_.contains_key(id) && names_equal(id, name, "name"_str))))
        slots_dirty_ = true;
    auto &item = nodes_[usize(id)];
    if (item.role == ContentRole::Progress && (names_equal(id, name, "max"_str) || names_equal(id, name, "value"_str))) {
        if (!item.progress_state)
            item.progress_state = Some(Box<Progress>::make());
        auto &progress = **item.progress_state;
        if (names_equal(id, name, "max"_str))
            progress.maximum = progress_number(unqualified_attribute(id, "max"_str).unwrap_or(""_str), 1);
        else if (const auto value = unqualified_attribute(id, "value"_str))
            progress.amount = Some(progress_number(*value, 0));
        else
            progress.amount = None();
    }
    if (item.force_async && names_equal(id, name, "async"_str) && attribute(id, "async"_str))
        item.force_async = false;
    if (is_option(item) && names_equal(name, "selected"_str)) {
        if (const auto owner = option_select(id); owner != no_node) {
            auto &selection = nodes_[usize(owner)].control_selection;
            if (attribute(id, "selected"_str) && !attribute(owner, "multiple"_str)) {
                selection = Some(NodeId(id));
                selection_changed_ = true;
            } else if (selection && *selection == id) {
                selection = None();
            }
        }
    }
    if (item.role != ContentRole::TextInput)
        return;
    if (names_equal(name, "type"_str)) {
        const auto type = unqualified_attribute(id, "type"_str).unwrap_or(""_str);
        if (names_equal(type, "url"_str) && !names_equal(previous, type) && item.control_value)
            item.control_value = Some(String::make(strip_html_space(item.control_value->as_str())));
        if (!supports_selection_type(previous) && supports_selection_type(type))
            item.text_selection = {};
        else
            set_text_selection(id, item.text_selection.directed(), item.text_selection.backward);
    } else if (names_equal(name, "value"_str) && !item.control_value) {
        set_text_selection(id, item.text_selection.directed(), item.text_selection.backward);
    }
    if (names_equal(name, "checked"_str)) {
        if (item.dirty_checked)
            return;
        item.control_checked = None();
    } else if (!names_equal(name, "name"_str) && !names_equal(name, "type"_str) && !names_equal(name, "form"_str)) {
        return;
    }
    reconcile_radio(id);
}

void Document::reconcile_radio(NodeId id) {
    if (control_kind(id) != ControlKind::Radio || !control_checked(id))
        return;
    ++radio_revision_;
    for (auto peer : radio_group(id))
        if (peer != id && control_checked(peer))
            nodes_[usize(peer)].control_checked = Some(false);
}

void Document::options_removed(NodeId parent, NodeId child) {
    if (!selection_changed_)
        return;
    const auto owner = containing_select(parent);
    if (owner == no_node)
        return;
    auto &current = nodes_[usize(owner)].control_selection;
    if (!current)
        return;
    if (*current != no_node) {
        if (host_including_contains(child, *current))
            current = None();
        return;
    }
    auto cursor = subtree(child);
    while (auto item = cursor.next())
        if (option_select(*item) == owner) {
            current = None();
            return;
        }
}

void Document::reconcile_inserted(NodeId id) {
    if (!radio_revision_ && !selection_changed_)
        return;
    auto cursor = subtree(id);
    while (auto item = cursor.next()) {
        if (radio_revision_)
            reconcile_radio(*item);
        if (!selection_changed_ || !is_option(node(*item)))
            continue;
        const auto owner = option_select(*item);
        if (owner == no_node || owner == id || host_including_contains(id, owner))
            continue;
        auto &current = nodes_[usize(owner)].control_selection;
        if (auto selected = nodes_[usize(*item)].detached_selected.take()) {
            if (*selected)
                current = Some(NodeId(*item));
            continue;
        }
        if (current && (*current == no_node || attribute(*item, "selected"_str)))
            current = None();
    }
}

void Document::set_control_checked(NodeId id, bool checked, bool dirty) {
    auto &item = nodes_[usize(id)];
    item.control_checked = Some(bool(checked));
    item.dirty_checked = dirty;
    if (checked)
        reconcile_radio(id);
}

auto Document::containing_select(NodeId id) const -> NodeId {
    for (; id != no_node; id = node(id).parent)
        if (node(id).role == ContentRole::Select)
            return id;
    return no_node;
}

auto Document::selected_content_select(NodeId id) const -> NodeId {
    if (!contains(id) || !node(id).is_html() || node(id).name.as_str() != "selectedcontent"_str)
        return no_node;
    auto owner = no_node;
    for (auto parent = node(id).parent; parent != no_node; parent = node(parent).parent) {
        const auto &item = node(parent);
        if (!item.is_html())
            continue;
        if (item.name.as_str() == "option"_str || item.name.as_str() == "selectedcontent"_str)
            return no_node;
        if (item.role == ContentRole::Select) {
            if (owner != no_node)
                return no_node;
            owner = parent;
        }
    }
    return owner;
}

auto Document::option_select(NodeId option) const -> NodeId {
    if (!contains(option) || !is_option(node(option)))
        return no_node;
    bool grouped {};
    for (auto parent = node(option).parent; parent != no_node; parent = node(parent).parent) {
        const auto &item = node(parent);
        if (item.role == ContentRole::Select)
            return parent;
        if (!item.is_html())
            continue;
        const auto name = item.name.as_str();
        if (name == "option"_str || name == "datalist"_str || name == "selectedcontent"_str)
            return no_node;
        if (name == "optgroup"_str && rstd::exchange(grouped, true))
            return no_node;
    }
    return no_node;
}

namespace {
auto control_dimension(Option<ref<str>> attribute, unsigned fallback) -> unsigned {
    const auto bytes = attribute.unwrap_or(""_str)->as_bytes();
    usize i {};
    while (i < bytes.len() && html_space(bytes[i]))
        ++i;
    if (i < bytes.len() && bytes[i] == u8('+'))
        ++i;
    unsigned value {};
    while (i < bytes.len() && bytes[i] >= u8('0') && bytes[i] <= u8('9')) {
        const unsigned digit = (bytes[i++] - u8('0')).to_primitive();
        if (value > 214748364u || (value == 214748364u && digit > 7))
            return fallback;
        value = value * 10 + digit;
    }
    return value ? value : fallback;
}
}

auto Document::select_size(NodeId id) const -> unsigned {
    return control_dimension(attribute(id, "size"_str), 0);
}

auto Document::text_columns(NodeId id) const -> unsigned {
    return control_dimension(attribute(id, node(id).role == ContentRole::TextArea ? "cols"_str : "size"_str), 20);
}

auto Document::text_rows(NodeId id) const -> unsigned {
    return node(id).role == ContentRole::TextArea ? control_dimension(attribute(id, "rows"_str), 2) : 1;
}

auto Document::select_options(NodeId id) const -> Vec<NodeId> {
    Vec<NodeId> result;
    if (control_kind(id) != ControlKind::Select)
        return result;
    auto cursor = subtree(id);
    while (auto item = cursor.next())
        if (option_select(*item) == id)
            result.push(NodeId(*item));
    return result;
}

auto Document::selected_option(NodeId id) const -> NodeId {
    if (control_kind(id) != ControlKind::Select)
        return no_node;
    const auto &current = node(id).control_selection;
    if (current && (*current == no_node || option_select(*current) == id))
        return *current;
    auto selected = no_node;
    auto first = no_node;
    const bool multiple = attribute(id, "multiple"_str).is_some();
    for (auto item : select_options(id)) {
        if (attribute(item, "selected"_str)) {
            if (multiple)
                return item;
            selected = item;
        }
        if (first == no_node && !control_disabled(item))
            first = item;
    }
    return (selected != no_node || multiple || select_size(id) > 1) ? selected : first;
}

auto Document::set_selected_option(NodeId id, NodeId option) -> bool {
    if (control_kind(id) != ControlKind::Select || (option != no_node && option_select(option) != id))
        return false;
    selection_changed_ = true;
    nodes_[usize(id)].control_selection = Some(NodeId(option));
    return true;
}

auto Document::option_selected(NodeId option) const -> bool {
    if (!contains(option) || !is_option(node(option)))
        return false;
    const auto owner = option_select(option);
    if (owner != no_node) {
        if (!node(owner).control_selection && unqualified_attribute(owner, "multiple"_str))
            return unqualified_attribute(option, "selected"_str).is_some();
        return selected_option(owner) == option;
    }
    if (const auto &selected = node(option).detached_selected)
        return *selected;
    return attribute(option, "selected"_str).is_some();
}

auto Document::set_option_selected(NodeId option, bool selected) -> bool {
    if (!contains(option) || !is_option(node(option)))
        return false;
    const auto owner = option_select(option);
    if (owner == no_node) {
        nodes_[usize(option)].detached_selected = Some(bool(selected));
        selection_changed_ = true;
        return true;
    }
    if ((selected_option(owner) == option) == selected)
        return true;
    if (selected)
        return set_selected_option(owner, option);
    // Deselecting an option runs the select reset algorithm. selectedIndex = -1 does not.
    if (!attribute(owner, "multiple"_str) && select_size(owner) <= 1)
        for (auto item : select_options(owner))
            if (!control_disabled(item))
                return set_selected_option(owner, item);
    return set_selected_option(owner, no_node);
}

auto Document::move_before(NodeId parent, NodeId child, NodeId reference) -> Result<Vec<NodeId>, InsertionError> {
    if (child == reference && contains(child) && node(child).parent != no_node) {
        reference = no_node;
        const auto &siblings = node(node(child).parent).children;
        for (usize i { 1 }; i < siblings.len(); ++i)
            if (siblings[i - usize(1)] == child) {
                reference = siblings[i];
                break;
            }
    }
    if (auto valid = validate_insertion(parent, child, reference, Insertion::Move); !valid)
        return Err(valid.unwrap_err());
    const auto old_owner = containing_select(node(child).parent);
    const auto new_owner = containing_select(parent);
    const auto old_choice = old_owner != no_node ? selected_option(old_owner) : no_node;
    const auto new_choice = old_owner == new_owner ? old_choice : new_owner != no_node ? selected_option(new_owner)
                                                                                       : no_node;
    bool moving_options {};
    struct Target {
        NodeId id, owner;
    };
    Vec<Target> targets;
    if (old_owner != no_node || new_owner != no_node || has_selected_content_) {
        auto walk = subtree(child);
        while (auto item = walk.next()) {
            const auto &element = node(*item);
            if (is_option(element) && option_select(*item) == old_owner) {
                const bool selected = old_owner == no_node ? option_selected(*item) : *item == old_choice;
                nodes_[usize(*item)].detached_selected = Some(bool(selected));
                moving_options = true;
                selection_changed_ = true;
            }
            if (has_selected_content_ && element.is_html() && element.name.as_str() == "selectedcontent"_str)
                targets.push({ *item, selected_content_select(*item) });
        }
    }
    // An implicit first option stays selected when an unselected option moves before it.
    if (moving_options && new_choice != no_node)
        nodes_[usize(new_owner)].control_selection = Some(NodeId(new_choice));
    reparent(parent, child, reference, true);
    if (old_choice != no_node && option_select(old_choice) != old_owner)
        nodes_[usize(old_owner)].control_selection = None();
    Vec<NodeId> updates;
    if (has_selected_content_) {
        if (moving_options && old_owner != no_node && selected_option(old_owner) != old_choice)
            updates.push(NodeId(old_owner));
        if (moving_options && new_owner != no_node && old_owner != new_owner && selected_option(new_owner) != new_choice)
            updates.push(NodeId(new_owner));
        for (auto target : targets) {
            const auto owner = selected_content_select(target.id);
            if (owner != no_node && owner != target.owner)
                updates.push(NodeId(owner));
        }
    }
    return Ok(rstd::move(updates));
}

auto Document::option_text(NodeId option) const -> ref<str> {
    if (!contains(option) || !is_option(node(option)))
        return ""_str;
    if (auto cached = option_texts_.get(option))
        return (**cached)->as_str();
    String text;
    bool pending_space {};
    Vec<NodeId> stack;
    stack.push(NodeId(option));
    while (auto next = stack.pop()) {
        const auto &item = node(*next);
        if (item.kind == NodeKind::Element && (item.ns == Namespace::Html || item.ns == Namespace::Svg) &&
            item.name.as_str() == "script"_str)
            continue;
        if (!item.is_text()) {
            for (auto i = item.children.len(); i != usize();)
                stack.push(NodeId(item.children[--i]));
            continue;
        }
        const auto data = item.text.as_str();
        const auto bytes = data->as_bytes();
        for (usize i {}; i < bytes.len();) {
            if (html_space(bytes[i])) {
                pending_space = !text.is_empty();
                ++i;
                continue;
            }
            if (rstd::exchange(pending_space, false))
                text.push_ascii(' ');
            const auto start = i;
            while (i < bytes.len() && !html_space(bytes[i]))
                ++i;
            text.push_str(data[Range<usize> { start, i }]);
        }
    }
    option_texts_.insert(NodeId(option), Box<String>::make(rstd::move(text)));
    return (**option_texts_.get(option))->as_str();
}

auto Document::option_label(NodeId option) const -> ref<str> {
    const auto label = attribute(option, "label"_str);
    return label && !(*label)->is_empty() ? *label : option_text(option);
}

auto Document::control_value(NodeId id) const -> ref<str> {
    const auto &target = node(id);
    if (target.role == ContentRole::Select) {
        const auto option = selected_option(id);
        return option == no_node ? ""_str : control_value(option);
    }
    if (target.control_value)
        return target.control_value->as_str();
    if (target.role == ContentRole::TextArea)
        return target.text.as_str();
    if (auto value = unqualified_attribute(id, "value"_str)) {
        if (target.role == ContentRole::TextInput && names_equal(unqualified_attribute(id, "type"_str).unwrap_or(""_str), "url"_str))
            return strip_html_space(*value);
        return *value;
    }
    if (is_option(target))
        return option_text(id);
    const auto kind = control_kind(id);
    return kind == ControlKind::Checkbox || kind == ControlKind::Radio ? "on"_str : ""_str;
}

auto Document::control_text(NodeId id) const -> ref<str> {
    if (node(id).role == ContentRole::Select) {
        const auto option = selected_option(id);
        return option == no_node ? ""_str : option_label(option);
    }
    const auto kind = control_kind(id);
    if (kind == ControlKind::Checkbox || kind == ControlKind::Radio)
        return ""_str;
    const auto value = control_value(id);
    return value->is_empty() ? attribute(id, "placeholder"_str).unwrap_or(""_str) : value;
}

auto Document::normalize_control_input(NodeId id, ref<str> value) const -> String {
    return control_kind(id) == ControlKind::Text ? normalized_lines(value, node(id).role == ContentRole::TextArea)
                                                 : String::make(value);
}

auto Document::set_control_value(NodeId id, ref<str> value, ControlValueSource source) -> bool {
    if (node(id).role == ContentRole::Select) {
        const auto previous = selected_option(id);
        for (auto option : select_options(id)) {
            if (control_value(option) == value) {
                set_selected_option(id, option);
                return previous != option;
            }
        }
        set_selected_option(id, no_node);
        return previous != no_node;
    }
    if (source == ControlValueSource::Script && node(id).role == ContentRole::TextInput &&
        names_equal(unqualified_attribute(id, "type"_str).unwrap_or(""_str), "url"_str))
        value = strip_html_space(value);
    auto next = normalize_control_input(id, value);
    const bool changed = next.as_str() != control_value(id);
    auto &field = nodes_[usize(id)];
    if (changed && control_kind(id) == ControlKind::Text) {
        const auto end = unsigned(next.len().to_primitive());
        field.text_selection = { end, end };
    }
    field.control_value = Some(rstd::move(next));
    return changed;
}

auto Document::set_text_selection(NodeId id, TextRange range, bool backward) -> bool {
    if (control_kind(id) != ControlKind::Text)
        return false;
    const auto value = control_value(id);
    auto clamp = [&](unsigned at) {
        auto pos = rstd::cmp::min(usize(at), value->len());
        while (!value->is_char_boundary(pos))
            --pos;
        return unsigned(pos.to_primitive());
    };
    auto &selection = nodes_[usize(id)].text_selection;
    const auto start = clamp(rstd::cmp::min(range.begin, range.end));
    const auto end = clamp(rstd::cmp::max(range.begin, range.end));
    const TextControlSelection next { start, end, backward || range.begin > range.end };
    if (selection == next)
        return false;
    selection = next;
    return true;
}

void Document::set_hint(NodeId node, ref<str> css) { nodes_[usize(node)].hint = String::make(css); }

void Document::set_table_hints(NodeId table, TableHints hints) {
    auto &target = nodes_[usize(table)].table_hints;
    if (hints.cell.is_empty() && hints.row.is_empty() && hints.section.is_empty() && hints.column_group.is_empty())
        target = None();
    else
        target = Some(Box<TableHints>::make(rstd::move(hints)));
}

auto Document::table_hint(NodeId id) const -> Option<ref<str>> {
    const auto &item = node(id);
    if (!item.is_html())
        return None();
    auto section = [](ref<str> tag) {
        return tag == "thead"_str || tag == "tbody"_str || tag == "tfoot"_str;
    };
    const auto tag = item.name.as_str();
    const bool cell = tag == "td"_str || tag == "th"_str;
    auto parent = item.parent;
    if (cell) {
        if (parent == no_node || !node(parent).is_html() || node(parent).name.as_str() != "tr"_str)
            return None();
        parent = node(parent).parent;
    }
    if (cell || tag == "tr"_str) {
        if (parent != no_node && node(parent).is_html() && section(node(parent).name.as_str()))
            parent = node(parent).parent;
    } else if (tag != "colgroup"_str && !section(tag))
        return None();
    if (parent == no_node || !node(parent).table_hints)
        return None();
    const auto &hints = **node(parent).table_hints;
    const auto &css = cell ? hints.cell : tag == "tr"_str     ? hints.row
                                      : tag == "colgroup"_str ? hints.column_group
                                                              : hints.section;
    if (css.is_empty())
        return None();
    return Some(css.as_str());
}

void Document::set_link(NodeId node, ref<str> target) { nodes_[usize(node)].link = String::make(target); }
void Document::set_resource(NodeId node, ref<str> source) {
    if (nodes_[usize(node)].resource.as_str() != source)
        nodes_[usize(node)].image_broken = false;
    nodes_[usize(node)].resource = String::make(source);
    nodes_[usize(node)].local_image = None();
}
auto Document::set_image_broken(NodeId node, bool broken) -> bool {
    return rstd::exchange(nodes_[usize(node)].image_broken, broken) != broken;
}
void Document::set_local_image(NodeId node, Size intrinsic) {
    nodes_[usize(node)].image_broken = false;
    nodes_[usize(node)].resource = String {};
    nodes_[usize(node)].local_image = Some(intrinsic);
}
void Document::set_list_start(NodeId node, int start) { nodes_[usize(node)].list_start = start; }
void Document::set_list_value(NodeId node, int value) { set_list_value(node, Some(value)); }
void Document::set_list_value(NodeId node, Option<int> value) { nodes_[usize(node)].list_value = value; }
void Document::set_table_span(NodeId node, Index columns, Index rows) {
    auto &target = nodes_[usize(node)];
    target.column_span = columns;
    target.row_span = rows;
}
} // namespace veccss
