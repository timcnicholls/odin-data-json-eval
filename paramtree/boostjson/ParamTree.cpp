/*
 * boostjson/ParamTree.cpp - ParamTree implementation over Boost.JSON (prototype)
 */

#include "ParamTreeImpl.h"

#include <cstdint>
#include <limits>

#include <boost/json/value_from.hpp>
#include <boost/json/value_to.hpp>
#include <boost/system/system_error.hpp>

#include "detail/ParamTreeCommon.h"

namespace OdinData {

namespace json = boost::json;
using detail::parse_array_index;
using detail::split_path;

// ---------------------------------------------------------------------------------------------
// ParamTreeAccess
// ---------------------------------------------------------------------------------------------

const json::value& ParamTreeAccess::root(const ParamTree& tree)
{
    static const json::value empty_object = json::object();
    return tree.impl_ ? tree.impl_->value : empty_object;
}

json::value& ParamTreeAccess::root(ParamTree& tree)
{
    if (!tree.impl_) {
        tree.impl_ = std::make_unique<ParamTree::Impl>(ParamTree::Impl { json::object() });
    }
    return tree.impl_->value;
}

ParamTree ParamTreeAccess::make(json::value&& value)
{
    ParamTree tree;
    tree.impl_ = std::make_unique<ParamTree::Impl>(ParamTree::Impl { std::move(value) });
    return tree;
}

namespace {

using Access = ParamTreeAccess;

const json::value* find_node(const json::value& root, std::string_view path)
{
    const json::value* node = &root;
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

const json::value& require_node(const json::value& root, std::string_view path)
{
    const json::value* node = find_node(root, path);
    if (!node) {
        throw ParamTreeException("Missing parameter " + std::string(path));
    }
    return *node;
}

//! Resolves path for writing, creating intermediate objects. Throws without modifying the tree
//! if the path is malformed or passes through an existing non-object value.
json::value& writable_node(json::value& root, std::string_view path, bool& append)
{
    const std::vector<std::string> tokens = detail::parse_set_path(path, append);

    const json::value* probe = &root;
    for (const std::string& token : tokens) {
        const auto* obj = probe->if_object();
        if (!obj) {
            throw ParamTreeException(
                "Cannot set parameter " + std::string(path) + ": parent of '" + token + "' is "
                + std::string(json::to_string(probe->kind()))
            );
        }
        probe = obj->if_contains(token);
        if (!probe) break; // remainder will be created
    }

    json::value* node = &root;
    for (const std::string& token : tokens) {
        if (node->is_null()) {
            node->emplace_object();
        }
        node = &node->get_object()[token]; // inserts a null member if absent
    }
    return *node;
}

template <typename T> T from_value(const json::value& node, std::string_view path)
{
    if constexpr (std::is_same_v<T, ParamTree>) {
        return Access::make(json::value(node));
    } else if constexpr (std::is_same_v<T, std::vector<ParamTree>>) {
        const auto* arr = node.if_array();
        if (!arr) {
            throw ParamTreeException(
                "Parameter " + std::string(path) + " is " + std::string(json::to_string(node.kind())) + ", not array"
            );
        }
        std::vector<ParamTree> out;
        out.reserve(arr->size());
        for (const auto& element : *arr) {
            out.push_back(Access::make(json::value(element)));
        }
        return out;
    } else {
        try {
            return json::value_to<T>(node);
        } catch (const boost::system::system_error& e) {
            throw ParamTreeException(
                "Parameter " + std::string(path) + " (" + std::string(json::to_string(node.kind()))
                + "): " + e.code().message()
            );
        } catch (const std::exception& e) {
            throw ParamTreeException("Parameter " + std::string(path) + ": " + e.what());
        }
    }
}

template <typename T> json::value to_value(const T& value)
{
    if constexpr (std::is_same_v<T, ParamTree>) {
        return Access::root(value); // copy
    } else if constexpr (std::is_same_v<T, std::vector<ParamTree>>) {
        json::array arr;
        arr.reserve(value.size());
        for (const auto& element : value) {
            arr.push_back(Access::root(element));
        }
        return arr;
    } else {
        return json::value_from(value);
    }
}

double as_double(const json::value& v)
{
    if (v.is_double()) return v.get_double();
    if (v.is_int64()) return static_cast<double>(v.get_int64());
    return static_cast<double>(v.get_uint64());
}

bool deep_equal(const json::value& lhs, const json::value& rhs)
{
    if (lhs.is_object() && rhs.is_object()) {
        const auto& lo = lhs.get_object();
        const auto& ro = rhs.get_object();
        if (lo.size() != ro.size()) return false;
        for (const auto& kv : lo) {
            const auto* rv = ro.if_contains(kv.key());
            if (!rv || !deep_equal(kv.value(), *rv)) return false;
        }
        return true;
    }
    if (lhs.is_array() && rhs.is_array()) {
        const auto& la = lhs.get_array();
        const auto& ra = rhs.get_array();
        if (la.size() != ra.size()) return false;
        for (std::size_t i = 0; i < la.size(); ++i) {
            if (!deep_equal(la[i], ra[i])) return false;
        }
        return true;
    }
    if (lhs.is_number() && rhs.is_number() && (lhs.is_double() || rhs.is_double())) {
        return as_double(lhs) == as_double(rhs);
    }
    return lhs == rhs; // Boost.JSON compares int64 with uint64 by value
}

void merge_into(json::object& dst, const json::object& src)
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

//! Kind is defined by value, so that both backends agree: an unsigned integer that fits in
//! int64 reports Int (RapidJSON cannot tell such values apart from signed ones).
ParamTree::Kind to_kind(const json::value& v)
{
    switch (v.kind()) {
    case json::kind::null:
        return ParamTree::Kind::Null;
    case json::kind::bool_:
        return ParamTree::Kind::Bool;
    case json::kind::int64:
        return ParamTree::Kind::Int;
    case json::kind::uint64:
        return v.get_uint64() <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())
            ? ParamTree::Kind::Int
            : ParamTree::Kind::UInt;
    case json::kind::double_:
        return ParamTree::Kind::Double;
    case json::kind::string:
        return ParamTree::Kind::String;
    case json::kind::array:
        return ParamTree::Kind::Array;
    case json::kind::object:
        return ParamTree::Kind::Object;
    }
    return ParamTree::Kind::Null;
}

} // namespace

const json::value* ParamTreeAccess::find(const ParamTree& tree, std::string_view path)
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
    const json::value& node = require_node(Access::root(*this), path);
    if (const auto* arr = node.if_array()) return arr->size();
    if (const auto* obj = node.if_object()) return obj->size();
    throw ParamTreeException(
        "Parameter " + std::string(path) + " is " + std::string(json::to_string(node.kind())) + ", which has no size"
    );
}

std::vector<std::string> ParamTree::names(std::string_view path) const
{
    const json::value& node = require_node(Access::root(*this), path);
    const auto* obj = node.if_object();
    if (!obj) {
        throw ParamTreeException(
            "Parameter " + std::string(path) + " is " + std::string(json::to_string(node.kind())) + ", not object"
        );
    }
    std::vector<std::string> out;
    out.reserve(obj->size());
    for (const auto& kv : *obj) {
        out.emplace_back(kv.key());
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
    // Check and convert first so that a failure leaves the tree unmodified
    detail::check_finite(value, path);
    json::value new_value = to_value(value);
    bool append = false;
    json::value& node = writable_node(Access::root(*this), path, append);
    if (append) {
        if (!node.is_array()) {
            node.emplace_array();
        }
        node.get_array().push_back(std::move(new_value));
    } else {
        node = std::move(new_value);
    }
}

template <typename T> void ParamTree::set_root(const T& value)
{
    detail::check_finite(value, "(root)");
    Access::root(*this) = to_value(value);
}

void ParamTree::merge(const ParamTree& other, std::string_view prefix)
{
    const json::value& src = Access::root(other);
    json::value* dst = &Access::root(*this);
    if (!split_path(prefix).empty()) {
        bool append = false;
        dst = &writable_node(*dst, prefix, append);
        if (append) {
            throw ParamTreeException("Array suffix not permitted in merge prefix: " + std::string(prefix));
        }
    }
    if (src.is_object() && (dst->is_object() || dst->is_null())) {
        if (dst->is_null()) dst->emplace_object();
        merge_into(dst->get_object(), src.get_object());
    } else {
        *dst = src;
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
    json::value* parent = const_cast<json::value*>(find_node(impl_->value, parent_path));
    if (!parent) return false;
    if (auto* obj = parent->if_object()) {
        // stable_erase keeps the remaining members in order; plain erase() would move the last
        // member into the gap
        return obj->stable_erase(last) > 0;
    }
    if (auto* arr = parent->if_array()) {
        std::size_t index = 0;
        if (parse_array_index(last, index) && index < arr->size()) {
            arr->erase(arr->begin() + static_cast<std::ptrdiff_t>(index));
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
