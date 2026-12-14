#pragma once

#include <cstdio>
#include <cstdlib>

namespace vr::test {

// Fixture writes are meant to land in mapped memory. A rejected write leaves
// the machine half-initialised, so report it and stop instead of letting the
// test fail somewhere unrelated later on.
inline void require_store(bool ok, const char* expression, const char* file, int line) {
    if (ok) return;
    std::fprintf(stderr, "%s:%d: setup write rejected: %s\n", file, line, expression);
    std::exit(1);
}

} // namespace vr::test

#define VR_STORE(expression) \
    ::vr::test::require_store(static_cast<bool>(expression), #expression, __FILE__, __LINE__)
