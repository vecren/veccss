module veccss:ascii;
import rstd;

namespace veccss::ascii {
using namespace rstd::prelude;

constexpr auto space(unsigned c) -> bool {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}
constexpr auto space(u8 c) -> bool { return space(c.to_primitive()); }
constexpr auto digit(unsigned c) -> bool { return c >= '0' && c <= '9'; }
constexpr auto lower(unsigned c) -> unsigned { return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c; }

auto lowercase(ref<str> text) -> String;
auto equal(ref<str> a, ref<str> b) -> bool;
} // namespace veccss::ascii
