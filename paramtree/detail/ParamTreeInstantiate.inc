// detail/ParamTreeInstantiate.inc - PRIVATE: explicit instantiations of the ParamTree templates
// for every type accepted by detail::is_param_value. Included at the end of each backend's
// ParamTree.cpp, after get_impl / set_impl / set_root have been defined.

#define PARAMTREE_INSTANTIATE_ONE(T)                                                                                   \
    template T ParamTree::get_impl<T>(std::string_view) const;                                                         \
    template void ParamTree::set_impl<T>(std::string_view, const T&);                                                  \
    template void ParamTree::set_root<T>(const T&);
#define PARAMTREE_INSTANTIATE(T)                                                                                       \
    PARAMTREE_INSTANTIATE_ONE(T)                                                                                       \
    PARAMTREE_INSTANTIATE_ONE(std::vector<T>)

PARAMTREE_INSTANTIATE(bool)
PARAMTREE_INSTANTIATE(short)
PARAMTREE_INSTANTIATE(unsigned short)
PARAMTREE_INSTANTIATE(int)
PARAMTREE_INSTANTIATE(unsigned int)
PARAMTREE_INSTANTIATE(long)
PARAMTREE_INSTANTIATE(unsigned long)
PARAMTREE_INSTANTIATE(long long)
PARAMTREE_INSTANTIATE(unsigned long long)
PARAMTREE_INSTANTIATE(float)
PARAMTREE_INSTANTIATE(double)
PARAMTREE_INSTANTIATE(std::string)
PARAMTREE_INSTANTIATE(ParamTree)

#undef PARAMTREE_INSTANTIATE
#undef PARAMTREE_INSTANTIATE_ONE
