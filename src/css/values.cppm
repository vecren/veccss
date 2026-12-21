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
                        Unset };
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
    Scalar scale { 1 };
    Vec<Length> x, y;
};

struct Calculation {
    // Preserve the type and percentage basis even when a coefficient becomes zero.
    Vec<Length> terms;
    Scalar number {};
    auto is_number() const -> bool { return terms.is_empty(); }
    auto multiply(Scalar factor) -> bool;
    auto add(const Calculation &other, Scalar sign) -> bool;
};

auto numeric(ref<str> value) -> Option<Decimal>;
auto milliseconds(ref<str> value) -> Option<Scalar>;
auto length(ref<str> value, bool allow_auto = false) -> Option<Length>;
auto computed_length(Length input, Scalar em_size, Scalar root_em, Size viewport = {}) -> Length;
auto computed_sum(slice<Length> terms, Scalar em_size, Scalar root_em, Size viewport) -> Length;
auto as_border_width(ref<str> value) -> Option<Length>;
auto nonnegative_number(ref<str> value) -> Option<Scalar>;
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
auto calculation(ref<str> value) -> Option<Calculation>;
auto calculated_length(ref<str> value) -> Option<Length>;
auto grid_length(ref<str> value, bool allow_auto = false) -> Option<Length>;
auto transform_list(ref<str> value) -> Option<Transform>;

} // namespace veccss::css
