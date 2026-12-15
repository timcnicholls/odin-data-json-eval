/*!
 * detail/Codec.h - PRIVATE: the text encoding functions each ParamTree backend must provide
 *
 * Everything that reads or writes JSON text goes through these three functions, so a backend
 * consists of these plus the ParamTree member functions (ParamTree.cpp). The IpcMessage envelope
 * logic, timestamps and ParamContainer are shared by all backends.
 */

#ifndef PARAMTREE_CODEC_H_
#define PARAMTREE_CODEC_H_

#include <string>
#include <string_view>

#include <boost/date_time/posix_time/posix_time_types.hpp>

#include "IpcMessage.h"
#include "ParamTree.h"

namespace OdinData {
namespace detail {

//! The parts of an encoded IpcMessage, as extracted by the backend
struct ParsedMessage {
    enum class IdState { Missing, Valid, Invalid };

    IpcMessage::MsgType msg_type = IpcMessage::MsgTypeIllegal; //!< Illegal if missing or unknown
    IpcMessage::MsgVal msg_val = IpcMessage::MsgValIllegal;    //!< Illegal if missing or unknown
    boost::posix_time::ptime timestamp { boost::posix_time::not_a_date_time };
    IdState id_state = IdState::Missing;
    unsigned int id = 0;
    bool has_params = false; //!< true if a "params" member holding an object was present
    ParamTree params;
};

//! Parses an encoded message. Throws ParamTreeException (with the byte offset) on a syntax error
//! or if the message is not an object.
ParsedMessage parse_message(std::string_view text);

//! Parses JSON text into a tree (any root kind). Throws ParamTreeException on a syntax error.
ParamTree parse_tree(std::string_view text);

//! Appends the JSON text of the tree, or of the subtree at path, to out without copying it.
//! Throws ParamTreeException if path does not exist.
void append_json(std::string& out, const ParamTree& tree, std::string_view path = {});

} // namespace detail
} // namespace OdinData

#endif /* PARAMTREE_CODEC_H_ */
