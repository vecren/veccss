module veccss:html.style;
import :model;
import :css;
import rstd;

using namespace rstd::prelude;

namespace veccss::html::detail {
auto default_sheet(bool scripting) -> Result<StyleSheet, Error>;
auto css_type(const Node &node) -> bool;
auto stylesheet_link(const Node &node) -> bool;
} // namespace veccss::html::detail
