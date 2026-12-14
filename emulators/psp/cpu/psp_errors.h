#pragma once

#include <cstdint>

namespace vr::psp {

// Allegrex result codes this core models. Guest code compares these against the
// documented values, so they are the hardware's own numbers.
inline constexpr std::int32_t kErrorInvalidArgument = static_cast<std::int32_t>(0x800200D9u);
inline constexpr std::int32_t kErrorNotFound = static_cast<std::int32_t>(0x800201A8u);
inline constexpr std::int32_t kErrorUnsupported = static_cast<std::int32_t>(0x8002013Au);

// vR extension codes for outcomes the three modelled Allegrex errors cannot
// express. These are vR's own values, chosen inside a range the Allegrex does not
// define; nothing outside this core may assume they mean anything else.
inline constexpr std::int32_t kErrorAlreadyExists = static_cast<std::int32_t>(0x8002FF01u);
inline constexpr std::int32_t kErrorWouldBlock = static_cast<std::int32_t>(0x8002FF02u);
inline constexpr std::int32_t kErrorWaitTimeout = static_cast<std::int32_t>(0x8002FF03u);
inline constexpr std::int32_t kErrorOutOfMemory = static_cast<std::int32_t>(0x8002FF04u);
inline constexpr std::int32_t kErrorIo = static_cast<std::int32_t>(0x8002FF05u);
inline constexpr std::int32_t kErrorInvalidHandle = static_cast<std::int32_t>(0x8002FF06u);
    inline constexpr std::int32_t kErrorPermissionDenied = static_cast<std::int32_t>(0x8002FF07u);
    inline constexpr std::int32_t kErrorNotDirectory = static_cast<std::int32_t>(0x8002FF08u);
    inline constexpr std::int32_t kErrorIsDirectory = static_cast<std::int32_t>(0x8002FF09u);
    inline constexpr std::int32_t kErrorEncryptedModule = static_cast<std::int32_t>(0x8002FF0Au);

} // namespace vr::psp
