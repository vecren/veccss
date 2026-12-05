export module veccss:html.document;
import :model;
import :style;
using namespace rstd::prelude;
using namespace rstd::literals;

export namespace veccss::html {
struct HtmlDocument {
    Document tree { NameCase::AsciiInsensitive };
    Vec<StyleSheet> sheets;
    String title;
};

auto parse(ref<str> input) -> Result<HtmlDocument, Error>;
// The context controls parsing. The result's root owns the fragment children.
auto parse_fragment(ref<str> input, ref<str> context_tag = "body"_str) -> Result<HtmlDocument, Error>;
} // namespace veccss::html
