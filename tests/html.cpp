#include <rstd/test/gtest.hpp>

import veccss.html;
import rstd.test;

using namespace rstd::prelude;
using namespace rstd::literals;
using namespace veccss;

namespace {
auto child(const Document &document, NodeId parent, ref<str> name, unsigned occurrence = 0) -> NodeId {
    for (auto id : document.node(parent).children)
        if (document.node(id).name.as_str() == name && occurrence-- == 0)
            return id;
    return no_node;
}
} // namespace

TEST(Html, NormalizesDocumentAndDecodesHtml4References) {
    auto parsed = html::parse(
        "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.01//EN\"><HTML lang=EN><!-- 中文 -->"
        "<TITLE> A — &amp; &#946; </TITLE><P ALIGN=中心>Café &copy; &Alpha; &#x1F642; &unknown;\r\n"
        "<A HREF='/a?x=1&amp;y=2' href=ignored>link</A><IMG ALT='white &nbsp; space' src=icon width=32>"_str);
    ASSERT_TRUE(parsed.is_ok());
    auto document = rstd::move(parsed).unwrap();
    EXPECT_TRUE(document.title.as_str() == "A — & β"_str);
    const auto &tree = document.tree;
    const auto html_node = child(tree, tree.root(), "html"_str);
    ASSERT_TRUE(html_node != no_node);
    EXPECT_TRUE(tree.node(html_node).attribute("lang"_str).unwrap() == "EN"_str);
    const auto body = child(tree, html_node, "body"_str);
    ASSERT_TRUE(body != no_node);
    const auto para = child(tree, body, "p"_str);
    ASSERT_TRUE(para != no_node);
    EXPECT_TRUE(tree.node(tree.node(para).children[usize()]).text.as_str() == "Café © Α 🙂 &unknown;\n"_str);
    const auto link = child(tree, para, "a"_str);
    ASSERT_TRUE(link != no_node);
    EXPECT_TRUE(tree.node(link).link.as_str() == "/a?x=1&y=2"_str);
    const auto image = child(tree, para, "img"_str);
    ASSERT_TRUE(image != no_node);
    EXPECT_TRUE(tree.node(image).role == ContentRole::Image);
    EXPECT_TRUE(tree.node(image).resource.as_str() == "icon"_str);
    EXPECT_TRUE(tree.node(image).hint.as_str() == "width:32px;"_str);
}

TEST(Html, ClosesOptionalElementsAndPreservesListAndTableInputs) {
    auto document = html::parse(
                        "<ol start=5><li>First<li value=8>Other<li>Last</ol>"
                        "<table cellpadding=4><tr><td rowspan=2>One<td>Two<tr><td colspan=2>Other</table><p>Done"_str)
                        .unwrap();
    const auto &tree = document.tree;
    const auto body = child(tree, child(tree, tree.root(), "html"_str), "body"_str);
    const auto list = child(tree, body, "ol"_str);
    ASSERT_TRUE(list != no_node);
    EXPECT_EQ(tree.node(list).list_start, 5);
    EXPECT_EQ(tree.node(list).children.len(), usize(3));
    const auto &list_value = tree.node(child(tree, list, "li"_str, 1)).list_value;
    ASSERT_TRUE(list_value.is_some());
    EXPECT_EQ(*list_value, 8);
    const auto table = child(tree, body, "table"_str);
    const auto group = child(tree, table, "tbody"_str);
    ASSERT_TRUE(group != no_node);
    EXPECT_EQ(tree.node(group).children.len(), usize(2));
    const auto row_one = child(tree, group, "tr"_str), row_two = child(tree, group, "tr"_str, 1);
    ASSERT_TRUE(row_one != no_node && row_two != no_node);
    const auto cell_one = child(tree, row_one, "td"_str), cell_two = child(tree, row_two, "td"_str);
    ASSERT_TRUE(cell_one != no_node && cell_two != no_node);
    EXPECT_EQ(tree.node(cell_one).row_span, 2u);
    EXPECT_EQ(tree.node(cell_two).column_span, 2u);
    EXPECT_TRUE(tree.node(cell_one).hint.as_str() == "padding:4px;"_str);
    EXPECT_TRUE(child(tree, body, "p"_str) != no_node);
}

TEST(Html, KeepsRawTextAndAppliesOnlyScreenAuthorStyles) {
    auto document = html::parse(
                        "<style media=print>p { color: purple !important; }</style>"
                        "<style media='print, screen'>P.note { color:#123456; }</style>"
                        "<script>if (a < b) c = '中文 &copy; </scripα>'; </ScRiPt>"
                        "<p class=note>Text<textarea>esc &lt;b&gt; <i> 中文</textarea>"_str)
                        .unwrap();
    const auto &tree = document.tree;
    const auto html_node = child(tree, tree.root(), "html"_str);
    const auto head = child(tree, html_node, "head"_str);
    const auto script = child(tree, head, "script"_str);
    ASSERT_TRUE(script != no_node);
    EXPECT_TRUE(tree.node(tree.node(script).children[usize()]).text.as_str() == "if (a < b) c = '中文 &copy; </scripα>'; "_str);
    EXPECT_EQ(document.sheets.len(), usize(2));
    const auto para = child(tree, child(tree, html_node, "body"_str), "p"_str);
    ASSERT_TRUE(para != no_node);
    const auto textarea = child(tree, para, "textarea"_str);
    ASSERT_TRUE(textarea != no_node);
    EXPECT_TRUE(tree.node(tree.node(textarea).children[usize()]).text.as_str() == "esc <b> <i> 中文"_str);
    auto styles = compute_styles(tree, document.sheets.as_slice()).unwrap();
    EXPECT_TRUE(styles[usize(para)].color == (Color { 0x12, 0x34, 0x56, 0xff }));
}

TEST(Html, RetainsHeadObjectsAndFramesetFallback) {
    auto document = html::parse(
                        "<head><object data='data'><param name=foo value=bar>fallback</object></head>"
                        "<frameset rows='*'><frame src=ignored><noframes><body><p>Plain text</body></noframes></frameset>"_str)
                        .unwrap();
    const auto &tree = document.tree;
    const auto html_node = child(tree, tree.root(), "html"_str);
    ASSERT_TRUE(html_node != no_node);
    const auto head = child(tree, html_node, "head"_str);
    ASSERT_TRUE(head != no_node);
    const auto object = child(tree, head, "object"_str);
    ASSERT_TRUE(object != no_node);
    EXPECT_TRUE(child(tree, object, "param"_str) != no_node);
    const auto frames = child(tree, html_node, "frameset"_str);
    ASSERT_TRUE(frames != no_node);
    EXPECT_TRUE(child(tree, frames, "frame"_str) != no_node);
    const auto fallback = child(tree, frames, "noframes"_str);
    ASSERT_TRUE(fallback != no_node);
    const auto body = child(tree, fallback, "body"_str);
    ASSERT_TRUE(body != no_node);
    EXPECT_TRUE(child(tree, body, "p"_str) != no_node);
}
