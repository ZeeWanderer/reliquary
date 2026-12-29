#include <cstdint>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <link.h>
#include <span>
#include <string_view>
import multitap.wine;


using namespace multitap::wine;
extern "C" {
__attribute__((visibility("default"))) Entry __wine_unix_call_funcs[capacity];
__attribute__((visibility("default"))) Entry __wine_unix_call_wow64_funcs[capacity];
}

namespace
{
// Wine looks up two exported arrays by name. No other Proton exports or
// generated wrappers are rebuilt. Retain the original handle for their lifetime.
size_t copyTable(void *stock, const char *name, Entry *to, uintptr_t &base)
{
    auto source = static_cast<Entry *>(dlsym(stock, name));
    Dl_info info{};
    void *symbol = nullptr;
    if (!source || source == to || !dladdr1(source, &info, &symbol, RTLD_DL_SYMENT) || !symbol) return 0;
    const auto bytes = static_cast<const ElfW(Sym) *>(symbol)->st_size;
    if (!bytes || bytes % sizeof(Entry) || bytes > capacity * sizeof(Entry)) return 0;
    base = reinterpret_cast<uintptr_t>(info.dli_fbase);
    std::memcpy(to, source, bytes);
    return bytes / sizeof(Entry);
}

__attribute__((constructor)) void forward()
{
    const char *path = std::getenv("MULTITAP_PAD_STOCK");
    void *stock = path && *path == '/' ? dlopen(path, RTLD_NOW | RTLD_LOCAL) : nullptr;
    uintptr_t base = 0, wowBase = 0;
    const auto count = stock ? copyTable(stock, "__wine_unix_call_funcs", __wine_unix_call_funcs, base) : 0;
    const auto layout = std::getenv("MULTITAP_PAD_LAYOUT");
    // Split Wine installs use a separate 32-bit library. The launcher
    // checks that it is present and leaves its mount unchanged.
    const bool split = layout && std::string_view(layout).starts_with("input006-split-v2 ");
    const auto wow = stock ? copyTable(stock, "__wine_unix_call_wow64_funcs",
                                        __wine_unix_call_wow64_funcs, wowBase) : 0;
    if (!count || (split ? wow != 0 : (wow != count || base != wowBase))) {
        // The launcher's preflight already checked these exports. Continuing
        // with null dispatch entries after a loader failure would crash Wine.
        std::fputs("Multitap: cannot load the original Proton bridge. Remove the launch option.\n", stderr);
        std::_Exit(1);
    }
    const auto app = std::getenv("SteamAppId");
    if (!app) return;
    unsigned id;
    const auto [end, error] = std::from_chars(app, app + std::strlen(app), id);
    if (error == std::errc{} && !*end && id && id <= 0xffffff)
        attach({__wine_unix_call_funcs, count}, base, layout, id);
}
}
