export module veccss.html;
export import veccss;
using namespace rstd::prelude;

export namespace veccss::html {
struct HtmlDocument {
    Document tree { NameCase::AsciiInsensitive };
    Vec<StyleSheet> sheets;
    String title;
};

auto parse(ref<str> input) -> Result<HtmlDocument, Error>;
} // namespace veccss::html
