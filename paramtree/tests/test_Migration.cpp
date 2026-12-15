/*
 * test_Migration.cpp - how each RapidJSON usage pattern in odin-data maps onto ParamTree
 *
 * Each test case reproduces one pattern found outside IpcMessage and ParamContainer. The
 * original RapidJSON code is quoted in a comment, followed by the library-neutral equivalent.
 */

#include <boost/test/unit_test.hpp>

#include <cstdint>
#include <string>
#include <vector>

#include "IpcMessage.h"
#include "ParamTreeJson.h"

using OdinData::IpcMessage;
using OdinData::ParamTree;
using OdinData::params_from_json;
using OdinData::params_to_json;

namespace {

IpcMessage configure_msg(const char* params_json)
{
    return IpcMessage(params_from_json(params_json), IpcMessage::MsgTypeCmd, IpcMessage::MsgValCmdConfigure);
}

} // namespace

BOOST_AUTO_TEST_SUITE(Migration)

// FileWriterPlugin.cpp:340, FrameProcessorController.cpp:418-688, ParameterAdjustmentPlugin.cpp:91,
// FrameReceiverController.cpp:428 (17 sites)
BOOST_AUTO_TEST_CASE(SubMessageFromSubtree)
{
    IpcMessage config = configure_msg(R"({"file": {"path": "/data", "prefix": "scan"}})");

    // Before: OdinData::IpcMessage fileConfig(config.get_param<const rapidjson::Value&>("file"));
    IpcMessage fileConfig(config.get_param<ParamTree>("file"));

    BOOST_CHECK_EQUAL(fileConfig.get_param<std::string>("path"), "/data");
}

// FileWriterPlugin.cpp:357-365: iterate datasets by name, building a sub-message for each
BOOST_AUTO_TEST_CASE(IterateNamedSubtrees)
{
    IpcMessage config = configure_msg(R"({"dataset": {"data": {"datatype": "uint16"}, "sum": {"datatype": "uint64"}}})");

    // Before: IpcMessage dataset_config(config.get_param<const rapidjson::Value&>("dataset"));
    //         for (name : dataset_config.get_param_names())
    //             IpcMessage dsetConfig(dataset_config.get_param<const rapidjson::Value&>(name));
    ParamTree datasets = config.get_param<ParamTree>("dataset");
    std::vector<std::string> types;
    for (const std::string& name : datasets.names()) {
        IpcMessage dsetConfig(datasets.subtree(name));
        types.push_back(dsetConfig.get_param<std::string>("datatype"));
    }
    BOOST_CHECK((types == std::vector<std::string> { "uint16", "uint64" }));
}

// FileWriterPlugin.cpp:746-772 (dims, chunks), GapFillPlugin.cpp:210-260 (6 sites)
BOOST_AUTO_TEST_CASE(ReadArrayIntoVector)
{
    IpcMessage config = configure_msg(R"({"dims": [2048, 2048], "grid_size": [2, 4]})");

    // Before: const rapidjson::Value& val = config.get_param<const rapidjson::Value&>("dims");
    //         std::vector<hsize_t> dims; for (SizeType i = 0; i < val.Size(); i++) dims.push_back(val[i].GetUint64());
    auto dims = config.get_param<std::vector<unsigned long long>>("dims"); // hsize_t
    auto grid = config.get_param<std::vector<int>>("grid_size");

    BOOST_CHECK_EQUAL(dims.size(), 2u);
    BOOST_CHECK_EQUAL(dims[1], 2048u);
    BOOST_CHECK_EQUAL(grid[1], 4);
}

// FrameReceiverController.cpp:1020
BOOST_AUTO_TEST_CASE(CopySubtreeBetweenMessages)
{
    IpcMessage rx_thread_status = configure_msg(R"({"decoder": {"name": "DummyUDP", "packets_lost": 0}})");
    IpcMessage status_reply(IpcMessage::MsgTypeAck, IpcMessage::MsgValCmdStatus);

    // Before: status_reply.set_param("decoder", rx_thread_status_->get_param<const rapidjson::Value&>("decoder"));
    status_reply.set_param("decoder", rx_thread_status.get_param<ParamTree>("decoder"));

    BOOST_CHECK_EQUAL(status_reply.get_param<std::string>("decoder/name"), "DummyUDP");
}

// ParameterPublishPlugin.cpp:106
BOOST_AUTO_TEST_CASE(ScalarThroughRawValue)
{
    IpcMessage config = configure_msg(R"({"add_parameter": "frame_count"})");

    // Before: config.get_param<const rapidjson::Value&>("add_parameter").GetString()
    BOOST_CHECK_EQUAL(config.get_param<std::string>("add_parameter"), "frame_count");
}

// FrameProcessorController.cpp:446-451 (store a configuration as text) and 469-480 (execute it)
BOOST_AUTO_TEST_CASE(StoreAndExecuteConfigurationArray)
{
    IpcMessage store = configure_msg(R"({"index": "cfg1", "value": [{"hdf": {"frames": 10}}, {"hdf": {"write": true}}]})");

    // Before: Writer<StringBuffer> writer(buffer); json_value.Accept(writer); stored = buffer.GetString();
    std::string stored = store.encode_params("value");

    // Before: rapidjson::Document param_doc; param_doc.Parse(stored.c_str());
    //         if (param_doc.IsArray()) for (i...) IpcMessage msg(param_doc[i], MsgTypeCmd, MsgValCmdConfigure);
    ParamTree param_doc = params_from_json(stored);
    std::vector<IpcMessage> submitted;
    if (param_doc.kind() == ParamTree::Kind::Array) {
        for (ParamTree& element : param_doc.elements()) {
            submitted.emplace_back(std::move(element), IpcMessage::MsgTypeCmd, IpcMessage::MsgValCmdConfigure);
        }
    }
    BOOST_CHECK_EQUAL(submitted.size(), 2u);
    BOOST_CHECK_EQUAL(submitted[0].get_param<int>("hdf/frames"), 10);
    BOOST_CHECK_EQUAL(submitted[1].get_param<bool>("hdf/write"), true);
}

// FrameProcessorApp.cpp:191-206, FrameReceiverApp.cpp:213-227: JSON config file of messages
BOOST_AUTO_TEST_CASE(ConfigFileWithParseError)
{
    // Before: config_json.Parse(text); if (HasParseError()) log GetParseError_En(...)
    BOOST_CHECK_THROW(params_from_json(R"([{"a": 1},])"), OdinData::ParamTreeException);

    ParamTree config_json = params_from_json(R"([{"fr_setup": {"fr_ready_cnxn": "tcp://127.0.0.1:5001"}}])");
    BOOST_CHECK_EQUAL(config_json.elements().at(0).get<std::string>("fr_setup/fr_ready_cnxn"), "tcp://127.0.0.1:5001");
}

// LiveViewPlugin.cpp:230-293: header for live view clients (JSON is part of the wire contract)
BOOST_AUTO_TEST_CASE(BuildExternalJsonHeader)
{
    // Before: rapidjson::Document document; document.SetObject(); add_json_member(&document, "frame_num", ...);
    //         array of shape strings built with PushBack; Writer<StringBuffer> writer; document.Accept(writer);
    ParamTree header;
    header.set("frame_num", 42u);
    header.set("acquisition_id", "acq1");
    header.set("dtype", "uint16");
    header.set("dsize", 8388608u);
    header.set("compression", "none");
    header.set("shape", std::vector<std::string> { "2048", "2048" });
    header.set("tags", std::vector<std::string> {});

    BOOST_CHECK_EQUAL(
        params_to_json(header),
        R"({"frame_num":42,"acquisition_id":"acq1","dtype":"uint16","dsize":8388608,"compression":"none",)"
        R"("shape":["2048","2048"],"tags":[]})"
    );
}

// FrameProcessorController.cpp:200-230: meta message whose header may or may not be JSON
BOOST_AUTO_TEST_CASE(MetaHeaderParsedOrKeptAsString)
{
    auto make_meta = [](const std::string& header_text) {
        ParamTree doc;
        doc.set("plugin", "hdf");
        doc.set("parameter", "frames");
        doc.set("type", "integer");
        // Before: if (headerDoc.Parse(...).HasParseError()) headerValue.SetString(...) else headerValue.CopyFrom(...)
        try {
            doc.set("header", params_from_json(header_text));
        } catch (const OdinData::ParamTreeException&) {
            doc.set("header", header_text);
        }
        return params_to_json(doc);
    };
    BOOST_CHECK(make_meta(R"({"frame": 1})").find(R"("header":{"frame":1})") != std::string::npos);
    BOOST_CHECK(make_meta("not json").find(R"("header":"not json")") != std::string::npos);
}

// KafkaProducerPlugin.cpp:291 (per-frame header written with the RapidJSON SAX Writer)
BOOST_AUTO_TEST_CASE(KafkaHeader)
{
    ParamTree header;
    header.set("frame_size", std::uint64_t(8388608));
    header.set("data_type", 2);
    header.set("frame_number", std::uint64_t(7));
    header.set("acquisition_id", "acq1");
    header.set("frame_dimensions", std::vector<unsigned long long> { 2048, 2048 });
    std::string text = params_to_json(header);
    BOOST_CHECK_EQUAL(params_from_json(text).get<int>("frame_dimensions/1"), 2048);
}

BOOST_AUTO_TEST_SUITE_END()
