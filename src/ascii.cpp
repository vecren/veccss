module veccss;
import rstd;
import :ascii;

using namespace rstd::prelude;

namespace veccss::ascii {
auto lowercase(ref<str> text) -> String {
    auto result = String::make(text);
    result.as_mut_str()->make_ascii_lowercase();
    return result;
}

auto equal(ref<str> a, ref<str> b) -> bool {
    const auto left = a->as_bytes(), right = b->as_bytes();
    if (left.len() != right.len())
        return false;
    for (usize i {}; i < left.len(); ++i)
        if (lower(left[i].to_primitive()) != lower(right[i].to_primitive()))
            return false;
    return true;
}
} // namespace veccss::ascii
