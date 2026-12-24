#pragma once

#include <Localization.hpp>
#include <imgui.h>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>

namespace dizui::ui
{
    template <size_t N>
    inline void copyStringToBuffer(char (&dst)[N], const std::string &src)
    {
        std::snprintf(dst, N, "%s", src.c_str());
    }

    template <size_t N>
    inline void renderSimpleRenameModal(
        const char *titleKey,
        const char *popupId,
        const char *labelKey,
        const char *inputId,
        bool &showModal,
        char (&buf)[N],
        float confirmWidth,
        const std::function<void(const std::string &)> &onConfirm,
        const std::function<void()> &onCancel = {},
        ImVec2 modalSize = ImVec2(400.0f, 150.0f),
        bool rightAlignButtons = true)
    {
        std::string modalTitle = std::string(tr(titleKey)) + popupId;
        if (showModal)
            ImGui::OpenPopup(modalTitle.c_str());

        ImGui::SetNextWindowSize(modalSize, ImGuiCond_Once);
        if (!ImGui::BeginPopupModal(modalTitle.c_str(), &showModal, ImGuiWindowFlags_NoResize))
            return;

        ImGui::Text("%s", tr(labelKey));
        ImGui::SetNextItemWidth(-1.0f);
        bool enterPressed = ImGui::InputText(inputId, buf, N, ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        if (rightAlignButtons)
        {
            const float availX = ImGui::GetContentRegionAvail().x;
            ImGui::SetCursorPosX(availX - 210.0f);
        }

        std::string cancelBtnLabel = std::string(tr("btn.cancel")) + "##Cancel_" + inputId;
        if (ImGui::Button(cancelBtnLabel.c_str(), ImVec2(rightAlignButtons ? 95.0f : 100.0f, 0.0f)))
        {
            if (onCancel)
                onCancel();
            showModal = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();

        const bool isValid = (std::strlen(buf) > 0);
        if (!isValid)
            ImGui::BeginDisabled();

        std::string confirmBtnLabel = std::string(tr("btn.confirm")) + "##Confirm_" + inputId;
        if (ImGui::Button(confirmBtnLabel.c_str(), ImVec2(confirmWidth, 0.0f)) || (enterPressed && isValid))
        {
            onConfirm(std::string(buf));
            showModal = false;
            ImGui::CloseCurrentPopup();
        }

        if (!isValid)
            ImGui::EndDisabled();

        ImGui::EndPopup();
    }
}
