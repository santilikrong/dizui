#include "WindowManager.hpp"
#include <GLFW/glfw3.h>
#if defined(DIZUI_GLFW_WAYLAND)
#define GLFW_EXPOSE_NATIVE_WAYLAND
#include <GLFW/glfw3native.h>
#endif
#include <stdexcept>

WindowManager::WindowManager(int width, int height, const std::string &title)
{
    if (!glfwInit())
    {
        throw std::runtime_error("Impossible d'initialiser GLFW");
    }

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
        // The Wayland corner mask needs a real alpha channel in its EGL buffer.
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

    glfwMakeContextCurrent(m_window);
    glfwSwapInterval(1); // Activation du VSync
}
WindowManager::~WindowManager()
{
    if (m_window)
    {
        glfwDestroyWindow(m_window);
    }
    glfwTerminate();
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
}

void WindowManager::swapBuffers()
{
    glfwSwapBuffers(m_window);
}

void WindowManager::pollEvents()
{
    glfwPollEvents();
}
