/*
 * boostjson/Codec.cpp - JSON text reading and writing (Boost.JSON backend)
 */

#include "detail/Codec.h"

#include <boost/json/serializer.hpp>
#include <boost/json/stream_parser.hpp>

#include "ParamTreeImpl.h"
#include "detail/Timestamp.h"

namespace OdinData {
namespace detail {

namespace {

//! Parses text with precise number handling; throws ParamTreeException with the error offset
boost::json::value parse_value(std::string_view text, const char* context)
{
    // stream_parser rather than boost::json::parse() so that the error offset can be reported
    boost::json::stream_parser parser({}, parse_options());
    boost::system::error_code ec;
    std::size_t consumed = parser.write(text.data(), text.size(), ec);
    if (!ec) {
        parser.finish(ec);
    }
    if (ec) {
        throw ParamTreeException(
            std::string("JSON parse error ") + context + "at offset " + std::to_string(consumed) + " : " + ec.message()
        );
    }
    return parser.release();
}

std::string_view string_attr(const boost::json::object& doc, std::string_view name)
{
    if (const auto* attr = doc.if_contains(name)) {
        if (const auto* str = attr->if_string()) {
            return std::string_view(str->data(), str->size());
        }
    }
    return std::string_view();
}

} // namespace

ParsedMessage parse_message(std::string_view text)
{
    boost::json::value doc = parse_value(text, "creating message from string ");
    auto* obj = doc.if_object();
    if (!obj) {
        throw ParamTreeException("Message is not a JSON object");
    }

    ParsedMessage msg;
    msg.msg_type = IpcMessage::valid_msg_type(string_attr(*obj, "msg_type"));
    msg.msg_val = IpcMessage::valid_msg_val(string_attr(*obj, "msg_val"));
    msg.timestamp = parse_iso_timestamp(string_attr(*obj, "timestamp"));

    if (const auto* id = obj->if_contains("id")) {
        boost::system::error_code ec;
        unsigned int value = 0;
        if (id->is_int64() || id->is_uint64()) {
            value = id->to_number<unsigned int>(ec);
        } else {
            ec = boost::json::error::not_number;
        }
        msg.id_state = ec ? ParsedMessage::IdState::Invalid : ParsedMessage::IdState::Valid;
        msg.id = ec ? 0 : value;
    }

    auto* params = obj->if_contains("params");
    if (params && params->is_object()) {
        msg.has_params = true;
        msg.params = ParamTreeAccess::make(std::move(*params));
    }
    return msg;
}

ParamTree parse_tree(std::string_view text)
{
    return ParamTreeAccess::make(parse_value(text, ""));
}

void append_json(std::string& out, const ParamTree& tree, std::string_view path)
{
    const boost::json::value* node = ParamTreeAccess::find(tree, path);
    if (!node) {
        throw ParamTreeException("Missing parameter " + std::string(path));
    }
    // Stream straight into out: no intermediate string, no copy of the tree
    boost::json::serializer sr;
    sr.reset(node);
    char buf[4096];
    while (!sr.done()) {
        out.append(sr.read(buf));
    }
}

} // namespace detail
} // namespace OdinData
