export module veccss:html.tokenizer;
import :model;
import rstd.parse;

using namespace rstd::prelude;
using namespace rstd::literals;

export namespace veccss::html::detail {
enum class TokenKind {
    StartTag,
    EndTag,
    Doctype,
    Text,
    Eof,
};

struct Token {
    TokenKind kind;
    String value;
    Vec<Attribute> attributes;
    String public_id, system_id;
};

enum class TextMode {
    Data,
    Rcdata,
    RawText,
    PlainText,
};

class Tokenizer {
    rstd::parse::TextInput input_;
    rstd::parse::Cursor<u8> cursor_;
    TextMode mode_ { TextMode::Data };
    String end_tag_;

    auto starts(ref<str> value, usize offset = {}, bool ignore_case = false) const -> bool;
    auto at_text_end() const -> bool;
    auto read_doctype() -> Token;
    void skip_declaration();
    auto read_tag() -> Result<Option<Token>, Error>;
    auto read_text() -> Token;

  public:
    explicit Tokenizer(ref<str> input);
    void enter_text(TextMode mode, ref<str> end_tag = ""_str);
    auto next() -> Result<Token, Error>;
};
} // namespace veccss::html::detail
