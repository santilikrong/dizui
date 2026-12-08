#pragma once
#include <string>
#include <vector>
struct GLFWwindow;

class RenderEngine {
public:
    struct FontFile { std::string name; std::string path; };

    RenderEngine(GLFWwindow* window);
    ~RenderEngine();

    void startFrame();
    void roundWindowCorners(float radius);
    void endFrame(int display_w, int display_h);
    const std::vector<FontFile>& systemFonts() const { return m_systemFonts; }
    const std::string& selectedFontPath() const { return m_selectedFontPath; }
    void requestFontChange(const std::string& path);

private:
    void rebuildFontAtlas(const std::string& path);
    std::vector<FontFile> m_systemFonts;
    std::string m_selectedFontPath;
    std::string m_pendingFontPath;
    bool m_fontChangePending = false;
};
