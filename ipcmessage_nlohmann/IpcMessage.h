/*!
 * IpcMessage.h - Inter-Process Communication JSON message class (nlohmann/json prototype)
 *
 * Prototype re-implementation of OdinData::IpcMessage using nlohmann/json in place of RapidJSON.
 *
 * Storage model: the header attributes (type, value, id, timestamp) are native members and the
 * params block is a separate nlohmann::ordered_json object. The full JSON message only exists
 * inside the parsing constructor and encode(); nothing else crosses that boundary.
 *
 * Parameter paths are slash-delimited ("a/b/c"). A trailing "[]" on the final path component
 * in set_param() appends to an array at that location ("a/b/list[]"). Reads (get_param,
 * has_param) can index into arrays with numeric components ("a/list/0"); writes cannot.
 */

#ifndef IPCMESSAGE_H_
#define IPCMESSAGE_H_

#include <cstdint>
#include <ctime>
#include <exception>
#include <limits>
#include <ostream>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include <boost/date_time/posix_time/posix_time.hpp>
#include <nlohmann/json.hpp>

namespace OdinData {

//! IpcMessageException - custom exception class implementing "what" for error string
class IpcMessageException : public std::exception {
public:
    IpcMessageException() noexcept = default;
    explicit IpcMessageException(std::string what) noexcept : what_(std::move(what)) { }
    const char* what() const noexcept override { return what_.c_str(); }

private:
    std::string what_;
};

//! IpcMessage - inter-process communication JSON message format class
class IpcMessage {
public:
    //! JSON type used for the params block. ordered_json preserves key insertion order on
    //! encode (as RapidJSON does); switch to nlohmann::json for sorted keys and faster lookup.
    using json = nlohmann::ordered_json;

    //! Type attribute of IPC message
    enum MsgType {
        MsgTypeIllegal = -1,
        MsgTypeCmd,
        MsgTypeAck,
        MsgTypeNack,
        MsgTypeNotify,
    };

    //! Value attribute of IPC message
    enum MsgVal {
        MsgValIllegal = -1,
        MsgValCmdReset,
        MsgValCmdStatus,
        MsgValCmdConfigure,
        MsgValCmdRequestConfiguration,
        MsgValCmdExecute,
        MsgValCmdRequestCommands,
        MsgValCmdRequestVersion,
        MsgValCmdBufferConfigRequest,
        MsgValCmdBufferPrechargeRequest,
        MsgValCmdResetStatistics,
        MsgValCmdShutdown,
        MsgValNotifyIdentity,
        MsgValNotifyFrameReady,
        MsgValNotifyFrameRelease,
        MsgValNotifyBufferConfig,
        MsgValNotifyBufferPrecharge,
        MsgValNotifyStatus,
    };

    //! Construct an empty message with the given type and value, timestamped now
    explicit IpcMessage(
        MsgType msg_type = MsgTypeIllegal, MsgVal msg_val = MsgValIllegal, bool strict_validation = true
    );

    //! Construct a message by parsing a JSON-formatted string
    explicit IpcMessage(const char* json_msg, bool strict_validation = true);
    explicit IpcMessage(const std::string& json_msg, bool strict_validation = true);

    //! Construct a message with the given params block (must be a JSON object)
    explicit IpcMessage(
        const json& params, MsgType msg_type = MsgTypeIllegal, MsgVal msg_val = MsgValIllegal,
        bool strict_validation = true
    );

    // ---------------------------------------------------------------------------------------
    // Parameter access
    // ---------------------------------------------------------------------------------------

    //! Gets the value of a parameter, throwing IpcMessageException if missing or of the
    //! wrong type. T = const json& returns a reference into the params block without copying.
    template <typename T> T get_param(const std::string& path) const
    {
        static_assert(
            !std::is_reference_v<T> || std::is_same_v<T, const json&>,
            "get_param<T>: the only supported reference type is const IpcMessage::json&"
        );
        const json& node = get_param_node(path);
        if constexpr (std::is_same_v<T, const json&>) {
            return node;
        } else {
            return convert<T>(node, path);
        }
    }

    //! Gets the value of a parameter, returning default_value if it is missing. Throws
    //! IpcMessageException if the parameter is present but of the wrong type.
    template <typename T> T get_param(const std::string& path, const T& default_value) const
    {
        static_assert(!std::is_reference_v<T>, "get_param<T>(path, default): T must not be a reference");
        const json* node = find_node(path);
        return node ? convert<T>(*node, path) : default_value;
    }

    //! Returns a reference to the JSON node at path (empty path = whole params block)
    const json& get_param_node(const std::string& path = std::string()) const;

    //! Returns the names of all top-level parameters
    std::vector<std::string> get_param_names() const;

    //! Returns true if a parameter exists at path
    bool has_param(const std::string& path) const { return find_node(path) != nullptr; }

    //! Sets a parameter, creating intermediate objects as required. A trailing "[]" on the
    //! final path component appends to an array at that location (replacing any non-array).
    //! T may be anything convertible to json: scalars, strings, std::vector, std::map, json.
    template <typename T> void set_param(const std::string& path, const T& value)
    {
        bool append = false;
        json& node = writable_node(path, append);
        try {
            if (append) {
                if (!node.is_array()) {
                    node = json::array();
                }
                node.push_back(value);
            } else {
                node = value;
            }
        } catch (const json::exception& e) {
            throw IpcMessageException("Cannot set parameter " + path + ": " + e.what());
        }
    }

    //! Merges the top-level parameters of another message into this one (top-level replace)
    void update(const IpcMessage& other);

    //! Recursively merges a JSON value into the params block, optionally under a path prefix
    void update(const json& values, const std::string& prefix = std::string());

    // ---------------------------------------------------------------------------------------
    // Message attributes
    // ---------------------------------------------------------------------------------------

    void set_nack(const std::string& reason);
    bool is_valid() const;

    MsgType get_msg_type() const { return msg_type_; }
    MsgVal get_msg_val() const { return msg_val_; }
    unsigned int get_msg_id() const { return msg_id_; }
    std::string get_msg_timestamp() const;
    struct tm get_msg_datetime() const;

    void set_msg_type(MsgType msg_type) { msg_type_ = msg_type; }
    void set_msg_val(MsgVal msg_val) { msg_val_ = msg_val; }
    void set_msg_id(unsigned int msg_id) { msg_id_ = msg_id; }

    // ---------------------------------------------------------------------------------------
    // Encoding
    // ---------------------------------------------------------------------------------------

    //! Returns the complete message as a JSON string
    [[nodiscard]] std::string encode() const;

    //! Returns the params block, or the subtree at path, as a JSON string
    [[nodiscard]] std::string encode_params(const std::string& path = std::string()) const;

    //! String <-> enum mappings (public so they can be tested directly)
    static MsgType valid_msg_type(std::string_view name);
    static std::string valid_msg_type(MsgType msg_type);
    static MsgVal valid_msg_val(std::string_view name);
    static std::string valid_msg_val(MsgVal msg_val);

    friend bool operator==(const IpcMessage& lhs, const IpcMessage& rhs);
    friend bool operator!=(const IpcMessage& lhs, const IpcMessage& rhs);
    friend std::ostream& operator<<(std::ostream& os, const IpcMessage& msg);

private:
    void parse(const char* json_msg);

    const json* find_node(const std::string& path) const;
    json& writable_node(const std::string& path, bool& append);
    static std::vector<std::string> split_path(std::string_view path);

    //! Converts a JSON node to T. Integers are range- and sign-checked (as RapidJSON's
    //! GetInt/GetUint etc. effectively were); other types use nlohmann's conversions.
    //! Note: element conversion inside containers (e.g. std::vector<int>) is NOT checked.
    template <typename T> static T convert(const json& node, const std::string& path)
    {
        try {
            if constexpr (std::is_integral_v<T> && !std::is_same_v<T, bool>) {
                return checked_integer<T>(node, path);
            } else {
                return node.get<T>();
            }
        } catch (const json::exception& e) {
            throw IpcMessageException("Parameter " + path + ": " + e.what());
        }
    }

    template <typename T> static T checked_integer(const json& node, const std::string& path)
    {
        if (!node.is_number_integer()) {
            throw IpcMessageException("Parameter " + path + " is not an integer: " + node.dump());
        }
        constexpr auto t_max = static_cast<std::uint64_t>(std::numeric_limits<T>::max());
        if (node.is_number_unsigned()) {
            auto v = node.get<std::uint64_t>();
            if (v > t_max) {
                throw IpcMessageException("Parameter " + path + " out of range: " + node.dump());
            }
            return static_cast<T>(v);
        }
        auto v = node.get<std::int64_t>();
        bool in_range;
        if constexpr (std::is_unsigned_v<T>) {
            in_range = (v >= 0) && (static_cast<std::uint64_t>(v) <= t_max);
        } else {
            in_range = (v >= static_cast<std::int64_t>(std::numeric_limits<T>::min()))
                && (v <= static_cast<std::int64_t>(std::numeric_limits<T>::max()));
        }
        if (!in_range) {
            throw IpcMessageException("Parameter " + path + " out of range: " + node.dump());
        }
        return static_cast<T>(v);
    }

    bool strict_validation_;
    MsgType msg_type_;
    MsgVal msg_val_;
    unsigned int msg_id_;
    boost::posix_time::ptime msg_timestamp_;
    json params_; //!< Invariant: always a JSON object
};

} // namespace OdinData

#endif /* IPCMESSAGE_H_ */
