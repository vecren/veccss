#include <rstd/test/gtest.hpp>
import rstd.test;
import veccss;

using namespace rstd::prelude;
using namespace rstd::literals;
using namespace veccss;

namespace {
struct TestText {
    mutable Vec<String> lines;
    mutable Vec<Scalar> widths;

    auto measure(const TextRequest &input) const -> Result<ParagraphLayout, Error> {
        lines.push(String::make(input.text));
        widths.push(Scalar(input.width));
        ParagraphLayout result { .size = { input.width, 20 } };
        for (Index i {}; usize(i) < input.links.len(); ++i)
            result.links.push({ i, { 32, 0, 24, 18 } });
        for (Index i {}; usize(i) < input.images.len(); ++i)
            result.images.push({ i, { 56, 0, input.images[usize(i)].size.width, input.images[usize(i)].size.height } });
        return Ok(rstd::move(result));
    }
};
struct TestPaint {
    mutable Index paragraphs {}, fills {};
    mutable String source;

    void fill(Rect, Color) const { ++fills; }
    void text(const ParagraphLayout &, Point) const { ++paragraphs; }
    void image(ref<str> name, Rect) const { source = String::make(name); }
};
} // namespace

template <>
struct rstd::Impl<TextBackend, TestText> : ImplBase<TestText> {
    auto layout(const TextRequest &request) const -> Result<ParagraphLayout, Error> { return self().measure(request); }
};

template <>
struct rstd::Impl<PaintSink, TestPaint> : ImplBase<TestPaint> {
    void fill(Rect rect, Color color) const { self().fill(rect, color); }
    void text(const ParagraphLayout &paragraph, Point point) const { self().text(paragraph, point); }
    void image(ref<str> source, Rect rect) const { self().image(source, rect); }
};

TEST(DocumentLayout, CollapsesWhitespaceAndReusesBackendGeometry) {
    Document document;
    const auto block = document.append_element(document.root(), "section"_str);
    document.append_text(block, " Hello \t"_str);
    const auto link = document.append_element(block, "ref"_str);
    document.set_link(link, "#destination"_str);
    document.append_text(link, " world  "_str);
    const auto image = document.append_element(block, "picture"_str, ContentRole::Image);
    document.set_resource(image, "asset:image"_str);

    Vec<ComputedStyle> styles;
    styles.resize_with(document.nodes().len(), [] {
        return ComputedStyle {};
    });
    styles[usize(block)].display = Display::Block;
    styles[usize(block)].padding.left = { 4 };
    styles[usize(block)].background = { 30, 60, 90, 255 };
    styles[usize(image)].width = { 16 };
    styles[usize(image)].height = { 12 };

    TestText backend;
    auto rendered = layout(document, styles.as_slice(), 100, dyn<TextBackend>::from_ref(backend).as_ref()).unwrap();
    ASSERT_EQ(backend.lines.len(), usize(1));
    EXPECT_TRUE((backend.lines[usize {}].as_str() == "Hello world \uFFFC"_str));
    EXPECT_EQ(backend.widths[usize {}], 96);
    EXPECT_EQ(rendered.size().height, 20);
    ASSERT_EQ(rendered.links().len(), usize(1));
    EXPECT_TRUE((rendered.link_at({ 40, 5 }).unwrap() == "#destination"_str));
    EXPECT_TRUE(rendered.link_at({ 23, 5 }).is_none());

    TestPaint paint;
    rendered.paint(dyn<PaintSink>::from_ref(paint).as_ref());
    EXPECT_EQ(paint.paragraphs, 1u);
    EXPECT_EQ(paint.fills, 1u);
    EXPECT_TRUE((paint.source.as_str() == "asset:image"_str));
}

TEST(DocumentLayout, AppliesRowAndColumnSpans) {
    Document document;
    const auto table = document.append_element(document.root(), "grid"_str);
    const auto row1 = document.append_element(table, "row"_str);
    const auto left = document.append_element(row1, "entry"_str);
    document.set_table_span(left, 1, 2);
    document.append_text(left, "left"_str);
    const auto right = document.append_element(row1, "entry"_str);
    document.set_table_span(right, 2, 1);
    document.append_text(right, "right"_str);
    const auto row2 = document.append_element(table, "row"_str);
    const auto bottom = document.append_element(row2, "entry"_str);
    document.append_text(bottom, "bottom"_str);

    Vec<ComputedStyle> styles;
    styles.resize_with(document.nodes().len(), [] {
        return ComputedStyle {};
    });
    styles[usize(table)].display = Display::Table;
    styles[usize(row1)].display = styles[usize(row2)].display = Display::TableRow;
    for (auto cell : { left, right, bottom })
        styles[usize(cell)].display = Display::TableCell;

    TestText backend;
    auto rendered = layout(document, styles.as_slice(), 240, dyn<TextBackend>::from_ref(backend).as_ref()).unwrap();
    ASSERT_EQ(backend.widths.len(), usize(3));
    EXPECT_EQ(backend.widths[usize(0)], 80);
    EXPECT_EQ(backend.widths[usize(1)], 160);
    EXPECT_EQ(backend.widths[usize(2)], 80);
    EXPECT_EQ(rendered.size().height, 40);
    TestPaint paint;
    rendered.paint(dyn<PaintSink>::from_ref(paint).as_ref(), Some(Rect { 0, 20, 240, 20 }));
    EXPECT_EQ(paint.paragraphs, 1u);
}
