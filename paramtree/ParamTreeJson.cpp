/*
 * ParamTreeJson.cpp - JSON text encoding for ParamTree (shared by all backends)
 */

#include "ParamTreeJson.h"

#include "detail/Codec.h"

namespace OdinData {

std::string params_to_json(const ParamTree& tree)
{
    std::string out;
    detail::append_json(out, tree);
    return out;
}

ParamTree params_from_json(std::string_view text)
{
    return detail::parse_tree(text);
}

std::ostream& operator<<(std::ostream& os, const ParamTree& tree)
{
    return os << params_to_json(tree);
}

} // namespace OdinData
