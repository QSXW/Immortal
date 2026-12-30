#pragma once

#include "Widget.h"
#include "ImGui/GuiLayer.h"
#include <list>

namespace Immortal
{

enum class MenuItemType
{
	Item,
	Menu
};

struct MenuItem
{
	std::string name;
	std::string tips;
	std::function<void()> callback;
	MenuItemType type;

	std::vector<MenuItem> nextItems;
	std::function<bool()> isEnabled;
};

class IMMORTAL_API WMenu : public Widget
{
public:
	WIDGET_SET_PROPERTIES(WMenu)
	WIDGET_PROPERTY_TEXT
	WIDGET_PROPERTY_COLOR
	WIDGET_SET_PROPERTY(HoveredColor, hoveredColor, uint32_t)

public:
	WMenu(Widget *parent = nullptr);

	virtual bool Draw() override;

    bool IsOpen() const
    {
        return open;
    }

    WMenu *Item(MenuItem &&item);

	WMenu *Sub(MenuItem &&item);

	// Draw a translated, checkable option inside a Sub() callback.
	static bool DrawChoice(const char *label, bool checked, bool enabled = true);

protected:
	std::list<MenuItem> items;
	
	float t = 0.0f;

	float factor = 0.0f;

	bool open = false;
};

class IMMORTAL_API WMenuBar : public Widget
{
public:
	WIDGET_SET_PROPERTIES(WMenuBar)
	WIDGET_PROPERTY_COLOR
	WIDGET_PROPERTY_BACKGROUND_COLOR
	WIDGET_SET_PROPERTY(PopupBackgroundColor, popupBackgroundColor, uint32_t, IM_COL32(252, 252, 254, 247))
	WIDGET_SET_PROPERTY(HoveredColor, hoveredColor, uint32_t, IM_COL32(218, 218, 221, 255))
	WIDGET_SET_PROPERTY(PressedColor, pressedColor, uint32_t, IM_COL32(204, 204, 208, 255))
	WIDGET_SET_PROPERTY(OpenColor, openColor, uint32_t, IM_COL32(226, 226, 230, 255))
	WIDGET_SET_PROPERTY(AccentColor, accentColor, uint32_t, IM_COL32(0, 120, 212, 255))
	WIDGET_SET_PROPERTY(PopupBorderColor, popupBorderColor, uint32_t, IM_COL32(198, 198, 204, 150))
	WIDGET_SET_PROPERTY_FUNC(Spacing, spacing, ImVec2)
	WIDGET_SET_PROPERTY(OnEvent, onEvent, std::function<void(Event &)>)
	WIDGET_SET_PROPERTY(OnRightSideDraw, onRightSideDraw, std::function<void(float &, float)>)

public:
	WMenuBar(Widget *parent = nullptr);

	virtual bool Draw() override;

	virtual bool OnEvent(Event &event) override;

	static bool DrawRightSideButton(const char *label, float &rightEdge, float rowHeight);

	bool IsMenuOpen() const
	{
		if (menuOpen)
		{
			return true;
		}

		// BeginMenu() updates the member during rendering, while input can be
		// delivered between frames. Query the child-menu popup stack for that
		// interval so a still-open menu cannot leak mouse input.
		return IsImGuiMenuPopupOpen();
	}

	/** Win32 无边框窗口：在菜单栏右侧绘制系统风格的最小化 / 最大化 / 关闭（需自行开启）。 */
	WMenuBar *ShowCaptionButtons(bool value)
	{
		showCaptionButtons = value;
		return this;
	}

protected:
	ImVec2 spacing;

	bool showCaptionButtons = false;
	bool menuOpen = false;
};

struct WItem
{
	std::string name;
	std::function<void()> callback;
};

class WItemList : public Widget
{
public:
	WIDGET_SET_PROPERTIES(WItemList)
	WIDGET_PROPERTY_COLOR
	WIDGET_SET_PROPERTY(HoveredColor, hoveredColor, uint32_t)

public:
	WItemList(Widget *parent = nullptr);

	virtual bool Draw() override;

	WItemList *Item(WItem &&item);

private:
	std::list<WItem> items;
};

}
