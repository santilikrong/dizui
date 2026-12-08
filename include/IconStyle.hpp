#pragma once

#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>
#include <cmath>
#include <string>

namespace dizui::icons
{
inline constexpr ImVec4 Niagara{0.329f, 0.529f, 0.643f, 1.0f}; // Niagara, Pantone 17-4123 TCX (#5487A4)
inline constexpr ImVec4 Latte{0.784f, 0.635f, 0.486f, 1.0f};

inline void drawGlyph(const char *glyph, ImVec2 pos, float size = 0.0f)
{
    if (!ImGui::GetCurrentContext())
        return;
    if (size <= 0.0f)
        size = ImGui::GetFontSize();
    ImGui::GetWindowDrawList()->AddText(ImGui::GetFont(), size, pos, ImGui::GetColorU32(Niagara), glyph);
}

inline void drawGlyph(const char *glyph)
{
    ImGui::TextColored(Niagara, "%s", glyph);
}

inline void drawIconLabel(const char *glyph, const char *label,
                          ImVec4 labelColor = ImGui::GetStyle().Colors[ImGuiCol_Text])
{
    ImGui::TextColored(Niagara, "%s", glyph);
    if (label && *label)
    {
        ImGui::SameLine(0.0f, ImGui::GetStyle().ItemSpacing.x);
        ImGui::TextColored(labelColor, "%s", label);
    }
}

inline void drawDisabledIconLabel(const char *glyph, const char *label)
{
    drawIconLabel(glyph, label, ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
}

inline std::string reserveIconColumn(const char *label, float extraWidth = 2.0f)
{
    const float fontSize = ImGui::GetFontSize();
    const float spaceWidth = std::max(ImGui::CalcTextSize(" ").x, fontSize * 0.25f);
    const float neededWidth = fontSize + ImGui::GetStyle().ItemInnerSpacing.x + extraWidth;
    const int spaceCount = static_cast<int>(std::ceil(neededWidth / spaceWidth));
    return std::string(static_cast<size_t>(spaceCount), ' ') + label;
}

inline bool button(const char *glyph, const char *label, const char *id, ImVec2 size, float glyphScale = 1.0f)
{
    const float fontSize = ImGui::GetFontSize();
    const ImVec2 baseIconSize = ImGui::CalcTextSize(glyph);
    const ImVec2 iconSize(baseIconSize.x * glyphScale, baseIconSize.y * glyphScale);
    const ImVec2 labelSize = label && *label ? ImGui::CalcTextSize(label) : ImVec2(0.0f, 0.0f);
    const float gap = labelSize.x > 0.0f ? std::max(ImGui::GetStyle().ItemInnerSpacing.x, 6.0f) : 0.0f;
    const float contentWidth = iconSize.x + gap + labelSize.x;
    const ImVec2 padding = ImGui::GetStyle().FramePadding;
    if (size.x == 0.0f)
        size.x = contentWidth + padding.x * 2.0f;
    else if (size.x < 0.0f)
        size.x = ImGui::GetContentRegionAvail().x + size.x;
    if (size.y == 0.0f)
        size.y = fontSize + padding.y * 2.0f;

    const bool pressed = ImGui::Button(id, size);
    const ImVec2 min = ImGui::GetItemRectMin();
    const ImVec2 max = ImGui::GetItemRectMax();
    const float x = min.x + (max.x - min.x - contentWidth) * 0.5f;
    const float y = min.y + (max.y - min.y - fontSize) * 0.5f;
    drawGlyph(glyph, ImVec2(x, min.y + (max.y - min.y - fontSize * glyphScale) * 0.5f), fontSize * glyphScale);
    if (labelSize.x > 0.0f)
        ImGui::GetWindowDrawList()->AddText(ImGui::GetFont(), fontSize, ImVec2(x + iconSize.x + gap, y),
                                            ImGui::GetColorU32(ImGuiCol_Text), label);
    return pressed;
}

inline bool smallButton(const char *glyph, const char *id)
{
    return button(glyph, "", id, ImVec2(0.0f, ImGui::GetFrameHeight() - ImGui::GetStyle().FramePadding.y));
}

inline bool selectable(const char *glyph, const char *label, const char *id, bool selected = false,
                       ImGuiSelectableFlags flags = 0, ImVec2 size = ImVec2(0.0f, 0.0f))
{
    const float glyphSize = ImGui::GetFontSize();
    const ImVec2 padding = ImGui::GetStyle().FramePadding;
    const std::string fullLabel = reserveIconColumn(label) + id;
    const bool activated = ImGui::Selectable(fullLabel.c_str(), selected, flags, size);
    const ImVec2 min = ImGui::GetItemRectMin();
    drawGlyph(glyph, ImVec2(min.x + padding.x, min.y + (ImGui::GetItemRectSize().y - glyphSize) * 0.5f), glyphSize);
    return activated;
}

inline bool menuItem(const char *glyph, const char *label, const char *shortcut = nullptr,
                     bool selected = false, bool enabled = true)
{
    const std::string spacedLabel = reserveIconColumn(label, 16.0f);
    if (selected)
        ImGui::PushStyleColor(ImGuiCol_Text, Latte);
    const bool activated = ImGui::MenuItem(spacedLabel.c_str(), shortcut, selected, enabled);
    if (selected)
        ImGui::PopStyleColor();
    const ImVec2 min = ImGui::GetItemRectMin();
    const float glyphSize = ImGui::GetFontSize();
    const ImVec2 padding = ImGui::GetStyle().FramePadding;
    drawGlyph(glyph, ImVec2(min.x + padding.x + 4.0f,
                            min.y + (ImGui::GetItemRectSize().y - glyphSize) * 0.5f), glyphSize);
    return activated;
}

inline bool beginMenu(const char *label, bool enabled = true)
{
    const ImGuiID id = ImGui::GetCurrentWindow()->GetID(label);
    const bool selected = ImGui::IsPopupOpen(id, ImGuiPopupFlags_None);
    if (selected)
        ImGui::PushStyleColor(ImGuiCol_Text, Latte);
    const bool open = ImGui::BeginMenu(label, enabled);
    if (selected)
        ImGui::PopStyleColor();
    return open;
}

inline bool beginMenu(const char *glyph, const char *label, bool enabled = true)
{
    const std::string spacedLabel = reserveIconColumn(label, 16.0f);
    const ImGuiID id = ImGui::GetCurrentWindow()->GetID(spacedLabel.c_str());
    const bool selected = ImGui::IsPopupOpen(id, ImGuiPopupFlags_None);
    if (selected)
        ImGui::PushStyleColor(ImGuiCol_Text, Latte);
    const bool open = ImGui::BeginMenu(spacedLabel.c_str(), enabled);
    if (selected)
        ImGui::PopStyleColor();
    const ImVec2 min = ImGui::GetItemRectMin();
    const float glyphSize = ImGui::GetFontSize();
    const ImVec2 padding = ImGui::GetStyle().FramePadding;
    drawGlyph(glyph, ImVec2(min.x + padding.x + 4.0f,
                            min.y + (ImGui::GetItemRectSize().y - glyphSize) * 0.5f), glyphSize);
    return open;
}

inline bool beginTabItem(const char *glyph, const char *label, const char *id, bool *open = nullptr,
                         ImGuiTabItemFlags flags = 0)
{
    const std::string paddedLabel = reserveIconColumn(label) + id;
    const bool visible = ImGui::BeginTabItem(paddedLabel.c_str(), open, flags);
    const ImVec2 min = ImGui::GetItemRectMin();
    const float glyphSize = ImGui::GetFontSize();
    const ImVec2 padding = ImGui::GetStyle().FramePadding;
    drawGlyph(glyph, ImVec2(min.x + padding.x,
                            min.y + (ImGui::GetItemRectSize().y - glyphSize) * 0.5f), glyphSize);
    return visible;
}

inline bool treeNode(const char *glyph, const char *label, const char *id)
{
    const std::string reservedLabel = std::string("   ") + label + id;
    ImGuiWindow *window = ImGui::GetCurrentWindow();
    const float arrowPaddingY = std::min(ImGui::GetStyle().FramePadding.y, window->DC.CurrLineTextBaseOffset);
    const bool open = ImGui::TreeNode(reservedLabel.c_str());
    const ImVec2 min = ImGui::GetItemRectMin();
    const float glyphSize = ImGui::GetFontSize();
    const float arrowWidth = ImGui::GetTreeNodeToLabelSpacing();
    ImGui::RenderArrow(ImGui::GetWindowDrawList(),
                       ImVec2(min.x + ImGui::GetStyle().FramePadding.x + glyphSize * 0.15f,
                              min.y + arrowPaddingY + glyphSize * 0.15f),
                       ImGui::GetColorU32(Niagara), open ? ImGuiDir_Down : ImGuiDir_Right, 0.70f);
    drawGlyph(glyph, ImVec2(min.x + arrowWidth, min.y + (ImGui::GetItemRectSize().y - glyphSize) * 0.5f), glyphSize);
    return open;
}

inline bool treeNode(const char *label)
{
    ImGuiWindow *window = ImGui::GetCurrentWindow();
    const float arrowPaddingY = std::min(ImGui::GetStyle().FramePadding.y, window->DC.CurrLineTextBaseOffset);
    const bool open = ImGui::TreeNode(label);
    const ImVec2 min = ImGui::GetItemRectMin();
    const float glyphSize = ImGui::GetFontSize();
    ImGui::RenderArrow(ImGui::GetWindowDrawList(),
                       ImVec2(min.x + ImGui::GetStyle().FramePadding.x + glyphSize * 0.15f,
                              min.y + arrowPaddingY + glyphSize * 0.15f),
                       ImGui::GetColorU32(Niagara), open ? ImGuiDir_Down : ImGuiDir_Right, 0.70f);
    return open;
}

inline bool treeNodeEx(const char *label, ImGuiTreeNodeFlags flags = 0)
{
    ImGuiWindow *window = ImGui::GetCurrentWindow();
    const float arrowPaddingY = (flags & ImGuiTreeNodeFlags_FramePadding)
                                    ? ImGui::GetStyle().FramePadding.y
                                    : std::min(ImGui::GetStyle().FramePadding.y, window->DC.CurrLineTextBaseOffset);
    const bool open = ImGui::TreeNodeEx(label, flags);
    const ImVec2 min = ImGui::GetItemRectMin();
    const float glyphSize = ImGui::GetFontSize();
    if ((flags & (ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_Bullet)) == 0)
    {
        const bool framed = (flags & ImGuiTreeNodeFlags_Framed) != 0;
        const float offset = framed ? 0.0f : glyphSize * 0.15f;
        ImGui::RenderArrow(ImGui::GetWindowDrawList(),
                           ImVec2(min.x + ImGui::GetStyle().FramePadding.x + offset,
                                  min.y + arrowPaddingY + offset),
                           ImGui::GetColorU32(Niagara), open ? ImGuiDir_Down : ImGuiDir_Right, framed ? 1.0f : 0.70f);
    }
    return open;
}

inline bool checkbox(const char *glyph, const char *label, const char *id, bool *value)
{
    const std::string reservedLabel = std::string("   ") + label + id;
    const bool changed = ImGui::Checkbox(reservedLabel.c_str(), value);
    const ImVec2 min = ImGui::GetItemRectMin();
    const float glyphSize = ImGui::GetFontSize();
    const float checkWidth = ImGui::GetFrameHeight();
    drawGlyph(glyph, ImVec2(min.x + checkWidth + ImGui::GetStyle().ItemInnerSpacing.x,
                            min.y + (ImGui::GetItemRectSize().y - glyphSize) * 0.5f), glyphSize);
    return changed;
}
}
