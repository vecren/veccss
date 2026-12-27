module veccss;
import rstd;
import :ascii;
import :html;
import :html.syntax;
import :html.style;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss::html::detail {
namespace {
constexpr auto default_css = R"css(
html, body, div, p, blockquote, address, center, form, fieldset, pre, noscript,
article, aside, footer, header, main, nav, section, figure, figcaption, search,
noframes, frameset, dl, dt, dd, ol, ul, dir, menu, hr, h1, h2, h3, h4, h5, h6, details, summary { display:block; }
details > summary:first-of-type::before { content:"▸ "; }
details[open] > summary:first-of-type::before { content:"▾ "; }
head, title, style, script, meta, base, link, frame, param, template { display:none; }
input, textarea, select, button { display:inline-block; font:13.333333px Arial; background:white; color:black; border:1px solid #767676; text-align:start; text-indent:0; }
input { border:2px inset #767676; padding:1px 2px; }
progress { display:inline-block; box-sizing:border-box; width:10em; height:1em; vertical-align:-0.2em; }
progress::-webkit-progress-bar { background:gray; }
progress::-webkit-progress-value { background:green; }
input[type=hidden], [hidden] { display:none; }
input[type=checkbox], input[type=radio] { width:13px; height:13px; box-sizing:border-box; border:1px solid #767676; padding:0; }
input[type=checkbox] { margin:3px 3px 3px 4px; }
input[type=radio] { border-radius:50%; margin:3px 3px 0 5px; }
select, input[type=search] { box-sizing:border-box; }
button, input[type=button], input[type=submit], input[type=reset] { box-sizing:border-box; background:#efefef; padding:1px 6px; border:2px outset; text-align:center; }
body { margin:8px; }
dialog, [popover] { display:block; position:absolute; background:white; color:black; border:2px solid black; padding:1em; }
dialog:not([open]):not(:popover-open), [popover]:not(:popover-open):not(dialog[open]) { display:none; }
p, blockquote, pre, dl, ol, ul, dir, menu { margin:1em 0; }
dd { margin-left:2em; }
blockquote { margin-left:2em; margin-right:2em; }
address, i, em, cite, dfn, var { font-style:italic; }
b, strong, th { font-weight:bold; }
h1, h2, h3, h4, h5, h6 { font-weight:bold; margin:0.67em 0; }
h1 { font-size:2em; }
h2 { font-size:1.5em; }
h3 { font-size:1.17em; }
h5 { font-size:0.83em; }
h6 { font-size:0.67em; }
big { font-size:1.2em; }
small, sub, sup { font-size:0.83em; }
sub { vertical-align:sub; }
sup { vertical-align:super; }
tt, code, kbd, samp, pre { font-family:monospace; }
pre { white-space:pre; }
textarea { font-family:monospace; white-space:pre-wrap; overflow-wrap:break-word; padding:2px; overflow:auto; }
u, a[href] { text-decoration:underline; }
s, strike, del { text-decoration:line-through; }
a[href] { color:#0000ee; }
center { text-align:center; }
ul, dir, menu, ol { padding-left:2em; }
ul, dir, menu { list-style-type:disc; }
ol { list-style-type:decimal; }
ol ol, ul ul, ul ol, ol ul { margin-top:0; margin-bottom:0; }
li { display:list-item; }
iframe { border:2px inset; }
table { display:table; box-sizing:border-box; border-spacing:2px; border-collapse:separate; text-indent:initial; }
caption { display:table-caption; text-align:center; }
colgroup { display:table-column-group; }
col { display:table-column; }
thead { display:table-header-group; }
tbody { display:table-row-group; }
tfoot { display:table-footer-group; }
tr { display:table-row; }
td, th { display:table-cell; padding:1px; }
thead, tbody, tfoot, table > tr { vertical-align:middle; }
tr, td, th { vertical-align:inherit; }
thead, tbody, tfoot, tr { border-color:inherit; }
td[nowrap], th[nowrap] { white-space:nowrap; }
th { text-align:center; }
hr { margin:0.5em auto; border-top:1px solid #888; }
)css"_str;

auto screen_style(const Node &node) -> bool {
    const auto media = node.attribute("media"_str).unwrap_or(""_str).trim_ascii();
    bool screen = media->is_empty();
    for (usize begin {}; begin < size(media) && !screen;) {
        auto end = begin;
        while (end < size(media) && byte(media, end) != ',')
            ++end;
        const auto item = cut(media, begin, end).trim_ascii();
        screen = ascii::equal(item, "screen"_str) || ascii::equal(item, "all"_str);
        begin = end + usize(1);
    }
    return screen;
}

} // namespace

auto default_sheet(bool scripting) -> Result<StyleSheet, Error> {
    if (!scripting)
        return StyleSheet::parse(default_css, StyleOrigin::UserAgent);
    auto css = String::make(default_css);
    css.push_str("noscript { display: none !important; }"_str);
    return StyleSheet::parse(css.as_str(), StyleOrigin::UserAgent);
}

auto css_type(const Node &node) -> bool {
    const auto type = node.attribute("type"_str).unwrap_or(""_str);
    return type->is_empty() || ascii::equal(type, "text/css"_str);
}

auto stylesheet_link(const Node &node) -> bool {
    if (node.attribute("disabled"_str) || node.attribute("href"_str).unwrap_or(""_str)->is_empty())
        return false;
    const auto rel = node.attribute("rel"_str).unwrap_or(""_str);
    bool style {};
    for (usize i {}; i < size(rel);) {
        if (ascii::space(byte(rel, i))) {
            ++i;
            continue;
        }
        const auto start = i;
        while (i < size(rel) && !ascii::space(byte(rel, i)))
            ++i;
        const auto token = cut(rel, start, i);
        if (ascii::equal(token, "alternate"_str))
            return false;
        style |= ascii::equal(token, "stylesheet"_str);
    }
    return style;
}

} // namespace veccss::html::detail

namespace veccss::html {
using namespace detail;

auto HtmlDocument::inline_sheet(NodeId id, NodeHandle scope, StyleSheet *previous) -> Result<StyleSheet, Error> {
    String text;
    for (auto child : tree.node(id).children)
        if (tree.node(child).is_text())
            text.push_str(tree.node(child).text.as_str());
    auto source = style_sources_.get_mut(text);
    if (!source) {
        auto parsed = StyleSheet::parse(text.as_str());
        if (!parsed)
            return Err(parsed.unwrap_err());
        style_sources_.insert(text.clone(), StyleSource { rstd::move(parsed).unwrap() });
        source = style_sources_.get_mut(text);
    }
#if LITO_FEAT_HTML5
    (*source)->used = true;
    // Only the owning element keeps CSSOM edits when source text is shared.
    if (previous && !changed_styles_.contains(id) && previous->shares_contents((*source)->sheet)) {
        previous->set_matching(screen_style(tree.node(id)));
        return Ok(rstd::move(*previous));
    }
#endif
    auto sheet = (*source)->sheet.in_shadow(scope);
    sheet.associate(tree.handle(id), scope, ++next_sheet_);
    sheet.set_matching(screen_style(tree.node(id)));
    return Ok(rstd::move(sheet));
}

#if LITO_FEAT_HTML5
void HtmlDocument::insert_loaded_sheet(usize index, StyleSheet sheet, NodeHandle owner, bool imported) {
    NodeHandle scope {};
    if (owner.id != no_node && tree.handle(owner.id) == owner) {
        const auto root = tree.tree_root(owner.id);
        if (root != tree.root())
            scope = tree.handle(root);
        sheet.set_matching(screen_style(tree.node(owner.id)));
    }
    sheet.associate(imported ? NodeHandle {} : owner, scope, ++next_sheet_);
    if (imported)
        sheet.set_import_owner(owner);
    sheets.insert(index, rstd::move(sheet));
}

void HtmlDocument::replace_linked_sheet(NodeHandle owner, StyleSheet sheet) {
    sheets.retain([&](const StyleSheet &old) {
        return old.owner() != owner && old.import_owner() != owner;
    });
    insert_loaded_sheet(sheets.len(), rstd::move(sheet), owner, false);
}

auto HtmlDocument::invalidate_style_block(NodeId id) -> bool {
    if (!tree.contains(id) || !tree.node(id).is_html() || tree.node(id).name.as_str() != "style"_str)
        return false;
    changed_styles_.insert(NodeId(id));
    return true;
}

void HtmlDocument::refresh_style_sheets() {
    linked_styles.clear();
    rstd::collections::HashMap<NodeId, StyleSheet> previous;
    rstd::collections::HashMap<NodeId, Vec<StyleSheet>> imports;
    auto old = rstd::exchange(sheets, Vec<StyleSheet> {});
    sheets.reserve(old.len());
    for (auto &sheet : old) {
        const auto owner = sheet.owner();
        const auto importer = sheet.import_owner();
        if (importer.id != no_node) {
            if (!imports.contains_key(importer.id))
                imports.insert(NodeId(importer.id), Vec<StyleSheet> {});
            imports.get_mut(importer.id).unwrap()->push(rstd::move(sheet));
        } else if (owner.id != no_node) {
            previous.insert(NodeId(owner.id), rstd::move(sheet));
        } else {
            sheets.push(rstd::move(sheet));
        }
    }
    auto append = [&](StyleSheet sheet, bool keep_imports) {
        const auto owner = sheet.owner();
        if (keep_imports) {
            if (auto loaded = imports.get_mut(owner.id)) {
                for (auto &dependency : **loaded) {
                    if (dependency.import_owner() != owner)
                        continue;
                    dependency.set_matching(sheet.applies());
                    sheets.push(rstd::move(dependency));
                }
            }
        }
        sheets.push(rstd::move(sheet));
    };
    auto collect = [&](NodeId root, NodeHandle scope) {
        auto nodes = tree.subtree(root);
        while (auto id = nodes.next()) {
            const auto &node = tree.node(*id);
            if (!node.is_html())
                continue;
            const auto name = node.name.as_str();
            if ((name != "style"_str && name != "link"_str) || !css_type(node))
                continue;
            auto existing = previous.remove(*id);
            const bool same_owner = existing && existing->owner() == tree.handle(*id) && existing->scope() == scope;
            if (name == "link"_str) {
                if (!stylesheet_link(node))
                    continue;
                linked_styles.push({ *id, sheets.len() });
                if (same_owner) {
                    existing->set_matching(screen_style(node));
                    append(rstd::move(existing).unwrap(), true);
                }
                continue;
            }
            const auto association = same_owner ? existing->association() : 0;
            auto current = inline_sheet(*id, scope, same_owner ? &*existing : nullptr);
            if (!current)
                continue;
            const bool keep = current->association() == association;
            append(rstd::move(current).unwrap(), keep);
        }
    };
    collect(tree.root(), {});
    for (auto id : tree.shadow_roots())
        if (tree.tree_root(id, true) == tree.root())
            collect(id, tree.handle(id));
    changed_styles_.clear();
    style_sources_.retain([](const String &, StyleSource &entry) {
        return rstd::exchange(entry.used, false);
    });
}

#endif
} // namespace veccss::html
