module veccss;
import rstd;
import :model;
import :ascii;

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
        if (c == u8(0) || ascii::space(c) || c == u8('/') || c == u8('>') || (attribute && c == u8('=')))
            return false;
    return true;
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

auto Document::names_equal(ref<str> a, ref<str> b) const -> bool {
    return names_ == NameCase::Sensitive ? a == b : ascii::equal(a, b);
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
    if (!item.is_html() || !is_html_document(id))
        return String::make(name);
    String result;
    auto chars = name->chars();
    while (auto ch = chars.next()) {
        const auto c = ch->to_primitive();
        result.push(char32_t(c >= 'a' && c <= 'z' ? c - ('a' - 'A') : c));
    }
    return result;
}

auto AttributeTokens::next() -> Option<ref<str>> {
    const auto bytes = input_->as_bytes();
    while (position_ < bytes.len() && ascii::space(bytes[position_]))
        ++position_;
    const auto start = position_;
    while (position_ < bytes.len() && !ascii::space(bytes[position_]))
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
    const auto lower = html ? ascii::lowercase(name) : String {};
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

auto Document::language(NodeId id) const -> ref<str> {
    for (; contains(id); id = node(id).parent_or_host()) {
        const auto &element = node(id);
        if (element.attributes.is_empty())
            continue;
        auto tag = attribute_ns(id, namespace_uri(Namespace::Xml), "lang"_str);
        if (!tag && (element.is_html() || element.ns == Namespace::Svg))
            tag = unqualified_attribute(id, "lang"_str);
        if (tag)
            return (*tag)->is_empty() ? "und"_str : *tag;
    }
    return "und"_str;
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

auto Document::element_by_id(NodeId root, ref<str> name, bool include_root) const -> NodeId {
    if (name->is_empty())
        return no_node;
    auto cursor = subtree(root);
    while (auto candidate = cursor.next())
        if ((include_root || *candidate != root) && unqualified_attribute(*candidate, "id"_str).unwrap_or(""_str) == name)
            return *candidate;
    return no_node;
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
} // namespace veccss
