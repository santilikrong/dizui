#pragma once
#include <string>

struct GLFWwindow;

class WindowManager
{
public:
    WindowManager(int width, int height, const std::string &title);
    ~WindowManager();

    bool shouldClose() const;
    bool usesCustomTitleBar() const;
    void closeWindow();
    void minimizeWindow();
    void toggleMaximizeWindow();
    void requestWindowMove();
    void swapBuffers();
    void pollEvents();
    GLFWwindow *getNativeWindow() const { return m_window; }

    void handleCustomResize();

private:
    GLFWwindow *m_window = nullptr;
    bool m_usesCustomTitleBar = false;
    int m_resizeEdgeMask = 0;
};
