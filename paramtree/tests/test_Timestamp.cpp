/*
 * test_Timestamp.cpp - the hand-written timestamp code must behave exactly like Boost date_time
 *
 * Boost's to_iso_extended_string() and parse_delimited_time() are the reference: formatting must
 * produce identical text, and parsing must produce an identical ptime (or fail where Boost fails)
 * for every input, including the non-canonical inputs that Boost tolerates.
 */

#include <boost/test/unit_test.hpp>

#include <chrono>
#include <random>
#include <string>
#include <vector>

#include <boost/date_time/posix_time/posix_time.hpp>

#include "IpcMessage.h"
#include "detail/Timestamp.h"

namespace bpt = boost::posix_time;
namespace bg = boost::gregorian;
using OdinData::detail::format_iso_timestamp;
using OdinData::detail::parse_iso_timestamp;
using OdinData::detail::parse_iso_timestamp_fast;

namespace {

bpt::ptime boost_parse(const std::string& text)
{
    try {
        return boost::date_time::parse_delimited_time<bpt::ptime>(text, 'T');
    } catch (...) {
        return bpt::ptime(bpt::not_a_date_time);
    }
}

bpt::ptime random_ptime(std::mt19937_64& rng, bool zero_fraction)
{
    std::uniform_int_distribution<int> year(1400, 9999), month(1, 12), hour(0, 23), minsec(0, 59);
    std::uniform_int_distribution<long> micros(0, 999999);
    int y = year(rng), m = month(rng);
    std::uniform_int_distribution<int> day(1, bg::gregorian_calendar::end_of_month_day(y, m));
    return bpt::ptime(
        bg::date(y, m, day(rng)), bpt::time_duration(hour(rng), minsec(rng), minsec(rng), zero_fraction ? 0 : micros(rng))
    );
}

template <typename F> double ns_per_call(F f, int n)
{
    auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < n; ++i) f();
    return std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count() / n;
}

} // namespace

BOOST_AUTO_TEST_SUITE(Timestamp)

BOOST_AUTO_TEST_CASE(FormatMatchesBoost)
{
    std::mt19937_64 rng(12345);
    for (int i = 0; i < 200000; ++i) {
        bpt::ptime t = random_ptime(rng, i % 10 == 0); // 10% with no fractional part
        const std::string expected = bpt::to_iso_extended_string(t);
        const std::string actual = format_iso_timestamp(t);
        if (actual != expected) {
            BOOST_FAIL("format mismatch: " << actual << " != " << expected);
        }
    }
    for (bpt::ptime special :
         { bpt::ptime(bpt::not_a_date_time), bpt::ptime(bpt::pos_infin), bpt::ptime(bpt::neg_infin) }) {
        BOOST_CHECK_EQUAL(format_iso_timestamp(special), bpt::to_iso_extended_string(special));
    }
    // Fraction omitted when zero, zero padded otherwise
    BOOST_CHECK_EQUAL(format_iso_timestamp(bpt::ptime(bg::date(2015, 1, 27), bpt::time_duration(15, 26, 1))), "2015-01-27T15:26:01");
    BOOST_CHECK_EQUAL(
        format_iso_timestamp(bpt::ptime(bg::date(2015, 1, 27), bpt::time_duration(15, 26, 1, 120))),
        "2015-01-27T15:26:01.000120"
    );
}

BOOST_AUTO_TEST_CASE(CanonicalTextTakesTheFastPathAndMatchesBoost)
{
    std::mt19937_64 rng(67890);
    const int n = 200000;
    int matched = 0;
    for (int i = 0; i < n; ++i) {
        const std::string text = bpt::to_iso_extended_string(random_ptime(rng, i % 10 == 0));
        bpt::ptime fast(bpt::not_a_date_time);
        if (!parse_iso_timestamp_fast(text, fast) || fast != boost_parse(text)) {
            BOOST_FAIL("fast path failed or mismatched for " << text);
        }
        ++matched;
    }
    BOOST_CHECK_EQUAL(matched, n);
}

BOOST_AUTO_TEST_CASE(EdgeCasesMatchBoost)
{
    struct Case {
        const char* text;
        bool fast; // expected to take the fast path
    };
    const std::vector<Case> cases = {
        { "2015-01-27T15:26:01.123456", true },  // odin-data format
        { "2015-01-27T15:26:01", true },         // Python isoformat() when microseconds == 0
        { "2015-01-27T15:26:01.1", true },       // short fraction: 100000 us
        { "2016-02-29T00:00:00", true },         // leap day
        { "2015-01-27T15:26:01.123456789", false }, // Boost truncates extra digits
        { "2015-1-27T5:26:01", false },          // Boost accepts single-digit fields
        { "2015-01-27T25:00:00", false },        // Boost rolls hour 25 into the next day
        { "2015-01-27T15:26:61", false },        // ... and second 61 into the next minute
        { "2015-01-27T15:26:01.", false },       // Boost accepts a trailing dot
        { "2015-02-30T00:00:00", false },        // invalid date: rejected by both
        { "2015-01-27T15:26:01Z", false },       // time zones: rejected by both
        { "2015-01-27T15:26:01.123+01:00", false },
        { "1 Jan 1970 00:00:00", false },
        { "2015-01-27 15:26:01", false },
        { "20150127T152601", false },
        { "", false },
    };
    for (const auto& c : cases) {
        bpt::ptime fast(bpt::not_a_date_time);
        BOOST_TEST_CONTEXT(c.text)
        {
            BOOST_CHECK_EQUAL(parse_iso_timestamp_fast(c.text, fast), c.fast);
            BOOST_CHECK_EQUAL(parse_iso_timestamp(c.text), boost_parse(c.text));
        }
    }
}

BOOST_AUTO_TEST_CASE(MutatedInputsMatchBoost)
{
    // Randomly corrupt canonical timestamps and check the result always equals Boost's
    std::mt19937_64 rng(424242);
    const std::string alphabet = "0123456789-:T. Z+";
    std::uniform_int_distribution<std::size_t> pick(0, alphabet.size() - 1);
    int fast_count = 0;
    for (int i = 0; i < 100000; ++i) {
        std::string text = bpt::to_iso_extended_string(random_ptime(rng, i % 4 == 0));
        for (int k = 0, edits = 1 + static_cast<int>(rng() % 3); k < edits && !text.empty(); ++k) {
            const std::size_t pos = rng() % text.size(); // recomputed: the length changes
            switch (rng() % 3) {
            case 0:
                text[pos] = alphabet[pick(rng)];
                break;
            case 1:
                text.erase(pos, 1);
                break;
            default:
                text.insert(pos, 1, alphabet[pick(rng)]);
                break;
            }
        }
        bpt::ptime dummy;
        fast_count += parse_iso_timestamp_fast(text, dummy) ? 1 : 0;
        if (parse_iso_timestamp(text) != boost_parse(text)) {
            BOOST_FAIL("mismatch with Boost for '" << text << "'");
        }
    }
    BOOST_TEST_MESSAGE("Mutated inputs: " << fast_count << " of 100000 took the fast path, all matched Boost");
    BOOST_CHECK_GT(fast_count, 0); // the mutations exercise both paths
}

BOOST_AUTO_TEST_CASE(MessageRoundTripKeepsTimestamp)
{
    OdinData::IpcMessage msg(OdinData::IpcMessage::MsgTypeCmd, OdinData::IpcMessage::MsgValCmdStatus);
    OdinData::IpcMessage decoded(msg.encode());
    BOOST_CHECK_EQUAL(decoded.get_msg_timestamp(), msg.get_msg_timestamp());
    BOOST_CHECK(decoded.get_msg_timestamp() == bpt::to_iso_extended_string(boost_parse(msg.get_msg_timestamp())));
}

BOOST_AUTO_TEST_CASE(Speed)
{
    const bpt::ptime t(bg::date(2026, 12, 15), bpt::time_duration(10, 30, 0, 123456));
    const std::string text = "2026-12-15T10:30:00.123456";
    const int n = 200000;
    volatile std::size_t sink = 0;
    double boost_fmt = ns_per_call([&] { sink += bpt::to_iso_extended_string(t).size(); }, n);
    double fast_fmt = ns_per_call([&] { sink += format_iso_timestamp(t).size(); }, n);
    double boost_prs = ns_per_call([&] { sink += boost_parse(text).time_of_day().ticks(); }, n);
    double fast_prs = ns_per_call([&] { sink += parse_iso_timestamp(text).time_of_day().ticks(); }, n);
    BOOST_TEST_MESSAGE("Format: Boost " << boost_fmt << " ns, hand-written " << fast_fmt << " ns");
    BOOST_TEST_MESSAGE("Parse:  Boost " << boost_prs << " ns, hand-written " << fast_prs << " ns");
    BOOST_CHECK_LT(fast_fmt, boost_fmt);
    BOOST_CHECK_LT(fast_prs, boost_prs);
}

BOOST_AUTO_TEST_SUITE_END()
