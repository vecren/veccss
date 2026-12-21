module veccss:layout.table;
import rstd;
import :model;
import :css;
import :layout.geometry;

using namespace rstd::prelude;

namespace veccss::table {
struct Measure {
    Scalar minimum {}, maximum {}, percent {};
    bool constrained {};
};

struct Column : Measure {
    Scalar used {};
    bool collapsed {};
    void include(Measure cell);
};

struct Span {
    usize first, end;
    Measure measure;
};

struct Columns {
    Vec<Column> tracks;
    Scalar minimum {}, maximum {};
    bool fixed {};
    void distribute_fixed(Scalar width);
    void distribute(usize first, usize end, Scalar width, bool constrained);
    void include_span(const Span &span);
    void resolve(Vec<Span> &spans, Scalar limit);
    void assign(Scalar available);
};
} // namespace veccss::table

namespace veccss::layout_detail {
struct TableRule {
    Scalar width {};
    Color color {};
    BorderStyle style {};
    auto operator==(const TableRule &) const -> bool = default;
    static auto priority(BorderStyle style) -> unsigned;
    void merge(TableRule candidate);
};

struct TableLines {
    Vec<TableRule> rules;
    usize segments {};
    void init(usize tracks, usize count);
    auto at(usize line, usize offset) const -> const TableRule & { return rules[line * segments + offset]; }
    void merge(usize line, usize first, usize end, TableRule rule);
    auto half_width(usize line, usize first, usize end) const -> Scalar;
};

struct TableBorders {
    TableLines horizontal, vertical;
    bool rtl {};
    auto active() const -> bool { return !horizontal.rules.is_empty(); }
    void merge(const ComputedStyle &format, usize top, usize bottom, usize start, usize end);
    auto insets(usize top, usize bottom, usize start, usize end) const -> BoxEdges;
};
} // namespace veccss::layout_detail
