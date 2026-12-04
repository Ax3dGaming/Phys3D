#pragma once

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace game::ui {

struct UiFonts {
    ImFont* body{nullptr};
    ImFont* bold{nullptr};
    ImFont* heading{nullptr};
    ImFont* title{nullptr};
    ImFont* small{nullptr};
};

// Modern Obsidian + Electric Cyan / Amber / Emerald palette
namespace Palette {
    inline constexpr ImVec4 BgDeep      {0.043f, 0.063f, 0.106f, 0.90f}; // #0B101B
    inline constexpr ImVec4 BgCard      {0.067f, 0.094f, 0.153f, 0.86f}; // #111827
    inline constexpr ImVec4 BgElevated  {0.094f, 0.133f, 0.212f, 0.94f}; // #182236
    inline constexpr ImVec4 BorderSubtle{0.240f, 0.340f, 0.480f, 0.38f};
    inline constexpr ImVec4 TextPrimary {0.945f, 0.965f, 0.990f, 1.00f};
    inline constexpr ImVec4 TextMuted   {0.580f, 0.655f, 0.765f, 1.00f};

    inline constexpr ImVec4 Cyan        {0.133f, 0.827f, 0.933f, 1.00f}; // #22D3EE
    inline constexpr ImVec4 Emerald     {0.063f, 0.725f, 0.506f, 1.00f}; // #10B981
    inline constexpr ImVec4 Amber       {0.961f, 0.620f, 0.043f, 1.00f}; // #F59E0B
    inline constexpr ImVec4 Violet      {0.655f, 0.420f, 0.980f, 1.00f}; // #A76BFA
    inline constexpr ImVec4 Coral       {0.957f, 0.247f, 0.369f, 1.00f}; // #F43F5E
    inline constexpr ImVec4 Gold        {1.000f, 0.840f, 0.220f, 1.00f};
}

inline ImU32 toU32(const ImVec4& c, float alphaScale = 1.0f) {
    return ImGui::ColorConvertFloat4ToU32(ImVec4(c.x, c.y, c.z, std::clamp(c.w * alphaScale, 0.0f, 1.0f)));
}

inline std::string findFirstExistingFont(const std::vector<const char*>& candidates) {
    namespace fs = std::filesystem;
    std::error_code ec;
    for (const char* path : candidates) {
        if (fs::exists(path, ec)) {
            return std::string(path);
        }
    }
    return {};
}

inline UiFonts initArenaUiTheme() {
    ImGuiIO& io = ImGui::GetIO();
    UiFonts fonts{};

    const std::string regularPath = findFirstExistingFont({
        "/usr/share/fonts/hypryou/Google Sans Text/GoogleSansText-Medium.ttf",
        "/usr/share/fonts/hypryou/Google Sans/GoogleSans-Regular.ttf",
        "/usr/share/fonts/carlito/Carlito-Regular.ttf",
        "/usr/share/fonts/liberation/LiberationSans-Regular.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/truetype/ubuntu/Ubuntu-R.ttf"
    });
    const std::string boldPath = findFirstExistingFont({
        "/usr/share/fonts/hypryou/Google Sans/GoogleSans-Bold.ttf",
        "/usr/share/fonts/hypryou/Google Sans Text/GoogleSansText-Bold.ttf",
        "/usr/share/fonts/carlito/Carlito-Bold.ttf",
        "/usr/share/fonts/liberation/LiberationSans-Bold.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
        "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf",
        "/usr/share/fonts/truetype/noto/NotoSans-Bold.ttf",
        "/usr/share/fonts/truetype/ubuntu/Ubuntu-B.ttf"
    });

    ImFontConfig cfg;
    cfg.OversampleH = 2;
    cfg.OversampleV = 2;
    cfg.PixelSnapH = true;

    if (!regularPath.empty()) {
        fonts.body  = io.Fonts->AddFontFromFileTTF(regularPath.c_str(), 16.5f, &cfg);
        fonts.small = io.Fonts->AddFontFromFileTTF(regularPath.c_str(), 13.5f, &cfg);
    }
    const std::string& bPath = !boldPath.empty() ? boldPath : regularPath;
    if (!bPath.empty()) {
        fonts.bold    = io.Fonts->AddFontFromFileTTF(bPath.c_str(), 16.5f, &cfg);
        fonts.heading = io.Fonts->AddFontFromFileTTF(bPath.c_str(), 21.0f, &cfg);
        fonts.title   = io.Fonts->AddFontFromFileTTF(bPath.c_str(), 36.0f, &cfg);
    }

    if (!fonts.body) {
        fonts.body = io.Fonts->AddFontDefault();
        fonts.bold = fonts.body;
        fonts.heading = fonts.body;
        fonts.title = fonts.body;
        fonts.small = fonts.body;
    } else {
        if (!fonts.bold) fonts.bold = fonts.body;
        if (!fonts.heading) fonts.heading = fonts.bold;
        if (!fonts.title) fonts.title = fonts.heading;
        if (!fonts.small) fonts.small = fonts.body;
    }
    io.FontDefault = fonts.body;

    // Complete dark glassmorphism Sci-Fi theme (replaces default blue ImGui widgets!)
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding    = 12.0f;
    s.ChildRounding     = 10.0f;
    s.FrameRounding     = 7.0f;
    s.PopupRounding     = 10.0f;
    s.ScrollbarRounding = 9.0f;
    s.GrabRounding      = 7.0f;
    s.TabRounding       = 8.0f;
    s.WindowBorderSize  = 1.0f;
    s.ChildBorderSize   = 1.0f;
    s.FrameBorderSize   = 1.0f;
    s.PopupBorderSize   = 1.0f;
    s.WindowPadding     = ImVec2(16.0f, 14.0f);
    s.FramePadding      = ImVec2(11.0f, 7.0f);
    s.ItemSpacing       = ImVec2(10.0f, 8.0f);
    s.ItemInnerSpacing  = ImVec2(8.0f, 6.0f);
    s.ScrollbarSize     = 11.0f;

    ImVec4* c = s.Colors;
    c[ImGuiCol_Text]                 = Palette::TextPrimary;
    c[ImGuiCol_TextDisabled]         = Palette::TextMuted;
    c[ImGuiCol_WindowBg]             = Palette::BgDeep;
    c[ImGuiCol_ChildBg]              = Palette::BgCard;
    c[ImGuiCol_PopupBg]              = ImVec4(0.055f, 0.078f, 0.130f, 0.97f);
    c[ImGuiCol_Border]               = Palette::BorderSubtle;
    c[ImGuiCol_BorderShadow]         = ImVec4(0, 0, 0, 0);

    c[ImGuiCol_FrameBg]              = ImVec4(0.085f, 0.122f, 0.195f, 0.90f);
    c[ImGuiCol_FrameBgHovered]       = ImVec4(0.118f, 0.172f, 0.270f, 0.96f);
    c[ImGuiCol_FrameBgActive]        = ImVec4(0.133f, 0.220f, 0.340f, 1.00f);

    c[ImGuiCol_TitleBg]              = ImVec4(0.050f, 0.072f, 0.122f, 0.98f);
    c[ImGuiCol_TitleBgActive]        = ImVec4(0.068f, 0.105f, 0.180f, 0.98f);
    c[ImGuiCol_TitleBgCollapsed]     = ImVec4(0.045f, 0.065f, 0.110f, 0.80f);

    c[ImGuiCol_MenuBarBg]            = ImVec4(0.055f, 0.078f, 0.130f, 0.95f);
    c[ImGuiCol_ScrollbarBg]          = ImVec4(0.040f, 0.055f, 0.095f, 0.50f);
    c[ImGuiCol_ScrollbarGrab]        = ImVec4(0.220f, 0.310f, 0.440f, 0.70f);
    c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.133f, 0.720f, 0.850f, 0.85f);
    c[ImGuiCol_ScrollbarGrabActive]  = Palette::Cyan;

    c[ImGuiCol_CheckMark]            = Palette::Cyan;
    c[ImGuiCol_SliderGrab]           = Palette::Cyan;
    c[ImGuiCol_SliderGrabActive]     = ImVec4(0.45f, 0.92f, 1.00f, 1.00f);

    // Subtle dark slate buttons instead of harsh default blue rectangles!
    c[ImGuiCol_Button]               = ImVec4(0.110f, 0.155f, 0.240f, 0.90f);
    c[ImGuiCol_ButtonHovered]        = ImVec4(0.145f, 0.225f, 0.340f, 0.98f);
    c[ImGuiCol_ButtonActive]         = ImVec4(0.133f, 0.650f, 0.780f, 0.95f);

    c[ImGuiCol_Header]               = ImVec4(0.115f, 0.180f, 0.285f, 0.75f);
    c[ImGuiCol_HeaderHovered]        = ImVec4(0.133f, 0.560f, 0.690f, 0.65f);
    c[ImGuiCol_HeaderActive]         = ImVec4(0.133f, 0.720f, 0.850f, 0.85f);

    c[ImGuiCol_Separator]            = ImVec4(0.250f, 0.350f, 0.490f, 0.35f);
    c[ImGuiCol_SeparatorHovered]     = Palette::Cyan;
    c[ImGuiCol_SeparatorActive]      = Palette::Cyan;

    c[ImGuiCol_PlotHistogram]        = Palette::Cyan;
    c[ImGuiCol_PlotHistogramHovered] = Palette::Amber;

    c[ImGuiCol_TableHeaderBg]        = ImVec4(0.085f, 0.130f, 0.210f, 0.95f);
    c[ImGuiCol_TableBorderStrong]    = ImVec4(0.133f, 0.827f, 0.933f, 0.30f);
    c[ImGuiCol_TableBorderLight]     = ImVec4(0.250f, 0.340f, 0.480f, 0.22f);
    c[ImGuiCol_TableRowBg]           = ImVec4(0.000f, 0.000f, 0.000f, 0.00f);
    c[ImGuiCol_TableRowBgAlt]        = ImVec4(0.120f, 0.170f, 0.260f, 0.26f);

    c[ImGuiCol_NavHighlight]         = Palette::Cyan;
    return fonts;
}

inline void drawBackdropVignette(int width, int height, float topAlpha = 0.52f, float bottomAlpha = 0.76f) {
    ImDrawList* bg = ImGui::GetBackgroundDrawList();
    const float w = static_cast<float>(width);
    const float h = static_cast<float>(height);
    const ImU32 colTop = ImGui::ColorConvertFloat4ToU32(ImVec4(0.025f, 0.038f, 0.072f, topAlpha));
    const ImU32 colBot = ImGui::ColorConvertFloat4ToU32(ImVec4(0.020f, 0.030f, 0.058f, bottomAlpha));
    bg->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(w, h), colTop, colTop, colBot, colBot);

    // Subtle sci-fi horizon glow bar at very top
    bg->AddRectFilledMultiColor(
        ImVec2(0, 0), ImVec2(w, 3.0f),
        toU32(Palette::Cyan, 0.90f), toU32(Palette::Violet, 0.85f),
        toU32(Palette::Violet, 0.85f), toU32(Palette::Cyan, 0.90f)
    );
}

inline void drawCardTopAccent(const ImVec4& accentCol, float thickness = 2.5f) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetWindowPos();
    const ImVec2 sz = ImGui::GetWindowSize();
    const float r = ImGui::GetStyle().WindowRounding;
    dl->AddRectFilledMultiColor(
        ImVec2(p.x + r * 0.4f, p.y),
        ImVec2(p.x + sz.x - r * 0.4f, p.y + thickness),
        toU32(accentCol, 0.95f), toU32(accentCol, 0.25f),
        toU32(accentCol, 0.25f), toU32(accentCol, 0.95f)
    );
}

inline void drawSectionHeader(const UiFonts& fonts, const char* title, const ImVec4& accentCol) {
    const ImVec2 cursor = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(
        ImVec2(cursor.x, cursor.y + 2.0f),
        ImVec2(cursor.x + 4.0f, cursor.y + 19.0f),
        toU32(accentCol), 2.0f
    );
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 12.0f);
    ImGui::PushFont(fonts.bold);
    ImGui::TextColored(accentCol, "%s", title);
    ImGui::PopFont();

    const ImVec2 linePos = ImGui::GetCursorScreenPos();
    const float availW = ImGui::GetContentRegionAvail().x;
    dl->AddRectFilledMultiColor(
        ImVec2(linePos.x, linePos.y),
        ImVec2(linePos.x + availW, linePos.y + 1.0f),
        toU32(accentCol, 0.55f), toU32(accentCol, 0.02f),
        toU32(accentCol, 0.02f), toU32(accentCol, 0.55f)
    );
    ImGui::Dummy(ImVec2(0.0f, 5.0f));
}

inline void drawPillBadge(const UiFonts& fonts, const char* text, const ImVec4& accentCol) {
    ImGui::PushFont(fonts.small);
    const ImVec2 textSz = ImGui::CalcTextSize(text);
    const ImVec2 pad(10.0f, 4.0f);
    const ImVec2 total(textSz.x + pad.x * 2.0f, textSz.y + pad.y * 2.0f);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(p, ImVec2(p.x + total.x, p.y + total.y), toU32(accentCol, 0.16f), total.y * 0.5f);
    dl->AddRect(p, ImVec2(p.x + total.x, p.y + total.y), toU32(accentCol, 0.65f), total.y * 0.5f, 0, 1.2f);
    dl->AddText(ImVec2(p.x + pad.x, p.y + pad.y), toU32(accentCol, 1.0f), text);
    ImGui::Dummy(total);
    ImGui::PopFont();
}

inline bool accentButton(const UiFonts& fonts, const char* label, const ImVec2& size, const ImVec4& accent, bool primaryFill = false) {
    ImGui::PushFont(fonts.bold);
    const ImVec4 bg     = primaryFill ? ImVec4(accent.x * 0.68f, accent.y * 0.68f, accent.z * 0.68f, 0.92f)
                                      : ImVec4(accent.x * 0.18f + 0.06f, accent.y * 0.18f + 0.08f, accent.z * 0.18f + 0.13f, 0.92f);
    const ImVec4 hover  = primaryFill ? ImVec4(accent.x * 0.85f, accent.y * 0.85f, accent.z * 0.85f, 0.98f)
                                      : ImVec4(accent.x * 0.30f + 0.08f, accent.y * 0.30f + 0.11f, accent.z * 0.30f + 0.17f, 0.98f);
    const ImVec4 active = accent;

    ImGui::PushStyleColor(ImGuiCol_Button, bg);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hover);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, active);
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(accent.x, accent.y, accent.z, primaryFill ? 0.90f : 0.55f));
    ImGui::PushStyleColor(ImGuiCol_Text, primaryFill ? ImVec4(0.98f, 0.99f, 1.0f, 1.0f) : Palette::TextPrimary);

    const bool clicked = ImGui::Button(label, size);
    const ImVec2 pMin = ImGui::GetItemRectMin();
    const ImVec2 pMax = ImGui::GetItemRectMax();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    // Crisp glowing accent bar on left edge of button
    dl->AddRectFilled(
        ImVec2(pMin.x + 1.0f, pMin.y + 4.0f),
        ImVec2(pMin.x + 5.0f, pMax.y - 4.0f),
        toU32(accent, ImGui::IsItemHovered() ? 1.0f : 0.80f), 2.0f
    );

    ImGui::PopStyleColor(5);
    ImGui::PopFont();
    return clicked;
}

inline bool arenaCardButton(
    const UiFonts& fonts,
    const char* id,
    const char* title,
    const char* badgeText,
    const ImVec4& badgeCol,
    bool selected,
    float width
) {
    const float h = 50.0f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton(id, ImVec2(width, h));
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    const ImVec4 bg = selected ? ImVec4(0.10f, 0.22f, 0.32f, 0.95f)
                    : (hovered ? ImVec4(0.11f, 0.16f, 0.25f, 0.95f)
                               : ImVec4(0.075f, 0.105f, 0.172f, 0.88f));
    const ImVec4 border = selected ? Palette::Cyan
                        : (hovered ? ImVec4(0.35f, 0.72f, 0.88f, 0.65f) : Palette::BorderSubtle);

    dl->AddRectFilled(p, ImVec2(p.x + width, p.y + h), toU32(bg), 9.0f);
    dl->AddRect(p, ImVec2(p.x + width, p.y + h), toU32(border), 9.0f, 0, selected ? 1.8f : 1.0f);
    if (selected) {
        dl->AddRectFilled(ImVec2(p.x + 2.0f, p.y + 8.0f), ImVec2(p.x + 6.0f, p.y + h - 8.0f), toU32(Palette::Cyan), 2.0f);
    }

    ImGui::PushFont(fonts.bold);
    dl->AddText(ImVec2(p.x + 15.0f, p.y + 8.0f), toU32(selected ? Palette::TextPrimary : ImVec4(0.88f, 0.92f, 0.97f, 1.0f)), title);
    ImGui::PopFont();

    ImGui::PushFont(fonts.small);
    dl->AddText(ImVec2(p.x + 15.0f, p.y + 28.0f), toU32(badgeCol, 0.95f), badgeText);
    ImGui::PopFont();

    return clicked;
}

inline void drawWeaponSlotCard(
    const UiFonts& fonts,
    const char* keyNum,
    const char* name,
    bool active,
    bool upgraded,
    const ImVec4& accent,
    float cdRatio,
    float width
) {
    const float h = 48.0f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    const ImVec4 effAccent = upgraded ? Palette::Gold : accent;
    const ImVec4 bg = active ? ImVec4(effAccent.x * 0.22f + 0.05f, effAccent.y * 0.22f + 0.07f, effAccent.z * 0.22f + 0.12f, 0.94f)
                             : ImVec4(0.055f, 0.078f, 0.130f, 0.78f);
    const ImVec4 border = active ? effAccent : ImVec4(0.28f, 0.36f, 0.50f, 0.32f);

    dl->AddRectFilled(p, ImVec2(p.x + width, p.y + h), toU32(bg), 9.0f);
    dl->AddRect(p, ImVec2(p.x + width, p.y + h), toU32(border), 9.0f, 0, active ? 2.0f : 1.0f);

    // Keycap square
    const ImVec2 kp(p.x + 8.0f, p.y + 9.0f);
    dl->AddRectFilled(kp, ImVec2(kp.x + 22.0f, kp.y + 22.0f), toU32(effAccent, active ? 0.30f : 0.12f), 5.0f);
    dl->AddRect(kp, ImVec2(kp.x + 22.0f, kp.y + 22.0f), toU32(effAccent, active ? 0.90f : 0.40f), 5.0f, 0, 1.0f);
    ImGui::PushFont(fonts.bold);
    dl->AddText(ImVec2(kp.x + 7.0f, kp.y + 2.0f), toU32(active ? Palette::TextPrimary : Palette::TextMuted), keyNum);
    dl->AddText(ImVec2(kp.x + 29.0f, p.y + 11.0f), toU32(active ? Palette::TextPrimary : Palette::TextMuted), name);
    ImGui::PopFont();

    // Cooldown bar integrated at bottom of active weapon card (or any card currently on long cooldown)
    if (active || cdRatio > 0.01f) {
        const float fill = std::clamp(1.0f - cdRatio, 0.0f, 1.0f);
        const float barY = p.y + h - 7.0f;
        dl->AddRectFilled(ImVec2(p.x + 8.0f, barY), ImVec2(p.x + width - 8.0f, barY + 3.5f), toU32(ImVec4(0.15f, 0.20f, 0.30f, 0.8f)), 2.0f);
        if (fill > 0.01f) {
            const ImVec4 barCol = (cdRatio > 0.01f && !active) ? Palette::Amber : effAccent;
            dl->AddRectFilled(ImVec2(p.x + 8.0f, barY), ImVec2(p.x + 8.0f + (width - 16.0f) * fill, barY + 3.5f), toU32(barCol), 2.0f);
        }
    }

    ImGui::Dummy(ImVec2(width, h));
}

inline void drawAbilityChip(
    const UiFonts& fonts,
    const char* keyLabel,
    const char* name,
    bool activeNow,
    float cdRatio,
    float secondsLeft,
    const ImVec4& accent,
    float width
) {
    const float h = 34.0f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    const bool ready = (cdRatio <= 0.01f);
    const ImVec4 bg = activeNow ? ImVec4(accent.x * 0.32f + 0.05f, accent.y * 0.32f + 0.07f, accent.z * 0.32f + 0.12f, 0.94f)
                    : (ready    ? ImVec4(0.065f, 0.095f, 0.160f, 0.84f)
                                : ImVec4(0.050f, 0.065f, 0.105f, 0.72f));
    const ImVec4 border = activeNow ? accent
                        : (ready    ? ImVec4(accent.x, accent.y, accent.z, 0.55f)
                                    : ImVec4(0.35f, 0.35f, 0.42f, 0.35f));

    dl->AddRectFilled(p, ImVec2(p.x + width, p.y + h), toU32(bg), 8.0f);
    dl->AddRect(p, ImVec2(p.x + width, p.y + h), toU32(border), 8.0f, 0, activeNow ? 1.8f : 1.0f);

    // Recharge progress fill along bottom edge
    if (!ready) {
        const float fill = std::clamp(1.0f - cdRatio, 0.0f, 1.0f);
        dl->AddRectFilled(
            ImVec2(p.x + 5.0f, p.y + h - 4.0f),
            ImVec2(p.x + 5.0f + (width - 10.0f) * fill, p.y + h - 1.5f),
            toU32(Palette::Amber, 0.90f), 1.5f
        );
    }

    char textBuf[64]{};
    if (activeNow) {
        std::snprintf(textBuf, sizeof(textBuf), "%s %s", keyLabel, name);
    } else if (!ready) {
        std::snprintf(textBuf, sizeof(textBuf), "%s %.1fs", name, secondsLeft);
    } else {
        std::snprintf(textBuf, sizeof(textBuf), "%s %s", keyLabel, name);
    }

    ImGui::PushFont(fonts.small);
    const ImVec2 ts = ImGui::CalcTextSize(textBuf);
    const ImVec4 tCol = activeNow ? accent : (ready ? Palette::TextPrimary : Palette::Amber);
    dl->AddText(ImVec2(p.x + (width - ts.x) * 0.5f, p.y + (h - ts.y) * 0.5f - 1.0f), toU32(tCol), textBuf);
    ImGui::PopFont();

    ImGui::Dummy(ImVec2(width, h));
}

} // namespace game::ui

