module veccss:html.parser;
import :model;
import :html;
import rstd;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss::html::detail {
constexpr usize max_input { 16 * 1024 * 1024 }, max_nodes { HtmlDocument::node_limit }, max_depth { 256 };

auto parse_html(ref<str> input, Option<ref<str>> context, ParseOptions options, bool collect_styles = true,
                ref<str> encoding = ""_str, const HtmlDocument *registry = nullptr) -> Result<HtmlDocument, Error>;
} // namespace veccss::html::detail
