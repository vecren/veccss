module veccss:layout.table;
import :model;

using namespace rstd::prelude;
using rstd::cmp::max;
using rstd::cmp::min;

namespace veccss::table {
struct Measure {
    Scalar minimum {}, maximum {}, percent {};
    bool constrained {};
};

struct Column : Measure {
    Scalar used {};
    bool collapsed {};

    void include(Measure cell) {
        minimum = max(minimum, cell.minimum);
        if (constrained == cell.constrained)
            maximum = max(maximum, cell.maximum);
        else if (cell.constrained)
            maximum = cell.maximum;
        maximum = max(maximum, minimum);
        constrained |= cell.constrained;
        percent = max(percent, cell.percent);
    }
};

struct Span {
    usize first, end;
    Measure measure;
};

struct Columns {
    Vec<Column> tracks;
    Scalar minimum {}, maximum {};
    bool fixed {};

    void distribute_fixed(Scalar width) {
        Scalar specified {}, percent {}, count {};
        for (const auto &column : tracks) {
            if (column.percent)
                percent += column.percent;
            else if (column.constrained)
                specified += column.maximum;
            else
                ++count;
        }
        const auto remainder = max(0., width - specified);
        const auto percentages = specified || count ? min(remainder, width * percent) : width;
        const auto extra = max(0., remainder - percentages);
        for (auto &column : tracks) {
            if (column.percent)
                column.used = percentages * column.percent / percent;
            else if (!column.constrained)
                column.used = extra / count;
            else
                column.used = column.maximum + (!count && specified ? extra * column.maximum / specified : 0.);
        }
    }

    void distribute(usize first, usize end, Scalar width, bool constrained) {
        Scalar base {}, targets[3] {}, weights[3] {}, counts[3] {};
        const auto kind = [](const Column &column) {
            return column.percent ? 0 : column.constrained ? 1
                                                           : 2;
        };
        for (auto i = first; i < end; ++i) {
            auto &column = tracks[i];
            const auto group = kind(column);
            base += column.minimum;
            column.used = column.percent ? max(column.minimum, width * column.percent) : column.maximum;
            targets[group] += column.used - column.minimum;
            weights[group] += group ? column.maximum : column.percent;
            ++counts[group];
        }
        // Interpolate between the minimum, percentage, specified and maximum sizing guesses.
        Scalar extra = max(0., width - base);
        Scalar factors[3] {};
        for (int i = 0; i < 3; ++i) {
            if (targets[i] > 0) {
                const auto growth = min(extra, targets[i]);
                factors[i] = growth / targets[i];
                extra -= growth;
            }
        }
        const int grow = counts[2] ? 2 : counts[1] ? 1
                                                   : 0;
        for (auto i = first; i < end; ++i) {
            auto &column = tracks[i];
            const auto group = kind(column);
            column.used = column.minimum + factors[group] * (column.used - column.minimum);
            if (extra > 0 && group == grow && (group != 1 || constrained)) {
                const auto weight = group ? column.maximum : column.percent;
                column.used += extra * (weights[group] ? weight / weights[group] : 1 / counts[group]);
            }
        }
    }

    void include_span(const Span &span) {
        const auto [first, end, cell] = span;
        if (cell.percent > 0) {
            Scalar remaining = cell.percent, weight {}, count {};
            for (auto i = first; i < end; ++i) {
                const auto &column = tracks[i];
                if (column.percent)
                    remaining -= column.percent;
                else {
                    weight += column.maximum;
                    ++count;
                }
            }
            if (remaining > 0 && count)
                for (auto i = first; i < end; ++i)
                    if (!tracks[i].percent)
                        tracks[i].percent = remaining * (weight ? tracks[i].maximum / weight : 1 / count);
        }
        distribute(first, end, cell.minimum, true);
        for (auto i = first; i < end; ++i) {
            auto &column = tracks[i];
            column.minimum = max(column.minimum, column.used);
            column.maximum = max(column.maximum, column.minimum);
        }
        distribute(first, end, cell.maximum, cell.constrained);
        for (auto i = first; i < end; ++i)
            tracks[i].maximum = max(tracks[i].maximum, tracks[i].used);
    }

    void resolve(Vec<Span> &spans, Scalar limit) {
        rstd::slice_::sort_by_key(spans.as_mut_slice().as_mut_ref(), [](const Span &span) {
            return span.end - span.first;
        });
        for (const auto &span : spans)
            include_span(span);
        Scalar remaining = 1, non_percent {};
        for (auto &column : tracks) {
            minimum += column.minimum;
            if (!fixed) {
                column.percent = min(column.percent, remaining);
                remaining -= column.percent;
                if (column.percent)
                    maximum = max(maximum, column.maximum / column.percent);
                else
                    non_percent += column.maximum;
            }
        }
        if (non_percent)
            maximum = max(maximum, remaining > 0 ? non_percent / remaining : limit);
        maximum = max(minimum, min(limit, maximum));
    }

    void assign(Scalar available) {
        if (fixed)
            distribute_fixed(available);
        else
            distribute({}, tracks.len(), available, true);
    }
};
} // namespace veccss::table
