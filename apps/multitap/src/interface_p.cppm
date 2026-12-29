module multitap.steam:interface_p;

namespace multitap
{
struct Interface {
    void *object = nullptr;

    template <typename R, typename... A> R call(int slot, A... args) const
    {
        using Function = R (*)(void *, A...);
        if (!object || slot < 0) return R();
        const auto entry = (*static_cast<void ***>(object))[slot];
        if (!entry) return R();
        return reinterpret_cast<Function>(entry)(object, args...);
    }
};
}
