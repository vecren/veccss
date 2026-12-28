module veccss;
import rstd;
import :model;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss {
namespace {
constexpr int epoch_year = 1970;
constexpr unsigned last_year = 275760;
constexpr double day_ms = 86400000;
constexpr double date_limit = 8640000000000000.0;
using Day = rstd::int64_t;

auto kind_for(const Document &tree, NodeId id) -> InputNumber {
    return tree.contains(id) && tree.node(id).role == ContentRole::TextInput ? tree.input_type(id).numeric : InputNumber::Other;
}

auto supports(InputNumber kind, ControlConversion mode) -> bool {
    return mode == ControlConversion::Number ? kind != InputNumber::Other : kind == InputNumber::Date || kind == InputNumber::Week || kind == InputNumber::Month || kind == InputNumber::Time;
}

auto calendar_day(unsigned year, unsigned month, unsigned day) -> Option<Day> {
    if (!year || year > 275761 || !month || month > 12 || !day || day > 31)
        return None();
    const auto m = rstd::time::Month::from_number(u8(month)).unwrap();
    const auto days = rstd::time::days_from_calendar_date(i32(year), m, u8(day));
    return days ? Some(days->to_primitive()) : None<Day>();
}

auto monday(Day day) -> Day { return day - ((day + 3) % 7 + 7) % 7; }
auto week_start(unsigned year) -> Day { return monday(calendar_day(year, 1, 4).unwrap()); }

struct DateParser {
    ref<str> text;
    usize offset {};

    auto digit() const -> bool {
        const auto bytes = text->as_bytes();
        return offset < bytes.len() && bytes[offset] >= u8('0') && bytes[offset] <= u8('9');
    }
    auto take(char c) -> bool {
        if (offset == text->len() || text->as_bytes()[offset] != u8(c))
            return false;
        ++offset;
        return true;
    }
    auto number(unsigned count) -> unsigned {
        unsigned result {};
        while (count--) {
            if (!digit())
                return 100;
            result = result * 10 + (text->as_bytes()[offset++] - u8('0')).to_primitive();
        }
        return result;
    }
    auto time() -> Option<double> {
        const auto hour = number(2);
        if (hour > 23 || !take(':'))
            return None();
        const auto minute = number(2);
        if (minute > 59)
            return None();
        unsigned second {}, ms {};
        if (take(':')) {
            second = number(2);
            if (second > 59)
                return None();
            if (take('.')) {
                if (!digit())
                    return None();
                for (unsigned scale = 100; scale && digit(); scale /= 10)
                    ms += scale * number(1);
            }
        }
        if (offset != text->len())
            return None();
        return Some(double(((hour * 60 + minute) * 60 + second) * 1000 + ms));
    }
    auto parse(InputNumber kind) -> Option<double> {
        if (kind == InputNumber::Time)
            return time();
        unsigned year {};
        while (digit()) {
            year = year * 10 + number(1);
            if (year > last_year)
                return None();
        }
        if (!year || offset < usize(4) || !take('-'))
            return None();
        if (kind == InputNumber::Week) {
            if (!take('W'))
                return None();
            const auto week = number(2);
            if (!week || week > 53 || offset != text->len())
                return None();
            const auto days = week_start(year) + (week - 1) * 7;
            if (days >= week_start(year + 1))
                return None();
            return Some(double(days) * day_ms);
        }
        const auto month = number(2);
        if (!month || month > 12)
            return None();
        if (kind == InputNumber::Month) {
            if (offset != text->len())
                return None();
            return Some((double(year) - epoch_year) * 12 + month - 1);
        }
        if (!take('-'))
            return None();
        const auto days = calendar_day(year, month, number(2));
        if (!days)
            return None();
        double value = double(*days) * day_ms;
        if (kind == InputNumber::Local) {
            if (!take('T') && !take(' '))
                return None();
            auto clock = time();
            if (!clock)
                return None();
            value += *clock;
        }
        if (offset != text->len() || value > date_limit)
            return None();
        return Some(double(value));
    }
};

auto format_time(unsigned ms, bool shortest) -> String {
    const auto hour = ms / 3600000, minute = ms / 60000 % 60, second = ms / 1000 % 60;
    auto result = rstd::format("{:02}:{:02}", hour, minute);
    if (second || ms % 1000)
        result.push_str(rstd::format(":{:02}", second).as_str());
    if (ms % 1000) {
        auto part = rstd::format(".{:03}", ms % 1000);
        const auto digits = !shortest || ms % 10 ? 3 : ms % 100 ? 2
                                                                : 1;
        result.push_str(part.as_str()[Range<usize> { {}, usize(digits + 1) }]);
    }
    return result;
}

auto within_day(double value) -> unsigned {
    const auto ms = (f64(value).trunc() % f64(day_ms)).to_primitive();
    return unsigned(ms < 0 ? ms + day_ms : ms);
}

auto calendar_month(double value) -> Option<Day> {
    if (value < (1 - epoch_year) * 12 || value >= (last_year + 1 - epoch_year) * 12)
        return None();
    const auto index = int(value) + epoch_year * 12;
    return calendar_day(unsigned(index / 12), unsigned(index % 12 + 1), 1);
}

struct InputValue {
    String text;
    Option<double> number;
};

auto from_number(InputNumber kind, double value) -> InputValue {
    if (!f64(value).is_finite())
        return {};
    if (kind == InputNumber::Number || kind == InputNumber::Range) {
        if (value == 0)
            value = 0;
        return { rstd::format("{}", value), Some(double(value)) };
    }
    if (kind == InputNumber::Time) {
        const auto ms = within_day(value);
        return { format_time(ms, false), Some(double(ms)) };
    }
    const auto month_day = kind == InputNumber::Month ? calendar_month(value) : None<Day>();
    if (kind == InputNumber::Month) {
        if (!month_day)
            return {};
        value = double(*month_day) * day_ms;
    }
    if (value < -date_limit || value > date_limit)
        return {};
    const auto days = Day(f64(value / day_ms).floor().to_primitive());
    const auto start = kind == InputNumber::Week ? monday(days) : days;
    // The Thursday determines the ISO week year.
    const auto date = rstd::time::calendar_date_from_days(i64(kind == InputNumber::Week ? start + 3 : start)).unwrap();
    if (date.year < i32(1))
        return {};
    const auto year = unsigned(date.year.to_primitive()), month = unsigned(date.month.number().to_primitive());
    if (kind == InputNumber::Month)
        return { rstd::format("{:04}-{:02}", year, month), Some((double(year) - epoch_year) * 12 + month - 1) };
    if (kind == InputNumber::Week) {
        const auto week = unsigned((start - week_start(year)) / 7 + 1);
        return { rstd::format("{:04}-W{:02}", year, week), Some(double(start) * day_ms) };
    }
    auto text = rstd::format("{:04}-{:02}-{:02}", year, month, unsigned(date.day.to_primitive()));
    auto number = double(days) * day_ms;
    if (kind == InputNumber::Local) {
        const auto ms = within_day(value);
        text.push_str("T"_str);
        text.push_str(format_time(ms, true).as_str());
        number += ms;
    }
    return { rstd::move(text), Some(double(number)) };
}

struct StepRange {
    Option<double> low, high;
    double base {}, step {}, scale { 1 };

    auto multiple(double offset) const -> double {
        if (scale != 1 && f64(offset).abs().to_primitive() < 1e15)
            return ((f64(base * scale).round().to_primitive()) + offset * f64(step * scale).round().to_primitive()) / scale;
        return base + offset * step;
    }
    auto index(double value) const -> double {
        const double n = (value - base) / step;
        const auto nearest = f64(n).round().to_primitive();
        return f64(n - nearest).abs().to_primitive() <= 1e-9 ? nearest : n;
    }
    auto constrain(double value) const -> double {
        if (low && value < *low)
            value = *low;
        if (high && value > *high)
            value = *high;
        if (!step || !f64(index(value)).is_finite())
            return value;
        auto offset = f64(index(value) + 0.5).floor().to_primitive();
        if (low && multiple(offset) < *low)
            ++offset;
        if (high && multiple(offset) > *high)
            --offset;
        const auto snapped = multiple(offset);
        return f64(snapped).is_finite() && (!low || snapped >= *low) && (!high || snapped <= *high) ? snapped : value;
    }
};
} // namespace

struct Document::NumericInput {
    const Document &tree;
    NodeId id;
    InputNumber kind;
    auto attribute(ref<str> name) const -> ref<str> {
        return tree.unqualified_attribute(id, name).unwrap_or(""_str);
    }
    auto parse(ref<str> value) const -> Option<double> {
        if (value->is_empty())
            return None();
        if (kind == InputNumber::Range || kind == InputNumber::Number)
            return parse_control_number(value, true);
        return DateParser { value }.parse(kind);
    }
    auto limits() const -> StepRange {
        StepRange result;
        result.low = parse(attribute("min"_str));
        result.high = parse(attribute("max"_str));
        const auto initial = kind == InputNumber::Week ? -3 * day_ms : 0;
        result.base = result.low ? *result.low : parse(attribute("value"_str)).unwrap_or(initial);
        if (kind == InputNumber::Time) {
            if (!result.low)
                result.low = Some(0.);
            if (!result.high)
                result.high = Some(day_ms - 1);
        }
        if (kind == InputNumber::Range) {
            if (!result.low)
                result.low = Some(0.);
            if (!result.high)
                result.high = Some(100.);
            if (*result.high < *result.low)
                result.high = result.low;
        }
        const auto step = attribute("step"_str);
        if (tree.names_equal(step, "any"_str))
            return result;
        const bool clock = kind == InputNumber::Time || kind == InputNumber::Local;
        double amount = parse_control_number(step, true).unwrap_or(0.);
        if (amount <= 0)
            amount = clock ? 60 : 1;
        const auto unit = kind == InputNumber::Week ? 7 * day_ms : kind == InputNumber::Date ? day_ms
                                                               : clock                       ? 1000.
                                                                                             : 1.;
        result.step = amount * unit;
        // Keep decimal step grids exact when they fit within the integer precision of a double.
        for (double scale = 1; scale <= 1e12; scale *= 10) {
            const double start = result.base * scale, span = result.step * scale;
            if (f64(start).abs().to_primitive() > 9e15 || span > 9e15)
                break;
            if (f64(start).round().to_primitive() == start && f64(span).round().to_primitive() == span) {
                result.scale = scale;
                break;
            }
        }
        return result;
    }
    auto slider(Option<double> amount) const -> InputValue {
        const auto span = limits();
        const auto middle = *span.low / 2 + *span.high / 2;
        return from_number(kind, span.constrain(amount.unwrap_or(middle)));
    }
    auto sanitize(ref<str> value) const -> InputValue {
        const auto amount = parse(value);
        if (kind == InputNumber::Range)
            return slider(amount);
        if (!amount)
            return {};
        if (kind == InputNumber::Local)
            return from_number(kind, *amount);
        return { String::make(value), amount };
    }
};

auto Document::set_numeric_value(NodeId id, ref<str> value, bool dirty) -> Option<bool> {
    const auto kind = kind_for(*this, id);
    if (kind == InputNumber::Other)
        return None();
    auto normalized = NumericInput { *this, id, kind }.sanitize(value);
    return Some(store_control_value(id, rstd::move(normalized.text), normalized.number, dirty));
}

auto Document::control_number(NodeId id, ControlConversion mode) const -> Option<double> {
    const auto kind = kind_for(*this, id);
    if (!supports(kind, mode))
        return None();
    const auto number = control_state(id).number;
    if (!number)
        return Some(f64::NAN_.to_primitive());
    if (mode == ControlConversion::Date && kind == InputNumber::Month) {
        auto days = calendar_month(*number);
        return Some(days ? double(*days) * day_ms : f64::NAN_.to_primitive());
    }
    return number;
}

auto Document::set_control_number(NodeId id, double value, ControlConversion mode) -> bool {
    const auto kind = kind_for(*this, id);
    if (!supports(kind, mode))
        return false;
    if (mode == ControlConversion::Date && kind == InputNumber::Month && f64(value).is_finite()) {
        if (value < -date_limit || value > date_limit)
            return false;
        const auto date = rstd::time::calendar_date_from_days(i64(Day(f64(value / day_ms).floor().to_primitive()))).unwrap();
        value = (double(date.year.to_primitive()) - epoch_year) * 12 + date.month.number().to_primitive() - 1;
    }
    auto next = kind == InputNumber::Range
                    ? NumericInput { *this, id, kind }.slider(f64(value).is_finite() ? Some(double(value)) : None<double>())
                    : from_number(kind, value);
    store_control_value(id, rstd::move(next.text), next.number, true);
    return true;
}

auto Document::step_control(NodeId id, double count) -> bool {
    const auto kind = kind_for(*this, id);
    if (kind == InputNumber::Other)
        return false;
    const auto span = NumericInput { *this, id, kind }.limits();
    if (!span.step)
        return false;
    if ((span.low && span.high && *span.low > *span.high) || !f64(span.step).is_finite())
        return true;
    const auto previous = control_state(id).number;
    const auto value = previous ? *previous : 0.;
    auto index = span.index(value);
    const auto lower = f64(index).floor().to_primitive();
    if (index != lower)
        index = count < 0 ? lower : lower + 1;
    else
        index += count;
    const auto next = span.constrain(span.multiple(index));
    if (!f64(next).is_finite() || (previous && (count < 0 ? next > value : next < value)))
        return true;
    return set_control_number(id, next, ControlConversion::Number);
}
} // namespace veccss
