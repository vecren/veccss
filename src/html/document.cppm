export module veccss:html.document;
import :model;
import :css;
using namespace rstd::prelude;
using namespace rstd::literals;

export namespace veccss::html {
struct HtmlDocument {
    Document tree { NameCase::AsciiInsensitive };
    Vec<StyleSheet> sheets;
    String title;

    auto create_element(ref<str> name) -> NodeId;
    void set_attribute(NodeId id, ref<str> name, ref<str> value);
};

auto parse(ref<str> input) -> Result<HtmlDocument, Error>;
// The context controls parsing. The result's root owns the fragment children.
auto parse_fragment(ref<str> input, ref<str> context_tag = "body"_str) -> Result<HtmlDocument, Error>;
} // namespace veccss::html
