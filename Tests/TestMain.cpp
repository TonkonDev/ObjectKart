#include "TestRegistry.h"

#include <cstdio>

int main(int argc, char** argv)
{
    const std::string contentRoot = argc > 1 ? argv[1] : "Content";
    const int failures = ok::runSelfTests(contentRoot);
    return failures == 0 ? 0 : 1;
}
