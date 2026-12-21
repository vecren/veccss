module veccss;
import rstd;
import :html;
import :html.syntax;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss::html {
using namespace detail;
namespace {
void escape_markup(String &out, ref<str> text, bool attribute) {
    usize start {};
    for (usize i {}; i < size(text); ++i) {
        const auto c = byte(text, i);
        if (c != '&' && !(attribute ? c == '"' : c == '<' || c == '>'))
            continue;
        out.push_str(cut(text, start, i));
        out.push_str(c == '&' ? "&amp;"_str : c == '"' ? "&quot;"_str
                                          : c == '<'   ? "&lt;"_str
                                                       : "&gt;"_str);
        start = i + usize(1);
    }
    out.push_str(cut(text, start, size(text)));
}

auto serialized_element_name(const Node &node) -> ref<str> {
    return node.is_html() || node.ns == Namespace::Svg || node.ns == Namespace::MathML
               ? node.name.as_str()
               : node.qualified_name();
}

auto serialize(const Document &tree, NodeId id, bool scripting, bool outer,
               bool serializable_roots = false, slice<NodeId> shadow_roots = {}, slice<ComputedStyle> svg_styles = {},
               slice<NodeId> definitions = {}, bool definition = false) -> String {
    String out;
    struct Frame {
        NodeId id;
        usize index {};
    };
    Vec<Frame> path;
    auto descend = [&](NodeId element) {
        path.push({ element });
        const auto shadow = tree.node(element).shadow_root;
        if (shadow == no_node)
            return;
        const auto &root = tree.node(shadow);
        const auto &options = root.shadow_options;
        if (!(serializable_roots && options.serializable) && position(shadow_roots, shadow) == shadow_roots.len())
            return;
        out.push_str(root.mode == ShadowMode::Open ? "<template shadowrootmode=\"open\""_str
                                                   : "<template shadowrootmode=\"closed\""_str);
        if (options.delegates_focus)
            out.push_str(" shadowrootdelegatesfocus=\"\""_str);
        if (options.serializable)
            out.push_str(" shadowrootserializable=\"\""_str);
        if (options.manual_slot_assignment)
            out.push_str(" shadowrootslotassignment=\"manual\""_str);
        if (options.clonable)
            out.push_str(" shadowrootclonable=\"\""_str);
        out.push_ascii('>');
        path.push({ shadow });
    };
    auto visit = [&](NodeId child) {
        const auto &item = tree.node(child);
        if (item.kind == NodeKind::DocumentType) {
            out.push_str("<!DOCTYPE "_str);
            out.push_str(item.name.as_str());
            out.push_ascii('>');
        } else if (item.kind == NodeKind::Comment) {
            out.push_str("<!--"_str);
            out.push_str(item.text.as_str());
            out.push_str("-->"_str);
        } else if (item.kind == NodeKind::ProcessingInstruction) {
            out.push_str("<?"_str);
            out.push_str(item.name.as_str());
            out.push_ascii(' ');
            out.push_str(item.text.as_str());
            out.push_str("?>"_str);
        } else if (item.is_text()) {
            const auto parent = item.parent;
            const auto mode = parent != no_node && tree.node(parent).is_html()
                                  ? text_mode(tree.node(parent).name.as_str(), scripting)
                                  : TextMode::Data;
            if (mode == TextMode::RawText || mode == TextMode::PlainText)
                out.push_str(item.text.as_str());
            else
                escape_markup(out, item.text.as_str(), false);
        } else if (item.kind == NodeKind::Element) {
            out.push_ascii('<');
            out.push_str(serialized_element_name(item));
            String presentation;
            const bool svg = item.ns == Namespace::Svg && usize(child) < svg_styles.len();
            if (svg)
                presentation = svg_styles[usize(child)].svg_presentation(child == id && !definition);
            const bool path = svg && item.name.as_str() == "path"_str;
            if (path && !svg_styles[usize(child)].svg_path.is_empty()) {
                out.push_str(" d=\""_str);
                escape_markup(out, svg_styles[usize(child)].svg_path.as_str(), true);
                out.push_ascii('"');
            }
            for (const auto &attr : item.attributes) {
                if (path && attr.name.as_str() == "d"_str)
                    continue;
                out.push_ascii(' ');
                out.push_str(attr.name.as_str());
                out.push_str("=\""_str);
                escape_markup(out, attr.value.as_str(), true);
                if (!presentation.is_empty() && attr.name.as_str() == "style"_str) {
                    out.push_ascii(';');
                    escape_markup(out, presentation.as_str(), true);
                    presentation.clear();
                }
                out.push_ascii('"');
            }
            if (!presentation.is_empty()) {
                out.push_str(" style=\""_str);
                escape_markup(out, presentation.as_str(), true);
                out.push_ascii('"');
            }
            out.push_ascii('>');
            if (!item.is_html() || !is_void(item.name.as_str()))
                descend(child);
        }
    };
    if (outer)
        visit(id);
    else
        descend(id);
    while (!path.is_empty()) {
        auto &frame = path[path.len() - usize(1)];
        const auto &node = tree.node(frame.id);
        const auto &children = node.template_contents == no_node ? node.children : tree.node(node.template_contents).children;
        if (frame.index < children.len()) {
            visit(children[frame.index++]);
            continue;
        }
        if (frame.id == id && !definitions.is_empty()) {
            out.push_str("<defs>"_str);
            for (auto target : definitions)
                out.push_str(serialize(tree, target, scripting, true, false, {}, svg_styles, {}, true).as_str());
            out.push_str("</defs>"_str);
        }
        if (outer || frame.id != id) {
            out.push_str("</"_str);
            out.push_str(node.host != no_node ? "template"_str : serialized_element_name(node));
            out.push_ascii('>');
        }
        path.pop_back();
    }
    return out;
}
} // namespace

auto HtmlDocument::inner_html(NodeId id, bool serializable_roots, slice<NodeId> shadow_roots) const -> String {
    return serialize(tree, id, scripting, false, serializable_roots, shadow_roots);
}
auto HtmlDocument::outer_html(NodeId id) const -> String { return serialize(tree, id, scripting, true); }
namespace {
auto svg_use_fragment(const Document &tree, NodeId id) -> Option<ref<str>> {
    const auto &node = tree.node(id);
    if (node.ns != Namespace::Svg || node.name.as_str() != "use"_str)
        return None();
    auto href = tree.unqualified_attribute(id, "href"_str);
    if (!href)
        href = tree.attribute(id, "xlink:href"_str);
    return href ? (*href)->strip_prefix("#"_str) : None<ref<str>>();
}
} // namespace

auto HtmlDocument::svg_revision(NodeId id, const StyleCache &styles) const -> rstd::uint64_t {
    // The first matching ID can change even when the referencing subtree did not.
    auto cursor = tree.subtree(id);
    while (auto node = cursor.next())
        if (svg_use_fragment(tree, *node))
            return styles.subtree_revision(tree.tree_root(id));
    return styles.subtree_revision(id);
}

auto HtmlDocument::svg_markup(NodeId id, slice<ComputedStyle> styles) const -> String {
    Vec<NodeId> definitions;
    for (usize i {}; i <= definitions.len(); ++i) {
        auto cursor = tree.subtree(i == usize() ? id : definitions[i - usize(1)]);
        while (auto node = cursor.next()) {
            auto fragment = svg_use_fragment(tree, *node);
            if (!fragment)
                continue;
            const auto target = tree.element_by_id(tree.tree_root(id), *fragment);
            if (target == no_node || tree.node(target).ns != Namespace::Svg ||
                tree.host_including_contains(id, target) || tree.host_including_contains(target, id))
                continue;
            bool covered = false;
            for (auto existing : definitions)
                if (tree.host_including_contains(existing, target)) {
                    covered = true;
                    break;
                }
            if (!covered)
                definitions.push(NodeId(target));
        }
    }
    return serialize(tree, id, scripting, true, false, {}, styles, definitions.as_slice());
}

} // namespace veccss::html
