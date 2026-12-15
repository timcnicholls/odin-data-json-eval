/*
 * rapidjson/ParamTree.cpp - ParamTree implementation over RapidJSON (fallback backend)
 *
 * Must behave exactly like the Boost.JSON backend; test_Backend.cpp pins down the differences
 * between the two libraries that this file has to smooth over (numeric conversion rules, kinds,
 * member order on erase).
 */

#include "ParamTreeImpl.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>

#include "detail/ParamTreeCommon.h"

namespace OdinData {

using detail::parse_array_index;
using detail::split_path;

// ---------------------------------------------------------------------------------------------
// ParamTreeAccess
// ---------------------------------------------------------------------------------------------

const rj::Value& ParamTreeAccess::root(const ParamTree& tree)
{
    static const rj::Value empty_object(rapidjson::kObjectType);
    return tree.impl_ ? tree.impl_->value : empty_object;
}

rj::Value& ParamTreeAccess::root(ParamTree& tree)
{
    if (!tree.impl_) {
        tree.impl_ = std::make_unique<ParamTree::Impl>(rj::Value(rapidjson::kObjectType));
    }
    return tree.impl_->value;
}

ParamTree ParamTreeAccess::make(rj::Value&& value)
{
    ParamTree tree;
    tree.impl_ = std::make_unique<ParamTree::Impl>(std::move(value));
    return tree;
}

namespace {

using Access = ParamTreeAccess;

const char* kind_name(const rj::Value& v)
{
    if (v.IsNull()) return "null";
    if (v.IsBool()) return "bool";
    if (v.IsInt64()) return "int64";
    if (v.IsUint64()) return "uint64";
    if (v.IsDouble()) return "double";
    if (v.IsString()) return "string";
    if (v.IsArray()) return "array";
    return "object";
}

//! A non-owning key for lookups (never stored in a tree)
inline rj::Value key_ref(const std::string& token)
{
    return rj::Value(rapidjson::StringRef(token.data(), token.size()));
}

inline rj::Value key_copy(const char* data, std::size_t size)
{
    return rj::Value(data, static_cast<rapidjson::SizeType>(size), rj::allocator());
}

const rj::Value* find_child(const rj::Value& node, const std::string& token)
{
    if (node.IsObject()) {
        auto it = node.FindMember(key_ref(token));
        return it == node.MemberEnd() ? nullptr : &it->value;
    }
    if (node.IsArray()) {
        std::size_t index = 0;
        if (parse_array_index(token, index) && index < node.Size()) {
            return &node[static_cast<rapidjson::SizeType>(index)];
        }
    }
    return nullptr;
}

const rj::Value* find_node(const rj::Value& root, std::string_view path)
{
    const rj::Value* node = &root;
    for (const std::string& token : split_path(path)) {
        node = find_child(*node, token);
        if (!node) return nullptr;
    }
    return node;
}

const rj::Value& require_node(const rj::Value& root, std::string_view path)
{
    const rj::Value* node = find_node(root, path);
    if (!node) {
        throw ParamTreeException("Missing parameter " + std::string(path));
    }
    return *node;
}

rj::Value& writable_node(rj::Value& root, std::string_view path, bool& append)
{
    const std::vector<std::string> tokens = detail::parse_set_path(path, append);

    // Check the whole path first so that a failure leaves the tree unmodified
    const rj::Value* probe = &root;
    for (const std::string& token : tokens) {
        if (!probe->IsObject()) {
            throw ParamTreeException(
                "Cannot set parameter " + std::string(path) + ": parent of '" + token + "' is " + kind_name(*probe)
            );
        }
        auto it = probe->FindMember(key_ref(token));
        if (it == probe->MemberEnd()) break; // remainder will be created
        probe = &it->value;
    }

    rj::Value* node = &root;
    for (const std::string& token : tokens) {
        if (node->IsNull()) {
            node->SetObject();
        }
        auto it = node->FindMember(key_ref(token));
        if (it == node->MemberEnd()) {
            node->AddMember(key_copy(token.data(), token.size()), rj::Value(), rj::allocator());
            it = node->MemberEnd() - 1;
        }
        node = &it->value;
    }
    return *node;
}

// ---------------------------------------------------------------------------------------------
// Conversions: these reproduce Boost.JSON's value_to / value_from rules
// ---------------------------------------------------------------------------------------------

[[noreturn]] void conversion_error(const rj::Value& node, std::string_view path, const char* why)
{
    throw ParamTreeException("Parameter " + std::string(path) + " (" + kind_name(node) + "): " + why);
}

template <typename T> T to_integer(const rj::Value& node, std::string_view path)
{
    using limits = std::numeric_limits<T>;
    if (node.IsInt64()) {
        const std::int64_t v = node.GetInt64();
        if constexpr (std::is_unsigned_v<T>) {
            if (v < 0 || static_cast<std::uint64_t>(v) > limits::max()) conversion_error(node, path, "out of range");
        } else {
            if (v < static_cast<std::int64_t>(limits::min()) || v > static_cast<std::int64_t>(limits::max())) {
                conversion_error(node, path, "out of range");
            }
        }
        return static_cast<T>(v);
    }
    if (node.IsUint64()) { // only values above INT64_MAX get here
        if (node.GetUint64() > static_cast<std::uint64_t>(limits::max())) conversion_error(node, path, "out of range");
        return static_cast<T>(node.GetUint64());
    }
    if (node.IsDouble()) {
        // Accepted only if integral and in range. Bounds are powers of two, which doubles
        // represent exactly (limits::max() itself may not be representable).
        const double d = node.GetDouble();
        const double upper = std::ldexp(1.0, limits::digits);
        const double lower = limits::is_signed ? -upper : 0.0;
        if (d != std::trunc(d)) conversion_error(node, path, "not an integer");
        if (!(d >= lower && d < upper)) conversion_error(node, path, "out of range");
        return static_cast<T>(d);
    }
    conversion_error(node, path, "not a number");
}

template <typename T> T to_scalar(const rj::Value& node, std::string_view path)
{
    if constexpr (std::is_same_v<T, bool>) {
        if (!node.IsBool()) conversion_error(node, path, "not a bool");
        return node.GetBool();
    } else if constexpr (std::is_same_v<T, std::string>) {
        if (!node.IsString()) conversion_error(node, path, "not a string");
        return std::string(node.GetString(), node.GetStringLength());
    } else if constexpr (std::is_floating_point_v<T>) {
        if (!node.IsNumber()) conversion_error(node, path, "not a number");
        return static_cast<T>(node.GetDouble()); // like Boost.JSON: not range checked
    } else if constexpr (std::is_same_v<T, ParamTree>) {
        return Access::make(rj::copy(node));
    } else {
        return to_integer<T>(node, path);
    }
}

template <typename T> T from_value(const rj::Value& node, std::string_view path)
{
    if constexpr (detail::is_vector<T>::value) {
        if (!node.IsArray()) conversion_error(node, path, "not an array");
        T out;
        out.reserve(node.Size());
        for (const auto& element : node.GetArray()) {
            out.push_back(to_scalar<typename T::value_type>(element, path));
        }
        return out;
    } else {
        return to_scalar<T>(node, path);
    }
}

template <typename T> rj::Value scalar_value(const T& value)
{
    rj::Value v;
    if constexpr (std::is_same_v<T, bool>) {
        v.SetBool(value);
    } else if constexpr (std::is_same_v<T, std::string>) {
        v.SetString(value.data(), static_cast<rapidjson::SizeType>(value.size()), rj::allocator());
    } else if constexpr (std::is_floating_point_v<T>) {
        v.SetDouble(static_cast<double>(value));
    } else if constexpr (std::is_same_v<T, ParamTree>) {
        v = rj::copy(Access::root(value));
    } else if constexpr (std::is_signed_v<T>) {
        v.SetInt64(static_cast<std::int64_t>(value));
    } else {
        v.SetUint64(static_cast<std::uint64_t>(value));
    }
    return v;
}

template <typename T> rj::Value to_value(const T& value)
{
    if constexpr (detail::is_vector<T>::value) {
        rj::Value arr(rapidjson::kArrayType);
        arr.Reserve(static_cast<rapidjson::SizeType>(value.size()), rj::allocator());
        for (const auto& element : value) {
            arr.PushBack(scalar_value<typename T::value_type>(element), rj::allocator());
        }
        return arr;
    } else {
        return scalar_value(value);
    }
}

bool numbers_equal(const rj::Value& lhs, const rj::Value& rhs)
{
    if (lhs.IsDouble() || rhs.IsDouble()) return lhs.GetDouble() == rhs.GetDouble();
    if (lhs.IsInt64() && rhs.IsInt64()) return lhs.GetInt64() == rhs.GetInt64();
    if (lhs.IsUint64() && rhs.IsUint64()) return lhs.GetUint64() == rhs.GetUint64();
    return false; // a negative int64 and a uint64 above INT64_MAX
}

bool deep_equal(const rj::Value& lhs, const rj::Value& rhs)
{
    if (lhs.IsObject() && rhs.IsObject()) {
        if (lhs.MemberCount() != rhs.MemberCount()) return false;
        for (const auto& member : lhs.GetObject()) {
            auto it = rhs.FindMember(member.name);
            if (it == rhs.MemberEnd() || !deep_equal(member.value, it->value)) return false;
        }
        return true;
    }
    if (lhs.IsArray() && rhs.IsArray()) {
        if (lhs.Size() != rhs.Size()) return false;
        for (rapidjson::SizeType i = 0; i < lhs.Size(); ++i) {
            if (!deep_equal(lhs[i], rhs[i])) return false;
        }
        return true;
    }
    if (lhs.IsNumber() && rhs.IsNumber()) return numbers_equal(lhs, rhs);
    if (lhs.IsString() && rhs.IsString()) {
        return lhs.GetStringLength() == rhs.GetStringLength()
            && std::memcmp(lhs.GetString(), rhs.GetString(), lhs.GetStringLength()) == 0;
    }
    if (lhs.IsBool() && rhs.IsBool()) return lhs.GetBool() == rhs.GetBool();
    return lhs.IsNull() && rhs.IsNull();
}

void merge_into(rj::Value& dst, const rj::Value& src)
{
    for (const auto& member : src.GetObject()) {
        auto it = dst.FindMember(member.name);
        if (it != dst.MemberEnd() && it->value.IsObject() && member.value.IsObject()) {
            merge_into(it->value, member.value);
        } else if (it != dst.MemberEnd()) {
            rj::Value replacement = rj::copy(member.value);
            it->value.Swap(replacement);
        } else {
            dst.AddMember(key_copy(member.name.GetString(), member.name.GetStringLength()), rj::copy(member.value), rj::allocator());
        }
    }
}

//! Kind by value: IsInt64 is true for any integer that fits in int64, signed or not
ParamTree::Kind to_kind(const rj::Value& v)
{
    if (v.IsNull()) return ParamTree::Kind::Null;
    if (v.IsBool()) return ParamTree::Kind::Bool;
    if (v.IsInt64()) return ParamTree::Kind::Int;
    if (v.IsUint64()) return ParamTree::Kind::UInt;
    if (v.IsDouble()) return ParamTree::Kind::Double;
    if (v.IsString()) return ParamTree::Kind::String;
    if (v.IsArray()) return ParamTree::Kind::Array;
    return ParamTree::Kind::Object;
}

} // namespace

const rj::Value* ParamTreeAccess::find(const ParamTree& tree, std::string_view path)
{
    return find_node(root(tree), path);
}

// ---------------------------------------------------------------------------------------------
// Special members
// ---------------------------------------------------------------------------------------------

ParamTree::ParamTree() noexcept = default;
ParamTree::~ParamTree() = default;
ParamTree::ParamTree(ParamTree&& other) noexcept = default;
ParamTree& ParamTree::operator=(ParamTree&& other) noexcept = default;

ParamTree::ParamTree(const ParamTree& other) :
    impl_(other.impl_ ? std::make_unique<Impl>(*other.impl_) : nullptr)
{
}

ParamTree& ParamTree::operator=(const ParamTree& other)
{
    if (this != &other) {
        impl_ = other.impl_ ? std::make_unique<Impl>(*other.impl_) : nullptr;
    }
    return *this;
}

// ---------------------------------------------------------------------------------------------
// Queries
// ---------------------------------------------------------------------------------------------

bool ParamTree::has(std::string_view path) const
{
    return find_node(Access::root(*this), path) != nullptr;
}

ParamTree::Kind ParamTree::kind(std::string_view path) const
{
    return to_kind(require_node(Access::root(*this), path));
}

std::size_t ParamTree::size(std::string_view path) const
{
    const rj::Value& node = require_node(Access::root(*this), path);
    if (node.IsArray()) return node.Size();
    if (node.IsObject()) return node.MemberCount();
    throw ParamTreeException("Parameter " + std::string(path) + " is " + kind_name(node) + ", which has no size");
}

std::vector<std::string> ParamTree::names(std::string_view path) const
{
    const rj::Value& node = require_node(Access::root(*this), path);
    if (!node.IsObject()) {
        throw ParamTreeException("Parameter " + std::string(path) + " is " + kind_name(node) + ", not object");
    }
    std::vector<std::string> out;
    out.reserve(node.MemberCount());
    for (const auto& member : node.GetObject()) {
        out.emplace_back(member.name.GetString(), member.name.GetStringLength());
    }
    return out;
}

template <typename T> T ParamTree::get_impl(std::string_view path) const
{
    return from_value<T>(require_node(Access::root(*this), path), path);
}

// ---------------------------------------------------------------------------------------------
// Modification
// ---------------------------------------------------------------------------------------------

template <typename T> void ParamTree::set_impl(std::string_view path, const T& value)
{
    detail::check_finite(value, path);
    rj::Value new_value = to_value(value);
    bool append = false;
    rj::Value& node = writable_node(Access::root(*this), path, append);
    if (append) {
        if (!node.IsArray()) {
            node.SetArray();
        }
        node.PushBack(new_value, rj::allocator()); // moves new_value
    } else {
        node.Swap(new_value);
    }
}

template <typename T> void ParamTree::set_root(const T& value)
{
    detail::check_finite(value, "(root)");
    rj::Value new_value = to_value(value);
    Access::root(*this).Swap(new_value);
}

void ParamTree::merge(const ParamTree& other, std::string_view prefix)
{
    const rj::Value& src = Access::root(other);
    rj::Value* dst = &Access::root(*this);
    if (!split_path(prefix).empty()) {
        bool append = false;
        dst = &writable_node(*dst, prefix, append);
        if (append) {
            throw ParamTreeException("Array suffix not permitted in merge prefix: " + std::string(prefix));
        }
    }
    if (src.IsObject() && (dst->IsObject() || dst->IsNull())) {
        if (dst->IsNull()) dst->SetObject();
        merge_into(*dst, src);
    } else {
        rj::Value replacement = rj::copy(src);
        dst->Swap(replacement);
    }
}

bool ParamTree::erase(std::string_view path)
{
    std::vector<std::string> tokens = split_path(path);
    if (tokens.empty() || !impl_) {
        return false;
    }
    std::string last = tokens.back();
    tokens.pop_back();
    std::string parent_path;
    for (const auto& token : tokens) {
        if (!parent_path.empty()) parent_path += '/';
        parent_path += token;
    }
    rj::Value* parent = const_cast<rj::Value*>(find_node(impl_->value, parent_path));
    if (!parent) return false;
    if (parent->IsObject()) {
        auto it = parent->FindMember(key_ref(last));
        if (it == parent->MemberEnd()) return false;
        parent->EraseMember(it); // keeps the remaining members in order (RemoveMember would not)
        return true;
    }
    if (parent->IsArray()) {
        std::size_t index = 0;
        if (parse_array_index(last, index) && index < parent->Size()) {
            parent->Erase(parent->Begin() + index);
            return true;
        }
    }
    return false;
}

bool operator==(const ParamTree& lhs, const ParamTree& rhs)
{
    return deep_equal(ParamTreeAccess::root(lhs), ParamTreeAccess::root(rhs));
}

#include "detail/ParamTreeInstantiate.inc"

} // namespace OdinData
