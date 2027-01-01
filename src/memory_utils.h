#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace wt::mem {

struct SectionSpan {
    uintptr_t base = 0;
    std::size_t size = 0;
};

struct ModuleSpan {
    uintptr_t base = 0;
    std::size_t size = 0;
    SectionSpan text{};
};

bool IsValidUserPtr(uintptr_t addr) noexcept;
bool IsFiniteFloat(float value) noexcept;
bool QueryModuleSpan(const wchar_t* moduleName, ModuleSpan& outSpan) noexcept;
bool IsInsideSpan(uintptr_t addr, std::size_t bytes, const SectionSpan& span) noexcept;
bool IsInsideModule(uintptr_t addr, std::size_t bytes, const ModuleSpan& mod) noexcept;

uintptr_t FindUniquePattern(const uint8_t* data, std::size_t size, std::string_view idaPattern) noexcept;
uintptr_t FindUniquePatternInSpan(const SectionSpan& span, std::string_view idaPattern) noexcept;

uintptr_t DecodeRipRelative(uintptr_t instrAddr, std::size_t dispOffset, std::size_t instrLen) noexcept;

}
