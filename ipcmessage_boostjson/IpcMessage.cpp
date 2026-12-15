/*
 * IpcMessage.cpp - Inter-Process Communication JSON message class (Boost.JSON prototype)
 */

#include "IpcMessage.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <limits>

#include <boost/json/serialize.hpp>
#include <boost/json/stream_parser.hpp>

namespace OdinData {

namespace {

// Bidirectional string <-> enum tables. Constant-initialised, so there is no lazy
// initialisation (and no first-use race between threads) as there was with the static bimaps.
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

//! Returns the string value of a top-level message attribute, or "" if missing / not a string
std::string string_attr(const boost::json::object& doc, std::string_view name)
{
    if (const auto* attr = doc.if_contains(name)) {
        if (const auto* str = attr->if_string()) {
            return std::string(*str);
        }
    }
    return std::string();
}

//! Parses an ISO8601 extended timestamp, returning not_a_date_time on failure
boost::posix_time::ptime parse_timestamp(const std::string& text)
{
    try {
        return boost::date_time::parse_delimited_time<boost::posix_time::ptime>(text, 'T');
    } catch (...) {
        return boost::posix_time::ptime(boost::posix_time::not_a_date_time);
    }
}

//! Parses a path component as an array index, returning false if it is not a valid one
bool parse_array_index(const std::string& token, std::size_t& index)
{
    if (token.empty() || !std::all_of(token.begin(), token.end(), [](unsigned char c) { return std::isdigit(c); })) {
        return false;
    }
    auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), index);
    return ec == std::errc() && ptr == token.data() + token.size();
}

double as_double(const boost::json::value& v)
{
    if (v.is_double()) return v.get_double();
    if (v.is_int64()) return static_cast<double>(v.get_int64());
    return static_cast<double>(v.get_uint64());
}

//! Deep equality matching RapidJSON's Value::operator== semantics: object key order is
//! ignored (as Boost.JSON already does) and integers compare equal to equal doubles
//! (which Boost.JSON does not do: value(1) != value(1.0)).
bool json_equal(const boost::json::value& lhs, const boost::json::value& rhs)
{
    if (lhs.is_object() && rhs.is_object()) {
        const auto& lo = lhs.get_object();
        const auto& ro = rhs.get_object();
        if (lo.size() != ro.size()) return false;
        for (const auto& kv : lo) {
            const auto* rv = ro.if_contains(kv.key());
            if (!rv || !json_equal(kv.value(), *rv)) return false;
        }
        return true;
    }
    if (lhs.is_array() && rhs.is_array()) {
        const auto& la = lhs.get_array();
        const auto& ra = rhs.get_array();
        if (la.size() != ra.size()) return false;
        for (std::size_t i = 0; i < la.size(); ++i) {
            if (!json_equal(la[i], ra[i])) return false;
        }
        return true;
    }
    if (lhs.is_number() && rhs.is_number() && (lhs.is_double() || rhs.is_double())) {
        return as_double(lhs) == as_double(rhs);
    }
    return lhs == rhs; // Boost.JSON handles int64 vs uint64 comparison itself
}

//! Recursive merge: objects present on both sides are merged, everything else is replaced.
//! Same semantics as nlohmann::json::update(other, merge_objects=true).
void merge_into(boost::json::object& dst, const boost::json::object& src)
{
    for (const auto& kv : src) {
        auto* existing = dst.if_contains(kv.key());
        if (existing && existing->is_object() && kv.value().is_object()) {
            merge_into(existing->get_object(), kv.value().get_object());
        } else {
            dst[kv.key()] = kv.value();
        }
    }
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
    msg_timestamp_(boost::posix_time::microsec_clock::local_time()),
    params_(boost::json::object())
{
}

IpcMessage::IpcMessage(const json& params, MsgType msg_type, MsgVal msg_val, bool strict_validation) :
    IpcMessage(msg_type, msg_val, strict_validation)
{
    if (!params.is_object()) {
        throw IpcMessageException("Params block must be a JSON object, got: " + std::string(to_string(params.kind())));
    }
    params_ = params;
}

IpcMessage::IpcMessage(const char* json_msg, bool strict_validation) :
    strict_validation_(strict_validation),
    msg_type_(MsgTypeIllegal),
    msg_val_(MsgValIllegal),
    msg_id_(0),
    msg_timestamp_(boost::posix_time::not_a_date_time),
    params_(boost::json::object())
{
    parse(json_msg);
}

IpcMessage::IpcMessage(const std::string& json_msg, bool strict_validation) :
    IpcMessage(json_msg.c_str(), strict_validation)
{
}

//! The only place where JSON is converted into the native header attributes
void IpcMessage::parse(const char* json_msg)
{
    if (json_msg == nullptr) {
        throw IpcMessageException("Null message string");
    }

    // stream_parser is used rather than boost::json::parse() so the error offset can be
    // reported (parse() only gives e.g. "syntax error").
    std::string_view text(json_msg);
    boost::json::stream_parser parser;
    boost::system::error_code ec;
    std::size_t consumed = parser.write(text.data(), text.size(), ec);
    if (!ec) {
        parser.finish(ec);
    }
    if (ec) {
        throw IpcMessageException(
            "JSON parse error creating message from string at offset " + std::to_string(consumed) + " : "
            + ec.message()
        );
    }
    json doc = parser.release();

    auto* obj = doc.if_object();
    if (!obj) {
        throw IpcMessageException("Message is not a JSON object");
    }

    msg_type_ = valid_msg_type(string_attr(*obj, "msg_type"));
    if (strict_validation_ && msg_type_ == MsgTypeIllegal) {
        throw IpcMessageException("Illegal or missing msg_type attribute in message");
    }

    msg_val_ = valid_msg_val(string_attr(*obj, "msg_val"));
    if (strict_validation_ && msg_val_ == MsgValIllegal) {
        throw IpcMessageException("Illegal or missing msg_val attribute in message");
    }

    msg_timestamp_ = parse_timestamp(string_attr(*obj, "timestamp"));
    if (strict_validation_ && msg_timestamp_.is_not_a_date_time()) {
        throw IpcMessageException("Illegal or missing timestamp attribute in message");
    }

    // id is optional (defaults to 0) but must be an integer in unsigned int range if present
    if (const auto* id = obj->if_contains("id")) {
        boost::system::error_code id_ec;
        unsigned int id_val = 0;
        if (id->is_int64() || id->is_uint64()) {
            id_val = id->to_number<unsigned int>(id_ec);
        } else {
            id_ec = boost::json::error::not_number;
        }
        if (!id_ec) {
            msg_id_ = id_val;
        } else if (strict_validation_) {
            throw IpcMessageException("Illegal id attribute in message");
        }
    }

    auto* params = obj->if_contains("params");
    if (params && params->is_object()) {
        params_ = std::move(*params);
    } else if (strict_validation_) {
        throw IpcMessageException("Missing params block in message");
    }
}

// -------------------------------------------------------------------------------------------
// Parameter access
// -------------------------------------------------------------------------------------------

std::vector<std::string> IpcMessage::split_path(std::string_view path)
{
    std::vector<std::string> tokens;
    if (path.empty()) {
        return tokens;
    }
    std::size_t start = 0;
    while (true) {
        std::size_t pos = path.find('/', start);
        tokens.emplace_back(path.substr(start, pos == std::string_view::npos ? std::string_view::npos : pos - start));
        if (pos == std::string_view::npos) break;
        start = pos + 1;
    }
    return tokens;
}

const IpcMessage::json* IpcMessage::find_node(const std::string& path) const
{
    const json* node = &params_; // empty path -> whole params block
    for (const std::string& token : split_path(path)) {
        if (const auto* obj = node->if_object()) {
            node = obj->if_contains(token);
        } else if (const auto* arr = node->if_array()) {
            std::size_t index = 0;
            node = parse_array_index(token, index) ? arr->if_contains(index) : nullptr;
        } else {
            node = nullptr;
        }
        if (!node) return nullptr;
    }
    return node;
}

const IpcMessage::json& IpcMessage::get_param_node(const std::string& path) const
{
    const json* node = find_node(path);
    if (!node) {
        throw IpcMessageException("Missing parameter " + path);
    }
    return *node;
}

//! Resolves path for writing, creating intermediate objects. Sets append if the final
//! component carries the "[]" suffix. Throws (without modifying the message) if the path is
//! malformed or passes through an existing non-object value.
IpcMessage::json& IpcMessage::writable_node(const std::string& path, bool& append)
{
    std::vector<std::string> tokens = split_path(path);
    if (tokens.empty()) {
        throw IpcMessageException("Cannot set parameter with empty path");
    }

    append = false;
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        std::string& token = tokens[i];
        bool has_suffix = token.size() >= 2 && token.compare(token.size() - 2, 2, "[]") == 0;
        if (has_suffix) {
            if (i != tokens.size() - 1) {
                throw IpcMessageException("Array suffix only permitted on final path component: " + path);
            }
            token.resize(token.size() - 2);
            append = true;
        }
        if (token.empty()) {
            throw IpcMessageException("Empty component in parameter path: " + path);
        }
    }

    // Check the whole path first so that a failure leaves the message unmodified
    const json* probe = &params_;
    for (const std::string& token : tokens) {
        const auto* obj = probe->if_object();
        if (!obj) {
            throw IpcMessageException(
                "Cannot set parameter " + path + ": parent of '" + token + "' is a "
                + std::string(to_string(probe->kind()))
            );
        }
        probe = obj->if_contains(token);
        if (!probe) break; // remainder will be created
    }

    json* node = &params_;
    for (const std::string& token : tokens) {
        if (node->is_null()) {
            node->emplace_object();
        }
        node = &node->get_object()[token]; // inserts null member if absent
    }
    return *node;
}

std::vector<std::string> IpcMessage::get_param_names() const
{
    const auto& params = params_.get_object();
    std::vector<std::string> names;
    names.reserve(params.size());
    for (const auto& kv : params) {
        names.emplace_back(kv.key());
    }
    return names;
}

void IpcMessage::update(const IpcMessage& other)
{
    // Top-level replace, as the RapidJSON version
    auto& params = params_.get_object();
    for (const auto& kv : other.params_.get_object()) {
        params[kv.key()] = kv.value();
    }
}

void IpcMessage::update(const json& values, const std::string& prefix)
{
    if (prefix.empty()) {
        if (!values.is_object()) {
            throw IpcMessageException("update() with no prefix requires a JSON object");
        }
        merge_into(params_.get_object(), values.get_object());
        return;
    }

    bool append = false;
    json& node = writable_node(prefix, append);
    if (append) {
        throw IpcMessageException("Array suffix not permitted in update() prefix: " + prefix);
    }
    if (values.is_object() && (node.is_object() || node.is_null())) {
        if (node.is_null()) node.emplace_object();
        merge_into(node.get_object(), values.get_object());
    } else {
        node = values;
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
    // params_ is always an object by construction, so no params check is needed
    return msg_type_ != MsgTypeIllegal && msg_val_ != MsgValIllegal && !msg_timestamp_.is_not_a_date_time();
}

std::string IpcMessage::get_msg_timestamp() const
{
    return boost::posix_time::to_iso_extended_string(msg_timestamp_);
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

//! The only place where the native header attributes are converted to JSON
std::string IpcMessage::encode() const
{
    boost::json::object doc;
    doc.reserve(5);
    doc.emplace("msg_type", valid_msg_type(msg_type_));
    doc.emplace("msg_val", valid_msg_val(msg_val_));
    doc.emplace("timestamp", get_msg_timestamp());
    doc.emplace("id", msg_id_);
    doc.emplace("params", params_); // copies the params block
    return boost::json::serialize(doc);
}

std::string IpcMessage::encode_params(const std::string& path) const
{
    return boost::json::serialize(get_param_node(path));
}

bool operator==(const IpcMessage& lhs, const IpcMessage& rhs)
{
    // As before, id and timestamp are not compared
    return lhs.msg_type_ == rhs.msg_type_ && lhs.msg_val_ == rhs.msg_val_ && json_equal(lhs.params_, rhs.params_);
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
