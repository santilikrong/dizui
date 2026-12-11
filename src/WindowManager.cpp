#include "WindowManager.hpp"
#include "imgui.h"
#include <GLFW/glfw3.h>
#if defined(DIZUI_GLFW_WAYLAND)
#define GLFW_EXPOSE_NATIVE_WAYLAND
#include <GLFW/glfw3native.h>
#endif
#include <stdexcept>
#ifdef __APPLE__
#include "MacWindowUtils.hpp"
#endif

WindowManager::WindowManager(int width, int height, const std::string &title)
{
    if (!glfwInit())
    {
        throw std::runtime_error("Impossible d'initialiser GLFW");
    }

    // Active le redimensionnement de la fenêtre
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);

#if defined(GLFW_PLATFORM_WAYLAND)
    m_usesCustomTitleBar = glfwGetPlatform() == GLFW_PLATFORM_WAYLAND;
    if (m_usesCustomTitleBar)
        glfwWindowHint(GLFW_DECORATED, GLFW_FALSE);
#endif

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    if (m_usesCustomTitleBar)
    {
        glfwWindowHint(GLFW_ALPHA_BITS, 8);
        glfwWindowHint(GLFW_TRANSPARENT_FRAMEBUFFER, GLFW_TRUE);
    }

#ifdef __APPLE__
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 2);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#endif

    m_window = glfwCreateWindow(width, height, title.c_str(), nullptr, nullptr);
    if (!m_window)
    {
        glfwTerminate();
        throw std::runtime_error("Échec de la création de la fenêtre GLFW");
    }

#ifdef __APPLE__
    dizui::platform::configureMacTransparentTitlebar(m_window);
#endif

    glfwMakeContextCurrent(m_window);
    glfwSwapInterval(1);

    // Met à jour le viewport OpenGL lors du redimensionnement
    glfwSetFramebufferSizeCallback(m_window, [](GLFWwindow *window, int w, int h)
                                   { glViewport(0, 0, w, h); });
}

WindowManager::~WindowManager()
{
    if (m_window)
    {
        glfwDestroyWindow(m_window);
    }
    glfwTerminate();
}

void WindowManager::handleCustomResize()
{
    if (!m_usesCustomTitleBar || !m_window)
        return;

    // Évite le redimensionnement si la fenêtre est maximisée
    if (glfwGetWindowAttrib(m_window, GLFW_MAXIMIZED))
        return;

    ImGuiIO &io = ImGui::GetIO();
    int winW, winH;
    glfwGetWindowSize(m_window, &winW, &winH);

    const float border = 8.0f; // Épaisseur de la zone de détection en pixels
    const int minW = 300;
    const int minH = 200;

    enum Edge
    {
        None = 0,
        Left = 1 << 0,
        Right = 1 << 1,
        Top = 1 << 2,
        Bottom = 1 << 3
    };

    // 1. Détection du survol uniquement si aucun redimensionnement n'est déjà verrouillé
    if (m_resizeEdgeMask == None)
    {
        ImVec2 mouse = io.MousePos;
        int hoveredEdge = None;

        if (mouse.x >= 0 && mouse.x <= winW && mouse.y >= 0 && mouse.y <= winH)
        {
            if (mouse.x < border)
                hoveredEdge |= Left;
            else if (mouse.x > winW - border)
                hoveredEdge |= Right;

            if (mouse.y < border)
                hoveredEdge |= Top;
            else if (mouse.y > winH - border)
                hoveredEdge |= Bottom;
        }

        // Changement du curseur ImGui
        if (hoveredEdge == (Left | Top) || hoveredEdge == (Right | Bottom))
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNWSE);
        else if (hoveredEdge == (Right | Top) || hoveredEdge == (Left | Bottom))
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNESW);
        else if (hoveredEdge & (Left | Right))
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        else if (hoveredEdge & (Top | Bottom))
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);

        // Verrouillage au clic gauche
        if (hoveredEdge != None && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
        {
            m_resizeEdgeMask = hoveredEdge;
        }
    }

    // 2. Application du redimensionnement tant que le bouton gauche est maintenu
    if (m_resizeEdgeMask != None)
    {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
        {
            // Maintient le curseur actif même si la souris sort légèrement de la bordure
            if (m_resizeEdgeMask == (Left | Top) || m_resizeEdgeMask == (Right | Bottom))
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNWSE);
            else if (m_resizeEdgeMask == (Right | Top) || m_resizeEdgeMask == (Left | Bottom))
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNESW);
            else if (m_resizeEdgeMask & (Left | Right))
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
            else if (m_resizeEdgeMask & (Top | Bottom))
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);

            int winX = 0, winY = 0;
            glfwGetWindowPos(m_window, &winX, &winY);

            int newX = winX;
            int newY = winY;
            int newW = winW;
            int newH = winH;

            int dx = static_cast<int>(io.MouseDelta.x);
            int dy = static_cast<int>(io.MouseDelta.y);

            if (m_resizeEdgeMask & Right)
            {
                newW = std::max(minW, winW + dx);
            }
            if (m_resizeEdgeMask & Bottom)
            {
                newH = std::max(minH, winH + dy);
            }
            if (m_resizeEdgeMask & Left)
            {
                int proposedW = winW - dx;
                if (proposedW >= minW)
                {
                    newW = proposedW;
                    newX += dx;
                }
            }
            if (m_resizeEdgeMask & Top)
            {
                int proposedH = winH - dy;
                if (proposedH >= minH)
                {
                    newH = proposedH;
                    newY += dy;
                }
            }

            if (newX != winX || newY != winY)
                glfwSetWindowPos(m_window, newX, newY);

            if (newW != winW || newH != winH)
                glfwSetWindowSize(m_window, newW, newH);
        }
        else
        {
            // Relâchement du clic
            m_resizeEdgeMask = None;
        }
    }
}

bool WindowManager::shouldClose() const
{
    return glfwWindowShouldClose(m_window);
}

bool WindowManager::usesCustomTitleBar() const
{
    return m_usesCustomTitleBar;
}

void WindowManager::closeWindow()
{
    glfwSetWindowShouldClose(m_window, GLFW_TRUE);
}

void WindowManager::minimizeWindow()
{
    glfwIconifyWindow(m_window);
}

void WindowManager::toggleMaximizeWindow()
{
    if (glfwGetWindowAttrib(m_window, GLFW_MAXIMIZED))
        glfwRestoreWindow(m_window);
    else
        glfwMaximizeWindow(m_window);
}

void WindowManager::requestWindowMove()
{
#if defined(DIZUI_GLFW_WAYLAND)
    if (m_usesCustomTitleBar)
        glfwRequestWindowMoveWayland(m_window);
#endif
#ifdef __APPLE__
    dizui::platform::performMacWindowDrag(m_window);
    return;
#endif
}

void WindowManager::swapBuffers()
{
    glfwSwapBuffers(m_window);
}

void WindowManager::pollEvents()
{
    glfwPollEvents();
}
