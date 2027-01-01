#include "detour.h"
#include "memory_utils.h"

#include <Windows.h>
#include <cstring>

namespace wt::hook {

namespace {

constexpr std::size_t kAbsJumpSize = 14;
constexpr std::size_t kMaxStolenLen = 32;

void WriteAbsJump(uint8_t* dst, uintptr_t targetAddr) noexcept {
    dst[0] = 0xFF;
    dst[1] = 0x25;
    dst[2] = 0x00;
    dst[3] = 0x00;
    dst[4] = 0x00;
    dst[5] = 0x00;
    std::memcpy(dst + 6, &targetAddr, sizeof(targetAddr));
}

}

Detour64::~Detour64() {
    Remove();
}

bool Detour64::Install(
    uintptr_t targetAddr,
    void* detourFn,
    std::size_t stolenLen,
    const uint8_t* expectedPrologue,
    std::size_t expectedPrologueLen) noexcept {
    if (installed_ || trampoline_ != nullptr) {
        return false;
    }
    if (!mem::IsValidUserPtr(targetAddr) || !detourFn) {
        return false;
    }
    if (stolenLen < kAbsJumpSize || stolenLen > kMaxStolenLen) {
        return false;
    }
    if (expectedPrologue && expectedPrologueLen > 0) {
        if (expectedPrologueLen > stolenLen) {
            return false;
        }
        if (std::memcmp(reinterpret_cast<const void*>(targetAddr), expectedPrologue, expectedPrologueLen) != 0) {
            return false;
        }
    }

    const std::size_t trampSize = stolenLen + kAbsJumpSize;
    void* tramp = VirtualAlloc(nullptr, trampSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!tramp) {
        return false;
    }

    std::vector<uint8_t> backup(stolenLen);
    std::memcpy(backup.data(), reinterpret_cast<const void*>(targetAddr), stolenLen);

    auto* trampBytes = static_cast<uint8_t*>(tramp);
    std::memcpy(trampBytes, backup.data(), stolenLen);
    WriteAbsJump(trampBytes + stolenLen, targetAddr + stolenLen);

    DWORD unusedProtect = 0;
    if (!VirtualProtect(tramp, trampSize, PAGE_EXECUTE_READ, &unusedProtect)) {
        VirtualFree(tramp, 0, MEM_RELEASE);
        return false;
    }
    FlushInstructionCache(GetCurrentProcess(), tramp, trampSize);

    DWORD oldProtect = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(targetAddr), stolenLen, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        VirtualFree(tramp, 0, MEM_RELEASE);
        return false;
    }

    std::vector<uint8_t> patch(stolenLen, 0x90);
    WriteAbsJump(patch.data(), reinterpret_cast<uintptr_t>(detourFn));
    std::memcpy(reinterpret_cast<void*>(targetAddr), patch.data(), stolenLen);

    DWORD restoredProtect = 0;
    VirtualProtect(reinterpret_cast<void*>(targetAddr), stolenLen, oldProtect, &restoredProtect);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(targetAddr), stolenLen);

    target_ = targetAddr;
    trampoline_ = tramp;
    stolenLen_ = stolenLen;
    savedBytes_ = std::move(backup);
    installed_ = true;
    return true;
}

bool Detour64::Unhook() noexcept {
    if (!installed_) {
        return true;
    }

    bool restoredOk = false;
    if (mem::IsValidUserPtr(target_) && savedBytes_.size() == stolenLen_) {
        DWORD oldProtect = 0;
        if (VirtualProtect(reinterpret_cast<void*>(target_), stolenLen_, PAGE_EXECUTE_READWRITE, &oldProtect)) {
            std::memcpy(reinterpret_cast<void*>(target_), savedBytes_.data(), stolenLen_);
            DWORD unusedProtect = 0;
            VirtualProtect(reinterpret_cast<void*>(target_), stolenLen_, oldProtect, &unusedProtect);
            FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(target_), stolenLen_);
            restoredOk = true;
        }
    }

    installed_ = false;
    return restoredOk;
}

void Detour64::ReleaseTrampoline() noexcept {
    if (installed_) {
        Unhook();
    }
    if (trampoline_) {
        VirtualFree(trampoline_, 0, MEM_RELEASE);
        trampoline_ = nullptr;
    }
    target_ = 0;
    stolenLen_ = 0;
    savedBytes_.clear();
}

bool Detour64::Remove() noexcept {
    const bool ok = Unhook();
    ReleaseTrampoline();
    return ok;
}

}
