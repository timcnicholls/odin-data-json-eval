/*!
 * ParamTree.h - library-neutral tree of parameters (prototype)
 *
 * A ParamTree owns a tree of values in the JSON data model (null, bool, integer, double,
 * string, array, object) without exposing any JSON library. The implementation (currently
 * Boost.JSON) is hidden behind a private Impl, so this header pulls in only the standard library.
 * Text encodings live separately (ParamTreeJson.h), so nothing here assumes JSON text.
 *
 * Paths are slash-delimited ("a/b/c"); a leading '/' is ignored. Reads may index into arrays
 * with numeric components ("dims/0"). A trailing "[]" on the final component of set() appends
 * to an array at that location ("list[]").
 *
 * get<T>/set<T> support a fixed set of types, checked at compile time:
 *   bool, all standard integer types, float, double, std::string, ParamTree, and
 *   std::vector of any of those. set() also accepts const char*.
 * Numeric conversions are checked: reading a value that T cannot represent exactly throws.
 */

#ifndef PARAMTREE_H_
#define PARAMTREE_H_

#include <cstddef>
#include <exception>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace OdinData {

//! ParamTreeException - thrown for missing parameters, type mismatches and malformed paths
class ParamTreeException : public std::exception {
public:
    explicit ParamTreeException(std::string what) noexcept : what_(std::move(what)) { }
    const char* what() const noexcept override { return what_.c_str(); }

private:
    std::string what_;
};

class ParamTree;

namespace detail {
// clang-format off
template <typename T> struct is_param_scalar : std::false_type { };
template <> struct is_param_scalar<bool> : std::true_type { };
template <> struct is_param_scalar<short> : std::true_type { };
template <> struct is_param_scalar<unsigned short> : std::true_type { };
template <> struct is_param_scalar<int> : std::true_type { };
template <> struct is_param_scalar<unsigned int> : std::true_type { };
template <> struct is_param_scalar<long> : std::true_type { };
template <> struct is_param_scalar<unsigned long> : std::true_type { };
template <> struct is_param_scalar<long long> : std::true_type { };
template <> struct is_param_scalar<unsigned long long> : std::true_type { };
template <> struct is_param_scalar<float> : std::true_type { };
template <> struct is_param_scalar<double> : std::true_type { };
template <> struct is_param_scalar<std::string> : std::true_type { };
template <> struct is_param_scalar<ParamTree> : std::true_type { };
// clang-format on

template <typename T> struct is_param_value : is_param_scalar<T> { };
template <typename T> struct is_param_value<std::vector<T>> : is_param_scalar<T> { };
} // namespace detail

//! ParamTree - owning tree of parameter values
class ParamTree {
public:
    //! Kind of value held at a node
    enum class Kind { Null, Bool, Int, UInt, Double, String, Array, Object };

    //! Construct an empty object (no allocation until something is set)
    ParamTree() noexcept;

    ParamTree(const ParamTree& other);
    ParamTree(ParamTree&& other) noexcept;
    ParamTree& operator=(const ParamTree& other);
    ParamTree& operator=(ParamTree&& other) noexcept;
    ~ParamTree();

    //! Construct a tree whose root is the given value (e.g. a scalar or an array)
    template <typename T> static ParamTree from(const T& value)
    {
        static_assert(detail::is_param_value<T>::value, "ParamTree::from<T>: unsupported type T");
        ParamTree tree;
        tree.set_root(value);
        return tree;
    }

    // -----------------------------------------------------------------------------------------
    // Queries (an empty path refers to the root)
    // -----------------------------------------------------------------------------------------

    //! Returns true if a value exists at path
    bool has(std::string_view path) const;

    //! Returns the kind of value at path; throws if missing
    Kind kind(std::string_view path = {}) const;

    //! Returns the number of elements of the array or object at path; throws otherwise
    std::size_t size(std::string_view path = {}) const;

    //! Returns the member names of the object at path, in insertion order; throws otherwise
    std::vector<std::string> names(std::string_view path = {}) const;

    //! Returns copies of the elements of the array at path; throws otherwise
    std::vector<ParamTree> elements(std::string_view path = {}) const;

    //! Returns the value at path converted to T; throws if missing or not exactly convertible
    template <typename T> T get(std::string_view path) const
    {
        static_assert(detail::is_param_value<T>::value, "ParamTree::get<T>: unsupported type T");
        return get_impl<T>(path);
    }

    //! Returns the value at path converted to T, or default_value if missing. Throws if the
    //! value is present but not exactly convertible.
    template <typename T> T get(std::string_view path, const T& default_value) const
    {
        static_assert(detail::is_param_value<T>::value, "ParamTree::get<T>: unsupported type T");
        return has(path) ? get_impl<T>(path) : default_value;
    }

    //! Returns a copy of the subtree at path; throws if missing
    ParamTree subtree(std::string_view path) const { return get<ParamTree>(path); }

    // -----------------------------------------------------------------------------------------
    // Modification
    // -----------------------------------------------------------------------------------------

    //! Sets the value at path, creating intermediate objects as required. A trailing "[]" on
    //! the final component appends to an array (replacing any non-array value there). Throws,
    //! leaving the tree unmodified, if the path is malformed or passes through a non-object.
    template <typename T> void set(std::string_view path, const T& value)
    {
        static_assert(detail::is_param_value<T>::value, "ParamTree::set<T>: unsupported type T");
        set_impl<T>(path, value);
    }
    void set(std::string_view path, const char* value) { set(path, std::string(value)); }

    //! Recursively merges another tree into this one, optionally under a path prefix. Objects
    //! present on both sides are merged; everything else is replaced.
    void merge(const ParamTree& other, std::string_view prefix = {});

    //! Removes the value at path; returns false if it was not present
    bool erase(std::string_view path);

    //! Deep equality. Object member order is ignored and integers compare equal to equal doubles.
    friend bool operator==(const ParamTree& lhs, const ParamTree& rhs);
    friend bool operator!=(const ParamTree& lhs, const ParamTree& rhs) { return !(lhs == rhs); }

private:
    template <typename T> T get_impl(std::string_view path) const;
    template <typename T> void set_impl(std::string_view path, const T& value);
    template <typename T> void set_root(const T& value);

    struct Impl;
    std::unique_ptr<Impl> impl_; //!< Null means "empty object"
    friend struct ParamTreeAccess;
};

//! Returns a readable name for a Kind ("object", "array", ...)
const char* to_string(ParamTree::Kind kind);

} // namespace OdinData

#endif /* PARAMTREE_H_ */
