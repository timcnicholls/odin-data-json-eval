/*
 * test_IpcMessage.cpp - unit tests for the Boost.JSON IpcMessage prototype
 *
 * Suite "Original" is a port of cpp/frameReceiver/test/IpcMessageUnitTest.cpp, adapted only
 * where the API deliberately changed (encode() returns std::string). The remaining suites
 * exercise the new behaviour and the differences from the RapidJSON implementation.
 */

#include <boost/test/unit_test.hpp>

#include <chrono>
#include <cstdint>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include <boost/json/parse.hpp>
#include <boost/json/serialize.hpp>

#include "IpcMessage.h"

using OdinData::IpcMessage;
using OdinData::IpcMessageException;
using json = IpcMessage::json;
namespace bj = boost::json;

namespace {

const char* const valid_msg_text = "{\"msg_type\":\"cmd\", "
                                   "\"msg_val\":\"status\", "
                                   "\"timestamp\" : \"2015-01-27T15:26:01.123456\", "
                                   "\"params\" : {"
                                   "    \"paramInt\" : 1234, "
                                   "    \"paramStr\" : \"testParam\", "
                                   "    \"paramDouble\" : 3.1415 "
                                   "  } "
                                   "}";

IpcMessage make_cmd()
{
    return IpcMessage(IpcMessage::MsgTypeCmd, IpcMessage::MsgValCmdConfigure);
}

} // namespace

// =============================================================================================
BOOST_AUTO_TEST_SUITE(Original)

BOOST_AUTO_TEST_CASE(ValidIpcMessageFromString)
{
    IpcMessage msg(valid_msg_text);

    BOOST_CHECK(msg.is_valid());
    BOOST_CHECK_EQUAL(msg.get_msg_type(), IpcMessage::MsgTypeCmd);
    BOOST_CHECK_EQUAL(msg.get_msg_val(), IpcMessage::MsgValCmdStatus);
    BOOST_CHECK_EQUAL(msg.get_msg_timestamp(), "2015-01-27T15:26:01.123456");
    struct tm timestamp_tm = msg.get_msg_datetime();
    BOOST_CHECK_EQUAL(asctime(&timestamp_tm), "Tue Jan 27 15:26:01 2015\n");

    BOOST_CHECK_EQUAL(msg.get_param<int>("paramInt"), 1234);
    BOOST_CHECK_EQUAL(msg.get_param<std::string>("paramStr"), "testParam");
    BOOST_CHECK_EQUAL(msg.get_param<double>("paramDouble"), 3.1415);

    BOOST_CHECK_THROW(msg.get_param<int>("missingParam"), IpcMessageException);
    BOOST_CHECK_EQUAL(msg.get_param<int>("missingParam", 90210), 90210);
}

BOOST_AUTO_TEST_CASE(EmptyIpcMessage)
{
    IpcMessage msg;
    BOOST_CHECK(!msg.is_valid());
}

BOOST_AUTO_TEST_CASE(CreateValidIpcMessageFromEmpty)
{
    IpcMessage msg;
    BOOST_CHECK(!msg.is_valid());
    msg.set_msg_type(IpcMessage::MsgTypeCmd);
    msg.set_msg_val(IpcMessage::MsgValCmdReset);
    BOOST_CHECK(msg.is_valid());
}

BOOST_AUTO_TEST_CASE(CreateAndModifyParametersInEmptyIpcMessage)
{
    IpcMessage msg;
    msg.set_param("paramInt", 1234);
    msg.set_param("paramInt2", 90210);
    msg.set_param("paramInt3", 4567);
    msg.set_param("paramStr", std::string("paramString"));

    BOOST_CHECK_EQUAL(msg.get_param<int>("paramInt"), 1234);
    BOOST_CHECK_EQUAL(msg.get_param<int>("paramInt2"), 90210);
    BOOST_CHECK_EQUAL(msg.get_param<int>("paramInt3"), 4567);
    BOOST_CHECK_EQUAL(msg.get_param<std::string>("paramStr"), "paramString");

    msg.set_param("paramInt2", 228724);
    msg.set_param("paramStr", std::string("another string"));
    BOOST_CHECK_EQUAL(msg.get_param<int>("paramInt2"), 228724);
    BOOST_CHECK_EQUAL(msg.get_param<std::string>("paramStr"), "another string");
}

BOOST_AUTO_TEST_CASE(UpdateParametersInExistingIpcMessage)
{
    IpcMessage msg1;
    msg1.set_param("paramInt", 1234);
    msg1.set_param("paramInt2", 90210);
    msg1.set_param("paramInt3", 4567);
    msg1.set_param("paramStr", std::string("paramString"));

    IpcMessage msg2;
    msg2.set_param("paramInt2", 90310);
    msg2.set_param("paramInt4", 42);
    msg2.set_param("paramStr", std::string("newParamStr"));
    msg2.set_param("paramStr2", std::string("paramStr2"));

    msg1.update(msg2);

    BOOST_CHECK_EQUAL(msg1.get_param<int>("paramInt"), 1234);
    BOOST_CHECK_EQUAL(msg1.get_param<int>("paramInt2"), 90310);
    BOOST_CHECK_EQUAL(msg1.get_param<int>("paramInt3"), 4567);
    BOOST_CHECK_EQUAL(msg1.get_param<int>("paramInt4"), 42);
    BOOST_CHECK_EQUAL(msg1.get_param<std::string>("paramStr"), "newParamStr");
    BOOST_CHECK_EQUAL(msg1.get_param<std::string>("paramStr2"), "paramStr2");
}

BOOST_AUTO_TEST_CASE(RoundTripFromEmptyIpcMessage)
{
    IpcMessage msg;
    msg.set_msg_type(IpcMessage::MsgTypeCmd);
    msg.set_msg_val(IpcMessage::MsgValCmdReset);
    msg.set_param("paramInt", 1234);
    msg.set_param("paramInt2", 90210);
    msg.set_param("paramInt3", 4567);
    msg.set_param("paramStr", std::string("paramString"));

    IpcMessage decoded(msg.encode());

    BOOST_CHECK_EQUAL(decoded.get_msg_type(), IpcMessage::MsgTypeCmd);
    BOOST_CHECK_EQUAL(decoded.get_msg_val(), IpcMessage::MsgValCmdReset);
    BOOST_CHECK_EQUAL(decoded.get_msg_timestamp(), msg.get_msg_timestamp());
    BOOST_CHECK_EQUAL(decoded.get_param<int>("paramInt"), 1234);
    BOOST_CHECK_EQUAL(decoded.get_param<int>("paramInt2"), 90210);
    BOOST_CHECK_EQUAL(decoded.get_param<int>("paramInt3"), 4567);
    BOOST_CHECK_EQUAL(decoded.get_param<std::string>("paramStr"), "paramString");
}

BOOST_AUTO_TEST_CASE(RoundTripFromEmptyIpcMessageComparison)
{
    IpcMessage msg;
    msg.set_msg_type(IpcMessage::MsgTypeCmd);
    msg.set_msg_val(IpcMessage::MsgValCmdReset);
    msg.set_param("paramInt", 1234);
    msg.set_param("paramStr", std::string("paramString"));

    IpcMessage decoded(msg.encode());
    BOOST_CHECK(decoded == msg);
    BOOST_CHECK(!(decoded != msg));
}

BOOST_AUTO_TEST_CASE(InvalidIpcMessageFromString)
{
    BOOST_CHECK_THROW(IpcMessage("{\"wibble\" : \"wobble\" \"shouldnt be here\"}"), IpcMessageException);
}

BOOST_AUTO_TEST_CASE(IllegalAttributesWithoutStrictValidation)
{
    IpcMessage bad_type(
        "{\"msg_type\":\"wrong\", \"msg_val\":\"status\", \"timestamp\" : \"2015-01-27T15:26:01.123456\" }", false
    );
    BOOST_CHECK(!bad_type.is_valid());

    IpcMessage bad_val(
        "{\"msg_type\":\"cmd\", \"msg_val\":\"wrong\", \"timestamp\" : \"2015-01-27T15:26:01.123456\" }", false
    );
    BOOST_CHECK(!bad_val.is_valid());

    IpcMessage bad_ts("{\"msg_type\":\"cmd\", \"msg_val\":\"status\", \"timestamp\" : \"1 Jan 1970 00:00:00\" }", false);
    BOOST_CHECK(!bad_ts.is_valid());
}

BOOST_AUTO_TEST_CASE(IllegalAttributesWithStrictValidation)
{
    BOOST_CHECK_THROW(
        IpcMessage(
            "{\"msg_type\":\"wrong\", \"msg_val\":\"status\", \"timestamp\" : \"2015-01-27T15:26:01.123456\" }", true
        ),
        IpcMessageException
    );
    BOOST_CHECK_THROW(
        IpcMessage(
            "{\"msg_type\":\"cmd\", \"msg_val\":\"wrong\", \"timestamp\" : \"2015-01-27T15:26:01.123456\" }", true
        ),
        IpcMessageException
    );
    BOOST_CHECK_THROW(
        IpcMessage("{\"msg_type\":\"cmd\", \"msg_val\":\"status\", \"timestamp\" : \"1 Jan 1970 00:00:00\" }", true),
        IpcMessageException
    );
}

BOOST_AUTO_TEST_CASE(MissingParamsIpcMessageFromStringStrictValidation)
{
    BOOST_CHECK_THROW(
        IpcMessage(
            "{\"msg_type\":\"cmd\", \"msg_val\":\"status\", \"timestamp\" : \"2015-01-27T15:26:01.123456\" }", true
        ),
        IpcMessageException
    );
}

BOOST_AUTO_TEST_CASE(TestIpcMessageCreationSpeed)
{
    using clock = std::chrono::steady_clock;
    const int num_loops = 10000;

    auto start = clock::now();
    BOOST_CHECK_NO_THROW(for (int i = 0; i < num_loops; i++) {
        IpcMessage msg(IpcMessage::MsgTypeCmd, IpcMessage::MsgValCmdStatus);
        msg.set_param<int>("loopParam", i);
        std::string encoded = msg.encode();
    });
    double secs = std::chrono::duration<double>(clock::now() - start).count();
    BOOST_TEST_MESSAGE(
        "Created and encoded " << num_loops << " IPC messages in " << secs << " secs, rate " << num_loops / secs
                               << " Hz"
    );

    start = clock::now();
    BOOST_CHECK_NO_THROW(for (int i = 0; i < num_loops; i++) {
        IpcMessage msg(valid_msg_text);
        msg.set_param<int>("loopParam", i);
    });
    secs = std::chrono::duration<double>(clock::now() - start).count();
    BOOST_TEST_MESSAGE(
        "Created and parsed " << num_loops << " IPC messages from string in " << secs << " secs, rate "
                              << num_loops / secs << " Hz"
    );
}

BOOST_AUTO_TEST_SUITE_END()

// =============================================================================================
BOOST_AUTO_TEST_SUITE(NestedParams)

BOOST_AUTO_TEST_CASE(SetCreatesIntermediateObjects)
{
    IpcMessage msg = make_cmd();
    msg.set_param("hdf/dataset/data/datatype", std::string("uint16"));
    msg.set_param("hdf/dataset/data/dims", std::vector<int> { 512, 1024 });
    msg.set_param("hdf/frames", 100);

    BOOST_CHECK(msg.has_param("hdf"));
    BOOST_CHECK(msg.has_param("hdf/dataset/data"));
    BOOST_CHECK(!msg.has_param("hdf/dataset/missing"));
    BOOST_CHECK_EQUAL(msg.get_param<std::string>("hdf/dataset/data/datatype"), "uint16");
    BOOST_CHECK_EQUAL(msg.get_param<int>("hdf/frames"), 100);

    std::vector<int> dims = msg.get_param<std::vector<int>>("hdf/dataset/data/dims");
    BOOST_CHECK_EQUAL(dims.size(), 2u);
    BOOST_CHECK_EQUAL(dims[1], 1024);

    BOOST_CHECK_EQUAL(
        msg.encode_params(), R"({"hdf":{"dataset":{"data":{"datatype":"uint16","dims":[512,1024]}},"frames":100}})"
    );
    BOOST_CHECK_EQUAL(msg.encode_params("hdf/dataset"), R"({"data":{"datatype":"uint16","dims":[512,1024]}})");
}

BOOST_AUTO_TEST_CASE(ArrayAppendSuffix)
{
    IpcMessage msg = make_cmd();
    msg.set_param("plugin/list[]", std::string("hdf"));
    msg.set_param("plugin/list[]", std::string("offset"));
    msg.set_param("top[]", 1);
    msg.set_param("top[]", 2);

    BOOST_CHECK_EQUAL(msg.encode_params(), R"({"plugin":{"list":["hdf","offset"]},"top":[1,2]})");

    // Appending replaces an existing non-array value (as the RapidJSON version did)
    msg.set_param("scalar", 5);
    msg.set_param("scalar[]", 6);
    BOOST_CHECK_EQUAL(msg.encode_params("scalar"), "[6]");
}

BOOST_AUTO_TEST_CASE(ArrayIndexOnRead)
{
    IpcMessage msg(bj::parse(R"({"rois": [{"x": 1, "y": 2}, {"x": 3, "y": 4}]})"));
    BOOST_CHECK_EQUAL(msg.get_param<int>("rois/1/x"), 3);
    BOOST_CHECK(msg.has_param("rois/0/y"));
    BOOST_CHECK(!msg.has_param("rois/2"));
    BOOST_CHECK(!msg.has_param("rois/99999999999999999999999")); // overflow, not an exception
    BOOST_CHECK(!msg.has_param("rois/x"));
}

BOOST_AUTO_TEST_CASE(GetDefaultSupportsPaths)
{
    // The RapidJSON default-value overload did not handle paths
    IpcMessage msg = make_cmd();
    msg.set_param("a/b", 7);
    BOOST_CHECK_EQUAL(msg.get_param<int>("a/b", -1), 7);
    BOOST_CHECK_EQUAL(msg.get_param<int>("a/c", -1), -1);
    BOOST_CHECK_EQUAL(msg.get_param<std::string>("x/y/z", std::string("dflt")), "dflt");
}

BOOST_AUTO_TEST_CASE(GetNodeReferenceAndCopy)
{
    IpcMessage msg = make_cmd();
    msg.set_param("cfg/a", 1);
    msg.set_param("cfg/b", std::string("two"));

    const json& ref = msg.get_param<const json&>("cfg");
    BOOST_CHECK(ref.is_object());
    BOOST_CHECK_EQUAL(ref.as_object().size(), 2u); // value is a variant: as_object() needed
    BOOST_CHECK_EQUAL(&ref, &msg.get_param_node("cfg")); // no copy

    json copy = msg.get_param<json>("cfg");
    BOOST_CHECK(copy == ref);
}

BOOST_AUTO_TEST_CASE(SetContainersAndJson)
{
    IpcMessage msg = make_cmd();
    msg.set_param("map", std::map<std::string, double> { { "gain", 1.5 }, { "offset", -2.0 } });
    msg.set_param("blob", bj::parse(R"({"nested": {"deep": [true, null]}})"));
    msg.set_param("literal", "string literal"); // const char[N]

    BOOST_CHECK_EQUAL(msg.get_param<double>("map/gain"), 1.5);
    BOOST_CHECK_EQUAL(msg.get_param<bool>("blob/nested/deep/0"), true);
    BOOST_CHECK(msg.get_param_node("blob/nested/deep/1").is_null());
    BOOST_CHECK_EQUAL(msg.get_param<std::string>("literal"), "string literal");

    auto as_map = msg.get_param<std::map<std::string, double>>("map");
    BOOST_CHECK_EQUAL(as_map.at("offset"), -2.0);
}

BOOST_AUTO_TEST_CASE(ParamNames)
{
    IpcMessage msg = make_cmd();
    msg.set_param("z", 1);
    msg.set_param("a/b", 2);
    msg.set_param("m", 3);
    std::vector<std::string> expected { "z", "a", "m" }; // insertion order (ordered_json)
    std::vector<std::string> names = msg.get_param_names();
    BOOST_CHECK_EQUAL_COLLECTIONS(names.begin(), names.end(), expected.begin(), expected.end());
}

BOOST_AUTO_TEST_SUITE_END()

// =============================================================================================
BOOST_AUTO_TEST_SUITE(Update)

BOOST_AUTO_TEST_CASE(UpdateFromMessageIsTopLevelReplace)
{
    IpcMessage msg1 = make_cmd();
    msg1.set_param("cfg/a", 1);
    msg1.set_param("cfg/b", 2);
    IpcMessage msg2 = make_cmd();
    msg2.set_param("cfg/b", 20);

    msg1.update(msg2);
    BOOST_CHECK(!msg1.has_param("cfg/a")); // whole "cfg" replaced
    BOOST_CHECK_EQUAL(msg1.get_param<int>("cfg/b"), 20);
}

BOOST_AUTO_TEST_CASE(UpdateFromJsonIsDeepMerge)
{
    IpcMessage msg = make_cmd();
    msg.set_param("cfg/a", 1);
    msg.set_param("cfg/b", 2);

    msg.update(bj::parse(R"({"cfg": {"b": 20, "c": 30}, "other": true})"));
    BOOST_CHECK_EQUAL(msg.get_param<int>("cfg/a"), 1);
    BOOST_CHECK_EQUAL(msg.get_param<int>("cfg/b"), 20);
    BOOST_CHECK_EQUAL(msg.get_param<int>("cfg/c"), 30);
    BOOST_CHECK_EQUAL(msg.get_param<bool>("other"), true);
}

BOOST_AUTO_TEST_CASE(UpdateWithPrefix)
{
    IpcMessage msg = make_cmd();
    msg.set_param("plugin/hdf/frames", 10);

    msg.update(bj::parse(R"({"frames": 20, "path": "/tmp"})"), "plugin/hdf");
    BOOST_CHECK_EQUAL(msg.get_param<int>("plugin/hdf/frames"), 20);
    BOOST_CHECK_EQUAL(msg.get_param<std::string>("plugin/hdf/path"), "/tmp");

    msg.update(json(42), "plugin/new/value"); // scalar with prefix = set_param
    BOOST_CHECK_EQUAL(msg.get_param<int>("plugin/new/value"), 42);

    BOOST_CHECK_THROW(msg.update(json(1)), IpcMessageException); // scalar, no prefix
}

BOOST_AUTO_TEST_SUITE_END()

// =============================================================================================
BOOST_AUTO_TEST_SUITE(TypeChecking)

BOOST_AUTO_TEST_CASE(WrongTypeThrows)
{
    IpcMessage msg(valid_msg_text);
    BOOST_CHECK_THROW(msg.get_param<std::string>("paramInt"), IpcMessageException);
    BOOST_CHECK_THROW(msg.get_param<int>("paramStr"), IpcMessageException);
    BOOST_CHECK_THROW(msg.get_param<bool>("paramInt"), IpcMessageException);
    // Present but wrong type throws even when a default is supplied (as before)
    BOOST_CHECK_THROW(msg.get_param<int>("paramStr", 0), IpcMessageException);
}

BOOST_AUTO_TEST_CASE(IntegerRangeAndSignChecks)
{
    IpcMessage msg = make_cmd();
    msg.set_param("neg", -1);
    msg.set_param("frac", 3.7);
    msg.set_param("big", std::uint64_t(1) << 40);
    msg.set_param("pos_signed", 5); // stored as a signed integer internally

    BOOST_CHECK_THROW(msg.get_param<unsigned int>("neg"), IpcMessageException);
    BOOST_CHECK_THROW(msg.get_param<int>("frac"), IpcMessageException);
    BOOST_CHECK_THROW(msg.get_param<int>("big"), IpcMessageException);
    BOOST_CHECK_EQUAL(msg.get_param<std::uint64_t>("big"), std::uint64_t(1) << 40);
    BOOST_CHECK_EQUAL(msg.get_param<unsigned int>("pos_signed"), 5u);
    BOOST_CHECK_EQUAL(msg.get_param<std::int64_t>("neg"), -1);

    // Integers are accepted as doubles (as RapidJSON's GetDouble did)
    BOOST_CHECK_EQUAL(msg.get_param<double>("pos_signed"), 5.0);
}

BOOST_AUTO_TEST_CASE(ContainerElementsAreChecked)
{
    // Boost.JSON checks exactness for container elements too (nlohmann silently truncates)
    IpcMessage msg(bj::parse(R"({"v": [1.9, -1], "u": [1, -1]})"));
    BOOST_CHECK_THROW(msg.get_param<std::vector<int>>("v"), IpcMessageException);
    BOOST_CHECK_THROW(msg.get_param<std::vector<unsigned int>>("u"), IpcMessageException);
}

BOOST_AUTO_TEST_CASE(IntegralDoubleAcceptedAsInteger)
{
    // Behaviour difference: Boost.JSON converts exactly-integral doubles to integers,
    // where RapidJSON's GetInt() on a double asserted (and so threw)
    IpcMessage msg = make_cmd();
    msg.set_param("whole", 5.0);
    BOOST_CHECK_EQUAL(msg.get_param<int>("whole"), 5);
}

BOOST_AUTO_TEST_SUITE_END()

// =============================================================================================
BOOST_AUTO_TEST_SUITE(PathValidation)

BOOST_AUTO_TEST_CASE(MalformedSetPaths)
{
    IpcMessage msg = make_cmd();
    BOOST_CHECK_THROW(msg.set_param("", 1), IpcMessageException);
    BOOST_CHECK_THROW(msg.set_param("a//b", 1), IpcMessageException);
    BOOST_CHECK_THROW(msg.set_param("/a", 1), IpcMessageException);
    BOOST_CHECK_THROW(msg.set_param("a/", 1), IpcMessageException);
    BOOST_CHECK_THROW(msg.set_param("a[]/b", 1), IpcMessageException); // suffix only on last
    BOOST_CHECK_THROW(msg.set_param("[]", 1), IpcMessageException);
    BOOST_CHECK_EQUAL(msg.encode_params(), "{}");
}

BOOST_AUTO_TEST_CASE(SetThroughScalarFailsWithoutSideEffects)
{
    IpcMessage msg = make_cmd();
    msg.set_param("a/b", 1);
    std::string before = msg.encode_params();
    BOOST_CHECK_THROW(msg.set_param("a/b/c/d", 2), IpcMessageException);
    BOOST_CHECK_EQUAL(msg.encode_params(), before);
}

BOOST_AUTO_TEST_CASE(KeysThatLookLikeIndicesOrPointerEscapes)
{
    // A key of "0" creates an object member (json_pointer would have created an array),
    // and '~' needs no escaping (json_pointer would treat it as an escape).
    IpcMessage msg = make_cmd();
    msg.set_param("chan/0", 10);
    msg.set_param("odd~key/x", 1);
    BOOST_CHECK(msg.get_param_node("chan").is_object());
    BOOST_CHECK_EQUAL(msg.get_param<int>("chan/0"), 10);
    BOOST_CHECK_EQUAL(msg.get_param<int>("odd~key/x"), 1);
}

BOOST_AUTO_TEST_SUITE_END()

// =============================================================================================
BOOST_AUTO_TEST_SUITE(Encoding)

BOOST_AUTO_TEST_CASE(HeaderFieldsOnlyMaterialisedOnEncode)
{
    IpcMessage msg(IpcMessage::MsgTypeAck, IpcMessage::MsgValCmdConfigure);
    msg.set_msg_id(42);
    msg.set_param("x", 1);

    json doc = bj::parse(msg.encode());
    BOOST_CHECK_EQUAL(bj::value_to<std::string>(doc.at("msg_type")), "ack");
    BOOST_CHECK_EQUAL(bj::value_to<std::string>(doc.at("msg_val")), "configure");
    BOOST_CHECK_EQUAL(bj::value_to<unsigned int>(doc.at("id")), 42u);
    BOOST_CHECK_EQUAL(bj::value_to<std::string>(doc.at("timestamp")), msg.get_msg_timestamp());

    // Params block contains only parameters, never header attributes
    BOOST_CHECK_EQUAL(msg.encode_params(), R"({"x":1})");
    BOOST_CHECK_EQUAL(msg.get_param_names().size(), 1u);
}

BOOST_AUTO_TEST_CASE(EncodeIsRepeatableAndConst)
{
    const IpcMessage msg = make_cmd();
    std::string first = msg.encode();
    std::string second = msg.encode();
    BOOST_CHECK_EQUAL(first, second);

    std::ostringstream os;
    os << msg;
    BOOST_CHECK_EQUAL(os.str(), first);
}

BOOST_AUTO_TEST_CASE(IdParsing)
{
    const std::string base = R"("msg_type":"cmd","msg_val":"status","timestamp":"2015-01-27T15:26:01.123456","params":{})";
    BOOST_CHECK_EQUAL(IpcMessage("{" + base + ",\"id\":7}").get_msg_id(), 7u);
    BOOST_CHECK_EQUAL(IpcMessage("{" + base + "}").get_msg_id(), 0u); // optional
    BOOST_CHECK_THROW(IpcMessage("{" + base + ",\"id\":-1}"), IpcMessageException);
    BOOST_CHECK_THROW(IpcMessage("{" + base + ",\"id\":\"7\"}"), IpcMessageException);
    BOOST_CHECK_THROW(IpcMessage("{" + base + ",\"id\":4294967296}"), IpcMessageException);
    BOOST_CHECK_EQUAL(IpcMessage("{" + base + ",\"id\":-1}", false).get_msg_id(), 0u);
}

BOOST_AUTO_TEST_CASE(InvalidUtf8PassesEncodeButFailsParse)
{
    // Like RapidJSON, the serializer passes invalid UTF-8 through unchecked; but the parser
    // validates it, so the receiving side rejects the message
    IpcMessage msg = make_cmd();
    msg.set_param("bad", std::string("\xff\xfe"));
    std::string encoded;
    BOOST_CHECK_NO_THROW(encoded = msg.encode());
    BOOST_CHECK_THROW(IpcMessage { encoded }, IpcMessageException);
}

BOOST_AUTO_TEST_CASE(DoubleFormatting)
{
    // Wire-format difference: Boost.JSON always writes doubles in exponent form. Valid JSON
    // (Python's json module reads it fine) but changes the text compared to RapidJSON.
    IpcMessage msg = make_cmd();
    msg.set_param("gain", 1.5);
    msg.set_param("pi", 3.1415);
    BOOST_CHECK_EQUAL(msg.encode_params(), R"({"gain":1.5E0,"pi":3.1415E0})");

    IpcMessage decoded(msg.encode());
    BOOST_CHECK_EQUAL(decoded.get_param<double>("pi"), 3.1415);
}

BOOST_AUTO_TEST_CASE(ParseErrorReportsOffset)
{
    try {
        IpcMessage msg("{\"a\": 1 \"b\": 2}");
        BOOST_FAIL("expected exception");
    } catch (const IpcMessageException& e) {
        BOOST_TEST_MESSAGE("Parse error: " << e.what());
        BOOST_CHECK(std::string(e.what()).find("offset 8") != std::string::npos);
    }
}

BOOST_AUTO_TEST_CASE(NonObjectInputs)
{
    BOOST_CHECK_THROW(IpcMessage("[1, 2, 3]"), IpcMessageException);
    BOOST_CHECK_THROW(IpcMessage(""), IpcMessageException);
    BOOST_CHECK_THROW(IpcMessage(static_cast<const char*>(nullptr)), IpcMessageException);
    BOOST_CHECK_THROW(IpcMessage(bj::array()), IpcMessageException);
    BOOST_CHECK_THROW(IpcMessage(json(5)), IpcMessageException);
}

BOOST_AUTO_TEST_CASE(EqualityIgnoresKeyOrderIdAndTimestamp)
{
    IpcMessage a(bj::parse(R"({"x": 1, "y": {"p": 1, "q": 2}})"), IpcMessage::MsgTypeCmd, IpcMessage::MsgValCmdReset);
    IpcMessage b(bj::parse(R"({"y": {"q": 2, "p": 1}, "x": 1.0})"), IpcMessage::MsgTypeCmd, IpcMessage::MsgValCmdReset);
    b.set_msg_id(99);
    BOOST_CHECK(a == b);

    b.set_param("y/q", 3);
    BOOST_CHECK(a != b);
}

BOOST_AUTO_TEST_CASE(NackSetsTypeAndError)
{
    IpcMessage msg = make_cmd();
    msg.set_nack("something failed");
    BOOST_CHECK_EQUAL(msg.get_msg_type(), IpcMessage::MsgTypeNack);
    BOOST_CHECK_EQUAL(msg.get_param<std::string>("error"), "something failed");
}

BOOST_AUTO_TEST_CASE(EnumStringMappings)
{
    BOOST_CHECK_EQUAL(IpcMessage::valid_msg_val("request_buffer_precharge"), IpcMessage::MsgValCmdBufferPrechargeRequest);
    BOOST_CHECK_EQUAL(IpcMessage::valid_msg_val(IpcMessage::MsgValNotifyStatus), "notify_status");
    BOOST_CHECK_EQUAL(IpcMessage::valid_msg_type("bogus"), IpcMessage::MsgTypeIllegal);
    BOOST_CHECK_EQUAL(IpcMessage::valid_msg_type(IpcMessage::MsgTypeIllegal), "illegal");
}

BOOST_AUTO_TEST_SUITE_END()
