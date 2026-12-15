/*
 * rapidjson/Codec.cpp - JSON text reading and writing (RapidJSON fallback backend)
 *
 * Parsing is made to behave like the Boost.JSON backend:
 *  - kParseFullPrecisionFlag: doubles round-trip exactly (RapidJSON's default fast path does not)
 *  - kParseValidateEncodingFlag: invalid UTF-8 is rejected
 *  - duplicate object keys are collapsed afterwards: the last value wins and keeps the position
 *    of the first occurrence (RapidJSON would otherwise keep every copy)
 */

#include "detail/Codec.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <vector>

#include "ParamTreeImpl.h"
#include "detail/Timestamp.h"
#include "rapidjson/error/en.h"
#include "rapidjson/writer.h"

namespace OdinData {
namespace detail {

namespace {

constexpr unsigned kParseFlags = rapidjson::kParseValidateEncodingFlag | rapidjson::kParseFullPrecisionFlag;

bool same_name(const rj::Value& a, const rj::Value& b)
{
    return a.GetStringLength() == b.GetStringLength()
        && std::memcmp(a.GetString(), b.GetString(), a.GetStringLength()) == 0;
}

bool has_duplicate_names(const rj::Value& obj)
{
    const rapidjson::SizeType n = obj.MemberCount();
    if (n < 2) return false;
    auto members = obj.MemberBegin();
    if (n <= 16) {
        for (rapidjson::SizeType i = 0; i + 1 < n; ++i) {
            for (rapidjson::SizeType j = i + 1; j < n; ++j) {
                if (same_name(members[i].name, members[j].name)) return true;
            }
        }
        return false;
    }
    std::vector<std::string_view> names;
    names.reserve(n);
    for (rapidjson::SizeType i = 0; i < n; ++i) {
        names.emplace_back(members[i].name.GetString(), members[i].name.GetStringLength());
    }
    std::sort(names.begin(), names.end());
    return std::adjacent_find(names.begin(), names.end()) != names.end();
}

//! Collapses duplicate keys throughout the tree to match Boost.JSON: the last value wins (whole,
//! not merged) and takes the position of the first occurrence.
void collapse_duplicates(rj::Value& value)
{
    if (value.IsObject()) {
        if (has_duplicate_names(value)) {
            for (auto i = value.MemberBegin(); i != value.MemberEnd(); ++i) {
                for (auto j = i + 1; j != value.MemberEnd();) {
                    if (same_name(i->name, j->name)) {
                        i->value.Swap(j->value);
                        j = value.EraseMember(j); // order-preserving
                    } else {
                        ++j;
                    }
                }
            }
        }
        for (auto& member : value.GetObject()) {
            collapse_duplicates(member.value);
        }
    } else if (value.IsArray()) {
        for (auto& element : value.GetArray()) {
            collapse_duplicates(element);
        }
    }
}

//! Parses text; throws ParamTreeException with the error offset
rj::Value parse_value(std::string_view text, const char* context)
{
    rj::Document doc(&rj::allocator());
    doc.Parse<kParseFlags>(text.data(), text.size());
    if (doc.HasParseError()) {
        throw ParamTreeException(
            std::string("JSON parse error ") + context + "at offset " + std::to_string(doc.GetErrorOffset()) + " : "
            + rapidjson::GetParseError_En(doc.GetParseError())
        );
    }
    rj::Value value;
    value.Swap(doc); // all memory comes from the shared CrtAllocator, so it can outlive doc
    collapse_duplicates(value);
    return value;
}

std::string_view string_attr(const rj::Value& doc, const char* name)
{
    auto it = doc.FindMember(name);
    if (it != doc.MemberEnd() && it->value.IsString()) {
        return std::string_view(it->value.GetString(), it->value.GetStringLength());
    }
    return std::string_view();
}

//! RapidJSON output stream appending to a std::string
struct StringAppender {
    using Ch = char;
    std::string& out;
    void Put(char c) { out.push_back(c); }
    void Flush() { }
};

} // namespace

ParsedMessage parse_message(std::string_view text)
{
    rj::Value doc = parse_value(text, "creating message from string ");
    if (!doc.IsObject()) {
        throw ParamTreeException("Message is not a JSON object");
    }

    ParsedMessage msg;
    msg.msg_type = IpcMessage::valid_msg_type(string_attr(doc, "msg_type"));
    msg.msg_val = IpcMessage::valid_msg_val(string_attr(doc, "msg_val"));
    msg.timestamp = parse_iso_timestamp(string_attr(doc, "timestamp"));

    auto id = doc.FindMember("id");
    if (id != doc.MemberEnd()) {
        // As Boost.JSON's to_number<unsigned>: integers only, within range
        const rj::Value& v = id->value;
        bool valid = false;
        if (v.IsInt64()) {
            valid = v.GetInt64() >= 0 && v.GetInt64() <= std::numeric_limits<unsigned int>::max();
        } else if (v.IsUint64()) {
            valid = v.GetUint64() <= std::numeric_limits<unsigned int>::max();
        }
        msg.id_state = valid ? ParsedMessage::IdState::Valid : ParsedMessage::IdState::Invalid;
        msg.id = valid ? static_cast<unsigned int>(v.GetUint64()) : 0;
    }

    auto params = doc.FindMember("params");
    if (params != doc.MemberEnd() && params->value.IsObject()) {
        msg.has_params = true;
        msg.params = ParamTreeAccess::make(std::move(params->value));
    }
    return msg;
}

ParamTree parse_tree(std::string_view text)
{
    return ParamTreeAccess::make(parse_value(text, ""));
}

void append_json(std::string& out, const ParamTree& tree, std::string_view path)
{
    const rj::Value* node = ParamTreeAccess::find(tree, path);
    if (!node) {
        throw ParamTreeException("Missing parameter " + std::string(path));
    }
    // Write straight into out: no intermediate buffer, no copy of the tree
    StringAppender stream { out };
    rapidjson::Writer<StringAppender, rapidjson::UTF8<>, rapidjson::UTF8<>, rj::Allocator> writer(stream);
    if (!node->Accept(writer)) {
        throw ParamTreeException("Failed to write parameter " + std::string(path)); // unreachable: values are finite
    }
}

} // namespace detail
} // namespace OdinData
