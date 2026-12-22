module veccss:css.tokenizer;
import rstd;
import rstd.parse.cursor;

using namespace rstd::prelude;

namespace veccss::css {

using Position = usize;

auto byte_at(ref<str> value, Position i) -> unsigned char { return value->as_bytes()[i].to_primitive(); }
auto part(ref<str> value, Position first, Position last) -> ref<str> {
    return value[Range<usize> { first, last }];
}
auto trim(ref<str> value) -> ref<str> { return value.trim_ascii(); }
auto same_keyword(ref<str> value, ref<str> word) -> bool;
auto integer(ref<str> text) -> Option<int>;

class Tokenizer {
    rstd::parse::TextInput input_;
    rstd::parse::Cursor<u8> cursor_;

    auto consume_escape(String *output, bool in_string) -> bool;
    auto consume_string(String *output) -> bool;

    friend auto without_comments(ref<str> source) -> Option<String>;

  public:
    explicit Tokenizer(ref<str> source) : input_(rstd::parse::text_input(source)), cursor_(input_) {}

    auto end() const -> bool { return cursor_.is_eof(); }
    auto position() const -> usize { return cursor_.position(); }
    auto checkpoint() const -> rstd::parse::Checkpoint { return cursor_.checkpoint(); }
    void rewind(rstd::parse::Checkpoint checkpoint) { cursor_.rewind(checkpoint); }
    void advance() { (void)cursor_.take(); }
    auto peek(usize ahead = {}) const -> unsigned char {
        auto byte = cursor_.peek(ahead);
        return byte ? byte->get().to_primitive() : 0;
    }
    auto take(unsigned char byte) -> bool { return !end() && peek() == byte && cursor_.advance(usize(1)); }
    auto view(usize first, usize last) const -> ref<str> { return input_.text({ first, last }).unwrap(); }

    auto integer_digits(bool negative) -> int;
    auto skip_space() -> bool;
    auto starts_identifier() const -> bool;
    auto identifier() -> Option<String>;
    auto quoted() -> Option<String>;
    auto url_body() -> Option<String>;
    auto read_components(ref<str> stops, bool stop_space = false) -> ref<str>;
};

auto without_comments(ref<str> source) -> Option<String>;
auto serialize_identifier(ref<str> text) -> String;

}
