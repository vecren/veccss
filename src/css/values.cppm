module veccss:css.values;
import :model;
import :css;
import :css.tokenizer;
import :css.property;
import rstd;

using namespace rstd::prelude;

namespace veccss::css {
enum class Resolution { Specified,
                        Inherit,
                        Initial,
                        Unset,
                        Revert };
auto resolution(ref<str> value) -> Resolution;

struct Decimal {
    Scalar number {};
    Position length {};
};

struct AspectRatio {
    Scalar value {};
    bool fallback {};
};

struct FontFamilies {
    String first;
    Vec<String> fallbacks;
};

struct Decorations {
    bool underline {}, strike {};
};

struct Transform {
    LinearTransform linear;
    Scalar degrees {}, scale_z { 1 };
    Option<Scalar> rotation;
    Vec<Length> x, y, x_from_y, y_from_x;
};

struct Computation {
    Size viewport, container;
    const Document *document {};
    NodeId node { no_node };
    auto sibling(bool count) const -> Scalar;
};

struct NumberTerm {
    enum class Op { Constant,
                    SiblingIndex,
                    SiblingCount,
                    SignLength,
                    Sign,
                    Add,
                    Subtract,
                    Multiply,
                    Divide,
                    Minimum,
                    Maximum };
    Op op;
    Scalar value {};
    Length length;
    auto operator==(const NumberTerm &) const -> bool = default;
};

struct DeferredNumber {
    usize index;
    Vec<NumberTerm> terms;
    auto evaluate(Scalar em, Scalar root_em, const Computation &context) const -> Scalar;
};

struct Calculation {
    // Preserve the type and percentage basis even when a coefficient becomes zero.
    Vec<Length> terms;
    Scalar number {};
    Vec<NumberTerm> expression;
    String specified;
    int exponent {};
    bool was_nan {};
    auto is_number() const -> bool { return terms.is_empty(); }
    auto multiply(Scalar factor) -> bool;
    auto scale(Calculation &&factor, bool divide) -> bool;
    auto add(Calculation &&other, Scalar sign) -> bool;
    auto combine(Calculation &&other, NumberTerm::Op op) -> bool;
};

auto parse_easing(ref<str> value, Vec<DeferredNumber> *numbers, usize index) -> Option<Easing>;

constexpr auto computed_count(Scalar value, Index minimum = 0) -> Index {
    if (!(value > minimum))
        return minimum;
    if (value >= Scalar(~Index {}))
        return ~Index {};
    return Index(value + .5);
}

auto numeric(ref<str> value) -> Option<Decimal>;
auto milliseconds(ref<str> value, bool *ms_unit = nullptr) -> Option<Scalar>;
void append_time(String &, Scalar ms, bool ms_unit);
auto length(ref<str> value, bool allow_auto = false) -> Option<Length>;
auto computed_length(Length input, Scalar em_size, Scalar root_em, const Computation &context = {}) -> Length;
auto computed_sum(slice<Length> terms, Scalar em_size, Scalar root_em, const Computation &context) -> Length;
auto as_border_width(ref<str> value) -> Option<Length>;
auto nonnegative_number(ref<str> value) -> Option<Scalar>;
auto number_or_percent(ref<str> value) -> Option<Scalar>;
auto aspect_ratio(ref<str> value) -> Option<AspectRatio>;
auto object_position(ref<str> value, Property property = P::ObjectPosition) -> Option<ObjectPosition>;
auto background_size(ref<str> value) -> Option<BackgroundSize>;
auto url(Tokenizer &cursor) -> Option<String>;
auto copy_images(slice<BackgroundImage> source) -> Vec<BackgroundImage>;
auto background_image(ref<str> value) -> Option<BackgroundImage>;
auto sequential_weight(ref<str> value) -> Option<unsigned>;
auto oblique_degrees(ref<str> value) -> Option<float>;
auto family_name(ref<str> value) -> Option<String>;
auto family(ref<str> value) -> Option<FontFamilies>;
auto decorations(ref<str> value) -> Option<Decorations>;
auto intrinsic_width(ref<str> value) -> Option<Length>;
auto valid(Property property, ref<str> value) -> bool;
enum class CalculationUnit { Number,
                             Time,
                             Percent };
auto calculation(ref<str> value, CalculationUnit unit = CalculationUnit::Number) -> Option<Calculation>;
auto calculated_length(ref<str> value) -> Option<Length>;
auto nonnegative_length(ref<str> value, bool allow_auto = false) -> Option<Length>;
auto transform_list(Property property, ref<str> value) -> Option<Transform>;
auto rotation(Scalar degrees) -> LinearTransform;

} // namespace veccss::css
