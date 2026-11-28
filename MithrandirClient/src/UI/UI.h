/**
* @file UI.h
* @brief ImGui graphical user interface layout, control panels, and telemetry log renderer.
*/

#pragma once
#include "../../imgui/imgui.h"
#include "../Core/AppState.h" 

// ============================================================================
// Public Interface Rendering API
// ============================================================================

/**
* @brief Renders the primary ImGui interface including the banner, security feature controls,
* Mithrandir logo, and real-time telemetry log console.
*
* @param state: Reference to the central application state model.
* @param statusText: Reference to the status and telemetry log buffer.
* @param pMainFont: Pointer to the standard body ImGui font.
* @param pTitleFont: Pointer to the bold banner ImGui font.
* @return True if the "Set Services" button was clicked in GUI_CFG mode, false otherwise.
*/
bool RenderMainInterface(AppState & state,std::string& statusText,ImFont * pMainFont, ImFont * pTitleFont);