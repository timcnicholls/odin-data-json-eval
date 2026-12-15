/*
 * IpcMessage.cpp - Inter-Process Communication message class (ParamTree prototype)
 *
 * Shared by all backends: no JSON library is used here. Reading and writing JSON text goes
 * through the backend's detail/Codec.h functions.
 */

#include "IpcMessage.h"

#include <array>

#include "detail/Codec.h"
#include "detail/Timestamp.h"

namespace OdinData {

namespace {

constexpr std::array<std::pair<std::string_view, IpcMessage::MsgType>, 4> msg_type_table { {
    { "cmd", IpcMessage::MsgTypeCmd },
    { "ack", IpcMessage::MsgTypeAck },
    { "nack", IpcMessage::MsgTypeNack },
    { "notify", IpcMessage::MsgTypeNotify },
} };

constexpr std::array<std::pair<std::string_view, IpcMessage::MsgVal>, 17> msg_val_table { {
    { "reset", IpcMessage::MsgValCmdReset },
    { "status", IpcMessage::MsgValCmdStatus },
    { "configure", IpcMessage::MsgValCmdConfigure },
    { "request_configuration", IpcMessage::MsgValCmdRequestConfiguration },
    { "execute", IpcMessage::MsgValCmdExecute },
    { "request_commands", IpcMessage::MsgValCmdRequestCommands },
    { "request_version", IpcMessage::MsgValCmdRequestVersion },
    { "request_buffer_config", IpcMessage::MsgValCmdBufferConfigRequest },
    { "request_buffer_precharge", IpcMessage::MsgValCmdBufferPrechargeRequest },
    { "reset_statistics", IpcMessage::MsgValCmdResetStatistics },
    { "shutdown", IpcMessage::MsgValCmdShutdown },
    { "identity", IpcMessage::MsgValNotifyIdentity },
    { "frame_ready", IpcMessage::MsgValNotifyFrameReady },
    { "frame_release", IpcMessage::MsgValNotifyFrameRelease },
    { "buffer_config", IpcMessage::MsgValNotifyBufferConfig },
    { "buffer_precharge", IpcMessage::MsgValNotifyBufferPrecharge },
    { "notify_status", IpcMessage::MsgValNotifyStatus },
} };

template <typename Table, typename Enum> Enum lookup_by_name(const Table& table, std::string_view name, Enum illegal)
{
    for (const auto& [entry_name, entry_value] : table) {
        if (entry_name == name) return entry_value;
    }
    return illegal;
}

template <typename Table, typename Enum> std::string lookup_by_value(const Table& table, Enum value)
{
    for (const auto& [entry_name, entry_value] : table) {
        if (entry_value == value) return std::string(entry_name);
    }
    return "illegal";
}

} // namespace

// -------------------------------------------------------------------------------------------
// Construction
// -------------------------------------------------------------------------------------------

IpcMessage::IpcMessage(MsgType msg_type, MsgVal msg_val, bool strict_validation) :
    strict_validation_(strict_validation),
    msg_type_(msg_type),
    msg_val_(msg_val),
    msg_id_(0),
    msg_timestamp_(boost::posix_time::microsec_clock::local_time())
{
}

IpcMessage::IpcMessage(ParamTree params, MsgType msg_type, MsgVal msg_val, bool strict_validation) :
    IpcMessage(msg_type, msg_val, strict_validation)
{
    if (params.kind() != ParamTree::Kind::Object) {
        throw IpcMessageException(std::string("Message parameters must be an object, got ") + to_string(params.kind()));
    }
    params_ = std::move(params);
}

IpcMessage::IpcMessage(const char* encoded_msg, bool strict_validation) :
    strict_validation_(strict_validation),
    msg_type_(MsgTypeIllegal),
    msg_val_(MsgValIllegal),
    msg_id_(0),
    msg_timestamp_(boost::posix_time::not_a_date_time)
{
    if (encoded_msg == nullptr) {
        throw IpcMessageException("Null message string");
    }
    parse(encoded_msg);
}

IpcMessage::IpcMessage(const std::string& encoded_msg, bool strict_validation) :
    strict_validation_(strict_validation),
    msg_type_(MsgTypeIllegal),
    msg_val_(MsgValIllegal),
    msg_id_(0),
    msg_timestamp_(boost::posix_time::not_a_date_time)
{
    parse(encoded_msg);
}

void IpcMessage::parse(std::string_view text)
{
    detail::ParsedMessage parsed;
    try {
        parsed = detail::parse_message(text);
    } catch (const ParamTreeException& e) {
        throw IpcMessageException(e.what());
    }

    msg_type_ = parsed.msg_type;
    if (strict_validation_ && msg_type_ == MsgTypeIllegal) {
        throw IpcMessageException("Illegal or missing msg_type attribute in message");
    }

    msg_val_ = parsed.msg_val;
    if (strict_validation_ && msg_val_ == MsgValIllegal) {
        throw IpcMessageException("Illegal or missing msg_val attribute in message");
    }

    msg_timestamp_ = parsed.timestamp;
    if (strict_validation_ && msg_timestamp_.is_not_a_date_time()) {
        throw IpcMessageException("Illegal or missing timestamp attribute in message");
    }

    // id is optional (defaults to 0) but must be an integer in unsigned int range if present
    if (parsed.id_state == detail::ParsedMessage::IdState::Valid) {
        msg_id_ = parsed.id;
    } else if (parsed.id_state == detail::ParsedMessage::IdState::Invalid && strict_validation_) {
        throw IpcMessageException("Illegal id attribute in message");
    }

    if (parsed.has_params) {
        params_ = std::move(parsed.params);
    } else if (strict_validation_) {
        throw IpcMessageException("Missing params block in message");
    }
}

// -------------------------------------------------------------------------------------------
// Parameters
// -------------------------------------------------------------------------------------------

void IpcMessage::update(const IpcMessage& other)
{
    // Top-level replace, as the RapidJSON version
    for (const std::string& name : other.params_.names()) {
        params_.set(name, other.params_.subtree(name));
    }
}

void IpcMessage::update(const ParamTree& values, std::string_view prefix)
{
    if (prefix.empty() && values.kind() != ParamTree::Kind::Object) {
        throw IpcMessageException("update() with no prefix requires an object");
    }
    try {
        params_.merge(values, prefix);
    } catch (const ParamTreeException& e) {
        throw IpcMessageException(e.what());
    }
}

// -------------------------------------------------------------------------------------------
// Message attributes
// -------------------------------------------------------------------------------------------

void IpcMessage::set_nack(const std::string& reason)
{
    set_msg_type(MsgTypeNack);
    set_param("error", reason);
}

bool IpcMessage::is_valid() const
{
    return msg_type_ != MsgTypeIllegal && msg_val_ != MsgValIllegal && !msg_timestamp_.is_not_a_date_time();
}

std::string IpcMessage::get_msg_timestamp() const
{
    return detail::format_iso_timestamp(msg_timestamp_);
}

struct tm IpcMessage::get_msg_datetime() const
{
    return boost::posix_time::to_tm(msg_timestamp_);
}

IpcMessage::MsgType IpcMessage::valid_msg_type(std::string_view name)
{
    return lookup_by_name(msg_type_table, name, MsgTypeIllegal);
}

std::string IpcMessage::valid_msg_type(MsgType msg_type)
{
    return lookup_by_value(msg_type_table, msg_type);
}

IpcMessage::MsgVal IpcMessage::valid_msg_val(std::string_view name)
{
    return lookup_by_name(msg_val_table, name, MsgValIllegal);
}

std::string IpcMessage::valid_msg_val(MsgVal msg_val)
{
    return lookup_by_value(msg_val_table, msg_val);
}

// -------------------------------------------------------------------------------------------
// Encoding
// -------------------------------------------------------------------------------------------

//! Writes the header fields directly and serialises the parameters in place, so the parameter
//! tree is never copied into a temporary document. The header strings come from the fixed name
//! tables and the ISO timestamp format, so they never need escaping; the timestamp is formatted
//! straight into the output buffer.
std::string IpcMessage::encode() const
{
    std::string out;
    out.reserve(128);
    out += R"({"msg_type":")";
    out += valid_msg_type(msg_type_);
    out += R"(","msg_val":")";
    out += valid_msg_val(msg_val_);
    out += R"(","timestamp":")";
    detail::append_iso_timestamp(out, msg_timestamp_);
    out += R"(","id":)";
    out += std::to_string(msg_id_);
    out += R"(,"params":)";
    detail::append_json(out, params_);
    out += '}';
    return out;
}

//! Serialises the parameters, or the subtree at path, in place without copying it
std::string IpcMessage::encode_params(std::string_view path) const
{
    std::string out;
    try {
        detail::append_json(out, params_, path);
    } catch (const ParamTreeException& e) {
        throw IpcMessageException(e.what());
    }
    return out;
}

bool operator==(const IpcMessage& lhs, const IpcMessage& rhs)
{
    // As before, id and timestamp are not compared
    return lhs.msg_type_ == rhs.msg_type_ && lhs.msg_val_ == rhs.msg_val_ && lhs.params_ == rhs.params_;
}

bool operator!=(const IpcMessage& lhs, const IpcMessage& rhs)
{
    return !(lhs == rhs);
}

std::ostream& operator<<(std::ostream& os, const IpcMessage& msg)
{
    return os << msg.encode();
}

} // namespace OdinData
