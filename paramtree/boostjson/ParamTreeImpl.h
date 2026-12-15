/*!
 * boostjson/ParamTreeImpl.h - PRIVATE: ParamTree implementation details (Boost.JSON backend)
 *
 * Included only by the Boost.JSON backend's implementation files. It must never be included from
 * a public header or installed.
 */

#ifndef PARAMTREE_IMPL_H_
#define PARAMTREE_IMPL_H_

#include <string_view>

#include <boost/json/parse_options.hpp>
#include <boost/json/value.hpp>

#include "ParamTree.h"

namespace OdinData {

struct ParamTree::Impl {
    boost::json::value value;
};

//! Gives the backend's implementation files direct access to the underlying value
struct ParamTreeAccess {
    //! Root value of a tree (a shared empty object if the tree has never been written)
    static const boost::json::value& root(const ParamTree& tree);

    //! Mutable root value, allocating an empty object if necessary
    static boost::json::value& root(ParamTree& tree);

    //! Wraps an existing value in a tree, taking ownership
    static ParamTree make(boost::json::value&& value);

    //! Finds the value at path without copying it; returns nullptr if missing
    static const boost::json::value* find(const ParamTree& tree, std::string_view path);
};

//! Parse options used everywhere. Precise number parsing is required for doubles to survive a
//! serialise/parse round trip exactly: in the default (imprecise) mode about 10-30% of doubles
//! come back one unit in the last place out.
inline boost::json::parse_options parse_options()
{
    boost::json::parse_options options;
    options.numbers = boost::json::number_precision::precise;
    return options;
}

} // namespace OdinData

#endif /* PARAMTREE_IMPL_H_ */
