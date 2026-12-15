/*!
 * rapidjson/ParamTreeImpl.h - PRIVATE: ParamTree implementation details (RapidJSON backend)
 *
 * Fallback backend for platforms without Boost.JSON >= 1.83 (Ubuntu 22.04), using the RapidJSON
 * copy already vendored in odin-data. Included only by this backend's implementation files; it
 * must never be included from a public header or installed.
 *
 * Values use CrtAllocator (malloc/free) rather than RapidJSON's default MemoryPoolAllocator. The
 * pool never frees memory until its document is destroyed, so long-lived trees that are updated
 * repeatedly would keep growing; with CrtAllocator each value owns and frees its own memory, and
 * a value can live outside any Document.
 */

#ifndef PARAMTREE_IMPL_H_
#define PARAMTREE_IMPL_H_

#include <string_view>

#include "ParamTree.h"

// RapidJSON reports misuse through RAPIDJSON_ASSERT; make it throw rather than abort. The backend
// checks kinds before every access, so this is a safety net only.
#ifdef RAPIDJSON_ASSERT
#undef RAPIDJSON_ASSERT
#endif
#define RAPIDJSON_ASSERT(x)                                                                                            \
    do {                                                                                                               \
        if (!(x)) throw ::OdinData::ParamTreeException("RapidJSON assertion failed: " #x);                             \
    } while (0)

#include "rapidjson/allocators.h"
#include "rapidjson/document.h"

namespace OdinData {

namespace rj {
using Allocator = rapidjson::CrtAllocator;
using Value = rapidjson::GenericValue<rapidjson::UTF8<>, Allocator>;
using Document = rapidjson::GenericDocument<rapidjson::UTF8<>, Allocator, Allocator>;

//! CrtAllocator is stateless (malloc/free), so one shared instance serves every value
inline Allocator& allocator()
{
    static Allocator instance;
    return instance;
}

//! Deep copy (RapidJSON values are move-only)
inline Value copy(const Value& value)
{
    return Value(value, allocator());
}
} // namespace rj

struct ParamTree::Impl {
    rj::Value value;

    explicit Impl(rj::Value&& v) : value(std::move(v)) { }
    Impl(const Impl& other) : value(other.value, rj::allocator()) { }
};

//! Gives the backend's implementation files direct access to the underlying value
struct ParamTreeAccess {
    static const rj::Value& root(const ParamTree& tree);
    static rj::Value& root(ParamTree& tree);
    static ParamTree make(rj::Value&& value);
    static const rj::Value* find(const ParamTree& tree, std::string_view path);
};

} // namespace OdinData

#endif /* PARAMTREE_IMPL_H_ */
