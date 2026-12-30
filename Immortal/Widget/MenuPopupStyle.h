#pragma once

#include "ImGui/GuiLayer.h"

namespace Immortal
{

// Apply only while submitting floating menus. The title bar and ordinary
// child panels keep their own window styles.
class MenuPopupStyle
{
public:
	explicit MenuPopupStyle(ImU32 border = 0, float opacity = 1.f) :
	    colors{
	        { ImGuiCol_Border, border },
	        { ImGuiCol_WindowShadowStart, IM_COL32(0, 0, 0, static_cast<int>(90.f * opacity)) },
	        { ImGuiCol_WindowShadowEnd, IM_COL32(0, 0, 0, 0) },
	    },
	    metrics{
	        { ImGuiStyleVar_PopupBorderSize, (border & IM_COL32_A_MASK) ? 1.f : 0.f },
	        { ImGuiStyleVar_PopupRounding, UiScaled(8.f) },
	        { ImGuiStyleVar_WindowShadowSize, UiScaled(16.f) },
	    }
	{
	}

private:
	StyleColorStack<ImU32> colors;
	StyleVarStack<float> metrics;
};

}
