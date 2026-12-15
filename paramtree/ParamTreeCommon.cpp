/*
 * ParamTreeCommon.cpp - ParamTree members that do not depend on the backend
 */

#include "ParamTree.h"

namespace OdinData {

std::vector<ParamTree> ParamTree::elements(std::string_view path) const
{
    return get<std::vector<ParamTree>>(path);
}

const char* to_string(ParamTree::Kind kind)
{
    switch (kind) {
    case ParamTree::Kind::Null:
        return "null";
    case ParamTree::Kind::Bool:
        return "bool";
    case ParamTree::Kind::Int:
        return "int";
    case ParamTree::Kind::UInt:
        return "uint";
    case ParamTree::Kind::Double:
        return "double";
    case ParamTree::Kind::String:
        return "string";
    case ParamTree::Kind::Array:
        return "array";
    case ParamTree::Kind::Object:
        return "object";
    }
    return "unknown";
}

} // namespace OdinData
