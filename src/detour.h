#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace wt::hook {

class Detour64 {
public:
    Detour64() = default;
    ~Detour64();

    Detour64(const Detour64&) = delete;
    Detour64& operator=(const Detour64&) = delete;

    bool Install(
        uintptr_t targetAddr,
        void* detourFn,
        std::size_t stolenLen,
        const uint8_t* expectedPrologue,
        std::size_t expectedPrologueLen) noexcept;

    bool Unhook() noexcept;
    void ReleaseTrampoline() noexcept;
    bool Remove() noexcept;

    bool IsInstalled() const noexcept { return installed_; }
    uintptr_t Target() const noexcept { return target_; }

    template <typename Fn>
    Fn TrampolineAs() const noexcept {
        return reinterpret_cast<Fn>(trampoline_);
    }

private:
    uintptr_t target_ = 0;
    void* trampoline_ = nullptr;
    std::size_t stolenLen_ = 0;
    std::vector<uint8_t> savedBytes_;
    bool installed_ = false;
};

}
