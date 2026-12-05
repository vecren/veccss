#include <rstd/test/gtest.hpp>
import veccss;

using namespace rstd::prelude;
using namespace rstd::literals;
using namespace veccss;

TEST(VeccssStyle, MatchesCompoundSelectorsAndCascadesOrigins) {
    Document document;
    const auto article = document.append_element(document.root(), "article"_str);
    const auto first = document.append_element(article, "p"_str);
    const auto second = document.append_element(article, "p"_str);
    document.set_attribute(second, "class"_str, "info selected"_str);
    document.set_attribute(second, "data-tags"_str, "draft current"_str);
    document.set_attribute(second, "id"_str, "note"_str);
    document.set_hint(first, "color: green"_str);
    document.set_hint(second, "color: orange"_str);
    document.set_attribute(second, "style"_str, "color: blue; margin-left: 4px !important"_str);
    const auto text = document.append_text(second, "Status"_str);

    Vec<StyleSheet> sheets;
    sheets.push(StyleSheet::parse("p { display: block; color: teal; }"_str, StyleOrigin::UserAgent).unwrap());
    sheets.push(StyleSheet::parse(
                    "article > p + p.selected[data-tags~=current] { background-color: #ddeeff; }"
                    "#note { color: red !important; margin-left: 18px !important; }"
                    "article p { color: purple; }"_str)
                    .unwrap());

    const auto styles = compute_styles(document, sheets.as_slice()).unwrap();
    EXPECT_EQ(styles[usize(first)].display, Display::Block);
    EXPECT_EQ(styles[usize(first)].color, (Color { 128, 0, 128, 255 }));
    EXPECT_EQ(styles[usize(second)].color, (Color { 255, 0, 0, 255 }));
    EXPECT_EQ(styles[usize(second)].background, (Color { 221, 238, 255, 255 }));
    EXPECT_EQ(styles[usize(second)].margin.left, (Length { 4 }));
    EXPECT_EQ(styles[usize(text)].color, styles[usize(second)].color);
    EXPECT_EQ(styles[usize(text)].background, Color {});
}

TEST(VeccssStyle, ResolvesTypographyLengthsAndCurrentColor) {
    Document document;
    const auto outer = document.append_element(document.root(), "chapter"_str);
    const auto inner = document.append_element(outer, "quote"_str);
    const auto text = document.append_text(inner, "Words"_str);
    Vec<StyleSheet> sheets;
    sheets.push(StyleSheet::parse(
                    "chapter { font: italic 20px / 1.5 'Example Font', sans; color: #004488;"
                    " text-decoration: underline; white-space: pre-wrap; }"
                    "quote { font-size: 1.2em; margin: 2px 1em 10% auto;"
                    " padding: 3px 4px; border: 1pt solid currentColor;"
                    " text-decoration: none; direction: rtl; }"_str)
                    .unwrap());
    const auto styles = compute_styles(document, sheets.as_slice()).unwrap();
    const auto &style = styles[usize(inner)];
    EXPECT_TRUE(style.font_family.as_str() == "Example Font"_str);
    EXPECT_EQ(style.font_size, 24.);
    EXPECT_EQ(style.line_height, 36.);
    EXPECT_TRUE(style.italic);
    EXPECT_EQ(style.margin.right, (Length { 24 }));
    EXPECT_EQ(style.margin.bottom, (Length { 10, LengthUnit::Percent }));
    EXPECT_EQ(style.margin.left.unit, LengthUnit::Auto);
    EXPECT_EQ(style.padding.top.value, 3.);
    EXPECT_EQ(style.padding.left.value, 4.);
    EXPECT_EQ(style.border_width.top.value, 96. / 72.);
    EXPECT_EQ(style.border_color, (Color { 0, 68, 136, 255 }));
    EXPECT_TRUE(styles[usize(text)].underline);
    EXPECT_EQ(styles[usize(text)].white_space, WhiteSpace::PreWrap);
    EXPECT_EQ(styles[usize(text)].direction, Direction::Rtl);
}

TEST(VeccssStyle, AppliesTreeNamePolicyAndSkipsInvalidDeclarations) {
    Document document(NameCase::AsciiInsensitive);
    const auto first = document.append_element(document.root(), "Para"_str);
    const auto second = document.append_element(document.root(), "Para"_str);
    document.set_attribute(first, "data-rank"_str, "english-gb"_str);
    document.set_attribute(second, "data-rank"_str, "english-gb"_str);
    Vec<StyleSheet> sheets;
    sheets.push(StyleSheet::parse(
                    "PARA[DATA-RANK|=english]:first-child { color: #113366; width: 80%; padding: 3px; }"
                    "para { color: #abcdef; padding: 4px -1px; padding-left:10px; padding-left: broken; }"
                    "para, :unsupported { color: orange; }"
                    "@media print { para { color: red !important; } }"_str)
                    .unwrap());
    const auto styles = compute_styles(document, sheets.as_slice()).unwrap();
    EXPECT_EQ(styles[usize(first)].color, (Color { 17, 51, 102, 255 }));
    EXPECT_EQ(styles[usize(first)].width, (Length { 80, LengthUnit::Percent }));
    EXPECT_EQ(styles[usize(first)].padding.left, (Length { 3 }));
    EXPECT_EQ(styles[usize(second)].color, (Color { 171, 205, 239, 255 }));
    EXPECT_EQ(styles[usize(second)].padding.top, Length {});
    EXPECT_EQ(styles[usize(second)].padding.left, (Length { 10 }));
}
