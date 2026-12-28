module veccss;
import rstd;
import :model;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss {
auto Node::has_image() const -> bool {
    if (is_svg_viewport())
        return true;
    return role == ContentRole::Image && (local_image || (!resource.is_empty() &&
                                                          (!image_broken || attribute("alt"_str).unwrap_or(""_str)->is_empty())));
}

auto Node::density_corrected_size(Size decoded) const -> Size {
    if (image_density == 1)
        return decoded;
    const auto scale = [&](Scalar extent) {
        if (extent == 0 || image_density == f64::INFINITY_.to_primitive())
            return 0.0;
        return image_density > 0 ? rstd::cmp::min(extent / image_density, max_layout_extent) : max_layout_extent;
    };
    return { scale(decoded.width), scale(decoded.height) };
}

Document::Document(NameCase names) : names_(names) {
    nodes_.push(Node { .format = names == NameCase::AsciiInsensitive ? DocumentFormat::Html : DocumentFormat::Xml });
}

auto Document::release_detached(slice<NodeId> roots) -> usize {
    auto before = free_.len();
    for (auto id : roots) {
        if (id == root() || !contains(id) || node(id).storage_parent() != no_node)
            continue;
        const auto start = free_.len();
        auto release = [&](NodeId start) {
            auto cursor = TreeCursor(*this, start, true, true);
            while (auto item = cursor.next())
                free_.push(NodeId(*item));
        };
        release(id);
        if (node(id).template_document != no_node)
            release(node(id).template_document);
        for (auto i = start; i < free_.len(); ++i) {
            if (!disclosure_order_.is_empty())
                disclosure_order_.remove(free_[i]);
            controls_.remove(free_[i]);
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
        for (auto state : controls_.values_mut()) {
            auto &selected = (*state)->selected;
            if (selected && *selected != no_node && !contains(*selected))
                selected = None();
        }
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

void Document::set_parent(NodeId child, NodeId parent, bool moving) {
    auto &item = nodes_[usize(child)];
    const auto previous = rstd::exchange(item.parent, parent);
    if (!item.subtree_iframes || previous == parent)
        return;
    bool removed {}, inserted {};
    for (auto id = previous; id != no_node; id = node(id).parent_or_host()) {
        nodes_[usize(id)].subtree_iframes -= item.subtree_iframes;
        if (id == root())
            removed = true;
    }
    for (auto id = parent; id != no_node; id = node(id).parent_or_host()) {
        nodes_[usize(id)].subtree_iframes += item.subtree_iframes;
        if (id == root())
            inserted = true;
    }
    if (!removed && !inserted)
        return;
    ++iframe_revision_;
    // A state-preserving move changes the tree but keeps the original connection.
    if (moving)
        return;
    const bool single = item.is_iframe() && item.subtree_iframes == 1;
    if (removed)
        connected_iframes_.retain([&](const ConnectedIframe &frame) {
            return single ? frame.element.id != child : !host_including_contains(child, frame.element.id);
        });
    if (!inserted)
        return;
    if (single) {
        connected_iframes_.push({ handle(child), iframe_revision_ });
        return;
    }
    auto cursor = shadow_including_subtree(child);
    while (auto id = cursor.next())
        if (node(*id).is_iframe())
            connected_iframes_.push({ handle(*id), iframe_revision_ });
}

auto Document::append(NodeId parent, Node value) -> NodeId {
    auto id = static_cast<NodeId>(nodes_.len().to_primitive());
    if (value.is_html() && value.name.as_str() == "selectedcontent"_str)
        has_selected_content_ = true;
    if (value.is_iframe()) {
        value.subtree_iframes = 1;
        has_iframes_ = true;
    }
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
        set_parent(id, parent);
        nodes_[usize(parent)].children.push(NodeId(id));
        invalidate_children(parent, id);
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

auto Document::ensure_template_document(NodeId document) -> NodeId {
    if (node(document).template_document == no_node) {
        const auto inert = create_document(node(document).format);
        nodes_[usize(document)].template_document = inert;
        nodes_[usize(inert)].template_owner = document;
        // Nested templates share the enclosing template contents owner.
        nodes_[usize(inert)].template_document = inert;
    }
    return node(document).template_document;
}

auto Document::template_contents_cost(NodeId id) const -> usize {
    if (node(id).template_contents != no_node)
        return {};
    return usize(node(node(id).document).template_document == no_node ? 2 : 1);
}

auto Document::ensure_template_contents(NodeId id, bool transfer_children) -> NodeId {
    if (!contains(id) || !node(id).is_html() || node(id).name.as_str() != "template"_str ||
        node(id).shadow_root != no_node)
        return no_node;
    if (node(id).template_contents == no_node) {
        const auto fragment = create_fragment(ensure_template_document(node(id).document));
        if (transfer_children && !move_children(id, fragment))
            return no_node;
        nodes_[usize(fragment)].template_owner = id;
        nodes_[usize(id)].template_contents = fragment;
    }
    return node(id).template_contents;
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
    while (auto child = cursor.next()) {
        auto owner = document;
        if (*child != id) {
            const auto parent = node(*child).storage_parent();
            owner = node(parent).document;
            if (node(*child).template_owner != no_node)
                owner = ensure_template_document(owner);
        }
        nodes_[usize(*child)].document = owner;
    }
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
    set_parent(child, parent, moving);
    invalidate_children(parent, child);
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

auto Document::validate_insertion(NodeId parent, NodeId child, NodeId reference, Insertion mode, const Document &source) const
    -> Result<empty, InsertionError> {
    if (!contains(parent))
        return Err(InsertionError::Hierarchy);
    const auto target = node(parent).kind;
    if (target != NodeKind::Document && target != NodeKind::Element && target != NodeKind::DocumentFragment)
        return Err(InsertionError::Hierarchy);
    if (mode == Insertion::ReplaceAll && child == no_node)
        return Ok(empty {});
    if (!source.contains(child) || (this == &source && host_including_contains(child, parent)))
        return Err(InsertionError::Hierarchy);
    if (mode == Insertion::Move && (this != &source || tree_root(child, true) != tree_root(parent, true)))
        return Err(InsertionError::Hierarchy);
    const bool replacing = mode == Insertion::Replace;
    if ((replacing || reference != no_node) && (!contains(reference) || node(reference).parent != parent))
        return Err(InsertionError::NotFound);
    const auto kind = source.node(child).kind;
    if (kind == NodeKind::Document || (kind == NodeKind::DocumentType && target != NodeKind::Document))
        return Err(InsertionError::Hierarchy);
    if (mode == Insertion::Move && kind != NodeKind::Element && !source.node(child).is_character_data())
        return Err(InsertionError::Hierarchy);
    const bool fragment = kind == NodeKind::DocumentFragment;
    bool element = kind == NodeKind::Element;
    if (target == NodeKind::Document) {
        if (source.node(child).is_text())
            return Err(InsertionError::Hierarchy);
        if (fragment) {
            for (auto id : source.node(child).children) {
                if (source.node(id).is_text() || (element && source.node(id).kind == NodeKind::Element))
                    return Err(InsertionError::Hierarchy);
                element |= source.node(id).kind == NodeKind::Element;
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
    if (auto valid = validate_insertion(parent, child, reference, mode, *this); !valid)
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
            set_parent(item, no_node);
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

void Document::disconnect(NodeId parent, NodeId child) {
    options_removed(parent, child);
    clear_interaction_state(child);
#if LITO_FEAT_INCREMENTAL_STYLE
    nodes_[usize(child)].removed_at = ++removal_revision_;
#endif
}

#if LITO_FEAT_INCREMENTAL_STYLE
auto Document::removed_since(NodeId id, rstd::uint64_t revision) const -> bool {
    if (revision == removal_revision_)
        return false;
    for (; id != no_node; id = node(id).parent_or_host())
        if (node(id).removed_at > revision)
            return true;
    return false;
}
#endif

auto Document::detach_child(NodeId parent, NodeId child, bool moving) -> bool {
    if (usize(parent) >= nodes_.len() || usize(child) >= nodes_.len() || node(child).parent != parent)
        return false;
    auto &children = nodes_[usize(parent)].children;
    for (usize i {}; i < children.len(); ++i) {
        if (children[i] != child)
            continue;
        before_removal(parent, child);
        if (!moving)
            disconnect(parent, child);
        children.remove(i);
        set_parent(child, no_node, moving);
        invalidate_children(parent, child);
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
    if (node(to).kind != NodeKind::Document)
        for (auto child : node(from).children)
            if (node(child).kind == NodeKind::DocumentType)
                return false;
    const auto count = node(from).children.len();
    nodes_[usize(to)].children.reserve(count);
    before_removal(from);
    for (usize i {}; i < count; ++i) {
        const auto child = node(from).children[i];
        disconnect(from, child);
        adopt(child, node(to).document);
        set_parent(child, to);
        nodes_[usize(to)].children.push(NodeId(child));
    }
    nodes_[usize(from)].children.clear();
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
        disconnect(parent, child);
        set_parent(child, no_node);
    }
    if (!children.is_empty()) {
        children.clear();
        invalidate_children(parent);
    }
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
    if (auto valid = validate_insertion(parent, child, reference, Insertion::Move, *this); !valid)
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
                edit_control(*item).detached_selected = Some(bool(selected));
                moving_options = true;
                selection_changed_ = true;
            }
            if (has_selected_content_ && element.is_html() && element.name.as_str() == "selectedcontent"_str)
                targets.push({ *item, selected_content_select(*item) });
        }
    }
    // An implicit first option stays selected when an unselected option moves before it.
    if (moving_options && new_choice != no_node)
        edit_control(new_owner).selected = Some(NodeId(new_choice));
    reparent(parent, child, reference, true);
    if (old_choice != no_node && option_select(old_choice) != old_owner && control_state(old_owner).selected)
        edit_control(old_owner).selected = None();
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
void Document::set_resource(NodeId node, ref<str> source, Scalar density) {
    nodes_[usize(node)].image_density = density;
    if (nodes_[usize(node)].resource.as_str() != source)
        nodes_[usize(node)].image_broken = false;
    nodes_[usize(node)].resource = String::make(source);
    nodes_[usize(node)].local_image = None();
}
auto Document::set_image_broken(NodeId node, bool broken) -> bool {
    return rstd::exchange(nodes_[usize(node)].image_broken, broken) != broken;
}
void Document::set_local_image(NodeId node, Size intrinsic) {
    nodes_[usize(node)].image_density = 1;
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
