module veccss;
import rstd;
import :ascii;
import :html;
import :html.syntax;
import :html.element;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss::html {
using namespace detail;

auto HtmlDocument::table_items(NodeId root, TableCollection collection) const -> Vec<NodeId> {
    Vec<NodeId> result;
    auto has_tag = [&](NodeId id, ref<str> name) {
        const auto &node = tree.node(id);
        return node.is_html() && node.name.as_str() == name;
    };
    auto rows = [&](NodeId section) {
        for (auto child : tree.node(section).children)
            if (has_tag(child, "tr"_str))
                result.push(NodeId(child));
    };
    const auto &children = tree.node(root).children;
    if (collection == TableCollection::Bodies) {
        for (auto child : children)
            if (has_tag(child, "tbody"_str))
                result.push(NodeId(child));
    } else if (collection == TableCollection::Cells) {
        for (auto child : children)
            if (has_tag(child, "td"_str) || has_tag(child, "th"_str))
                result.push(NodeId(child));
    } else if (has_tag(root, "table"_str)) {
        for (auto child : children)
            if (has_tag(child, "thead"_str))
                rows(child);
        for (auto child : children) {
            if (has_tag(child, "tr"_str))
                result.push(NodeId(child));
            else if (has_tag(child, "tbody"_str))
                rows(child);
        }
        for (auto child : children)
            if (has_tag(child, "tfoot"_str))
                rows(child);
    } else {
        rows(root);
    }
    return result;
}

auto HtmlDocument::tab_index(NodeId id) const -> Option<int> {
    if (!tree.contains(id) || tree.node(id).kind != NodeKind::Element)
        return None();
    if (auto value = tree.unqualified_attribute(id, "tabindex"_str))
        if (auto index = leading_integer(*value))
            return index;
    const auto &element = tree.node(id);
    const auto tag = element.name.as_str();
    if ((element.is_html() || element.ns == Namespace::Svg) && (tag == "a"_str || tag == "area"_str) &&
        tree.unqualified_attribute(id, "href"_str))
        return Some(0);
    if (!element.is_html())
        return None();
    if (tree.control_kind(id) != ControlKind::None || tag == "iframe"_str)
        return Some(0);
    if (auto value = tree.unqualified_attribute(id, "contenteditable"_str);
        value && (value->is_empty() || ascii::equal(*value, "true"_str) || ascii::equal(*value, "plaintext-only"_str)))
        return Some(0);
    return None();
}

auto HtmlDocument::viewport_style(slice<ComputedStyle> styles) const -> ViewportStyle {
    ViewportStyle result;
    if (styles.len() != tree.nodes().len())
        return result;
    const auto has_background = [](const ComputedStyle &style) {
        return style.background.alpha || style.has_background_image();
    };
    for (auto id : tree.node(tree.root()).children) {
        const auto &root = tree.node(id);
        if (root.kind != NodeKind::Element)
            continue;
        const auto &style = styles[usize(id)];
        if (style.display == Display::None)
            break;
        result.overflow = id;
        if (has_background(style))
            result.background = id;
        if (!root.is_html() || root.name.as_str() != "html"_str || style.contained)
            break;
        for (auto child : root.children) {
            const auto &node = tree.node(child);
            if (!node.is_html() || node.name.as_str() != "body"_str)
                continue;
            const auto &body = styles[usize(child)];
            if (body.display != Display::None && !body.contained) {
                if (result.background == no_node && has_background(body))
                    result.background = child;
                if (style.overflow_x == Overflow::Visible && style.overflow_y == Overflow::Visible)
                    result.overflow = child;
            }
            break;
        }
        break;
    }
    return result;
}

auto HtmlDocument::create_element(ref<str> name, NodeId document, Namespace ns, bool preserve_case) -> NodeId {
    if (ns != Namespace::Html || preserve_case || !tree.is_html_document(document))
        return create_element_ns({ ns, name }, document);
    const auto lower = ascii::lowercase(name);
    return create_element_ns({ ns, lower.as_str() }, document);
}

auto HtmlDocument::create_element_ns(QualifiedName name, NodeId document) -> NodeId {
    const auto role = name.ns == Namespace::Html ? role_for(name.local) : ContentRole::Normal;
    const auto id = tree.create_element_ns(name, role, document);
    if (name.ns == Namespace::Html && name.local == "canvas"_str)
        update_element(tree, id);
    if (name.ns == Namespace::Html && name.local == "script"_str)
        tree.set_pending_script(id, true);
    return id;
}

auto HtmlDocument::create_html_document(Option<ref<str>> name, usize limit, Option<ref<Reclaim>> reclaim) -> Result<NodeId, Error> {
    const auto count = name ? usize(7) : usize(5);
    if (!can_insert(count, limit, reclaim))
        return Err(Error::Limit);
    const auto document = tree.create_document();
    tree.append_child(document, tree.create_document_type(document, "html"_str));
    const auto html = tree.append_element(document, "html"_str);
    const auto head = tree.append_element(html, "head"_str);
    if (name)
        tree.append_text(tree.append_element(head, "title"_str), *name);
    tree.append_element(html, "body"_str);
    return Ok(NodeId(document));
}

auto HtmlDocument::attach_shadow(NodeId host, ShadowMode mode, ShadowOptions options) -> Option<NodeId> {
    if (!tree.contains(host) || !allows_shadow(tree.node(host).name.as_str()))
        return None();
    return tree.attach_shadow(host, mode, options);
}

void HtmlDocument::set_attribute(NodeId id, ref<str> name, ref<str> value, Namespace ns) {
    if (ns != Namespace::None || !tree.node(id).is_html() || !tree.is_html_document(id))
        tree.set_attribute(id, name, value, ns);
    else
        tree.set_attribute(id, ascii::lowercase(name).as_str(), value);
    update_element(tree, id, ns == Namespace::None && tree.names_equal(id, name, "src"_str));
}

void HtmlDocument::set_attribute_ns(NodeId id, ref<str> uri, ref<str> name, ref<str> value) {
    tree.set_attribute_ns(id, uri, name, value);
    if (uri->is_empty())
        update_element(tree, id, name == "src"_str);
}

auto HtmlDocument::remove_attribute_ns(NodeId id, ref<str> uri, ref<str> local_name) -> bool {
    if (!tree.remove_attribute_ns(id, uri, local_name))
        return false;
    if (uri->is_empty())
        update_element(tree, id, local_name == "src"_str);
    return true;
}

auto HtmlDocument::remove_attribute(NodeId id, ref<str> name) -> bool {
    if (!tree.remove_attribute(id, name))
        return false;
    update_element(tree, id, tree.names_equal(id, name, "src"_str));
    return true;
}

} // namespace veccss::html
