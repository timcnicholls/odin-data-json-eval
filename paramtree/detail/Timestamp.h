/*!
 * detail/Timestamp.h - PRIVATE: fast ISO 8601 timestamp formatting and parsing for IpcMessage
 *
 * Boost date_time's to_iso_extended_string() and parse_delimited_time() cost ~660 ns and ~760 ns
 * per call (they go through iostreams/lexical_cast), which was about half of the cost of encoding
 * or parsing a small per-frame message. These replacements give identical results:
 *
 *  - format_iso_timestamp() produces exactly the text of to_iso_extended_string():
 *    "YYYY-MM-DDTHH:MM:SS" plus ".ffffff" only when the fractional part is non-zero, and Boost's
 *    own text for special values such as not_a_date_time.
 *  - parse_iso_timestamp() handles the canonical form ("YYYY-MM-DDTHH:MM:SS" with an optional
 *    fraction of 1-6 digits, fields in range, a valid date) directly, and hands anything else to
 *    parse_delimited_time() so that Boost's more lenient behaviour is preserved. It returns
 *    not_a_date_time if the text cannot be parsed.
 */

#ifndef TIMESTAMP_H_
#define TIMESTAMP_H_

#include <string>
#include <string_view>

#include <boost/date_time/posix_time/posix_time_types.hpp>

namespace OdinData {
namespace detail {

//! Appends the ISO 8601 extended form of a timestamp to out
void append_iso_timestamp(std::string& out, const boost::posix_time::ptime& timestamp);

//! Returns the ISO 8601 extended form of a timestamp
std::string format_iso_timestamp(const boost::posix_time::ptime& timestamp);

//! Parses the canonical form only; returns false (leaving result unchanged) for anything else
bool parse_iso_timestamp_fast(std::string_view text, boost::posix_time::ptime& result);

//! Parses a timestamp (fast path, then Boost fallback); returns not_a_date_time on failure
boost::posix_time::ptime parse_iso_timestamp(std::string_view text);

} // namespace detail
} // namespace OdinData

#endif /* TIMESTAMP_H_ */
