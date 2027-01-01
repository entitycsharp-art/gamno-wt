#pragma once

#include "imgui.h"

namespace wt::ui {

struct Fonts {
    ImFont* body = nullptr;
    ImFont* display = nullptr;
    ImFont* mono = nullptr;
};

struct Palette {
    static constexpr ImU32 kCanvas = IM_COL32(20, 25, 31, 244);
    static constexpr ImU32 kBar = IM_COL32(16, 20, 26, 255);
    static constexpr ImU32 kSurface = IM_COL32(27, 34, 43, 255);
    static constexpr ImU32 kSurfaceHover = IM_COL32(36, 45, 57, 255);
    static constexpr ImU32 kBorder = IM_COL32(43, 53, 66, 255);

    static constexpr ImU32 kInkPrimary = IM_COL32(220, 228, 236, 255);
    static constexpr ImU32 kInkMuted = IM_COL32(132, 148, 166, 255);

    static constexpr ImU32 kAccent = IM_COL32(212, 155, 56, 255);
    static constexpr ImU32 kAccentHover = IM_COL32(228, 174, 78, 255);
    static constexpr ImU32 kAccentActive = IM_COL32(182, 128, 38, 255);

    static constexpr ImU32 kTrackOff = IM_COL32(45, 55, 68, 255);

    static constexpr ImU32 kAam = IM_COL32(76, 201, 240, 255);
    static constexpr ImU32 kAgs = IM_COL32(245, 158, 11, 255);
    static constexpr ImU32 kDanger = IM_COL32(239, 68, 68, 255);
    static constexpr ImU32 kFriendly = IM_COL32(52, 211, 153, 225);
    static constexpr ImU32 kShell = IM_COL32(253, 224, 71, 235);
    static constexpr ImU32 kShellLight = IM_COL32(254, 240, 138, 185);
};

void ApplyHorizonTheme(Fonts& outFonts) noexcept;

bool TopTab(const char* label, bool selected, float width) noexcept;
bool ToggleRow(const char* label, bool* value, const char* hint = nullptr) noexcept;
bool FlatSliderFloat(
    const char* label,
    float* value,
    float minVal,
    float maxVal,
    const char* valueFmt,
    ImFont* monoFont) noexcept;
bool GhostButton(const char* label, ImVec2 size) noexcept;

}
