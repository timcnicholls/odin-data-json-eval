/*
 * Timestamp.cpp - fast ISO 8601 timestamp formatting and parsing for IpcMessage (prototype)
 */

#include "detail/Timestamp.h"

#include <boost/date_time/gregorian/gregorian_types.hpp>
#include <boost/date_time/posix_time/posix_time.hpp>
#include <boost/date_time/posix_time/time_parsers.hpp>

namespace OdinData {
namespace detail {

namespace bpt = boost::posix_time;
namespace bg = boost::gregorian;

namespace {

//! Writes value as exactly width decimal digits (zero padded) and advances p
inline void put_digits(char*& p, unsigned long long value, int width)
{
    for (int i = width - 1; i >= 0; --i) {
        p[i] = static_cast<char>('0' + value % 10);
        value /= 10;
    }
    p += width;
}

//! Reads exactly n decimal digits starting at pos; returns false if any is not a digit
inline bool get_digits(std::string_view s, std::size_t pos, std::size_t n, long& value)
{
    value = 0;
    for (std::size_t i = 0; i < n; ++i) {
        char c = s[pos + i];
        if (c < '0' || c > '9') return false;
        value = value * 10 + (c - '0');
    }
    return true;
}

} // namespace

void append_iso_timestamp(std::string& out, const bpt::ptime& timestamp)
{
    if (timestamp.is_special()) {
        out += bpt::to_iso_extended_string(timestamp); // "not-a-date-time" etc.
        return;
    }
    const auto ymd = timestamp.date().year_month_day();
    const bpt::time_duration tod = timestamp.time_of_day();
    const int frac_digits = bpt::time_duration::num_fractional_digits();

    char buf[48];
    char* p = buf;
    put_digits(p, ymd.year, 4);
    *p++ = '-';
    put_digits(p, ymd.month.as_number(), 2);
    *p++ = '-';
    put_digits(p, ymd.day, 2);
    *p++ = 'T';
    put_digits(p, static_cast<unsigned long long>(tod.hours()), 2);
    *p++ = ':';
    put_digits(p, static_cast<unsigned long long>(tod.minutes()), 2);
    *p++ = ':';
    put_digits(p, static_cast<unsigned long long>(tod.seconds()), 2);
    if (const auto frac = tod.fractional_seconds(); frac != 0) {
        *p++ = '.';
        put_digits(p, static_cast<unsigned long long>(frac), frac_digits);
    }
    out.append(buf, p);
}

std::string format_iso_timestamp(const bpt::ptime& timestamp)
{
    std::string out;
    append_iso_timestamp(out, timestamp);
    return out;
}

bool parse_iso_timestamp_fast(std::string_view s, bpt::ptime& result)
{
    // Canonical layout: YYYY-MM-DDTHH:MM:SS[.f{1,N}], N = clock resolution digits (6)
    if (s.size() < 19) return false;
    long year, month, day, hours, minutes, seconds;
    if (!get_digits(s, 0, 4, year) || s[4] != '-' || !get_digits(s, 5, 2, month) || s[7] != '-'
        || !get_digits(s, 8, 2, day) || s[10] != 'T' || !get_digits(s, 11, 2, hours) || s[13] != ':'
        || !get_digits(s, 14, 2, minutes) || s[16] != ':' || !get_digits(s, 17, 2, seconds)) {
        return false;
    }

    long frac = 0;
    const int frac_digits = bpt::time_duration::num_fractional_digits();
    if (s.size() > 19) {
        const std::size_t n = s.size() - 20;
        if (s[19] != '.' || n < 1 || n > static_cast<std::size_t>(frac_digits) || !get_digits(s, 20, n, frac)) {
            return false;
        }
        for (std::size_t i = n; i < static_cast<std::size_t>(frac_digits); ++i) {
            frac *= 10; // ".1" means 100000 microseconds
        }
    }

    // Out-of-range fields go to Boost, which rolls them over (e.g. hour 25) or rejects them
    if (year < 1400 || year > 9999 || month < 1 || month > 12 || hours > 23 || minutes > 59 || seconds > 59) {
        return false;
    }
    if (day < 1
        || day > bg::gregorian_calendar::end_of_month_day(
               static_cast<unsigned short>(year), static_cast<unsigned short>(month)
           )) {
        return false;
    }

    result = bpt::ptime(
        bg::date(static_cast<unsigned short>(year), static_cast<unsigned short>(month), static_cast<unsigned short>(day)),
        bpt::time_duration(hours, minutes, seconds, frac)
    );
    return true;
}

bpt::ptime parse_iso_timestamp(std::string_view text)
{
    bpt::ptime result(bpt::not_a_date_time);
    if (parse_iso_timestamp_fast(text, result)) {
        return result;
    }
    try {
        return boost::date_time::parse_delimited_time<bpt::ptime>(std::string(text), 'T');
    } catch (...) {
        return bpt::ptime(bpt::not_a_date_time);
    }
}

} // namespace detail
} // namespace OdinData
