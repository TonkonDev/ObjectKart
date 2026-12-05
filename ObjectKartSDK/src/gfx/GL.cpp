#include "gfx/GL.h"

// Storage for the entry points declared in GL.h.
#define SDK_DEFINE_STORAGE(ret, name, args) PFN_##name name = nullptr;
SDK_GL_FUNCTIONS(SDK_DEFINE_STORAGE)
#undef SDK_DEFINE_STORAGE

namespace sdkgl {
namespace {
bool gLoaded = false;
}

bool load(void* (*getProcAddress)(const char* name))
{
    if (gLoaded) return true;
    if (!getProcAddress) return false;

#define SDK_DEFINE_GL(ret, name, args)                                                   \
    name = reinterpret_cast<PFN_##name>(getProcAddress(#name));                           \
    if (!name) return false;
    SDK_GL_FUNCTIONS(SDK_DEFINE_GL)
#undef SDK_DEFINE_GL

    gLoaded = true;
    return true;
}

} // namespace sdkgl
