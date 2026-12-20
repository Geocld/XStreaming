#pragma once

#include <cstdio>

namespace lsfg_android {

// JNI initContext and its caller run on the same LSFG worker. Keep only the
// first diagnostic of this attempt, never a log excerpt or user-supplied path.
inline thread_local bool selectedTiled{};
inline thread_local bool selectedMixed{};
inline thread_local char initError[192]{};

inline void initFailed(const char *message) {
    if (!initError[0]) std::snprintf(initError, sizeof(initError), "%s", message);
}

template<class... Args>
inline void initFailed(const char *format, Args... args) {
    if (!initError[0]) std::snprintf(initError, sizeof(initError), format, args...);
}

} // namespace lsfg_android
