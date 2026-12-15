/*!
 * ParamTreeJson.h - JSON text encoding for ParamTree (prototype)
 *
 * Kept separate from ParamTree.h so that the tree type itself makes no assumption about text
 * format. Another encoding (e.g. MessagePack) would sit alongside this as a sibling header.
 */

#ifndef PARAMTREEJSON_H_
#define PARAMTREEJSON_H_

#include <ostream>
#include <string>
#include <string_view>

#include "ParamTree.h"

namespace OdinData {

//! Serialises a tree to compact JSON text
std::string params_to_json(const ParamTree& tree);

//! Parses JSON text into a tree. The root may be any JSON value. Throws ParamTreeException
//! (including the byte offset) on a syntax error.
ParamTree params_from_json(std::string_view text);

//! Writes a tree as compact JSON text
std::ostream& operator<<(std::ostream& os, const ParamTree& tree);

} // namespace OdinData

#endif /* PARAMTREEJSON_H_ */
