#include "memory_utils.h"
#include "config.h"

#include <Windows.h>
#include <cmath>
#include <cstring>
#include <vector>

namespace wt::mem {

namespace {

struct PatternByte {
    uint8_t value = 0;
    bool wildcard = false;
};

bool ParseHexDigit(char c, uint8_t& out) noexcept {
    if (c >= '0' && c <= '9') {
        out = static_cast<uint8_t>(c - '0');
        return true;
    }
    if (c >= 'a' && c <= 'f') {
        out = static_cast<uint8_t>(10 + (c - 'a'));
        return true;
    }
    if (c >= 'A' && c <= 'F') {
        out = static_cast<uint8_t>(10 + (c - 'A'));
        return true;
    }
    return false;
}

bool ParseIdaPattern(std::string_view text, std::vector<PatternByte>& out) {
    out.clear();
    std::size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() && (text[i] == ' ' || text[i] == '\t')) {
            ++i;
        }
        if (i >= text.size()) {
            break;
        }
        if (text[i] == '?') {
            while (i < text.size() && text[i] == '?') {
                ++i;
            }
            out.push_back(PatternByte{0, true});
            continue;
        }
        if (i + 1 >= text.size()) {
            return false;
        }
        uint8_t hi = 0;
        uint8_t lo = 0;
        if (!ParseHexDigit(text[i], hi) || !ParseHexDigit(text[i + 1], lo)) {
            return false;
        }
        out.push_back(PatternByte{static_cast<uint8_t>((hi << 4) | lo), false});
        i += 2;
    }
    return !out.empty();
}

}

bool IsValidUserPtr(uintptr_t addr) noexcept {
    constexpr uintptr_t kMinUserAddr = 0x10000ULL;
    constexpr uintptr_t kMaxUserAddr = 0x00007FFFFFFFFFFFULL;
    return addr >= kMinUserAddr && addr <= kMaxUserAddr;
}

bool IsFiniteFloat(float value) noexcept {
    return std::isfinite(value);
}

bool QueryModuleSpan(const wchar_t* moduleName, ModuleSpan& outSpan) noexcept {
    outSpan = {};
    HMODULE mod = GetModuleHandleW(moduleName);
    if (!mod) {
        return false;
    }

    const auto base = reinterpret_cast<uintptr_t>(mod);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
        return false;
    }

    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + static_cast<uintptr_t>(dos->e_lfanew));
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) {
        return false;
    }

    outSpan.base = base;
    outSpan.size = static_cast<std::size_t>(nt->OptionalHeader.SizeOfImage);

    const auto* sec = IMAGE_FIRST_SECTION(nt);
    const WORD count = nt->FileHeader.NumberOfSections;
    for (WORD idx = 0; idx < count; ++idx) {
        if (std::memcmp(sec[idx].Name, ".text", 5) == 0) {
            const std::size_t vsize = sec[idx].Misc.VirtualSize != 0
                                          ? static_cast<std::size_t>(sec[idx].Misc.VirtualSize)
                                          : static_cast<std::size_t>(sec[idx].SizeOfRawData);
            if (static_cast<std::size_t>(sec[idx].VirtualAddress) + vsize <= outSpan.size) {
                outSpan.text.base = base + static_cast<uintptr_t>(sec[idx].VirtualAddress);
                outSpan.text.size = vsize;
                return true;
            }
        }
    }

    return false;
}

bool IsInsideSpan(uintptr_t addr, std::size_t bytes, const SectionSpan& span) noexcept {
    if (span.base == 0 || span.size == 0 || bytes > span.size) {
        return false;
    }
    if (addr < span.base) {
        return false;
    }
    return (addr - span.base) <= (span.size - bytes);
}

bool IsInsideModule(uintptr_t addr, std::size_t bytes, const ModuleSpan& mod) noexcept {
    SectionSpan span{mod.base, mod.size};
    return IsInsideSpan(addr, bytes, span);
}

uintptr_t FindUniquePattern(const uint8_t* data, std::size_t size, std::string_view idaPattern) noexcept {
    if (!data || size == 0) {
        return config::kUnset;
    }

    std::vector<PatternByte> pat;
    if (!ParseIdaPattern(idaPattern, pat) || pat.size() > size) {
        return config::kUnset;
    }

    std::size_t anchorIdx = 0;
    while (anchorIdx < pat.size() && pat[anchorIdx].wildcard) {
        ++anchorIdx;
    }
    if (anchorIdx >= pat.size()) {
        return config::kUnset;
    }

    const uint8_t anchorByte = pat[anchorIdx].value;
    const std::size_t lastStart = size - pat.size();
    uintptr_t foundOffset = config::kUnset;

    for (std::size_t pos = 0; pos <= lastStart; ++pos) {
        if (data[pos + anchorIdx] != anchorByte) {
            continue;
        }
        bool matched = true;
        for (std::size_t k = 0; k < pat.size(); ++k) {
            if (!pat[k].wildcard && data[pos + k] != pat[k].value) {
                matched = false;
                break;
            }
        }
        if (matched) {
            if (foundOffset != config::kUnset) {
                return config::kUnset;
            }
            foundOffset = static_cast<uintptr_t>(pos);
        }
    }

    return foundOffset;
}

uintptr_t FindUniquePatternInSpan(const SectionSpan& span, std::string_view idaPattern) noexcept {
    if (span.base == 0 || span.size == 0) {
        return config::kUnset;
    }
    const auto* ptr = reinterpret_cast<const uint8_t*>(span.base);
    const uintptr_t rel = FindUniquePattern(ptr, span.size, idaPattern);
    if (rel == config::kUnset) {
        return config::kUnset;
    }
    return span.base + rel;
}

uintptr_t DecodeRipRelative(uintptr_t instrAddr, std::size_t dispOffset, std::size_t instrLen) noexcept {
    if (!IsValidUserPtr(instrAddr) || dispOffset + sizeof(int32_t) > instrLen) {
        return config::kUnset;
    }
    int32_t disp = 0;
    std::memcpy(&disp, reinterpret_cast<const void*>(instrAddr + dispOffset), sizeof(disp));
    const int64_t nextRip = static_cast<int64_t>(instrAddr + instrLen);
    const int64_t target = nextRip + static_cast<int64_t>(disp);
    if (target <= 0) {
        return config::kUnset;
    }
    return static_cast<uintptr_t>(target);
}

}
