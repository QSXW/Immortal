#include "MenuBar.h"
#include "MenuPopupStyle.h"

#include "Framework/Application.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include "Graphics/Window.h"
#endif

namespace Immortal
{

namespace
{
constexpr float kMenuBarShadowSize = 0.f;
constexpr float kMenuItemFrameRounding = 5.f;
constexpr float kMenuFontSize = 16.f;
constexpr float kMenuFramePaddingX = 10.f;
constexpr float kMenuFramePaddingY = 10.f;
constexpr float kMenuPopupPadding = 8.f;
constexpr float kMenuItemHeight = 34.f;
constexpr float kMenuItemTextPadding = 12.f;
constexpr float kMenuShortcutGap = 36.f;
constexpr float kMenuMinItemWidth = 220.f;
constexpr float kMenuMaxItemWidth = 320.f;
constexpr ImU32 kMenuSepCol = IM_COL32(255, 255, 255, 18);
constexpr ImU32 kMenuShortcutTextCol = IM_COL32(174, 178, 186, 255);
constexpr float kRightSideChipRounding = 6.0f;
constexpr ImU32 kRightSideChipTextCol = IM_COL32(166, 171, 181, 235);

static float RightSideChipHeight(float rowHeight)
{
	return std::min(UiScaled(26.f), rowHeight - UiScaled(4.f));
}

static ImU32 MultiplyAlpha(ImU32 color, float alpha)
{
	ImVec4 value = ImGui::ColorConvertU32ToFloat4(color);
	value.w *= std::clamp(alpha, 0.0f, 1.0f);
	return ImGui::ColorConvertFloat4ToU32(value);
}

static float MenuRowHeight()
{
	return std::max(UiScaled(kMenuItemHeight), ImGui::GetTextLineHeight());
}

static void DrawMenuLabel(ImDrawList *draw, const ImRect &row, const char *label, ImU32 color, float trailingWidth)
{
	const float pad = UiScaled(kMenuItemTextPadding);
	const float y = std::round(row.GetCenter().y - ImGui::GetTextLineHeight() * 0.5f);
	draw->PushClipRect({ row.Min.x + pad, row.Min.y }, { row.Max.x - pad - trailingWidth, row.Max.y }, true);
	draw->AddText({ row.Min.x + pad, y }, color, label);
	draw->PopClipRect();
}

static void DrawMenuMark(ImDrawList *draw, const ImRect &row, ImU32 color, bool chevron)
{
	const ImVec2 center{ row.Max.x - UiScaled(kMenuItemTextPadding + 6.f), row.GetCenter().y };
	if (chevron)
	{
		draw->PathLineTo(center + UiScaled({ -2.f, -4.f }));
		draw->PathLineTo(center + UiScaled({  2.f,  0.f }));
		draw->PathLineTo(center + UiScaled({ -2.f,  4.f }));
	}
	else
	{
		draw->PathLineTo(center + UiScaled({ -5.f,  0.f }));
		draw->PathLineTo(center + UiScaled({ -1.5f, 3.5f }));
		draw->PathLineTo(center + UiScaled({  5.f, -3.5f }));
	}
	draw->PathStroke(color, 0, UiScaled(1.3f));
}

template <class DrawContents>
static bool DrawSubmenu(const char *label, float width, bool enabled, DrawContents drawContents)
{
	// Reserve a full row. BeginMenu's hit box extends by half the item spacing
	// above and below the font, so retain its hover, keyboard and popup handling.
	const float height = MenuRowHeight();
	ImGui::Dummy({ width, height });
	const ImRect row{ ImGui::GetItemRectMin(), ImGui::GetItemRectMax() };
	const float extra = height - ImGui::GetTextLineHeight();
	CursorStack cursor{ row.Min + ImVec2{ 0.f, std::floor(extra * 0.5f) } };
	auto *draw = ImGui::GetWindowDrawList();
	const ImU32 color = ImGui::GetColorU32(ImGuiCol_Text, enabled ? 1.f : ImGui::GetStyle().DisabledAlpha);
	bool open;
	{
		StyleVarStack<ImVec2> spacing{ { ImGuiStyleVar_ItemSpacing, { 0.f, extra } } };
		StyleColorStack<ImU32> colors{
			{ ImGuiCol_Text, IM_COL32(0, 0, 0, 0) },
			{ ImGuiCol_Header, ImGui::GetColorU32(ImGuiCol_HeaderHovered) },
		};
		open = ImGui::BeginMenu(label, enabled);
	}
	if (open)
	{
		drawContents();
		ImGui::EndMenu();
	}

	DrawMenuLabel(draw, row, label, color, UiScaled(24.f));
	DrawMenuMark(draw, row, color, true);
	return open;
}

static const WMenuBar *ResolveParentMenuBar(const WMenu *menu)
{
	return menu && menu->parent ? dynamic_cast<const WMenuBar *>(menu->parent) : nullptr;
}

static uint32_t ResolveMenuTextColor(const WMenu *menu)
{
	uint32_t color = menu->Color();
	if (color == 0xff000000 && menu->parent)
	{
		if (auto *menuBar = ResolveParentMenuBar(menu))
		{
			color = menuBar->Color();
		}
	}

	return color;
}

static ImVec2 ResolveMenuBarSpacing(const ImVec2 &spacing)
{
	if (spacing.x == 0.0f && spacing.y == 0.0f)
	{
		return ImVec2{ 6.0f, 0.0f };
	}

	return spacing;
}

static float EaseOutCubic(float value)
{
	const float inverse = 1.0f - std::clamp(value, 0.0f, 1.0f);
	return 1.0f - inverse * inverse * inverse;
}

static const char *ResolveBackendApiName(BackendAPI api)
{
	switch (api)
	{
	case BackendAPI::D3D11:
		return "D3D11";
	case BackendAPI::D3D12:
		return "D3D12";
	case BackendAPI::Vulkan:
		return "Vulkan";
	case BackendAPI::Metal:
		return "Metal";
	case BackendAPI::OpenGL:
		return "OpenGL";
	default:
		return "Unknown";
	}
}

static bool BuildMenuBarPerformanceStatus(char *buffer, size_t bufferSize)
{
	if (!buffer || bufferSize == 0)
	{
		return false;
	}

	buffer[0] = '\0';
	auto *guiLayer = Application::This ? Application::This->GetGuiLayer() : nullptr;
	if (!guiLayer)
	{
		return false;
	}

	std::snprintf(
	    buffer,
	    bufferSize,
	    "%.1f FPS  %s",
	    ImGui::GetIO().Framerate,
	    ResolveBackendApiName(guiLayer->GetBackendAPI()));
	return true;
}

static void DrawMenuBarPerformanceStatus(
	ImDrawList *drawList,
	const ImRect &reservedRegion,
	float leftLimit,
	float &rightEdge,
	ImU32 accentColor)
{
	char statusText[96] = {};
	if (!drawList || !BuildMenuBarPerformanceStatus(statusText, sizeof(statusText)))
	{
		return;
	}

	const ImVec2 textSize = ImGui::CalcTextSize(statusText);
	const float chipHeight = RightSideChipHeight(reservedRegion.GetHeight());
	const float chipWidth = textSize.x + UiScaled(24.f);
	const float chipLeft = rightEdge - chipWidth;
	if (chipHeight <= 0.0f || chipLeft < leftLimit)
	{
		return;
	}

	const float chipTop = reservedRegion.Min.y + (reservedRegion.GetHeight() - chipHeight) * 0.5f;
	const ImRect chipRect{ ImVec2{ chipLeft, chipTop }, ImVec2{ rightEdge, chipTop + chipHeight } };
	const ImVec2 dotCenter{ chipRect.Min.x + UiScaled(4.f), chipRect.GetCenter().y };
	drawList->AddCircleFilled(dotCenter, UiScaled(2.f), accentColor, 12);
	drawList->AddText(
		ImVec2{ chipRect.Min.x + UiScaled(12.f), chipRect.Min.y + (chipHeight - textSize.y) * 0.5f },
		kRightSideChipTextCol,
		statusText);
	rightEdge = chipRect.Min.x - UiScaled(8.f);
}

#ifdef _WIN32
enum class CaptionGlyph { Minimize, Maximize, Restore, Close };

static bool CaptionButton(const char *id, CaptionGlyph glyph, const ImVec2 &size, bool focused)
{
	const bool clicked = ImGui::InvisibleButton(id, size);
	const bool hovered = ImGui::IsItemHovered();
	const bool pressed = ImGui::IsItemActive() && hovered;
	const ImRect rect{ ImGui::GetItemRectMin(), ImGui::GetItemRectMax() };
	auto *draw = ImGui::GetWindowDrawList();
	if (hovered)
	{
		const ImU32 background = glyph == CaptionGlyph::Close
			? (pressed ? IM_COL32(171, 38, 24, 255) : IM_COL32(196, 43, 28, 255))
			: IM_COL32(255, 255, 255, pressed ? 15 : 24);
		draw->AddRectFilled(rect.Min, rect.Max, background);
	}
	const ImU32 ink = IM_COL32(255, 255, 255, pressed ? 170 : hovered ? 255 : focused ? 230 : 125);

	// Size the artwork independently of the hit target. Snap its outer edges
	// in framebuffer pixels so that even a one-pixel hairline stays crisp.
	const float density = std::max(1.f, ImGui::GetIO().DisplayFramebufferScale.x);
	const auto pixels = [density](float x) { return std::round(x * density) / density; };
	const float side = pixels(UiScaled(10.f));
	const float stroke = pixels(UiScaled(1.f));
	const auto center = rect.GetCenter();
	const ImVec2 lo{ pixels(center.x - side * 0.5f), pixels(center.y - side * 0.5f) };
	const ImVec2 hi = lo + ImVec2{ side, side };
	const float half = stroke * 0.5f;
	if (glyph == CaptionGlyph::Minimize)
	{
		const float top = pixels(center.y - half);
		draw->AddRectFilled({ lo.x, top }, { hi.x, top + stroke }, ink);
	}
	else if (glyph == CaptionGlyph::Close)
	{
		draw->PathLineTo(lo);
		draw->PathLineTo(hi);
		draw->PathStroke(ink, 0, stroke);
		draw->PathLineTo({ hi.x, lo.y });
		draw->PathLineTo({ lo.x, hi.y });
		draw->PathStroke(ink, 0, stroke);
	}
	else
	{
		const float offset = glyph == CaptionGlyph::Restore ? pixels(UiScaled(2.f)) : 0.f;
		const float radius = UiScaled(1.4f);
		const ImVec2 a = lo + ImVec2{ half, half };
		const ImVec2 b = hi - ImVec2{ half, half };
		if (offset > 0.f)
		{
			// Only the exposed top and right of the back window are visible.
			draw->PathLineTo({ a.x + offset, a.y + offset });
			draw->PathArcToFast({ a.x + offset + radius, a.y + radius }, radius, 6, 9);
			draw->PathArcToFast({ b.x - radius, a.y + radius }, radius, 9, 12);
			draw->PathArcToFast({ b.x - radius, b.y - offset - radius }, radius, 0, 3);
			draw->PathLineTo({ b.x - offset, b.y - offset });
			draw->PathStroke(ink, 0, stroke);
		}
		draw->PathRect({ a.x, a.y + offset }, { b.x - offset, b.y }, radius);
		draw->PathStroke(ink, ImDrawFlags_Closed, stroke);
	}
	return clicked;
}
#endif
}

WMenu::WMenu(Widget *parent) :
    Widget{parent}
{

}

bool WMenu::DrawChoice(const char *label, bool checked, bool enabled)
{
	const float trailing = UiScaled(24.f);
	const float width = std::max(UiScaled(168.f),
		ImGui::CalcTextSize(label).x + UiScaled(2.f * kMenuItemTextPadding) + trailing);
	ImGui::PushID(label);
	ImGui::BeginDisabled(!enabled);
	const bool pressed = ImGui::Selectable("##choice", false, ImGuiSelectableFlags_SpanAvailWidth,
		{ width, MenuRowHeight() });
	const ImRect row{ ImGui::GetItemRectMin(), ImGui::GetItemRectMax() };
	auto *draw = ImGui::GetWindowDrawList();
	const ImU32 color = ImGui::GetColorU32(ImGuiCol_Text);
	DrawMenuLabel(draw, row, label, color, trailing);
	if (checked)
		DrawMenuMark(draw, row, color, false);
	ImGui::EndDisabled();
	ImGui::PopID();
	return pressed && enabled;
}

bool WMenu::Draw()
{
	const uint32_t textColor = ResolveMenuTextColor(this);
	const WMenuBar *menuBar = ResolveParentMenuBar(this);
	const ImU32 hoverColor = HoveredColor() != 0
		? HoveredColor()
		: (menuBar ? menuBar->HoveredColor() : IM_COL32(255, 255, 255, 16));
	const ImU32 pressedColor = menuBar ? menuBar->PressedColor() : IM_COL32(74, 115, 168, 150);
	const ImU32 accentColor = menuBar ? menuBar->AccentColor() : IM_COL32(96, 165, 250, 255);

	float widestLabel = 0.0f;
	float widestShortcut = 0.0f;
	bool hasShortcut = false;
	for (const auto &item : items)
	{
		widestLabel = std::max(widestLabel, ImGui::CalcTextSize(item.name.c_str()).x);
		if (!item.tips.empty())
		{
			hasShortcut = true;
			widestShortcut = std::max(widestShortcut, ImGui::CalcTextSize(item.tips.c_str()).x);
		}
	}
	const float shortcutWidth = hasShortcut ? UiScaled(kMenuShortcutGap) + widestShortcut : 0.0f;
	const float menuItemWidth = std::clamp(
		UiScaled(kMenuItemTextPadding * 2.f) + widestLabel + std::max(shortcutWidth, UiScaled(24.f)),
		UiScaled(kMenuMinItemWidth),
		UiScaled(kMenuMaxItemWidth));

	MenuPopupStyle popupStyle{ menuBar ? menuBar->PopupBorderColor() : 0 };
	StyleColorStack<uint32_t> styleColor{
	    { ImGuiCol_Text, textColor },
	    { ImGuiCol_Separator, kMenuSepCol },
	};

	StyleVarStack<float> popupMetrics{
	    { ImGuiStyleVar_FrameRounding, UiScaled(kMenuItemFrameRounding) },
	};
	StyleVarStack<ImVec2> popupPadding{
	    { ImGuiStyleVar_WindowPadding, UiScaled({ kMenuPopupPadding, kMenuPopupPadding }) },
	};
	FontSizeStack fontSize(kMenuFontSize);

	auto drawItems = [&] {
		StyleVarStack<ImVec2> contentSpacing{
		    { ImGuiStyleVar_ItemSpacing, ImVec2{} },
		};
		StyleColorStack<uint32_t> itemColors{
		    { ImGuiCol_Header, IM_COL32(0, 0, 0, 0) },
		    { ImGuiCol_HeaderHovered, hoverColor },
		    { ImGuiCol_HeaderActive, pressedColor },
		    { ImGuiCol_Text, textColor },
		    { ImGuiCol_TextDisabled, kMenuShortcutTextCol },
		};

		for (auto &item : items)
		{
			ImGui::PushID(&item);
			if (item.name.empty())
			{
				ImGui::Dummy(ImVec2{ menuItemWidth, UiScaled(6.f) });
				ImGui::Separator();
				ImGui::Dummy(ImVec2{ menuItemWidth, UiScaled(6.f) });
				ImGui::PopID();
				continue;
			}

			const bool enabled = !item.isEnabled || item.isEnabled();
			if (item.type == MenuItemType::Item)
			{
				ImGui::BeginDisabled(!enabled);
				const bool selected = ImGui::Selectable(
					"##menu_item",
					false,
					ImGuiSelectableFlags_None,
					ImVec2{ menuItemWidth, MenuRowHeight() });
				const ImRect rowRect{ ImGui::GetItemRectMin(), ImGui::GetItemRectMax() };
				const bool held = ImGui::IsItemActive() ||
					(ImGui::IsItemHovered() && ImGui::IsMouseDown(ImGuiMouseButton_Left));
				ImDrawList *drawList = ImGui::GetWindowDrawList();
				if (held)
				{
					drawList->AddRectFilled(
						ImVec2{ rowRect.Min.x, rowRect.Min.y + UiScaled(7.f) },
						ImVec2{ rowRect.Min.x + UiScaled(2.f), rowRect.Max.y - UiScaled(7.f) },
						accentColor,
						1.0f);
				}

				DrawMenuLabel(drawList, rowRect, item.name.c_str(), ImGui::GetColorU32(ImGuiCol_Text),
					item.tips.empty() ? 0.f : widestShortcut + UiScaled(kMenuShortcutGap));

				if (!item.tips.empty())
				{
					const ImVec2 shortcutSize = ImGui::CalcTextSize(item.tips.c_str());
					drawList->AddText(
						ImVec2{
							rowRect.Max.x - UiScaled(kMenuItemTextPadding) - shortcutSize.x,
							rowRect.Min.y + (rowRect.GetHeight() - shortcutSize.y) * 0.5f },
						ImGui::GetColorU32(ImGuiCol_TextDisabled),
						item.tips.c_str());
				}

				ImGui::EndDisabled();
				if (selected && enabled && item.callback)
				{
					item.callback();
				}
			}
			else
			{
				DrawSubmenu(item.name.c_str(), menuItemWidth, enabled, [&] {
					if (item.callback)
						item.callback();
				});
			}
			ImGui::PopID();
		}
	};

	// Menus moved into the narrow-window overflow are vertical rows too.
	if (ImGui::GetCurrentWindow()->DC.LayoutType == ImGuiLayoutType_Vertical)
	{
		StyleVarStack<ImVec2> spacing{ { ImGuiStyleVar_ItemSpacing, ImVec2{} } };
		open = DrawSubmenu(text.c_str(), UiScaled(152.f), true, drawItems);
		return false;
	}

	ImDrawList *menuBarDrawList = ImGui::GetWindowDrawList();
	const bool menuOpen = ImGui::BeginMenu(text.c_str());
	open = menuOpen;
	const ImRect triggerRect{ ImGui::GetItemRectMin(), ImGui::GetItemRectMax() };
	const bool triggerHovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByPopup);
	const bool triggerPressed = triggerHovered && ImGui::IsMouseDown(ImGuiMouseButton_Left);

	if (menuOpen)
	{
		t = std::min(1.0f, t + Time::DeltaTime * 9.0f);
		factor = EaseOutCubic(t);
		drawItems();
		ImGui::EndMenu();
	}
	else
	{
		t = 0.0f;
		factor = 0.0f;
	}

	if (menuBarDrawList && (menuOpen || triggerPressed))
	{
		const float targetWidth = std::max(UiScaled(12.f), triggerRect.GetWidth() - UiScaled(16.f));
		const float progress = menuOpen ? std::max(0.35f, factor) : 0.35f;
		const float indicatorWidth = targetWidth * progress;
		const float centerX = triggerRect.GetCenter().x;
		menuBarDrawList->AddRectFilled(
			ImVec2{ centerX - indicatorWidth * 0.5f, triggerRect.Max.y - UiScaled(2.f) },
			ImVec2{ centerX + indicatorWidth * 0.5f, triggerRect.Max.y },
			accentColor,
			1.0f);
		if (triggerPressed)
		{
			menuBarDrawList->AddRect(
				triggerRect.Min + ImVec2{ 1.0f, 1.0f },
				triggerRect.Max - ImVec2{ 1.0f, 1.0f },
				MultiplyAlpha(accentColor, 0.46f),
				UiScaled(kMenuItemFrameRounding),
				0,
				1.0f);
		}
	}

	return false;
}

WMenu *WMenu::Item(MenuItem &&item)
{
	item.name = Translator::Translate(String{ item.name, StringEncoding::UTF8 });
	item.type = MenuItemType::Item;
	items.emplace_back(std::move(item));
	return this;
}

WMenu *WMenu::Sub(MenuItem &&item)
{
	item.name = Translator::Translate(String{ item.name, StringEncoding::UTF8 });
	item.type = MenuItemType::Menu;
	items.emplace_back(std::move(item));
	return this;
}

WMenuBar::WMenuBar(Widget *parent) :
	Widget{parent},
	spacing{}
{

}

bool WMenuBar::DrawRightSideButton(const char *label, float &rightEdge, float rowHeight)
{
	const ImVec2 cursor = ImGui::GetCursorPos();
	const ImVec2 textSize = ImGui::CalcTextSize(label);
	const float gap = UiScaled(8.f);
	const float height = RightSideChipHeight(rowHeight);
	const float width = std::min(textSize.x + UiScaled(24.f), rightEdge - cursor.x - gap);
	if (width <= 0.0f || height <= 0.0f)
	{
		return false;
	}

	const float left = rightEdge - width;
	ImGui::SetCursorPos({ left, cursor.y + (rowHeight - height) * 0.5f });
	StyleColorStack<uint32_t> colors{
		{ ImGuiCol_Button, IM_COL32(0, 0, 0, 0) },
		{ ImGuiCol_ButtonHovered, IM_COL32(255, 255, 255, 16) },
		{ ImGuiCol_ButtonActive, IM_COL32(255, 255, 255, 23) },
		{ ImGuiCol_BorderShadow, IM_COL32(0, 0, 0, 0) },
		{ ImGuiCol_Text, kRightSideChipTextCol },
	};
	StyleVarStack<float> geometry{
		{ ImGuiStyleVar_FrameRounding, UiScaled(kRightSideChipRounding) },
		{ ImGuiStyleVar_FrameBorderSize, 0.f },
		{ ImGuiStyleVar_FrameShadowSize, 0.0f },
	};
	StyleVarStack<ImVec2> spacing{
		{ ImGuiStyleVar_FramePadding, ImVec2{ UiScaled(8.f), 0.f } },
	};
	const bool pressed = ImGui::Button(label, { width, height });
	if (width < textSize.x + UiScaled(16.f) && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
	{
		ImGui::SetTooltip("%s", label);
	}
	ImGui::SetCursorPos(cursor);
	rightEdge = left - gap;
	return pressed;
}

bool WMenuBar::Draw()
{
	using namespace ImGui;
	menuOpen = false;
	__PreCalculateSize();
	FontSizeStack fontSize(kMenuFontSize);

	StyleColorStack<uint32_t> styleColor{
	    { ImGuiCol_MenuBarBg, BackgroundColor() },
	    { ImGuiCol_PopupBg, PopupBackgroundColor() },
	    { ImGuiCol_Text, Color() },
	    { ImGuiCol_Header, OpenColor() },
	    { ImGuiCol_HeaderHovered, HoveredColor() },
	    { ImGuiCol_HeaderActive, PressedColor() },
	    { ImGuiCol_Separator, kMenuSepCol },
	};

	StyleVarStack<float> styleVar{
	    { ImGuiStyleVar_WindowShadowSize, kMenuBarShadowSize },
	    { ImGuiStyleVar_WindowBorderSize, 0.f },
	    { ImGuiStyleVar_FrameRounding, UiScaled(kMenuItemFrameRounding) },
	};
	float barPaddingY = kMenuFramePaddingY;
	float captionWidth = 0.f;
#ifdef _WIN32
	Window *captionWindow = showCaptionButtons ? Application::GetMainWindow() : nullptr;
	HWND captionHandle = captionWindow && captionWindow->GetType() == Window::Type::Win32
	    ? static_cast<HWND>(captionWindow->GetPlatformSpecificHandle()) : nullptr;
	if (captionHandle)
	{
		barPaddingY = std::max(0.f, (UiScaled(32.f) - ImGui::GetTextLineHeight()) * 0.5f);
		captionWidth = std::round(UiScaled(46.f));
	}
#endif
	StyleVarStack<ImVec2> barStyleVar{
	    { ImGuiStyleVar_FramePadding, ImVec2{ UiScaled(kMenuFramePaddingX), barPaddingY } },
	    { ImGuiStyleVar_ItemSpacing, UiScaled(ResolveMenuBarSpacing(spacing)) },
	};

	if (ImGui::BeginMainMenuBar())
	{
		position = ImGui::GetItemRectMin();
		auto [x, y] = ImGui::GetWindowSize();
		renderWidth = x;
		renderHeight = y;

		ImGuiWindow *menuWindow = ImGui::GetCurrentWindow();
		const ImVec2 menuWindowPos = ImGui::GetWindowPos();
		const float frameHeight = ImGui::GetFrameHeight();
		const float contentRight = menuWindowPos.x + ImGui::GetWindowWidth() -
		    (captionWidth > 0.f ? 0.f : ImGui::GetStyle().WindowPadding.x);
		const float captionStart = contentRight - 3.f * captionWidth;

		// BeginMenu uses twice the horizontal item spacing in a menu bar.
		// Reserve space for an overflow menu before a long label can displace the caption.
		const float menuGap = 2.f * ImGui::GetStyle().ItemSpacing.x;
		constexpr const char *overflow = "...##WindowMenuOverflow";
		const float moreWidth = ImGui::CalcTextSize(overflow, nullptr, true).x + menuGap;
		for (auto it = children.begin(); it != children.end(); ++it)
		{
			auto *menu = dynamic_cast<WMenu *>(*it);
			if (menu && captionWidth > 0.f)
			{
				const float remaining = captionStart - ImGui::GetCursorScreenPos().x;
				const float width = ImGui::CalcTextSize(menu->Text().c_str(), nullptr, true).x + menuGap;
				if (remaining < width + (it + 1 == children.end() ? 0.f : moreWidth))
				{
					MenuPopupStyle overflowStyle{ PopupBorderColor() };
					StyleVarStack<ImVec2> overflowPadding{ { ImGuiStyleVar_WindowPadding, UiScaled({ kMenuPopupPadding, kMenuPopupPadding }) } };
					if (ImGui::BeginMenu(overflow))
					{
						menuOpen = true;
						for (; it != children.end(); ++it)
							(*it)->Draw();
						ImGui::EndMenu();
					}
					break;
				}
			}
			(*it)->Draw();
			if (menu)
				menuOpen |= menu->IsOpen();
		}

		const float rightRegionWidth = contentRight - ImGui::GetCursorScreenPos().x;

		if (rightRegionWidth > 1.0f)
		{
			// Reserve the whole right-side rectangle before placing overlay controls inside it.
			ImGui::Dummy(ImVec2{ rightRegionWidth, frameHeight });
			const ImRect reservedRegion{ ImGui::GetItemRectMin(), ImGui::GetItemRectMax() };
			CursorStack reservedCursor{ reservedRegion.Min };
			float rightContentEdge = captionStart;

			if (auto drawRightSide = OnRightSideDraw())
			{
				const float minimumRightSideWidth = UiScaled(156.f);
				if (rightContentEdge - reservedRegion.Min.x >= minimumRightSideWidth)
				{
					ImGui::SetCursorScreenPos(reservedRegion.Min);
					float localRightEdge = rightContentEdge - menuWindowPos.x;
					drawRightSide(localRightEdge, frameHeight);
					rightContentEdge = menuWindowPos.x + localRightEdge;
				}
			}

			DrawMenuBarPerformanceStatus(
				menuWindow->DrawList,
				reservedRegion,
				reservedRegion.Min.x + 8.0f,
				rightContentEdge,
				AccentColor());

#ifdef _WIN32
			if (captionHandle)
			{
				CursorStack cursor{ ImVec2{ captionStart, reservedRegion.Min.y } };
				const bool focused = Application::Reference().IsHeadless() || ::GetForegroundWindow() == captionHandle;
				const ImVec2 size{ captionWidth, frameHeight };
				if (CaptionButton("##immortal_cap_min", CaptionGlyph::Minimize, size, focused))
					captionWindow->CaptionButtonMinimize();
				ImGui::SameLine(0.f, 0.f);
				const auto toggle = ::IsZoomed(captionHandle) ? CaptionGlyph::Restore : CaptionGlyph::Maximize;
				if (CaptionButton("##immortal_cap_max", toggle, size, focused))
					captionWindow->CaptionButtonMaximizeOrRestore();
				ImGui::SameLine(0.f, 0.f);
				if (CaptionButton("##immortal_cap_close", CaptionGlyph::Close, size, focused))
					::PostMessageW(captionHandle, WM_CLOSE, 0, 0);
			}
#endif
		}

		ImGui::EndMainMenuBar();
	}

	if (menuOpen)
	{
		// BeginMenu() runs after NewFrame(), so publish the capture state now
		// for widgets drawn later in this same frame.
		ImGui::GetIO().WantCaptureMouse = true;
	}
	return false;
}

bool WMenuBar::OnEvent(Event &event)
{
	if (IsMenuOpen() && event.IsInCategory(Event::Category::Mouse))
	{
		event.Handled = true;
		return true;
	}

	return Widget::OnEvent(event);
}

WItemList::WItemList(Widget *parent) :
	Widget{parent}
{

}

bool WItemList::Draw()
{
	__PreCalculateSize();

	StyleColorStack<uint32_t> styleColor{
		{ImGuiCol_HeaderHovered, HoveredColor()},
		{ImGuiCol_ButtonHovered, HoveredColor()},
		{ImGuiCol_Text, Color()}
	};

	for (auto &item : items)
	{
		if (ImGui::MenuItem(item.name.c_str()))
		{
			item.callback();
		}
	}

	return true;
}

WItemList *WItemList::Item(WItem &&item)
{
	item.name = Translator::Translate(String{ item.name, StringEncoding::UTF8 });
	items.emplace_back(std::move(item));
	return this;
}

}
