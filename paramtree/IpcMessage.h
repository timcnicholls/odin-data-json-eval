/*!
 * IpcMessage.h - Inter-Process Communication message class (ParamTree prototype)
 *
 * An IpcMessage is an envelope (type, value, id, timestamp) around a ParamTree of parameters.
 * No JSON library type appears in this header: subtrees are exchanged as ParamTree, which
 * replaces get_param<const rapidjson::Value&>, the rapidjson::Value constructor, copy_params()
 * and update(const rapidjson::Value&, prefix).
 *
 * Paths follow ParamTree conventions: "a/b/c", "list[]" to append, "dims/0" to read an element.
 */

#ifndef IPCMESSAGE_H_
#define IPCMESSAGE_H_

#include <ctime>
#include <exception>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <boost/date_time/posix_time/posix_time.hpp>

#include "ParamTree.h"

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

//! IpcMessage - inter-process communication message format class
class IpcMessage {
public:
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

    //! Construct a message by parsing an encoded message string
    explicit IpcMessage(const char* encoded_msg, bool strict_validation = true);
    explicit IpcMessage(const std::string& encoded_msg, bool strict_validation = true);

    //! Construct a message with the given parameters (the tree root must be an object)
    explicit IpcMessage(
        ParamTree params, MsgType msg_type = MsgTypeIllegal, MsgVal msg_val = MsgValIllegal,
        bool strict_validation = true
    );

    // -----------------------------------------------------------------------------------------
    // Parameter access
    // -----------------------------------------------------------------------------------------

    //! Gets a parameter converted to T (any ParamTree-supported type, including ParamTree
    //! itself for a subtree). Throws IpcMessageException if missing or not convertible.
    template <typename T> T get_param(std::string_view path) const
    {
        try {
            return params_.get<T>(path);
        } catch (const ParamTreeException& e) {
            throw IpcMessageException(e.what());
        }
    }

    //! Gets a parameter, returning default_value if it is missing
    template <typename T> T get_param(std::string_view path, const T& default_value) const
    {
        try {
            return params_.get<T>(path, default_value);
        } catch (const ParamTreeException& e) {
            throw IpcMessageException(e.what());
        }
    }

    //! Sets a parameter, creating intermediate objects ("[]" suffix appends to an array)
    template <typename T> void set_param(std::string_view path, const T& value)
    {
        try {
            params_.set(path, value);
        } catch (const ParamTreeException& e) {
            throw IpcMessageException(e.what());
        }
    }
    void set_param(std::string_view path, const char* value) { set_param(path, std::string(value)); }

    //! Returns true if a parameter exists at path
    bool has_param(std::string_view path) const { return params_.has(path); }

    //! Returns the names of all top-level parameters
    std::vector<std::string> get_param_names() const { return params_.names(); }

    //! Read-only and mutable access to the whole parameter tree
    const ParamTree& params() const { return params_; }
    ParamTree& params() { return params_; }

    //! Replaces top-level parameters with those of another message
    void update(const IpcMessage& other);

    //! Recursively merges a tree into the parameters, optionally under a path prefix
    void update(const ParamTree& values, std::string_view prefix = {});

    // -----------------------------------------------------------------------------------------
    // Message attributes
    // -----------------------------------------------------------------------------------------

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

    // -----------------------------------------------------------------------------------------
    // Encoding
    // -----------------------------------------------------------------------------------------

    //! Returns the complete encoded message
    [[nodiscard]] std::string encode() const;

    //! Returns the encoded parameters, or the subtree at path
    [[nodiscard]] std::string encode_params(std::string_view path = {}) const;

    static MsgType valid_msg_type(std::string_view name);
    static std::string valid_msg_type(MsgType msg_type);
    static MsgVal valid_msg_val(std::string_view name);
    static std::string valid_msg_val(MsgVal msg_val);

    friend bool operator==(const IpcMessage& lhs, const IpcMessage& rhs);
    friend bool operator!=(const IpcMessage& lhs, const IpcMessage& rhs);
    friend std::ostream& operator<<(std::ostream& os, const IpcMessage& msg);

private:
    void parse(std::string_view encoded_msg);

    bool strict_validation_;
    MsgType msg_type_;
    MsgVal msg_val_;
    unsigned int msg_id_;
    boost::posix_time::ptime msg_timestamp_;
    ParamTree params_; //!< Invariant: root is always an object
};

} // namespace OdinData

#endif /* IPCMESSAGE_H_ */
