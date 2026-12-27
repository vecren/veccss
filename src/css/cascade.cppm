module veccss:css.cascade;
import :model;
import :css;
import :css.selector;
import :css.property;
import :css.values;
import :css.declaration;
import rstd;

using namespace rstd::prelude;

namespace veccss::css {
struct Winner {
    const Declaration *declaration {};
    Specificity weight;
    unsigned rank {};
    bool in_line {};
    usize order {};
    unsigned position {};

    auto outranks(const Winner &other) const -> bool;
    auto specified() const -> bool { return declaration && declaration->resolved == Resolution::Specified; }
    auto value() const -> ref<str>;
};

struct Winners {
    Winner element[property_count];
    Vec<Winner> variables;
    Vec<Winner> overridden_defaults;

    auto target(const Declaration &declaration) -> Winner *;
    void retain_default(const Winner &candidate);
    auto reverted(const Winner &candidate) const -> const Declaration *;
};

struct Cascade : Winners {
    Option<Box<Winners>> parts[unsigned(PseudoElement::None)];
};

struct LineHeight {
    // A negative factor denotes a fixed line height.
    Scalar line_factor { -1 };
};

void offer(Cascade &cascade, const Vec<Declaration> &declarations, unsigned origin, Specificity weight = {},
           bool in_line = false, usize order = {}, PseudoElement pseudo = PseudoElement::None);
void copy_property(Property property, ComputedStyle &style, LineHeight &metadata, const ComputedStyle &other,
                   const LineHeight &other_metadata);
void set_property(Property property, ComputedStyle &style, LineHeight &metadata, const Declaration &declaration,
                  const ComputedStyle &parent, Scalar root_em, const Computation &context = {});

} // namespace veccss::css
