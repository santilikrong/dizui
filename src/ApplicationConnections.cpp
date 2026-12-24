#include "Application.hpp"
#include "UiModalHelpers.hpp"
#include <Localization.hpp>
#include "IconsLucide.hpp"
#include "IconStyle.hpp"
#include <array>
#include <cstring>

namespace
{
    constexpr std::array<const char *, 6> kSslModes = {
        "disable", "allow", "prefer", "require", "verify-ca", "verify-full"};

    std::string buildPostgresConnectionString(
        const char *dbName,
        const char *user,
        const char *host,
        int port,
        const char *sslMode,
        const char *password)
    {
        std::string connStr = "dbname=" + std::string(dbName) +
                              " user=" + std::string(user) +
                              " host=" + std::string(host) +
                              " port=" + std::to_string(port) +
                              " sslmode=" + std::string(sslMode);
        if (std::strlen(password) > 0)
            connStr += " password=" + std::string(password);
        return connStr;
    }
}

void Application::renderPhysicalConnectionModal()
{
    std::string physModalTitle = std::string(tr("conn.phys_modal_title")) + "###PhysConnModal";
    if (m_showPhysConnModal)
        ImGui::OpenPopup(physModalTitle.c_str());

    ImGui::SetNextWindowSize(ImVec2(580.0f, 480.0f), ImGuiCond_Once);
    if (!ImGui::BeginPopupModal(physModalTitle.c_str(), &m_showPhysConnModal, ImGuiWindowFlags_NoResize))
        return;

    dizui::icons::drawIconLabel(ICON_LC_SERVER,
                                m_isEditingPhysConn ? tr("conn.phys_edit_subtitle") : tr("conn.phys_new_subtitle"),
                                ImVec4(0.35f, 0.75f, 1.0f, 1.0f));
    ImGui::Separator();
    ImGui::Spacing();

    ImGui::Text("%s", tr("conn.phys_name_label"));
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##PhysName", tr("conn.phys_name_hint"), m_physConnNameBuf, IM_ARRAYSIZE(m_physConnNameBuf));
    ImGui::Spacing();

    ImGui::BeginGroup();
    ImGui::Text("%s", tr("conn.host_label"));
    ImGui::SetNextItemWidth(310.0f);
    ImGui::InputText("##PhysHost", m_physConnHostBuf, IM_ARRAYSIZE(m_physConnHostBuf));
    ImGui::EndGroup();

    ImGui::SameLine();

    ImGui::BeginGroup();
    ImGui::Text("%s", tr("conn.port_label"));
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputInt("##PhysPort", &m_physConnPort, 0, 0);
    ImGui::EndGroup();

    ImGui::Spacing();
    ImGui::Text("%s", tr("conn.dbname_label"));
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##PhysDbName", tr("conn.dbname_hint"), m_physConnDbNameBuf, IM_ARRAYSIZE(m_physConnDbNameBuf));

    ImGui::Spacing();
    ImGui::Text("%s", tr("conn.user_label"));
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputText("##PhysUser", m_physConnUserBuf, IM_ARRAYSIZE(m_physConnUserBuf));

    ImGui::Spacing();
    ImGui::Text("%s", tr("conn.ssl_label"));
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::BeginCombo("##PhysSslMode", kSslModes[m_physConnSslModeIndex]))
    {
        for (int i = 0; i < static_cast<int>(kSslModes.size()); ++i)
        {
            if (ImGui::Selectable(kSslModes[i], m_physConnSslModeIndex == i))
                m_physConnSslModeIndex = i;
        }
        ImGui::EndCombo();
    }

    ImGui::Spacing();
    ImGui::Text("%s", tr("conn.password_label"));
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputText("##PhysPass", m_physConnPassBuf, IM_ARRAYSIZE(m_physConnPassBuf), ImGuiInputTextFlags_Password);
    ImGui::Spacing();

    if (dizui::icons::button(ICON_LC_PLAY, tr("conn.btn_test"), "###TestConnection", ImVec2(0.0f, 0.0f)))
    {
        const std::string connStr = buildPostgresConnectionString(
            m_physConnDbNameBuf, m_physConnUserBuf, m_physConnHostBuf,
            m_physConnPort, kSslModes[m_physConnSslModeIndex], m_physConnPassBuf);

        cppsqlx::Connection testConn(connStr);
        if (auto res = testConn.connect(); res.has_value())
        {
            m_physConnTestOk = true;
            m_physConnTestStatus = tr("conn.test_success");
            std::ignore = testConn.close();
        }
        else
        {
            m_physConnTestOk = false;
            m_physConnTestStatus = std::string(tr("conn.test_failure")) + " : " + res.error();
        }
    }

    if (!m_physConnTestStatus.empty())
    {
        ImGui::SameLine();
        const ImVec4 statusCol = m_physConnTestOk ? ImVec4(0.3f, 0.85f, 0.45f, 1.0f) : ImVec4(0.95f, 0.35f, 0.35f, 1.0f);
        ImGui::TextColored(statusCol, "%s", m_physConnTestStatus.c_str());
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    const float availX = ImGui::GetContentRegionAvail().x;
    ImGui::SetCursorPosX(availX - 230.0f);

    if (ImGui::Button(tr("btn.cancel"), ImVec2(100.0f, 0.0f)))
    {
        m_showPhysConnModal = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();

    const bool canSavePhys = (std::strlen(m_physConnNameBuf) > 0) && (std::strlen(m_physConnDbNameBuf) > 0);
    if (!canSavePhys)
        ImGui::BeginDisabled();

    if (ImGui::Button(tr("btn.save"), ImVec2(120.0f, 0.0f)))
    {
        auto historyBefore = captureProjectHistorySnapshot();
        std::string newName(m_physConnNameBuf);
        cppsqlx::PhysicalConnection phys;
        phys.name_ = newName;
        phys.dbhost_ = std::string(m_physConnHostBuf);
        phys.dbport_ = m_physConnPort;
        phys.dbname_ = std::string(m_physConnDbNameBuf);
        phys.dbuser_ = std::string(m_physConnUserBuf);
        phys.dbpassword_ = std::string(m_physConnPassBuf);
        phys.sslmode_ = std::string(kSslModes[m_physConnSslModeIndex]);

        if (m_isEditingPhysConn && !m_originalPhysConnName.empty() && m_originalPhysConnName != newName)
            m_activeProject->physicalConnections().erase(m_originalPhysConnName);

        m_activeProject->physicalConnections()[newName] = phys;
        m_activeProject->resolveDependencies();
        recordProjectHistoryAction(tr("history.save_connection"), std::move(historyBefore));

        m_showPhysConnModal = false;
        ImGui::CloseCurrentPopup();
    }

    if (!canSavePhys)
        ImGui::EndDisabled();

    ImGui::EndPopup();
}

void Application::renderLogicalConnectionModal()
{
    std::string logModalTitle = std::string(tr("conn.log_modal_title")) + "###LogConnModal";
    if (m_showLogConnModal)
        ImGui::OpenPopup(logModalTitle.c_str());

    ImGui::SetNextWindowSize(ImVec2(480.0f, 320.0f), ImGuiCond_Once);
    if (!ImGui::BeginPopupModal(logModalTitle.c_str(), &m_showLogConnModal, ImGuiWindowFlags_NoResize))
        return;

    dizui::icons::drawIconLabel(ICON_LC_GIT_BRANCH,
                                m_isEditingLogConn ? tr("conn.log_edit_subtitle") : tr("conn.log_new_subtitle"),
                                ImVec4(0.35f, 0.75f, 1.0f, 1.0f));
    ImGui::Separator();
    ImGui::Spacing();

    ImGui::Text("%s", tr("conn.log_name_label"));
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##LogName", tr("conn.log_name_hint"), m_logConnNameBuf, IM_ARRAYSIZE(m_logConnNameBuf));

    ImGui::Spacing();
    ImGui::TextColored(ImVec4(0.75f, 0.55f, 1.0f, 1.0f), "%s", tr("conn.env_mapping_header"));
    ImGui::Separator();
    ImGui::Spacing();

    auto renderEnvSelector = [&](const char *envLabel, const char *comboId, std::string &selectedPhys)
    {
        ImGui::Text("%-6s :", envLabel);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-1.0f);
        const char *preview = selectedPhys.empty() ? tr("conn.unassigned") : selectedPhys.c_str();
        if (ImGui::BeginCombo(comboId, preview))
        {
            if (ImGui::Selectable(tr("conn.unassigned"), selectedPhys.empty()))
                selectedPhys.clear();

            for (const auto &[physName, physObj] : m_activeProject->physicalConnections())
            {
                (void)physObj;
                if (ImGui::Selectable(physName.c_str(), selectedPhys == physName))
                    selectedPhys = physName;
            }
            ImGui::EndCombo();
        }
    };

    renderEnvSelector("DEV", "##LogDevCombo", m_logConnDevTarget);
    renderEnvSelector("TEST", "##LogTestCombo", m_logConnTestTarget);
    renderEnvSelector("PROD", "##LogProdCombo", m_logConnProdTarget);

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    const float availX = ImGui::GetContentRegionAvail().x;
    ImGui::SetCursorPosX(availX - 230.0f);

    if (ImGui::Button((std::string(tr("btn.cancel")) + "##LogModalCancel").c_str(), ImVec2(100.0f, 0.0f)))
    {
        m_showLogConnModal = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();

    const bool canSaveLog = (std::strlen(m_logConnNameBuf) > 0);
    if (!canSaveLog)
        ImGui::BeginDisabled();

    if (ImGui::Button((std::string(tr("btn.save")) + "##LogModalSave").c_str(), ImVec2(120.0f, 0.0f)))
    {
        auto historyBefore = captureProjectHistorySnapshot();
        std::string newName(m_logConnNameBuf);
        auto &gateways = m_activeProject->logicalConnections();
        const auto &physMap = m_activeProject->physicalConnections();

        if (m_isEditingLogConn && !m_originalLogConnName.empty() && m_originalLogConnName != newName)
        {
            gateways.erase(m_originalLogConnName);
            if (m_selectedGateway == m_originalLogConnName)
                m_selectedGateway = newName;
        }

        cppsqlx::LogicalConnection gw(newName);
        if (!m_logConnDevTarget.empty() && physMap.contains(m_logConnDevTarget))
            gw.registerEnvironment("DEV", physMap.at(m_logConnDevTarget));
        if (!m_logConnTestTarget.empty() && physMap.contains(m_logConnTestTarget))
            gw.registerEnvironment("TEST", physMap.at(m_logConnTestTarget));
        if (!m_logConnProdTarget.empty() && physMap.contains(m_logConnProdTarget))
            gw.registerEnvironment("PROD", physMap.at(m_logConnProdTarget));

        gateways[newName] = std::move(gw);
        m_activeProject->resolveDependencies();
        recordProjectHistoryAction(tr("history.save_connection"), std::move(historyBefore));

        m_showLogConnModal = false;
        ImGui::CloseCurrentPopup();
    }

    if (!canSaveLog)
        ImGui::EndDisabled();

    ImGui::EndPopup();
}

void Application::renderConnectionModals()
{
    if (!m_activeProject)
        return;

    renderPhysicalConnectionModal();

    dizui::ui::renderSimpleRenameModal(
        "conn.rename_phys_modal_title",
        "###RenamePhysConnModal",
        "conn.rename_phys_label",
        "##RenamePhysInput",
        m_showRenamePhysConnModal,
        m_renamePhysConnBuf,
        105.0f,
        [this](const std::string &newName)
        {
            auto &physMap = m_activeProject->physicalConnections();
            if (!m_renamingPhysConnOldName.empty() && m_renamingPhysConnOldName != newName && physMap.contains(m_renamingPhysConnOldName))
            {
                auto historyBefore = captureProjectHistorySnapshot();
                cppsqlx::PhysicalConnection copy = physMap.at(m_renamingPhysConnOldName);
                copy.name_ = newName;
                physMap.erase(m_renamingPhysConnOldName);
                physMap[newName] = std::move(copy);
                m_activeProject->resolveDependencies();
                recordProjectHistoryAction(tr("history.rename_connection"), std::move(historyBefore));
            }
        });

    renderLogicalConnectionModal();

    dizui::ui::renderSimpleRenameModal(
        "conn.rename_log_modal_title",
        "###RenameLogConnModal",
        "conn.rename_log_label",
        "##RenameLogInput",
        m_showRenameLogConnModal,
        m_renameLogConnBuf,
        105.0f,
        [this](const std::string &newName)
        {
            auto &gateways = m_activeProject->logicalConnections();
            if (!m_renamingLogConnOldName.empty() && m_renamingLogConnOldName != newName && gateways.contains(m_renamingLogConnOldName))
            {
                auto historyBefore = captureProjectHistorySnapshot();
                cppsqlx::LogicalConnection copy = gateways.at(m_renamingLogConnOldName);
                copy.setName(newName);
                gateways.erase(m_renamingLogConnOldName);
                gateways[newName] = std::move(copy);
                m_activeProject->resolveDependencies();
                recordProjectHistoryAction(tr("history.rename_connection"), std::move(historyBefore));

                if (m_selectedGateway == m_renamingLogConnOldName)
                    m_selectedGateway = newName;
            }
        });
}
