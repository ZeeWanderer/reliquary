#include "media.h"

import reliquary.sibling;

const CoverCodec *libraryCoverCodecV1()
{
    static const auto *codec = reinterpret_cast<decltype(&libraryCoverCodecV1)>(
        reliquary::sibling(LIBRARY_COVER_CODEC, "libraryCoverCodecV1"))();
    return codec;
}

const ProviderHttp *libraryProviderHttpV1()
{
    static const auto *http = reinterpret_cast<decltype(&libraryProviderHttpV1)>(
        reliquary::sibling(LIBRARY_PROVIDER_HTTP, "libraryProviderHttpV1"))();
    return http;
}
