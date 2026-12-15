/*
 * ParamContainer.cpp - typed binding of C++ members to parameter paths (ParamTree prototype)
 */

#include "ParamContainer.h"

#include "ParamTreeJson.h"

namespace OdinData {

namespace {

std::string join(std::string_view prefix, const std::string& path)
{
    std::string full(prefix);
    while (!full.empty() && full.back() == '/') {
        full.pop_back();
    }
    if (!full.empty() && full.front() == '/') {
        full.erase(0, 1);
    }
    return full.empty() ? path : full + "/" + path;
}

} // namespace

std::string ParamContainer::normalise(const std::string& path)
{
    std::size_t start = path.find_first_not_of('/');
    return start == std::string::npos ? std::string() : path.substr(start);
}

void ParamContainer::bind_container(ParamContainer& child, const std::string& path)
{
    bindings_[normalise(path)] = Binding {
        [&child](const ParamTree& tree, const std::string& p) { child.update(tree.subtree(p)); },
        [&child](ParamTree& tree, const std::string& p) { child.encode(tree, p); },
    };
}

ParamTree ParamContainer::tree() const
{
    ParamTree tree;
    encode(tree);
    return tree;
}

void ParamContainer::encode(ParamTree& tree, std::string_view prefix) const
{
    for (const auto& [path, binding] : bindings_) {
        binding.get(tree, join(prefix, path));
    }
}

std::string ParamContainer::encode() const
{
    return params_to_json(tree());
}

void ParamContainer::update(const ParamTree& tree)
{
    for (const auto& [path, binding] : bindings_) {
        if (tree.has(path)) {
            try {
                binding.set(tree, path);
            } catch (const ParamTreeException& e) {
                throw ParamContainerException(e.what());
            }
        }
    }
}

void ParamContainer::update(std::string_view encoded)
{
    ParamTree tree;
    try {
        tree = params_from_json(encoded);
    } catch (const ParamTreeException& e) {
        throw ParamContainerException(e.what());
    }
    update(tree);
}

} // namespace OdinData
