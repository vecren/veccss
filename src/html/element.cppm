module veccss:html.element;
import :model;
import rstd;

using namespace rstd::prelude;

namespace veccss::html::detail {
auto role_for(ref<str> name) -> ContentRole;
auto leading_integer(ref<str> value) -> Option<int>;
void update_element(Document &tree, NodeId id, bool refresh_image = true);
} // namespace veccss::html::detail
