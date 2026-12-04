#pragma once

#include <string>

namespace ok {

// Runs the headless test suite. Returns the number of failed checks.
int runSelfTests(const std::string& contentRoot);

} // namespace ok
