/*!
 * IpcMessage.h - Inter-Process Communication JSON message class (Boost.JSON prototype)
 *
 * Prototype re-implementation of OdinData::IpcMessage using Boost.JSON in place of RapidJSON.
 *
 * Storage model: the header attributes (type, value, id, timestamp) are native members and the
 * params block is a separate boost::json::value holding an object. The full JSON message only
 * exists inside the parsing constructor and encode(); nothing else crosses that boundary.
 *
 * Parameter paths are slash-delimited ("a/b/c"). A trailing "[]" on the final path component
 * in set_param() appends to an array at that location ("a/b/list[]"). Reads (get_param,
 * has_param) can index into arrays with numeric components ("a/list/0"); writes cannot.
 *
 * Conversions use boost::json::value_to / value_from, so any type with a Boost.JSON conversion
 * works (scalars, std::string, std::vector, std::map, user types with tag_invoke overloads).
 * Numeric conversions are checked for exactness by Boost.JSON, including container elements.
 */

#ifndef IPCMESSAGE_H_
#define IPCMESSAGE_H_

#include <ctime>
#include <exception>
#include <ostream>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include <boost/date_time/posix_time/posix_time.hpp>
#include <boost/json/value.hpp>
#include <boost/json/value_from.hpp>
#include <boost/json/value_to.hpp>
#include <boost/system/system_error.hpp>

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
    //! JSON type used for the params block. boost::json::object preserves insertion order.
    using json = boost::json::value;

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

    //! Gets the value of a parameter, throwing IpcMessageException if missing or not exactly
    //! convertible to T. T = const json& returns a reference into the params block (no copy).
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
    //! IpcMessageException if the parameter is present but not convertible to T.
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
    template <typename T> void set_param(const std::string& path, const T& value)
    {
        // Convert first so that a conversion failure leaves the message unmodified
        json new_value = to_json(value, path);
        bool append = false;
        json& node = writable_node(path, append);
        if (append) {
            if (!node.is_array()) {
                node.emplace_array();
            }
            node.get_array().push_back(std::move(new_value));
        } else {
            node = std::move(new_value);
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

    template <typename T> static T convert(const json& node, const std::string& path)
    {
        try {
            return boost::json::value_to<T>(node);
        } catch (const boost::system::system_error& e) {
            throw IpcMessageException("Parameter " + path + ": " + e.code().message());
        } catch (const std::exception& e) {
            throw IpcMessageException("Parameter " + path + ": " + e.what());
        }
    }

    template <typename T> static json to_json(const T& value, const std::string& path)
    {
        try {
            return boost::json::value_from(value);
        } catch (const std::exception& e) {
            throw IpcMessageException("Cannot set parameter " + path + ": " + e.what());
        }
    }

    bool strict_validation_;
    MsgType msg_type_;
    MsgVal msg_val_;
    unsigned int msg_id_;
    boost::posix_time::ptime msg_timestamp_;
    json params_; //!< Invariant: always holds a JSON object
};

} // namespace OdinData

#endif /* IPCMESSAGE_H_ */
