/*
 * test_ParamContainer.cpp - unit tests for the ParamTree-based ParamContainer
 *
 * The configuration classes mirror patterns from odin-data-dpdk: PacketRxConfiguration (scalars,
 * vectors, uint16_t and a nested dpdk_device section) and DpdkCoreConfiguration (free-form
 * per-worker subtrees, previously ParamContainer::Document members with rapidjson::Pointer
 * lookups).
 */

#include <boost/test/unit_test.hpp>

#include <cstdint>
#include <string>
#include <vector>

#include "IpcMessage.h"
#include "ParamContainer.h"
#include "ParamTreeJson.h"

using OdinData::IpcMessage;
using OdinData::ParamContainer;
using OdinData::ParamContainerException;
using OdinData::ParamTree;
using OdinData::params_from_json;

namespace {

class DeviceConfiguration : public ParamContainer {
public:
    DeviceConfiguration() { bind_params(); }
    DeviceConfiguration(const DeviceConfiguration& other) :
        ParamContainer(other), device_name(other.device_name), mtu(other.mtu)
    {
        bind_params();
    }
    DeviceConfiguration& operator=(const DeviceConfiguration&) = default;

    std::string device_name = "0000:01:00.0";
    unsigned int mtu = 9000;

private:
    void bind_params() override
    {
        bind_param(device_name, "device_name");
        bind_param(mtu, "mtu");
    }
};

class RxConfiguration : public ParamContainer {
public:
    RxConfiguration() { bind_params(); }
    RxConfiguration(const RxConfiguration& other) :
        ParamContainer(other),
        core_name(other.core_name),
        num_cores(other.num_cores),
        rx_ports(other.rx_ports),
        device_ip(other.device_ip),
        rx_queue_id(other.rx_queue_id),
        dpdk_device(other.dpdk_device)
    {
        bind_params();
    }

    std::string core_name = "PacketRxCore";
    unsigned int num_cores = 1;
    std::vector<std::uint16_t> rx_ports { 1234 };
    std::vector<std::string> device_ip { "10.0.0.1" };
    std::uint16_t rx_queue_id = 0;
    DeviceConfiguration dpdk_device;

private:
    void bind_params() override
    {
        bind_param(core_name, "core_name");
        bind_param(num_cores, "num_cores");
        bind_vector_param(rx_ports, "rx_ports");
        bind_param(device_ip, "device_ip");
        bind_param(rx_queue_id, "rx_queue_id");
        bind_container(dpdk_device, "dpdk_device");
    }
};

class CoreConfiguration : public ParamContainer {
public:
    CoreConfiguration() { bind_params(); }

    //! Replaces DpdkCoreConfiguration::get_worker_core_config, which returned a
    //! const ParamContainer::Value* found with rapidjson::Pointer
    bool has_worker_core_config(const std::string& core_name) const { return worker_cores.has(core_name); }
    ParamTree get_worker_core_config(const std::string& core_name) const { return worker_cores.subtree(core_name); }

    unsigned int num_secondary_processes = 0;
    ParamTree worker_cores; //!< Free-form: structure depends on the cores configured

private:
    void bind_params() override
    {
        bind_param(num_secondary_processes, "num_secondary_processes");
        bind_param(worker_cores, "worker_cores");
    }
};

} // namespace

BOOST_AUTO_TEST_SUITE(ParamContainerTests)

BOOST_AUTO_TEST_CASE(EncodeDefaults)
{
    RxConfiguration rx;
    ParamTree tree = rx.tree();
    BOOST_CHECK_EQUAL(tree.get<std::string>("core_name"), "PacketRxCore");
    BOOST_CHECK((tree.get<std::vector<int>>("rx_ports") == std::vector<int> { 1234 }));
    BOOST_CHECK_EQUAL(tree.get<std::string>("dpdk_device/device_name"), "0000:01:00.0");
    BOOST_CHECK_EQUAL(tree.get<unsigned int>("dpdk_device/mtu"), 9000u);
}

BOOST_AUTO_TEST_CASE(PartialUpdateFromTextIncludingNestedContainer)
{
    RxConfiguration rx;
    rx.update(R"({"num_cores": 4, "rx_ports": [5000, 5001], "dpdk_device": {"mtu": 1500}, "unknown": 1})");
    BOOST_CHECK_EQUAL(rx.num_cores, 4u);
    BOOST_CHECK((rx.rx_ports == std::vector<std::uint16_t> { 5000, 5001 }));
    BOOST_CHECK_EQUAL(rx.dpdk_device.mtu, 1500u);
    BOOST_CHECK_EQUAL(rx.dpdk_device.device_name, "0000:01:00.0"); // untouched
    BOOST_CHECK_EQUAL(rx.core_name, "PacketRxCore");               // untouched
}

BOOST_AUTO_TEST_CASE(TypeErrorsAreReported)
{
    RxConfiguration rx;
    BOOST_CHECK_THROW(rx.update(R"({"num_cores": "four"})"), ParamContainerException);
    BOOST_CHECK_THROW(rx.update(R"({"rx_ports": [70000]})"), ParamContainerException); // > uint16
    BOOST_CHECK_THROW(rx.update(R"({"rx_queue_id": -1})"), ParamContainerException);
    BOOST_CHECK_THROW(rx.update("{not json"), ParamContainerException);
}

BOOST_AUTO_TEST_CASE(UpdateFromAnotherContainer)
{
    RxConfiguration a;
    RxConfiguration b;
    b.num_cores = 8;
    b.dpdk_device.mtu = 4000;
    a.update(b);
    BOOST_CHECK_EQUAL(a.num_cores, 8u);
    BOOST_CHECK_EQUAL(a.dpdk_device.mtu, 4000u);
}

BOOST_AUTO_TEST_CASE(CopiesKeepTheirOwnBindings)
{
    RxConfiguration original;
    original.num_cores = 3;
    RxConfiguration copy(original);
    copy.update(R"({"num_cores": 6, "dpdk_device": {"mtu": 100}})");
    BOOST_CHECK_EQUAL(copy.num_cores, 6u);
    BOOST_CHECK_EQUAL(copy.dpdk_device.mtu, 100u);
    BOOST_CHECK_EQUAL(original.num_cores, 3u); // the copy's bindings do not point at the original
    BOOST_CHECK_EQUAL(original.dpdk_device.mtu, 9000u);

    DeviceConfiguration d1;
    DeviceConfiguration d2;
    d2.mtu = 1;
    d1 = d2; // assignment copies values, keeps d1's bindings
    d1.update(R"({"mtu": 2})");
    BOOST_CHECK_EQUAL(d1.mtu, 2u);
    BOOST_CHECK_EQUAL(d2.mtu, 1u);
}

BOOST_AUTO_TEST_CASE(FreeFormSubtreeReplacesDocumentMembers)
{
    // Mirrors DpdkCoreConfiguration resolving per-worker settings into typed containers
    CoreConfiguration core;
    core.update(R"({
        "num_secondary_processes": 2,
        "worker_cores": {
            "packet_rx": {"num_cores": 2, "rx_ports": [6000], "dpdk_device": {"mtu": 2000}},
            "frame_builder": {"anything": [1, 2, 3]}
        }
    })");
    BOOST_CHECK_EQUAL(core.num_secondary_processes, 2u);
    BOOST_CHECK(core.has_worker_core_config("frame_builder"));

    RxConfiguration rx;
    if (core.has_worker_core_config("packet_rx")) {
        rx.update(core.get_worker_core_config("packet_rx")); // nested dpdk_device handled by binding
    }
    BOOST_CHECK_EQUAL(rx.num_cores, 2u);
    BOOST_CHECK_EQUAL(rx.dpdk_device.mtu, 2000u);
}

BOOST_AUTO_TEST_CASE(BridgeToIpcMessage)
{
    // Previously: config.copy_params(doc); container.update(doc);  and
    //             container.encode(doc); reply.update(doc, "DummyDpdk");
    IpcMessage config(IpcMessage::MsgTypeCmd, IpcMessage::MsgValCmdConfigure);
    config.set_param("num_cores", 5);
    config.set_param("dpdk_device/mtu", 1234);

    RxConfiguration rx;
    rx.update(config.params());
    BOOST_CHECK_EQUAL(rx.num_cores, 5u);
    BOOST_CHECK_EQUAL(rx.dpdk_device.mtu, 1234u);

    IpcMessage reply(IpcMessage::MsgTypeAck, IpcMessage::MsgValCmdRequestConfiguration);
    rx.encode(reply.params(), "DummyDpdk");
    BOOST_CHECK_EQUAL(reply.get_param<unsigned int>("DummyDpdk/num_cores"), 5u);
    BOOST_CHECK_EQUAL(reply.get_param<unsigned int>("DummyDpdk/dpdk_device/mtu"), 1234u);
    BOOST_CHECK_EQUAL(IpcMessage(reply.encode()).get_param<int>("DummyDpdk/rx_ports/0"), 1234);
}

BOOST_AUTO_TEST_SUITE_END()
