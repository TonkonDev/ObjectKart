#include "Content/ContentRegistry.h"

#include <cstdio>
#include <string>

int main(int argc, char** argv)
{
    const std::string contentRoot = argc > 1 ? argv[1] : "Content";
    ok::ContentRegistry content;
    const bool loaded = content.load(contentRoot);

    std::printf("ObjectKart content validator\nroot: %s\n", contentRoot.c_str());
    std::printf("packs: %u, characters: %u, karts: %u, tracks: %u, items: %u\n",
                static_cast<unsigned>(content.packs().size()),
                static_cast<unsigned>(content.characters().size()),
                static_cast<unsigned>(content.karts().size()),
                static_cast<unsigned>(content.tracks().size()),
                static_cast<unsigned>(content.items().size()));
    for (const std::string& warning : content.warnings()) std::printf("[warn] %s\n", warning.c_str());
    for (const std::string& error : content.errors()) std::printf("[error] %s\n", error.c_str());

    if (!loaded || !content.errors().empty()) {
        std::printf("RESULT: FAILED\n");
        return 1;
    }
    std::printf("RESULT: OK\n");
    return 0;
}
