/*
 * test_Backend.cpp - behaviour that must be identical whichever JSON backend is built
 *
 * Boost.JSON and RapidJSON differ in several ways out of the box. Each test pins down one of
 * them; both backends must pass the same assertions. The only intended difference is how a
 * double is written as text, which is checked per backend at the end.
 */

#include <boost/test/unit_test.hpp>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <random>
#include <string>
#include <vector>

#include "IpcMessage.h"
#include "ParamTreeJson.h"

using OdinData::IpcMessage;
using OdinData::IpcMessageException;
using OdinData::ParamTree;
using OdinData::ParamTreeException;
using OdinData::params_from_json;
using OdinData::params_to_json;
using Kind = ParamTree::Kind;

BOOST_AUTO_TEST_SUITE(BackendParity)

BOOST_AUTO_TEST_CASE(KindIsDefinedByValue)
{
    // RapidJSON cannot distinguish an unsigned value that fits in int64 from a signed one, so
    // kind is defined by value on both backends
    ParamTree tree;
    tree.set("small_unsigned", std::uint64_t(5));
    tree.set("large_unsigned", std::uint64_t(1) << 63);
    tree.set("negative", -5);
    BOOST_CHECK(tree.kind("small_unsigned") == Kind::Int);
    BOOST_CHECK(tree.kind("large_unsigned") == Kind::UInt);
    BOOST_CHECK(tree.kind("negative") == Kind::Int);

    ParamTree parsed = params_from_json(R"({"a":5,"b":18446744073709551615,"c":18446744073709551616,"d":-9223372036854775809})");
    BOOST_CHECK(parsed.kind("a") == Kind::Int);
    BOOST_CHECK(parsed.kind("b") == Kind::UInt);
    BOOST_CHECK(parsed.kind("c") == Kind::Double); // beyond uint64
    BOOST_CHECK(parsed.kind("d") == Kind::Double); // beyond int64
}

BOOST_AUTO_TEST_CASE(NonFiniteValuesAreRejected)
{
    ParamTree tree;
    tree.set("x", 1.0);
    BOOST_CHECK_THROW(tree.set("x", std::numeric_limits<double>::quiet_NaN()), ParamTreeException);
    BOOST_CHECK_THROW(tree.set("y", std::numeric_limits<double>::infinity()), ParamTreeException);
    BOOST_CHECK_THROW(tree.set("z", -std::numeric_limits<float>::infinity()), ParamTreeException);
    BOOST_CHECK_THROW(tree.set("v", std::vector<double> { 1.0, NAN }), ParamTreeException);
    BOOST_CHECK_THROW(ParamTree::from(NAN), ParamTreeException);
    BOOST_CHECK_EQUAL(tree.get<double>("x"), 1.0); // unchanged by the failed calls
    BOOST_CHECK_EQUAL(tree.size(), 1u);
}

BOOST_AUTO_TEST_CASE(DuplicateKeysLastValueWinsInFirstPosition)
{
    ParamTree tree = params_from_json(R"({"a":1,"b":0,"a":2})");
    BOOST_CHECK((tree.names() == std::vector<std::string> { "a", "b" }));
    BOOST_CHECK_EQUAL(tree.get<int>("a"), 2);

    // Duplicate objects are replaced, not merged
    ParamTree nested = params_from_json(R"({"x":{"a":1,"a":{"q":1}},"x":{"b":2}})");
    BOOST_CHECK_EQUAL(params_to_json(nested), R"({"x":{"b":2}})");

    IpcMessage msg(R"({"msg_type":"cmd","msg_val":"status","timestamp":"2015-01-27T15:26:01.123456",)"
                   R"("params":{"k":1,"k":2}})");
    BOOST_CHECK_EQUAL(msg.get_param<int>("k"), 2);
    BOOST_CHECK_EQUAL(msg.get_param_names().size(), 1u);
}

BOOST_AUTO_TEST_CASE(InvalidUtf8IsRejectedOnParse)
{
    BOOST_CHECK_THROW(params_from_json("\"\xff\""), ParamTreeException);
    BOOST_CHECK_THROW(params_from_json("{\"a\":\"\xc3\x28\"}"), ParamTreeException);
    BOOST_CHECK_THROW(
        IpcMessage("{\"msg_type\":\"cmd\",\"msg_val\":\"status\",\"timestamp\":\"2015-01-27T15:26:01\",\"params\":{\"s\":\"\xff\"}}"),
        IpcMessageException
    );
    BOOST_CHECK_EQUAL(params_from_json("\"caf\xc3\xa9\"").get<std::string>(""), "caf\xc3\xa9"); // valid UTF-8
}

BOOST_AUTO_TEST_CASE(NumericConversionRules)
{
    // The rules Boost.JSON's value_to applies; the RapidJSON backend must match them
    auto tree = params_from_json(R"({
        "three": 3.0, "three_half": 3.5, "huge": 1e20, "neg_zero": -0.0, "two_31": 2147483648.0,
        "minus_one": -1, "two_32": 4294967296.0, "two_63": 9223372036854775808, "two_63_d": 9.223372036854776e18,
        "two_64_d": 1.8446744073709552e19, "ten_19_d": 1e19, "tenth": 0.1, "big_d": 1e300,
        "int64_max": 9223372036854775807, "uint64_max": 18446744073709551615, "t": true,
        "forty_k": 40000, "ushort_max_d": 65535.0, "five": 5, "text": "x"
    })");

    BOOST_CHECK_EQUAL(tree.get<int>("three"), 3);           // integral double accepted
    BOOST_CHECK_THROW(tree.get<int>("three_half"), ParamTreeException);
    BOOST_CHECK_THROW(tree.get<int>("huge"), ParamTreeException);
    BOOST_CHECK_EQUAL(tree.get<int>("neg_zero"), 0);
    BOOST_CHECK_THROW(tree.get<int>("two_31"), ParamTreeException);
    BOOST_CHECK_THROW(tree.get<int>("t"), ParamTreeException);
    BOOST_CHECK_THROW(tree.get<unsigned int>("minus_one"), ParamTreeException);
    BOOST_CHECK_EQUAL(tree.get<unsigned int>("neg_zero"), 0u);
    BOOST_CHECK_THROW(tree.get<unsigned int>("two_32"), ParamTreeException);
    BOOST_CHECK_THROW(tree.get<std::int64_t>("two_63"), ParamTreeException);
    BOOST_CHECK_THROW(tree.get<std::int64_t>("two_63_d"), ParamTreeException);
    BOOST_CHECK_THROW(tree.get<std::uint64_t>("two_64_d"), ParamTreeException);
    BOOST_CHECK_EQUAL(tree.get<std::uint64_t>("ten_19_d"), 10000000000000000000ull);
    BOOST_CHECK_EQUAL(tree.get<std::uint64_t>("uint64_max"), std::numeric_limits<std::uint64_t>::max());
    BOOST_CHECK_THROW(tree.get<short>("forty_k"), ParamTreeException);
    BOOST_CHECK_EQUAL(tree.get<unsigned short>("ushort_max_d"), 65535);

    // Conversions to floating point are not range checked
    BOOST_CHECK_EQUAL(tree.get<float>("tenth"), 0.1f);
    BOOST_CHECK(std::isinf(tree.get<float>("big_d")));
    BOOST_CHECK_EQUAL(tree.get<double>("int64_max"), 9223372036854775807.0);
    BOOST_CHECK_EQUAL(tree.get<double>("uint64_max"), 18446744073709551615.0);
    BOOST_CHECK_EQUAL(tree.get<double>("five"), 5.0);

    // No conversion between kinds
    BOOST_CHECK_THROW(tree.get<double>("t"), ParamTreeException);
    BOOST_CHECK_THROW(tree.get<bool>("five"), ParamTreeException);
    BOOST_CHECK_THROW(tree.get<std::string>("five"), ParamTreeException);
    BOOST_CHECK_THROW(tree.get<int>("text"), ParamTreeException);

    // Elements of vectors follow the same rules
    tree.set("list", std::vector<double> { 1.0, 2.5 });
    BOOST_CHECK_THROW(tree.get<std::vector<int>>("list"), ParamTreeException);
}

BOOST_AUTO_TEST_CASE(DoublesRoundTripExactly)
{
    // Needs precise number parsing on both backends: in their default modes Boost.JSON and
    // RapidJSON return a value one unit in the last place out for 10-35% of doubles
    std::mt19937_64 rng(2026);
    int checked = 0;
    for (int i = 0; i < 100000; ++i) {
        std::uint64_t bits = rng();
        double d;
        std::memcpy(&d, &bits, sizeof d);
        if (!std::isfinite(d)) continue;
        ParamTree tree;
        tree.set("d", d);
        double back = params_from_json(params_to_json(tree)).get<double>("d");
        if (back != d) {
            BOOST_FAIL("double did not round trip: " << params_to_json(tree));
        }
        ++checked;
    }
    BOOST_CHECK_GT(checked, 99000);

    // Decimal text is parsed to the nearest double
    ParamTree literals = params_from_json(
        R"({"a":0.1,"b":1.7976931348623157e308,"c":5e-324,"d":2.2250738585072011e-308,"e":0.30000000000000004})"
    );
    BOOST_CHECK_EQUAL(literals.get<double>("a"), 0.1);
    BOOST_CHECK_EQUAL(literals.get<double>("b"), 1.7976931348623157e308);
    BOOST_CHECK_EQUAL(literals.get<double>("c"), 5e-324);
    BOOST_CHECK_EQUAL(literals.get<double>("d"), 2.2250738585072011e-308);
    BOOST_CHECK_EQUAL(literals.get<double>("e"), 0.30000000000000004);
}

BOOST_AUTO_TEST_CASE(EraseKeepsMemberOrder)
{
    ParamTree tree = params_from_json(R"({"a":1,"b":2,"c":3,"d":4})");
    BOOST_CHECK(tree.erase("b"));
    BOOST_CHECK((tree.names() == std::vector<std::string> { "a", "c", "d" }));
}

BOOST_AUTO_TEST_CASE(SameTextForEverythingExceptDoubles)
{
    ParamTree tree;
    tree.set("s", std::string("q\"b\\s\n\t\x01/caf\xc3\xa9"));
    tree.set("i", std::numeric_limits<std::int64_t>::min());
    tree.set("u", std::numeric_limits<std::uint64_t>::max());
    tree.set("b", false);
    tree.set("l", std::vector<int> { 1, -2 });
    tree.set("e", std::vector<std::string> {});
    tree.set("o", ParamTree());
    BOOST_CHECK_EQUAL(
        params_to_json(tree),
        "{\"s\":\"q\\\"b\\\\s\\n\\t\\u0001/caf\xc3\xa9\",\"i\":-9223372036854775808,\"u\":18446744073709551615,"
        "\"b\":false,\"l\":[1,-2],\"e\":[],\"o\":{}}"
    );
}

BOOST_AUTO_TEST_CASE(ParseErrorsReportAnOffset)
{
    for (const char* bad : { R"({"a":1,})", R"([1,2)", "nul", "" }) {
        try {
            params_from_json(bad);
            BOOST_ERROR("expected a parse error for '" << bad << "'");
        } catch (const ParamTreeException& e) {
            BOOST_CHECK(std::string(e.what()).find("offset") != std::string::npos);
        }
    }
}

BOOST_AUTO_TEST_CASE(DoubleTextDiffersByBackend)
{
    // The one intended difference: both are valid JSON and parse back to the same value
    ParamTree tree;
    tree.set("gain", 2.5);
    tree.set("tiny", 1e-7);
    tree.set("neg_zero", -0.0);
#if defined(PARAMTREE_BACKEND_BOOSTJSON)
    BOOST_CHECK_EQUAL(params_to_json(tree), R"({"gain":2.5E0,"tiny":1E-7,"neg_zero":-0E0})");
#elif defined(PARAMTREE_BACKEND_RAPIDJSON)
    BOOST_CHECK_EQUAL(params_to_json(tree), R"({"gain":2.5,"tiny":1e-7,"neg_zero":-0.0})");
#else
#error "Unknown backend"
#endif
    BOOST_CHECK(params_from_json(params_to_json(tree)) == tree);
}

BOOST_AUTO_TEST_CASE(ControlCharacterHexCaseDiffersByBackend)
{
    // Control characters without a short escape: RapidJSON's hex digits are hard-coded upper case
    ParamTree tree;
    tree.set("s", std::string("\x1f"));
#if defined(PARAMTREE_BACKEND_BOOSTJSON)
    BOOST_CHECK_EQUAL(params_to_json(tree), R"({"s":"\u001f"})");
#else
    BOOST_CHECK_EQUAL(params_to_json(tree), R"({"s":"\u001F"})");
#endif
    BOOST_CHECK(params_from_json(params_to_json(tree)) == tree);
}

BOOST_AUTO_TEST_SUITE_END()
