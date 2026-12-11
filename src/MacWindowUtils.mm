#include "MacWindowUtils.hpp"

#define GLFW_EXPOSE_NATIVE_COCOA
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>
#import <Cocoa/Cocoa.h>

namespace dizui::platform
{
    void configureMacTransparentTitlebar(GLFWwindow *window)
    {
        if (!window)
            return;

        NSWindow *nsWindow = glfwGetCocoaWindow(window);
        if (!nsWindow)
            return;

        nsWindow.titlebarAppearsTransparent = YES;
        nsWindow.titleVisibility = NSWindowTitleHidden;
        nsWindow.styleMask |= (NSWindowStyleMaskFullSizeContentView | NSWindowStyleMaskResizable);
        nsWindow.movableByWindowBackground = YES;
    }

    void performMacWindowDrag(GLFWwindow *window)
    {
        if (!window)
            return;

        NSWindow *nsWindow = glfwGetCocoaWindow(window);
        NSEvent *currentEvent = [NSApp currentEvent];
        if (nsWindow && currentEvent)
        {
            [nsWindow performWindowDragWithEvent:currentEvent];
        }
    }
}
