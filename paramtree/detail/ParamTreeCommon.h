/*!
 * detail/ParamTreeCommon.h - PRIVATE: backend-independent helpers shared by the ParamTree backends
 *
 * Path handling and value checks that do not depend on the JSON library. Each backend
 * (boostjson/, rapidjson/) implements the tree operations on top of these.
 */

#ifndef PARAMTREE_COMMON_H_
#define PARAMTREE_COMMON_H_

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "ParamTree.h"

namespace OdinData {
namespace detail {

//! Splits a slash-delimited path into components; a leading '/' is ignored
inline std::vector<std::string> split_path(std::string_view path)
{
    std::vector<std::string> tokens;
    if (!path.empty() && path.front() == '/') {
        path.remove_prefix(1);
    }
    if (path.empty()) {
        return tokens;
    }
    std::size_t start = 0;
    while (true) {
        std::size_t pos = path.find('/', start);
        tokens.emplace_back(path.substr(start, pos == std::string_view::npos ? std::string_view::npos : pos - start));
        if (pos == std::string_view::npos) break;
        start = pos + 1;
    }
    return tokens;
}

//! Parses a path component as an array index; returns false if it is not one
inline bool parse_array_index(const std::string& token, std::size_t& index)
{
    if (token.empty() || !std::all_of(token.begin(), token.end(), [](unsigned char c) { return std::isdigit(c); })) {
        return false;
    }
    auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), index);
    return ec == std::errc() && ptr == token.data() + token.size();
}

//! Splits and validates a path for writing. Sets append if the final component has the "[]"
//! suffix (which is removed). Throws for an empty path, an empty component or a misplaced "[]".
inline std::vector<std::string> parse_set_path(std::string_view path, bool& append)
{
    std::vector<std::string> tokens = split_path(path);
    if (tokens.empty()) {
        throw ParamTreeException("Cannot set parameter with empty path");
    }
    append = false;
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        std::string& token = tokens[i];
        bool has_suffix = token.size() >= 2 && token.compare(token.size() - 2, 2, "[]") == 0;
        if (has_suffix) {
            if (i != tokens.size() - 1) {
                throw ParamTreeException("Array suffix only permitted on final path component: " + std::string(path));
            }
            token.resize(token.size() - 2);
            append = true;
        }
        if (token.empty()) {
            throw ParamTreeException("Empty component in parameter path: " + std::string(path));
        }
    }
    return tokens;
}

template <typename T> struct is_vector : std::false_type { };
template <typename T> struct is_vector<std::vector<T>> : std::true_type { };

//! Rejects NaN and infinity, which JSON cannot represent (Boost.JSON would write null or the
//! invalid token 1e99999, RapidJSON's writer would fail). Applies to vector elements too.
template <typename T> void check_finite(const T& value, std::string_view path)
{
    if constexpr (std::is_floating_point_v<T>) {
        if (!std::isfinite(value)) {
            throw ParamTreeException("Cannot set parameter " + std::string(path) + ": value is not finite");
        }
    } else if constexpr (is_vector<T>::value) {
        if constexpr (std::is_floating_point_v<typename T::value_type>) {
            for (const auto& element : value) {
                check_finite(element, path);
            }
        }
    }
}

} // namespace detail
} // namespace OdinData

#endif /* PARAMTREE_COMMON_H_ */
