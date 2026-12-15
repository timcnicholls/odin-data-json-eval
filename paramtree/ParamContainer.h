/*!
 * ParamContainer.h - typed binding of C++ members to parameter paths (ParamTree prototype)
 *
 * Derived classes bind member variables to paths in bind_params(). update() copies values from
 * a ParamTree (or encoded text, or another container) into the bound members; encode() writes
 * the bound members into a ParamTree.
 *
 * Differences from the RapidJSON version:
 *  - The Value/Document typedefs are gone; ParamTree is used throughout.
 *  - bind_param<T> accepts any ParamTree-supported type, including std::vector<T> (so
 *    bind_vector_param is now just a synonym) and ParamTree, which replaces binding
 *    ParamContainer::Document members to hold free-form subtrees.
 *  - bind_container() binds a nested ParamContainer to a path, replacing manual updates of
 *    subsections.
 *  - std::function and lambdas replace boost::function and boost::bind.
 */

#ifndef PARAMCONTAINER_H_
#define PARAMCONTAINER_H_

#include <exception>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ParamTree.h"

namespace OdinData {

//! ParamContainerException - thrown when a bound parameter cannot be updated
class ParamContainerException : public std::exception {
public:
    explicit ParamContainerException(std::string what) noexcept : what_(std::move(what)) { }
    const char* what() const noexcept override { return what_.c_str(); }

private:
    std::string what_;
};

//! ParamContainer - typed parameter binding with ParamTree encoding/decoding
class ParamContainer {
public:
    ParamContainer() = default;

    //! Bindings refer to members of a specific object, so they are never copied: a derived
    //! class's constructor calls bind_params() to bind its own members. Copying a derived
    //! container therefore copies its member values but keeps each object's own bindings.
    ParamContainer(const ParamContainer&) { }
    ParamContainer& operator=(const ParamContainer&) { return *this; }
    virtual ~ParamContainer() = default;

    //! Returns the bound parameters as a tree
    ParamTree tree() const;

    //! Writes the bound parameters into an existing tree, under an optional path prefix
    void encode(ParamTree& tree, std::string_view prefix = {}) const;

    //! Returns the bound parameters as encoded (JSON) text
    std::string encode() const;

    //! Updates bound parameters from those present in a tree. Paths absent from the tree are
    //! left unchanged. Throws ParamContainerException if a present value has the wrong type.
    void update(const ParamTree& tree);

    //! Updates bound parameters from encoded (JSON) text
    void update(std::string_view encoded);
    void update(const char* encoded) { update(std::string_view(encoded)); }
    void update(const std::string& encoded) { update(std::string_view(encoded)); }

    //! Updates bound parameters from another container's bound parameters
    void update(const ParamContainer& other) { update(other.tree()); }

protected:
    //! Binds a parameter of any ParamTree-supported type to a path
    template <typename T> void bind_param(T& param, const std::string& path)
    {
        static_assert(detail::is_param_value<T>::value, "bind_param<T>: unsupported type T");
        bindings_[normalise(path)] = Binding {
            [&param](const ParamTree& tree, const std::string& p) { param = tree.get<T>(p); },
            [&param](ParamTree& tree, const std::string& p) { tree.set(p, param); },
        };
    }

    //! Binds a vector parameter to a path (synonym for bind_param, kept for compatibility)
    template <typename T> void bind_vector_param(std::vector<T>& param, const std::string& path)
    {
        bind_param(param, path);
    }

    //! Binds a nested container to a path: its parameters live in the subtree at that path
    void bind_container(ParamContainer& child, const std::string& path);

private:
    //! Bind parameters - must be defined in derived classes and called from their constructors
    virtual void bind_params() = 0;

    struct Binding {
        std::function<void(const ParamTree&, const std::string&)> set;
        std::function<void(ParamTree&, const std::string&)> get;
    };

    static std::string normalise(const std::string& path);

    std::map<std::string, Binding> bindings_; //!< Bound parameters keyed by path
};

} // namespace OdinData

#endif // PARAMCONTAINER_H_
