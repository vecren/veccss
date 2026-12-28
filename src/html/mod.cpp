module veccss;
import rstd;
import :ascii;
import :html;
import :html.syntax;
import :html.element;
import :html.parser;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss::html {
using namespace detail;

auto is_custom_element_name(ref<str> name) -> bool {
    const auto first = byte(name, {});
    if (first < 'a' || first > 'z' || !name->contains("-"_str) ||
        among(name, { "annotation-xml"_str, "color-profile"_str, "font-face"_str, "font-face-src"_str, "font-face-uri"_str, "font-face-format"_str, "font-face-name"_str, "missing-glyph"_str }))
        return false;
    for (usize i {}; i < size(name); ++i) {
        const auto c = byte(name, i);
        if (!c || ascii::space(c) || c == '/' || c == '>' || c != ascii::lower(c))
            return false;
    }
    return true;
}

auto HtmlDocument::allows_shadow(ref<str> name) const -> bool {
    if (among(name, { "article"_str, "aside"_str, "blockquote"_str, "body"_str, "div"_str, "footer"_str, "h1"_str, "h2"_str, "h3"_str, "h4"_str, "h5"_str, "h6"_str, "header"_str, "main"_str, "nav"_str, "p"_str, "section"_str, "span"_str }))
        return true;
    if (!is_custom_element_name(name))
        return false;
#if LITO_FEAT_HTML5
    return shadow_disabled_.is_empty() || !shadow_disabled_.contains(String::make(name));
#else
    return true;
#endif
}

auto HtmlDocument::can_insert(usize count, usize limit, Option<ref<Reclaim>> reclaim) const -> bool {
    if (count > limit)
        return false;
    if (tree.node_count() > limit - count && reclaim)
        (**reclaim)();
    return tree.node_count() <= limit - count;
}

namespace {
auto omit_from_selection(const Node &item) -> bool {
    if (item.kind != NodeKind::Element)
        return false;
    const auto name = item.name.as_str();
    if (item.ns == Namespace::Svg)
        return name == "script"_str;
    return item.is_html() && among(name, { "script"_str, "iframe"_str, "frame"_str, "embed"_str, "object"_str });
}

enum class CopyKind { Clone,
                      Selection,
                      Adopt,
                      Parsed };
enum class CopyEdge { Child,
                      Template,
                      Shadow };

// Counting and copying must follow the same edges before replacing any existing content.
auto copy_descendants(const Document &source, NodeId root, NodeId result, bool deep, CopyKind kind, auto visit) -> bool {
    struct Frame {
        NodeId src, dst;
        usize index {};
    };
    Vec<Frame> path;
    auto descend = [&](NodeId src, NodeId dst, bool children) {
        if (children) {
            path.push({ src, dst });
            const auto content = source.node(src).template_contents;
            if (content != no_node) {
                const auto fragment = visit(CopyEdge::Template, content, dst);
                if (fragment == no_node)
                    return false;
                path.push({ content, fragment });
            }
        }
        const auto shadow = source.node(src).shadow_root;
        if (shadow != no_node && (kind == CopyKind::Parsed || kind == CopyKind::Adopt || source.node(shadow).shadow_options.clonable)) {
            const auto copy = visit(CopyEdge::Shadow, shadow, dst);
            if (copy == no_node)
                return false;
            // A shallow host clone still includes the entire clonable shadow tree.
            path.push({ shadow, copy });
        }
        return true;
    };
    if (!descend(root, result, deep))
        return false;
    while (!path.is_empty()) {
        auto &frame = path[path.len() - usize(1)];
        if (frame.index == source.node(frame.src).children.len()) {
            path.pop_back();
            continue;
        }
        const auto child = source.node(frame.src).children[frame.index++];
        if (kind == CopyKind::Selection && omit_from_selection(source.node(child)))
            continue;
        const auto next = visit(CopyEdge::Child, child, frame.dst);
        if (next == no_node || !descend(child, next, true))
            return false;
    }
    return true;
}

auto count_descendants(const Document &source, NodeId root, bool deep, CopyKind kind, usize &count, usize limit,
                       bool needs_template_document = false) -> bool {
    return copy_descendants(source, root, root, deep, kind, [&](CopyEdge edge, NodeId child, NodeId) {
        if (edge == CopyEdge::Template && needs_template_document) {
            needs_template_document = false;
            ++count;
        }
        return ++count > limit ? no_node : child;
    });
}

template <class Record = decltype([](NodeId, NodeId) {})>
auto copy_subtree(Document &target, const Document &source, NodeId root, bool deep, CopyKind kind,
                  NodeId document = no_node, Record record = {}) -> NodeId {
    if (document == no_node)
        document = &target == &source ? source.node(root).document : target.root();
    auto copy = [&](NodeId id) {
        const auto &node = source.node(id);
        if (node.kind == NodeKind::Document) {
            document = target.create_document(node.format);
            target.set_compatibility_mode(document, source.compatibility_mode(id));
            return document;
        }
        if (node.kind == NodeKind::DocumentType)
            return target.create_document_type(document, node.name.as_str(), node.public_id(), node.system_id());
        if (node.kind == NodeKind::DocumentFragment)
            return target.create_fragment(document);
        if (node.kind == NodeKind::Text)
            return target.create_text(node.text.as_str(), document);
        if (node.kind == NodeKind::CDataSection)
            return target.create_cdata_section(node.text.as_str(), document);
        if (node.kind == NodeKind::Comment)
            return target.create_comment(node.text.as_str(), document);
        if (node.kind == NodeKind::ProcessingInstruction)
            return target.create_processing_instruction(node.name.as_str(), node.text.as_str(), document);
        const auto result = target.create_element_ns(node.element_name(), node.role, document);
        // Appending to the same document can move the node storage.
        for (const auto &attr : source.node(id).attributes)
            target.set_attribute_ns(result, attr.namespace_uri(), attr.name.as_str(), attr.value.as_str());
        if (source.node(id).pending_script)
            target.set_pending_script(result, true);
        // Radio checkedness in a temporary parse tree belongs to that tree's form owners.
        if (kind != CopyKind::Parsed)
            target.copy_control_state(result, source, id);
        update_element(target, result);
        return result;
    };
    const auto result = copy(root);
    record(root, result);
    copy_descendants(source, root, result, deep, kind, [&](CopyEdge edge, NodeId src, NodeId parent) {
        NodeId next;
        if (edge == CopyEdge::Template)
            next = target.ensure_template_contents(parent);
        else if (edge == CopyEdge::Shadow) {
            const auto &shadow = source.node(src);
            next = target.attach_shadow(parent, shadow.mode, shadow.shadow_options).unwrap();
        } else {
            next = copy(src);
            target.append_child(parent, next);
        }
        record(src, next);
        return next;
    });
    return result;
}
} // namespace

auto HtmlDocument::refresh_selected_content(NodeId root, usize limit, Option<ref<Reclaim>> reclaim, SelectionUpdate mode,
                                            Option<ref<ContentReplaced>> replaced, NodeId pending_option) -> Result<empty, Error> {
    if (!tree.contains(root))
        return Err(Error::InvalidInput);
    if (!tree.has_selected_content())
        return Ok(empty {});
    Vec<Selection> changes;
    auto cursor = tree.subtree(root);
    auto last_owner = no_node;
    auto option = no_node;
    usize needed {};
    while (auto id = cursor.next()) {
        const auto &item = tree.node(*id);
        if (!item.is_html() || item.name.as_str() != "selectedcontent"_str)
            continue;
        const auto owner = tree.selected_content_select(*id);
        if (owner == no_node) {
            selected_contents_.remove(*id);
            continue;
        }
        if (tree.attribute(owner, "multiple"_str) &&
            (mode != SelectionUpdate::FinishMultiple || root != owner || tree.selected_option(owner) != no_node))
            continue;
        if (owner != last_owner) {
            last_owner = owner;
            option = tree.selected_option(owner);
        }
        if (option != no_node && option == pending_option)
            continue;
        Selection next { tree.handle(*id), tree.handle(owner), tree.handle(option) };
        if (auto previous = selected_contents_.get(*id); mode != SelectionUpdate::Force && previous && **previous == next)
            continue;
        if (option != no_node && !count_descendants(tree, option, true, CopyKind::Selection, needed, limit))
            return Err(Error::Limit);
        changes.push(rstd::move(next));
    }
    if (changes.is_empty())
        return Ok(empty {});
    if (!can_insert(needed, limit, reclaim))
        return Err(Error::Limit);
    for (const auto &entry : changes) {
        const auto id = entry.target.id;
        const auto source = entry.option.id;
        if (tree.handle(id) != entry.target || tree.handle(source) != entry.option || tree.handle(entry.owner.id) != entry.owner)
            return Err(Error::InvalidInput);
#if LITO_FEAT_HTML5
        auto removed = tree.node(id).children.clone();
#endif
        tree.set_text_content(id, ""_str);
        if (source != no_node) {
            const auto children = tree.node(source).children.clone();
            for (auto child : children)
                if (!omit_from_selection(tree.node(child)))
                    tree.append_child(id, copy_subtree(tree, tree, child, true, CopyKind::Selection));
        }
        selected_contents_.insert(NodeId(id), Selection(entry));
#if LITO_FEAT_HTML5
        if (replaced && (!removed.is_empty() || !tree.node(id).children.is_empty()))
            (**replaced)(id, removed.as_slice());
#endif
    }
    return Ok(empty {});
}

auto HtmlDocument::clone_node(NodeId id, bool deep, usize limit, Option<ref<Reclaim>> reclaim, NodeId document)
    -> Result<NodeId, Error> {
    return import_node(tree, id, document, deep, limit, reclaim);
}

auto HtmlDocument::import_node(const Document &source, NodeId child, NodeId document, bool deep, usize limit,
                               Option<ref<Reclaim>> reclaim) -> Result<NodeId, Error> {
    if (!source.contains(child) || source.node(child).host != no_node ||
        (document == no_node ? &tree != &source
                             : !tree.contains(document) || tree.node(document).kind != NodeKind::Document ||
                                   source.node(child).kind == NodeKind::Document))
        return Err(Error::InvalidInput);
    usize count { 1 };
    const auto owner = document == no_node ? source.node(child).document : document;
    const bool needs_document = source.node(child).kind == NodeKind::Document || tree.node(owner).template_document == no_node;
    if (count > limit || !count_descendants(source, child, deep, CopyKind::Clone, count, limit, needs_document))
        return Err(Error::Limit);
    if (!can_insert(count, limit, reclaim) || !source.contains(child) || !tree.contains(owner))
        return Err(Error::Limit);
    return Ok(copy_subtree(tree, source, child, deep, CopyKind::Clone, document));
}

#if LITO_FEAT_HTML5
auto HtmlDocument::adopt_from(Document &source, NodeId child, NodeId document, AdoptionMode mode, usize limit, Option<ref<Reclaim>> reclaim)
    -> Result<Adoption, Error> {
    if (&source == &tree || !source.contains(child) ||
        source.node(child).kind == NodeKind::Document || !tree.contains(document) || tree.node(document).kind != NodeKind::Document)
        return Err(Error::InvalidInput);
    // Insertion takes a fragment's children, leaving the fragment in its original document.
    const bool contents = mode == AdoptionMode::Insertion && source.node(child).kind == NodeKind::DocumentFragment;
    if (!contents && source.node(child).host != no_node)
        return Err(Error::InvalidInput);
    usize count { 1 };
    if (!count_descendants(source, child, true, CopyKind::Adopt, count, limit, tree.node(document).template_document == no_node) ||
        !can_insert(count, limit, reclaim))
        return Err(Error::Limit);
    Adoption result { no_node, contents ? child : source.node(child).parent, Vec<Adoption::Transfer>::with_capacity(count) };
    if (!contents && result.changed_parent != no_node && !source.remove_child(result.changed_parent, child))
        return Err(Error::InvalidInput);
    // The parser can still hold indices in the source arena until its open elements are popped.
    result.root = copy_subtree(tree, source, child, true, CopyKind::Adopt, document, [&](NodeId from, NodeId to) {
        if (!contents || from != child)
            result.transfers.push({ from, to });
    });
    if (contents)
        source.replace_children(child).unwrap();
    return Ok(rstd::move(result));
}

auto HtmlDocument::parse_document(ref<str> markup, usize limit, Option<ref<Reclaim>> reclaim, bool declarative_shadow_roots)
    -> Result<NodeId, Error> {
    auto parsed = parse_html(markup, None(), { .declarative_shadow_roots = Some(bool(declarative_shadow_roots)) }, false);
    if (!parsed)
        return Err(parsed.unwrap_err());
    const auto count = parsed->tree.node_count();
    if (!can_insert(count, limit, reclaim))
        return Err(Error::Limit);
    return Ok(copy_subtree(tree, parsed->tree, parsed->tree.root(), true, CopyKind::Parsed));
}

auto HtmlDocument::set_inner_html(NodeId id, ref<str> markup, usize limit, Option<ref<Reclaim>> reclaim,
                                  NodeId context_id, bool declarative_shadow_roots)
    -> Result<empty, Error> {
    if (!tree.contains(id) || (tree.node(id).kind != NodeKind::DocumentFragment && tree.node(id).kind != NodeKind::Element))
        return Err(Error::InvalidInput);
    if (context_id == no_node)
        context_id = tree.node(id).kind == NodeKind::DocumentFragment ? tree.node(id).storage_parent() : id;
    if (!tree.contains(context_id) || tree.node(context_id).kind != NodeKind::Element)
        return Err(Error::InvalidInput);
    const auto &context = tree.node(context_id);
    const ParseOptions options { .scripting = scripting, .context_namespace = context.ns, .context_mode = tree.compatibility_mode(context_id), .declarative_shadow_roots = Some(bool(declarative_shadow_roots)) };
    auto parsed = parse_html(markup, Some(context.name.as_str()), options, false, context.attribute("encoding"_str).unwrap_or(""_str), this);
    if (!parsed)
        return Err(parsed.unwrap_err());
    const auto &fragment = parsed->tree;
    const bool is_template = tree.node(id).is_html() && tree.node(id).name.as_str() == "template"_str;
    auto added = fragment.node_count() - usize(1) + (is_template ? tree.template_contents_cost(id) : usize {});
    if (fragment.node(fragment.root()).template_document != no_node &&
        (is_template || tree.node(tree.node(id).document).template_document != no_node))
        --added;
    if (!can_insert(added, limit, reclaim) || !tree.contains(id))
        return Err(Error::Limit);
    if (is_template)
        id = tree.ensure_template_contents(id);
    tree.set_text_content(id, ""_str);
    for (auto child : fragment.node(fragment.root()).children)
        tree.append_child(id, copy_subtree(tree, fragment, child, true, CopyKind::Parsed));
    return Ok(empty {});
}
#endif

auto parse(ref<str> input, ParseOptions options) -> Result<HtmlDocument, Error> {
    return parse_html(input, None(), options);
}

auto parse_fragment(ref<str> input, ref<str> context_tag, ParseOptions options) -> Result<HtmlDocument, Error> {
    return parse_html(input, Some(context_tag), options);
}
} // namespace veccss::html
