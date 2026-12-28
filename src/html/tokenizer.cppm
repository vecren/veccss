module veccss:html.tokenizer;
import :html.syntax;
import rstd;
import :model;
import rstd.parse.cursor;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss::html::detail {
enum class TokenKind {
    StartTag,
    EndTag,
    Doctype,
    Comment,
    ProcessingInstruction,
    Text,
    Boundary,
    Eof,
};

struct Token {
    TokenKind kind;
    String value;
    Vec<Attribute> attributes;
    String public_id, system_id, target;
    bool self_closing {}, force_quirks {};
};

enum class ForeignMode { Html,
                         IntegrationPoint,
                         Foreign };

class Tokenizer {
    rstd::parse::TextInput input_;
    rstd::parse::Cursor<u8> cursor_;
    TextMode mode_ { TextMode::Data };
    String end_tag_;
#if LITO_FEAT_HTML5
    bool final_ { true };
    Option<usize> script_start_;
#else
    static constexpr bool final_ = true;
#endif
    auto read_next(ForeignMode mode) -> Result<Token, Error>;

    auto starts_ignoring_case(ref<str> value, usize offset = {}) const -> bool;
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
#if LITO_FEAT_HTML5
    struct Context {
        TextMode mode { TextMode::Data };
        String end_tag;
    };
    Tokenizer(ref<str> input, Context state, bool final);
    auto release() -> Context { return { mode_, rstd::move(end_tag_) }; }
    auto position() const -> usize { return cursor_.position(); }
    auto script_start() const -> Option<usize> { return script_start_; }
#endif
    void enter_text(TextMode mode, ref<str> end_tag = ""_str);
    auto next(ForeignMode mode) -> Result<Token, Error>;
};
} // namespace veccss::html::detail
