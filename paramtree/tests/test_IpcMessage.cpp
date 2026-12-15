/*
 * test_IpcMessage.cpp - unit tests for the ParamTree-based IpcMessage
 *
 * Suite "Original" is reused unchanged from the earlier prototypes (itself a port of
 * cpp/frameReceiver/test/IpcMessageUnitTest.cpp). Suite "ParamTreeMessage" covers the
 * ParamTree-specific API.
 */

#include <boost/test/unit_test.hpp>

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

#include "IpcMessage.h"
#include "ParamTreeJson.h"

using OdinData::IpcMessage;
using OdinData::IpcMessageException;
using OdinData::ParamTree;
using OdinData::params_from_json;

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
BOOST_AUTO_TEST_SUITE(ParamTreeMessage)

BOOST_AUTO_TEST_CASE(SubtreeRoundTripsThroughMessage)
{
    IpcMessage msg(IpcMessage::MsgTypeCmd, IpcMessage::MsgValCmdConfigure);
    msg.set_param("hdf/file/path", "/data");
    msg.set_param("hdf/frames", 100);

    ParamTree hdf = msg.get_param<ParamTree>("hdf");
    BOOST_CHECK_EQUAL(hdf.get<int>("frames"), 100);

    IpcMessage sub(hdf, IpcMessage::MsgTypeCmd, IpcMessage::MsgValCmdConfigure);
    BOOST_CHECK_EQUAL(sub.get_param<std::string>("file/path"), "/data");
    BOOST_CHECK_THROW(IpcMessage(ParamTree::from(5)), IpcMessageException); // params must be an object
}

BOOST_AUTO_TEST_CASE(UpdateFromTreeIsDeepMergeWithPrefix)
{
    IpcMessage msg;
    msg.set_param("a/x", 1);
    msg.set_param("a/y", 2);
    msg.update(params_from_json(R"({"a":{"y":20},"b":3})"));
    BOOST_CHECK_EQUAL(msg.get_param<int>("a/x"), 1);
    BOOST_CHECK_EQUAL(msg.get_param<int>("a/y"), 20);
    BOOST_CHECK_EQUAL(msg.get_param<int>("b"), 3);

    msg.update(params_from_json(R"({"k":1})"), "plugin");
    BOOST_CHECK_EQUAL(msg.get_param<int>("plugin/k"), 1);
    BOOST_CHECK_THROW(msg.update(ParamTree::from(1)), IpcMessageException);
}

BOOST_AUTO_TEST_CASE(EncodedMessageHasHeaderAndParams)
{
    IpcMessage msg(IpcMessage::MsgTypeNotify, IpcMessage::MsgValNotifyFrameReady);
    msg.set_msg_id(7);
    msg.set_param("frame", std::uint64_t(12345));
    msg.set_param("buffer_id", 3);

    ParamTree doc = params_from_json(msg.encode());
    BOOST_CHECK_EQUAL(doc.get<std::string>("msg_type"), "notify");
    BOOST_CHECK_EQUAL(doc.get<std::string>("msg_val"), "frame_ready");
    BOOST_CHECK_EQUAL(doc.get<std::string>("timestamp"), msg.get_msg_timestamp());
    BOOST_CHECK_EQUAL(doc.get<unsigned int>("id"), 7u);
    BOOST_CHECK_EQUAL(doc.get<std::uint64_t>("params/frame"), 12345u);

    IpcMessage decoded(msg.encode());
    BOOST_CHECK(decoded == msg);
    BOOST_CHECK_EQUAL(decoded.get_msg_id(), 7u);
}

BOOST_AUTO_TEST_CASE(EncodeParamsAtPath)
{
    IpcMessage msg;
    msg.set_param("a/b", 1);
    BOOST_CHECK_EQUAL(msg.encode_params(), R"({"a":{"b":1}})");
    BOOST_CHECK_EQUAL(msg.encode_params("a"), R"({"b":1})");
    BOOST_CHECK_EQUAL(msg.encode_params("a/b"), "1");
    msg.set_param("list[]", "x");
    msg.set_param("list[]", "y");
    BOOST_CHECK_EQUAL(msg.encode_params("list/1"), R"("y")");
    BOOST_CHECK_THROW((void)msg.encode_params("missing"), IpcMessageException);
}

BOOST_AUTO_TEST_CASE(ErrorsAreIpcMessageExceptions)
{
    IpcMessage msg;
    msg.set_param("s", "text");
    BOOST_CHECK_THROW(msg.get_param<int>("s"), IpcMessageException);
    BOOST_CHECK_THROW(msg.set_param("s/child", 1), IpcMessageException);
    BOOST_CHECK_THROW(IpcMessage("{not json"), IpcMessageException);
}

BOOST_AUTO_TEST_SUITE_END()
