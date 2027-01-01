#include "ui_widgets.h"

#include <Windows.h>
#include <algorithm>
#include <cstdio>

namespace wt::ui {

namespace {

bool FileExistsA(const char* path) noexcept {
    const DWORD attrs = GetFileAttributesA(path);
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

}

void ApplyHorizonTheme(Fonts& outFonts) noexcept {
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;

    const ImWchar* glyphRanges = io.Fonts->GetGlyphRangesCyrillic();
    outFonts = {};
    if (FileExistsA("C:\\Windows\\Fonts\\segoeui.ttf")) {
        outFonts.body = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 15.0f, nullptr, glyphRanges);
    }
    if (FileExistsA("C:\\Windows\\Fonts\\segoeuib.ttf")) {
        outFonts.display = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeuib.ttf", 15.5f, nullptr, glyphRanges);
    }
    if (FileExistsA("C:\\Windows\\Fonts\\consola.ttf")) {
        outFonts.mono = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\consola.ttf", 13.0f, nullptr, glyphRanges);
    }
    if (!outFonts.body) {
        outFonts.body = io.Fonts->AddFontDefault();
    }
    if (!outFonts.display) {
        outFonts.display = outFonts.body;
    }
    if (!outFonts.mono) {
        outFonts.mono = outFonts.body;
    }
    io.FontDefault = outFonts.body;

    ImGuiStyle& style = ImGui::GetStyle();
    style = ImGuiStyle();

    style.WindowRounding = 2.0f;
    style.ChildRounding = 0.0f;
    style.FrameRounding = 2.0f;
    style.PopupRounding = 2.0f;
    style.ScrollbarRounding = 2.0f;
    style.GrabRounding = 0.0f;
    style.TabRounding = 0.0f;

    style.WindowBorderSize = 1.0f;
    style.ChildBorderSize = 0.0f;
    style.FrameBorderSize = 1.0f;
    style.PopupBorderSize = 1.0f;
    style.WindowPadding = ImVec2(0.0f, 0.0f);
    style.FramePadding = ImVec2(10.0f, 5.0f);
    style.ItemSpacing = ImVec2(8.0f, 6.0f);
    style.ScrollbarSize = 6.0f;

    ImVec4* c = style.Colors;
    c[ImGuiCol_WindowBg] = ImGui::ColorConvertU32ToFloat4(Palette::kCanvas);
    c[ImGuiCol_ChildBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    c[ImGuiCol_PopupBg] = ImGui::ColorConvertU32ToFloat4(Palette::kSurface);
    c[ImGuiCol_Border] = ImGui::ColorConvertU32ToFloat4(Palette::kBorder);
    c[ImGuiCol_BorderShadow] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);

    c[ImGuiCol_Text] = ImGui::ColorConvertU32ToFloat4(Palette::kInkPrimary);
    c[ImGuiCol_TextDisabled] = ImGui::ColorConvertU32ToFloat4(Palette::kInkMuted);

    c[ImGuiCol_FrameBg] = ImGui::ColorConvertU32ToFloat4(Palette::kSurface);
    c[ImGuiCol_FrameBgHovered] = ImGui::ColorConvertU32ToFloat4(Palette::kSurfaceHover);
    c[ImGuiCol_FrameBgActive] = ImGui::ColorConvertU32ToFloat4(Palette::kSurfaceHover);

    c[ImGuiCol_Button] = ImGui::ColorConvertU32ToFloat4(Palette::kSurface);
    c[ImGuiCol_ButtonHovered] = ImGui::ColorConvertU32ToFloat4(Palette::kSurfaceHover);
    c[ImGuiCol_ButtonActive] = ImGui::ColorConvertU32ToFloat4(Palette::kAccentActive);

    c[ImGuiCol_ScrollbarBg] = ImGui::ColorConvertU32ToFloat4(Palette::kBar);
    c[ImGuiCol_ScrollbarGrab] = ImGui::ColorConvertU32ToFloat4(Palette::kBorder);
    c[ImGuiCol_ScrollbarGrabHovered] = ImGui::ColorConvertU32ToFloat4(Palette::kAccent);
    c[ImGuiCol_ScrollbarGrabActive] = ImGui::ColorConvertU32ToFloat4(Palette::kAccentActive);

    c[ImGuiCol_ResizeGrip] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    c[ImGuiCol_ResizeGripHovered] = ImGui::ColorConvertU32ToFloat4(Palette::kAccent);
    c[ImGuiCol_ResizeGripActive] = ImGui::ColorConvertU32ToFloat4(Palette::kAccentHover);
    c[ImGuiCol_Separator] = ImGui::ColorConvertU32ToFloat4(Palette::kBorder);
}

bool TopTab(const char* label, bool selected, float width) noexcept {
    constexpr float kHeight = 36.0f;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImVec2 size(width, kHeight);

    ImGui::PushID(label);
    const bool clicked = ImGui::InvisibleButton("##toptab", size);
    const bool hovered = ImGui::IsItemHovered();
    ImGui::PopID();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (selected) {
        dl->AddRectFilled(pos, ImVec2(pos.x + size.x, pos.y + size.y), Palette::kCanvas);
        dl->AddRectFilled(ImVec2(pos.x, pos.y + size.y - 2.0f), ImVec2(pos.x + size.x, pos.y + size.y), Palette::kAccent);
    } else if (hovered) {
        dl->AddRectFilled(pos, ImVec2(pos.x + size.x, pos.y + size.y), IM_COL32(24, 30, 38, 255));
    }

    const ImVec2 textSize = ImGui::CalcTextSize(label);
    const ImVec2 textPos(pos.x + (size.x - textSize.x) * 0.5f, pos.y + (kHeight - textSize.y) * 0.5f);
    const ImU32 textCol = selected ? Palette::kInkPrimary : (hovered ? Palette::kInkPrimary : Palette::kInkMuted);
    dl->AddText(textPos, textCol, label);

    return clicked;
}

bool ToggleRow(const char* label, bool* value, const char* hint) noexcept {
    constexpr float kRowHeight = 28.0f;
    constexpr float kSwitchW = 32.0f;
    constexpr float kSwitchH = 16.0f;

    const float availW = ImGui::GetContentRegionAvail().x;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImVec2 size(availW, kRowHeight);

    ImGui::PushID(label);
    const bool clicked = ImGui::InvisibleButton("##toggle", size);
    const bool hovered = ImGui::IsItemHovered();
    ImGui::PopID();

    if (clicked && value) {
        *value = !(*value);
    }

    const bool on = value ? *value : false;
    ImDrawList* dl = ImGui::GetWindowDrawList();

    if (hovered) {
        dl->AddRectFilled(pos, ImVec2(pos.x + size.x, pos.y + size.y), IM_COL32(30, 38, 48, 170), 2.0f);
    }

    const ImVec2 labelSize = ImGui::CalcTextSize(label);
    const ImVec2 labelPos(pos.x + 4.0f, pos.y + (kRowHeight - labelSize.y) * 0.5f);
    dl->AddText(labelPos, on ? Palette::kInkPrimary : Palette::kInkMuted, label);

    const float swX = pos.x + size.x - kSwitchW - 2.0f;
    const float swY = pos.y + (kRowHeight - kSwitchH) * 0.5f;

    if (hint && hint[0] != '\0') {
        const ImVec2 hintSize = ImGui::CalcTextSize(hint);
        const ImVec2 hintPos(swX - hintSize.x - 10.0f, pos.y + (kRowHeight - hintSize.y) * 0.5f);
        dl->AddText(hintPos, Palette::kInkMuted, hint);
    }

    const ImU32 trackCol = on ? Palette::kAccent : Palette::kTrackOff;
    dl->AddRectFilled(ImVec2(swX, swY), ImVec2(swX + kSwitchW, swY + kSwitchH), trackCol, 2.0f);

    constexpr float kThumbPad = 2.0f;
    constexpr float kThumbSize = kSwitchH - kThumbPad * 2.0f;
    const float thumbX = on ? (swX + kSwitchW - kThumbPad - kThumbSize) : (swX + kThumbPad);
    const float thumbY = swY + kThumbPad;
    dl->AddRectFilled(
        ImVec2(thumbX, thumbY),
        ImVec2(thumbX + kThumbSize, thumbY + kThumbSize),
        on ? IM_COL32(16, 20, 26, 255) : Palette::kInkPrimary,
        1.0f);

    return clicked;
}

bool FlatSliderFloat(
    const char* label,
    float* value,
    float minVal,
    float maxVal,
    const char* valueFmt,
    ImFont* monoFont) noexcept {
    if (!value || maxVal <= minVal) {
        return false;
    }

    const float availW = ImGui::GetContentRegionAvail().x;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    constexpr float kTotalH = 34.0f;
    constexpr float kTrackH = 3.0f;

    ImGui::PushID(label);
    ImGui::InvisibleButton("##slider", ImVec2(availW, kTotalH));
    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();
    ImGui::PopID();

    bool changed = false;
    const float trackX0 = pos.x + 4.0f;
    const float trackX1 = pos.x + availW - 4.0f;
    const float trackW = std::max(1.0f, trackX1 - trackX0);

    if (active) {
        const float mouseX = ImGui::GetIO().MousePos.x;
        const float t = std::clamp((mouseX - trackX0) / trackW, 0.0f, 1.0f);
        const float nextVal = minVal + t * (maxVal - minVal);
        if (nextVal != *value) {
            *value = nextVal;
            changed = true;
        }
    }

    const float norm = std::clamp((*value - minVal) / (maxVal - minVal), 0.0f, 1.0f);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddText(ImVec2(trackX0, pos.y + 1.0f), Palette::kInkPrimary, label);

    char valBuf[64]{};
    std::snprintf(valBuf, sizeof(valBuf), valueFmt ? valueFmt : "%.2f", *value);
    if (monoFont) {
        ImGui::PushFont(monoFont);
    }
    const ImVec2 valSize = ImGui::CalcTextSize(valBuf);
    dl->AddText(
        ImVec2(trackX1 - valSize.x, pos.y + 2.0f),
        active ? Palette::kAccentHover : Palette::kInkMuted,
        valBuf);
    if (monoFont) {
        ImGui::PopFont();
    }

    const float trackY = pos.y + 23.0f;
    dl->AddRectFilled(ImVec2(trackX0, trackY), ImVec2(trackX1, trackY + kTrackH), Palette::kTrackOff);

    const float fillX = trackX0 + norm * trackW;
    dl->AddRectFilled(
        ImVec2(trackX0, trackY),
        ImVec2(fillX, trackY + kTrackH),
        (hovered || active) ? Palette::kAccentHover : Palette::kAccent);

    dl->AddRectFilled(
        ImVec2(fillX - 2.0f, trackY - 4.0f),
        ImVec2(fillX + 2.0f, trackY + kTrackH + 4.0f),
        Palette::kInkPrimary);

    return changed;
}

bool GhostButton(const char* label, ImVec2 size) noexcept {
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_Button, ImGui::ColorConvertU32ToFloat4(Palette::kSurface));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImGui::ColorConvertU32ToFloat4(Palette::kSurfaceHover));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImGui::ColorConvertU32ToFloat4(Palette::kAccentActive));
    ImGui::PushStyleColor(ImGuiCol_Border, ImGui::ColorConvertU32ToFloat4(Palette::kBorder));
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(Palette::kInkPrimary));
    const bool clicked = ImGui::Button(label, size);
    ImGui::PopStyleColor(5);
    ImGui::PopStyleVar();
    return clicked;
}

}
