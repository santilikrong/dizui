#pragma once

struct GLFWwindow;

namespace dizui::platform
{
    void configureMacTransparentTitlebar(GLFWwindow *window);
    void performMacWindowDrag(GLFWwindow *window);
}
