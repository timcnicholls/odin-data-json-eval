/*
 * IpcMessage.cpp - Inter-Process Communication JSON message class (nlohmann/json prototype)
 */

#include "IpcMessage.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>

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
std::string string_attr(const IpcMessage::json& doc, const char* name)
{
    auto it = doc.find(name);
    return (it != doc.end() && it->is_string()) ? it->get<std::string>() : std::string();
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

//! Deep equality that ignores object key order (ordered_json's operator== does not).
//! Matches the semantics of RapidJSON's Value::operator==.
bool json_equal(const IpcMessage::json& lhs, const IpcMessage::json& rhs)
{
    if (lhs.is_object() && rhs.is_object()) {
        if (lhs.size() != rhs.size()) return false;
        for (auto it = lhs.begin(); it != lhs.end(); ++it) {
            auto rit = rhs.find(it.key());
            if (rit == rhs.end() || !json_equal(*it, *rit)) return false;
        }
        return true;
    }
    if (lhs.is_array() && rhs.is_array()) {
        if (lhs.size() != rhs.size()) return false;
        for (std::size_t i = 0; i < lhs.size(); ++i) {
            if (!json_equal(lhs[i], rhs[i])) return false;
        }
        return true;
    }
    return lhs == rhs; // scalars; nlohmann compares mixed int/float numerically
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
    params_(json::object())
{
}

IpcMessage::IpcMessage(const json& params, MsgType msg_type, MsgVal msg_val, bool strict_validation) :
    IpcMessage(msg_type, msg_val, strict_validation)
{
    if (!params.is_object()) {
        throw IpcMessageException("Params block must be a JSON object, got: " + std::string(params.type_name()));
    }
    params_ = params;
}

IpcMessage::IpcMessage(const char* json_msg, bool strict_validation) :
    strict_validation_(strict_validation),
    msg_type_(MsgTypeIllegal),
    msg_val_(MsgValIllegal),
    msg_id_(0),
    msg_timestamp_(boost::posix_time::not_a_date_time),
    params_(json::object())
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

    json doc;
    try {
        doc = json::parse(json_msg);
    } catch (const json::exception& e) {
        throw IpcMessageException(std::string("JSON parse error creating message from string: ") + e.what());
    }
    if (!doc.is_object()) {
        throw IpcMessageException("Message is not a JSON object");
    }

    msg_type_ = valid_msg_type(string_attr(doc, "msg_type"));
    if (strict_validation_ && msg_type_ == MsgTypeIllegal) {
        throw IpcMessageException("Illegal or missing msg_type attribute in message");
    }

    msg_val_ = valid_msg_val(string_attr(doc, "msg_val"));
    if (strict_validation_ && msg_val_ == MsgValIllegal) {
        throw IpcMessageException("Illegal or missing msg_val attribute in message");
    }

    msg_timestamp_ = parse_timestamp(string_attr(doc, "timestamp"));
    if (strict_validation_ && msg_timestamp_.is_not_a_date_time()) {
        throw IpcMessageException("Illegal or missing timestamp attribute in message");
    }

    // id is optional (defaults to 0) but must be a valid unsigned int if present
    auto id = doc.find("id");
    if (id != doc.end()) {
        if (id->is_number_unsigned() && id->get<std::uint64_t>() <= std::numeric_limits<unsigned int>::max()) {
            msg_id_ = id->get<unsigned int>();
        } else if (strict_validation_) {
            throw IpcMessageException("Illegal id attribute in message");
        }
    }

    auto params = doc.find("params");
    if (params != doc.end() && params->is_object()) {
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
        if (node->is_object()) {
            auto it = node->find(token);
            if (it == node->end()) return nullptr;
            node = &*it;
        } else if (std::size_t index = 0; node->is_array() && parse_array_index(token, index)) {
            if (index >= node->size()) return nullptr;
            node = &(*node)[index];
        } else {
            return nullptr;
        }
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
        if (!probe->is_object()) {
            throw IpcMessageException(
                "Cannot set parameter " + path + ": parent of '" + token + "' is a " + probe->type_name()
            );
        }
        auto it = probe->find(token);
        if (it == probe->end()) break; // remainder will be created
        probe = &*it;
    }

    json* node = &params_;
    for (const std::string& token : tokens) {
        node = &(*node)[token]; // creates null member if absent; null converts to object
    }
    return *node;
}

std::vector<std::string> IpcMessage::get_param_names() const
{
    std::vector<std::string> names;
    names.reserve(params_.size());
    for (const auto& item : params_.items()) {
        names.push_back(item.key());
    }
    return names;
}

void IpcMessage::update(const IpcMessage& other)
{
    params_.update(other.params_); // top-level replace, as the RapidJSON version
}

void IpcMessage::update(const json& values, const std::string& prefix)
{
    if (prefix.empty()) {
        if (!values.is_object()) {
            throw IpcMessageException("update() with no prefix requires a JSON object");
        }
        params_.update(values, /*merge_objects=*/true);
        return;
    }

    bool append = false;
    json& node = writable_node(prefix, append);
    if (append) {
        throw IpcMessageException("Array suffix not permitted in update() prefix: " + prefix);
    }
    if (values.is_object() && (node.is_object() || node.is_null())) {
        if (node.is_null()) node = json::object();
        node.update(values, /*merge_objects=*/true);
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
    json doc = {
        { "msg_type", valid_msg_type(msg_type_) },
        { "msg_val", valid_msg_val(msg_val_) },
        { "timestamp", get_msg_timestamp() },
        { "id", msg_id_ },
        { "params", params_ },
    };
    try {
        return doc.dump();
    } catch (const json::exception& e) {
        // e.g. type_error.316 if a string parameter contains invalid UTF-8
        throw IpcMessageException(std::string("Failed to encode message: ") + e.what());
    }
}

std::string IpcMessage::encode_params(const std::string& path) const
{
    try {
        return get_param_node(path).dump();
    } catch (const json::exception& e) {
        throw IpcMessageException(std::string("Failed to encode params: ") + e.what());
    }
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
