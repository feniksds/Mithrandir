/**
* @file UI.cpp
* @brief Implementation of the ImGui graphical user interface.
*/

#include "UI.h"
#include "../Graphics/Graphics.h"

// ============================================================================
// Public Interface Implementations
// ============================================================================

bool RenderMainInterface(AppState& state, std::string& statusText,ImFont* pMainFont, ImFont* pTitleFont) {
    bool buttonClicked = false;

    ImGuiViewport* pViewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(pViewport->WorkPos);
    ImGui::SetNextWindowSize(pViewport->WorkSize);

    bool showApp = true;
    ImGuiWindowFlags windowFlags = (
        ImGuiWindowFlags_NoDecoration    |
        ImGuiWindowFlags_NoMove          |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoBringToFrontOnFocus
    );
    ImGui::Begin("Main UI", &showApp, windowFlags);

    const float windowWidth  = ImGui::GetWindowWidth();
    const float windowHeight = ImGui::GetWindowHeight();
    if (pMainFont) ImGui::PushFont(pMainFont);
    
    // ========================================================================
    // Top Banner
    // ========================================================================

    ImGui::SetCursorPos(ImVec2(0, 40));
    ImGui::BeginChild("TopZone", ImVec2(windowWidth, 80), false);
    if (pTitleFont) ImGui::PushFont(pTitleFont);
    const char* titleText  = "CHEATS SHALL NOT PASS!!!!!!";
    const float titleWidth = ImGui::CalcTextSize(titleText).x;
    ImGui::SetCursorPosX((windowWidth - titleWidth) / 2.0f);
    ImGui::TextColored(ImVec4(1.0f, 0.2f, 0.2f, 1.0f), titleText);
    if (pTitleFont) ImGui::PopFont();
    ImGui::EndChild();

    // ========================================================================
    // Left Panel: Security Service Configuration
    // ========================================================================

    ImGui::SetCursorPos(ImVec2(80, 160));
    ImGui::BeginChild("LeftZone", ImVec2(windowWidth / 2 - 100, windowHeight - 200), false);

#ifdef GUI_CFG
    // Interactive configuration mode
    ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.0f, 1.0f), "[CFG MODE]");
    ImGui::Dummy(ImVec2(0, 10));

    ImGui::BeginChild("CheckboxesZone", ImVec2(0, ImGui::GetContentRegionAvail().y - 90), false);

    ImGui::Checkbox(state.antiCheatLabel.c_str(), &state.isAntiCheatActive);
    ImGui::Dummy(ImVec2(0, 20));

    // Disable sub-checkboxes when master toggle is inactive
    if (!state.isAntiCheatActive) {
        ImGui::BeginDisabled(); 
    }

    for (Service& service : state.services) {
        ImGui::Checkbox(service.name.c_str(), &service.active);
    }

    if (!state.isAntiCheatActive) {
        ImGui::EndDisabled();
    }

    ImGui::EndChild();

    if (ImGui::Button("Set Services", ImVec2(350, 80))) {
        buttonClicked = true;

        if (!state.isAntiCheatActive) {
            for (Service& service : state.services) {
                service.active = false;
            }
        }
    }

#else
    // Non-configurable production enforcement mode
    ImGui::TextColored(ImVec4(0.0f, 1.0f, 0.0f, 1.0f), "[NCFG MODE]");
    ImGui::Text("Security is active and enforced.");
    ImGui::Dummy(ImVec2(0, 20));

    ImGui::BeginChild("CheckboxesZoneNCFG", ImVec2(0, ImGui::GetContentRegionAvail().y - 90), false);

    // In NCFG mode, all service controls are locked and non-interactive 
    ImGui::BeginDisabled();
    ImGui::Checkbox(state.antiCheatLabel.c_str(), &state.isAntiCheatActive);
    for (Service& service : state.services) {
        ImGui::Checkbox(service.name.c_str(), &service.active);
    }
    ImGui::EndDisabled();

    ImGui::EndChild();

    ImGui::BeginDisabled();
    ImGui::Button("Set Services", ImVec2(350, 80)); 
    ImGui::EndDisabled();
#endif

    ImGui::EndChild();

    // ========================================================================
    // Right Panel: Brand Logo & Telemetry Log Console
    // ========================================================================

    ImGui::SetCursorPos(ImVec2(windowWidth / 2 + 50, 160));
    ImGui::BeginChild("RightZone", ImVec2(windowWidth / 2 - 100, windowHeight - 200), false);

    float panelWidth  = ImGui::GetContentRegionAvail().x;
    float imageWidth  = panelWidth;
    float imageHeight = 300.0f; 

    if (g_pLogoTexture) {
        if (g_LogoWidth > 0 && g_LogoHeight > 0) {
            const float aspectRatio = static_cast<float>(g_LogoWidth) / static_cast<float>(g_LogoHeight);
            imageHeight = imageWidth / aspectRatio;

            const float maxImageHeight = (windowHeight - 200) * 0.40f;
            if (imageHeight > maxImageHeight) {
                imageHeight = maxImageHeight;
                imageWidth  = imageHeight * aspectRatio; 
            }
        }

        ImGui::SetCursorPosX((panelWidth - imageWidth) / 2.0f);
        ImGui::Image(static_cast<void*>(g_pLogoTexture), ImVec2(imageWidth, imageHeight));
    }else {
        ImGui::TextColored(ImVec4(1.0f, 0.0f, 0.0f, 1.0f), "Error: Cannot display image!");
    }

    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 20.0f);
    ImGui::Text("System Log:");
    ImGui::BeginChild("LogTerminal", ImVec2(panelWidth, ImGui::GetContentRegionAvail().y), true);
    ImGui::PushTextWrapPos(ImGui::GetContentRegionAvail().x - 5.0f); 
    ImGui::TextUnformatted(statusText.c_str());
    ImGui::PopTextWrapPos();

    // Automatically follow log output unless user has scrolled up
    if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY()) {
        ImGui::SetScrollHereY(1.0f);
    }
    
    ImGui::EndChild();
    ImGui::EndChild();

    if (pMainFont) ImGui::PopFont();
    ImGui::End();
    return buttonClicked;
}