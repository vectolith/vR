#pragma once

#include <cstdint>

namespace vr::psp {

// vR HLE ABI numbers.
//
// These are vR's internal service indices, not Sony syscall numbers. Guest code
// reaches them through the syscall instruction after the NID import resolver
// maps real imports onto this table; tests and the boot harness call them
// directly. Keeping them separate means no fabricated Sony constants live here.
enum VrSyscall : std::uint32_t {
    kVrSyscallDelayThread = 1,
    kVrSyscallGetSystemTimeLow = 2,
    kVrSyscallGetSystemTimeWide = 3,
    kVrSyscallExitThread = 4,
    kVrSyscallExitGame = 5,
    kVrSyscallCreateThread = 6,
    kVrSyscallStartThread = 7,
    kVrSyscallDeleteThread = 8,
    kVrSyscallSleepThread = 9,
    kVrSyscallGetThreadId = 10,
    kVrSyscallDisplaySetFrameBuf = 11,
    kVrSyscallDisplayGetFrameBuf = 12,
    kVrSyscallCtrlPeekBufferPositive = 13,
    kVrSyscallIoOpen = 14,
    kVrSyscallIoClose = 15,
    kVrSyscallIoRead = 16,
    kVrSyscallIoWrite = 17,
    kVrSyscallIoSeek = 18,
    kVrSyscallAllocMemory = 19,
    kVrSyscallFreeMemory = 20,
    kVrSyscallGetFreeMemorySize = 21,
    kVrSyscallCreateSemaphore = 22,
    kVrSyscallWaitSemaphore = 23,
    kVrSyscallSignalSemaphore = 24,
    kVrSyscallDeleteSemaphore = 25,
    kVrSyscallCreateMutex = 26,
    kVrSyscallLockMutex = 27,
    kVrSyscallUnlockMutex = 28,
    kVrSyscallDeleteMutex = 29,
    kVrSyscallCreateEventFlag = 30,
    kVrSyscallSetEventFlag = 31,
    kVrSyscallClearEventFlag = 32,
    kVrSyscallWaitEventFlag = 33,
    kVrSyscallDeleteEventFlag = 34,
    kVrSyscallLoadModule = 35,
    kVrSyscallStartModule = 36,
    kVrSyscallStopModule = 37,
    kVrSyscallUnloadModule = 38,
    kVrSyscallIoDopen = 39,
    kVrSyscallIoDread = 40,
    kVrSyscallIoDclose = 41,
    kVrSyscallIoGetstat = 42,
    kVrSyscallCreateMsgPipe = 43,
    kVrSyscallSendMsgPipe = 44,
    kVrSyscallReceiveMsgPipe = 45,
    kVrSyscallDeleteMsgPipe = 46,
    kVrSyscallCreateCallback = 47,
    kVrSyscallNotifyCallback = 48,
    kVrSyscallDeleteCallback = 49,
        kVrSyscallSetAlarm = 50,
        kVrSyscallCancelAlarm = 51,
        kVrSyscallQueryModuleInfo = 52,
        kVrSyscallGetModuleIdList = 53,
        kVrSyscallGetModuleIdByAddress = 54,
        kVrSyscallIoMkdir = 55,
        kVrSyscallIoRmdir = 56,
        kVrSyscallIoRemove = 57,
        kVrSyscallIoRename = 58,
        kVrSyscallIoDevctl = 59,
        kVrSyscallIoIoctl = 60,
        kVrSyscallCreateVTimer = 61,
        kVrSyscallSetVTimerTime = 62,
        kVrSyscallStartVTimer = 63,
        kVrSyscallStopVTimer = 64,
        kVrSyscallDeleteVTimer = 65,
        kVrSyscallRegisterSubIntrHandler = 66,
        kVrSyscallReleaseSubIntrHandler = 67,
        kVrSyscallEnableSubIntrHandler = 68,
        kVrSyscallDisableSubIntrHandler = 69,
        kVrSyscallCount = 70
};

} // namespace vr::psp
