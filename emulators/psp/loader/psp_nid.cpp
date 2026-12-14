#include "psp_nid.h"

#include <array>
#include <cstring>

#include "../cpu/psp_syscalls.h"

namespace vr::psp {
namespace {

// SHA-1 (FIPS 180-4), implemented here so the resolver has no external
// dependency. Only the first four bytes of the digest are used.
class Sha1 {
public:
    Sha1() = default;

    void update(const std::uint8_t* data, std::size_t length) {
        total_bits_ += static_cast<std::uint64_t>(length) * 8u;
        for (std::size_t i = 0; i < length; ++i) {
            block_[block_length_++] = data[i];
            if (block_length_ == 64u) {
                compress();
                block_length_ = 0;
            }
        }
    }

    [[nodiscard]] std::array<std::uint8_t, 20> finish() {
        const std::uint64_t total = total_bits_;
        const std::uint8_t padding = 0x80u;
        update(&padding, 1);
        const std::uint8_t zero = 0;
        while (block_length_ != 56u) update(&zero, 1);
        std::uint8_t length_bytes[8];
        for (int i = 0; i < 8; ++i) length_bytes[7 - i] = static_cast<std::uint8_t>(total >> (i * 8));
        // update() would count these bytes as message bytes; write them directly.
        std::memcpy(block_ + 56, length_bytes, 8);
        compress();
        block_length_ = 0;
        std::array<std::uint8_t, 20> digest{};
        for (int i = 0; i < 5; ++i) {
            digest[i * 4 + 0] = static_cast<std::uint8_t>(state_[i] >> 24);
            digest[i * 4 + 1] = static_cast<std::uint8_t>(state_[i] >> 16);
            digest[i * 4 + 2] = static_cast<std::uint8_t>(state_[i] >> 8);
            digest[i * 4 + 3] = static_cast<std::uint8_t>(state_[i]);
        }
        return digest;
    }

private:
    static constexpr std::uint32_t rotl(std::uint32_t value, int bits) {
        return (value << bits) | (value >> (32 - bits));
    }

    void compress() {
        std::uint32_t w[80];
        for (int i = 0; i < 16; ++i) {
            w[i] = (static_cast<std::uint32_t>(block_[i * 4]) << 24) |
                   (static_cast<std::uint32_t>(block_[i * 4 + 1]) << 16) |
                   (static_cast<std::uint32_t>(block_[i * 4 + 2]) << 8) |
                   static_cast<std::uint32_t>(block_[i * 4 + 3]);
        }
        for (int i = 16; i < 80; ++i) w[i] = rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);

        std::uint32_t a = state_[0];
        std::uint32_t b = state_[1];
        std::uint32_t c = state_[2];
        std::uint32_t d = state_[3];
        std::uint32_t e = state_[4];
        for (int i = 0; i < 80; ++i) {
            std::uint32_t f = 0;
            std::uint32_t k = 0;
            if (i < 20) {
                f = (b & c) | (~b & d);
                k = 0x5A827999u;
            } else if (i < 40) {
                f = b ^ c ^ d;
                k = 0x6ED9EBA1u;
            } else if (i < 60) {
                f = (b & c) | (b & d) | (c & d);
                k = 0x8F1BBCDCu;
            } else {
                f = b ^ c ^ d;
                k = 0xCA62C1D6u;
            }
            const std::uint32_t temp = rotl(a, 5) + f + e + k + w[i];
            e = d;
            d = c;
            c = rotl(b, 30);
            b = a;
            a = temp;
        }
        state_[0] += a;
        state_[1] += b;
        state_[2] += c;
        state_[3] += d;
        state_[4] += e;
    }

    std::uint32_t state_[5]{0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
    std::uint8_t block_[64]{};
    std::size_t block_length_{0};
    std::uint64_t total_bits_{0};
};

// The registry. Every row is a Sony import the kernel actually services; the NID
// is derived from the name, so there are no hand-written hashes to get wrong.
constexpr PspNidEntry kRegistry[] = {
    // ThreadManForUser: threads, delays, timing.
    {"ThreadManForUser", "sceKernelCreateThread", kVrSyscallCreateThread},
    {"ThreadManForUser", "sceKernelStartThread", kVrSyscallStartThread},
    {"ThreadManForUser", "sceKernelDeleteThread", kVrSyscallDeleteThread},
    {"ThreadManForUser", "sceKernelExitThread", kVrSyscallExitThread},
    {"ThreadManForUser", "sceKernelExitDeleteThread", kVrSyscallExitThread},
    {"ThreadManForUser", "sceKernelExitGame", kVrSyscallExitGame},
    {"ThreadManForUser", "sceKernelSleepThread", kVrSyscallSleepThread},
    {"ThreadManForUser", "sceKernelDelayThread", kVrSyscallDelayThread},
    {"ThreadManForUser", "sceKernelDelayThreadCB", kVrSyscallDelayThread},
    {"ThreadManForUser", "sceKernelGetThreadId", kVrSyscallGetThreadId},
    {"ThreadManForUser", "sceKernelGetSystemTimeLow", kVrSyscallGetSystemTimeLow},
    {"ThreadManForUser", "sceKernelGetSystemTimeWide", kVrSyscallGetSystemTimeWide},

    // ThreadManForUser: semaphores, mutexes, event flags.
    {"ThreadManForUser", "sceKernelCreateSema", kVrSyscallCreateSemaphore},
    {"ThreadManForUser", "sceKernelDeleteSema", kVrSyscallDeleteSemaphore},
    {"ThreadManForUser", "sceKernelWaitSema", kVrSyscallWaitSemaphore},
    {"ThreadManForUser", "sceKernelSignalSema", kVrSyscallSignalSemaphore},
    {"ThreadManForUser", "sceKernelCreateMutex", kVrSyscallCreateMutex},
    {"ThreadManForUser", "sceKernelDeleteMutex", kVrSyscallDeleteMutex},
    {"ThreadManForUser", "sceKernelLockMutex", kVrSyscallLockMutex},
    {"ThreadManForUser", "sceKernelUnlockMutex", kVrSyscallUnlockMutex},
    {"ThreadManForUser", "sceKernelCreateEventFlag", kVrSyscallCreateEventFlag},
    {"ThreadManForUser", "sceKernelDeleteEventFlag", kVrSyscallDeleteEventFlag},
    {"ThreadManForUser", "sceKernelSetEventFlag", kVrSyscallSetEventFlag},
    {"ThreadManForUser", "sceKernelClearEventFlag", kVrSyscallClearEventFlag},
    {"ThreadManForUser", "sceKernelWaitEventFlag", kVrSyscallWaitEventFlag},

    // ThreadManForUser: message pipes, callbacks and alarms.
    {"ThreadManForUser", "sceKernelCreateMsgPipe", kVrSyscallCreateMsgPipe},
    {"ThreadManForUser", "sceKernelSendMsgPipe", kVrSyscallSendMsgPipe},
    {"ThreadManForUser", "sceKernelReceiveMsgPipe", kVrSyscallReceiveMsgPipe},
    {"ThreadManForUser", "sceKernelDeleteMsgPipe", kVrSyscallDeleteMsgPipe},
    {"ThreadManForUser", "sceKernelCreateCallback", kVrSyscallCreateCallback},
    {"ThreadManForUser", "sceKernelNotifyCallback", kVrSyscallNotifyCallback},
    {"ThreadManForUser", "sceKernelDeleteCallback", kVrSyscallDeleteCallback},
    {"ThreadManForUser", "sceKernelSetAlarm", kVrSyscallSetAlarm},
    {"ThreadManForUser", "sceKernelCancelAlarm", kVrSyscallCancelAlarm},

    // IoFileMgrForUser: files and directories.
    {"IoFileMgrForUser", "sceIoOpen", kVrSyscallIoOpen},
    {"IoFileMgrForUser", "sceIoClose", kVrSyscallIoClose},
    {"IoFileMgrForUser", "sceIoRead", kVrSyscallIoRead},
    {"IoFileMgrForUser", "sceIoWrite", kVrSyscallIoWrite},
    {"IoFileMgrForUser", "sceIoLseek", kVrSyscallIoSeek},
    {"IoFileMgrForUser", "sceIoDopen", kVrSyscallIoDopen},
    {"IoFileMgrForUser", "sceIoDread", kVrSyscallIoDread},
    {"IoFileMgrForUser", "sceIoDclose", kVrSyscallIoDclose},
    {"IoFileMgrForUser", "sceIoGetstat", kVrSyscallIoGetstat},
    {"IoFileMgrForUser", "sceIoMkdir", kVrSyscallIoMkdir},
    {"IoFileMgrForUser", "sceIoRmdir", kVrSyscallIoRmdir},
    {"IoFileMgrForUser", "sceIoRemove", kVrSyscallIoRemove},
    {"IoFileMgrForUser", "sceIoRename", kVrSyscallIoRename},
    {"IoFileMgrForUser", "sceIoDevctl", kVrSyscallIoDevctl},
    {"IoFileMgrForUser", "sceIoIoctl", kVrSyscallIoIoctl},
    {"LoadCoreForKernel", "sceKernelQueryModuleInfo", kVrSyscallQueryModuleInfo},
    {"LoadCoreForKernel", "sceKernelGetModuleIdList", kVrSyscallGetModuleIdList},
    {"LoadCoreForKernel", "sceKernelGetModuleIdByAddress", kVrSyscallGetModuleIdByAddress},
    {"ThreadManForUser", "sceKernelCreateVTimer", kVrSyscallCreateVTimer},
    {"ThreadManForUser", "sceKernelSetVTimerTime", kVrSyscallSetVTimerTime},
    {"ThreadManForUser", "sceKernelStartVTimer", kVrSyscallStartVTimer},
    {"ThreadManForUser", "sceKernelStopVTimer", kVrSyscallStopVTimer},
    {"ThreadManForUser", "sceKernelDeleteVTimer", kVrSyscallDeleteVTimer},
    {"InterruptManagerForKernel", "sceKernelRegisterSubIntrHandler", kVrSyscallRegisterSubIntrHandler},
    {"InterruptManagerForKernel", "sceKernelReleaseSubIntrHandler", kVrSyscallReleaseSubIntrHandler},
    {"InterruptManagerForKernel", "sceKernelEnableSubIntrHandler", kVrSyscallEnableSubIntrHandler},
    {"InterruptManagerForKernel", "sceKernelDisableSubIntrHandler", kVrSyscallDisableSubIntrHandler},

    // Display and controller.
    {"sceDisplay", "sceDisplaySetFrameBuf", kVrSyscallDisplaySetFrameBuf},
    {"sceDisplay", "sceDisplayGetFrameBuf", kVrSyscallDisplayGetFrameBuf},
    {"sceCtrl", "sceCtrlPeekBufferPositive", kVrSyscallCtrlPeekBufferPositive},

    // SysMemUserForUser: allocations.
    {"SysMemUserForUser", "sceKernelAllocPartitionMemory", kVrSyscallAllocMemory},
    {"SysMemUserForUser", "sceKernelFreePartitionMemory", kVrSyscallFreeMemory},
        // The real exports are Total/MaxFreeMemSize; both report through the one
        // service, which answers with the free figure.
        {"SysMemUserForUser", "sceKernelTotalFreeMemSize", kVrSyscallGetFreeMemorySize},
        {"SysMemUserForUser", "sceKernelMaxFreeMemSize", kVrSyscallGetFreeMemorySize},

    // ModuleMgrForUser: PRX lifecycle.
    {"sceModuleManager", "sceKernelLoadModule", kVrSyscallLoadModule},
    {"sceModuleManager", "sceKernelStartModule", kVrSyscallStartModule},
    {"sceModuleManager", "sceKernelStopModule", kVrSyscallStopModule},
    {"sceModuleManager", "sceKernelUnloadModule", kVrSyscallUnloadModule},
};

} // namespace

std::uint32_t psp_nid(std::string_view symbol_name) {
    Sha1 sha;
    sha.update(reinterpret_cast<const std::uint8_t*>(symbol_name.data()), symbol_name.size());
    const std::array<std::uint8_t, 20> digest = sha.finish();
    return static_cast<std::uint32_t>(digest[0]) | (static_cast<std::uint32_t>(digest[1]) << 8u) |
           (static_cast<std::uint32_t>(digest[2]) << 16u) | (static_cast<std::uint32_t>(digest[3]) << 24u);
}

std::span<const PspNidEntry> psp_nid_registry() { return kRegistry; }

const PspNidEntry* psp_nid_lookup(std::uint32_t nid) {
    for (const PspNidEntry& entry : kRegistry) {
        if (psp_nid(entry.function) == nid) return &entry;
    }
    return nullptr;
}

PspElfLoadStatus load_module_with_default_bindings(std::span<const std::uint8_t> image,
                                                   PspMemory& memory,
                                                   const PspElfModuleOptions& options,
                                                   PspElfModuleResult& result,
                                                   PspImportBindResult& import_result) {
    return load_module_with_imports(image, memory, options, psp_default_import_bindings(), result,
                                    import_result);
}

std::span<const PspImportBinding> psp_default_import_bindings() {
    static const std::vector<PspImportBinding> bindings = [] {
        std::vector<PspImportBinding> out;
        out.reserve(std::size(kRegistry));
        for (const PspNidEntry& entry : kRegistry) {
            out.push_back(PspImportBinding{psp_nid(entry.function), entry.service});
        }
        return out;
    }();
    return bindings;
}

} // namespace vr::psp
