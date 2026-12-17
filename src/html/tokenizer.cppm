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
    Comment,
    ProcessingInstruction,
    Text,
    Eof,
};

struct Token {
    TokenKind kind;
    String value;
    Vec<Attribute> attributes;
    String public_id, system_id, target;
    bool self_closing {}, force_quirks {};
};

enum class ForeignMode { Html, IntegrationPoint, Foreign };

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
    auto read_comment() -> Token;
    auto read_bogus_comment() -> Token;
    auto read_processing_instruction() -> Token;
    auto read_cdata(bool replace_null) -> Token;
    auto read_tag() -> Result<Option<Token>, Error>;
    auto read_text(bool foreign = false) -> Token;

  public:
    explicit Tokenizer(ref<str> input, bool skip_bom = true);
    auto position() const -> usize { return cursor_.position(); }
    void enter_text(TextMode mode, ref<str> end_tag = ""_str);
    auto next(ForeignMode mode) -> Result<Token, Error>;
};
} // namespace veccss::html::detail
