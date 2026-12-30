#pragma once

#ifndef IMGUI_DEFINE_MATH_OPERATORS
#define IMGUI_DEFINE_MATH_OPERATORS
#endif

#include <imgui.h>
#include <imgui_internal.h>
#include <ImGuizmo.h>

#include "Core.h"
#include "Framework/Layer.h"
#include "Shared/IObject.h"
#include "Event/KeyEvent.h"
#include "Event/MouseEvent.h"
#include "Graphics/LightGraphics.h"
#include "String/IString.h"

#define DEFINE_CPP_STRING_API(FN_NAME, ...) \
    template <class...  Args> \
    static inline bool FN_NAME(const std::string &label, Args &&...args) \
    { \
        return ImGui::FN_NAME(label.c_str(), std::forward<Args>(args)...); \
    }


#define kDragDropProxyDirectoryEntry "@DirectoryEntry"

namespace ImGui
{

template <class T>
inline ImVec4 ConvertColor(T r, T g, T b, T a)
{
    ImVec4 ret;

    constexpr decltype(ret.x) max = (T)~0;

    ret.x = r / max;
    ret.y = g / max;
    ret.z = b / max;
    ret.w = a / max;

    return ret;
}

static inline ImVec4 RGBA32(uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    return ConvertColor<decltype(r)>(r, g, b, a);
}

static inline ImVec4 RGBA32(uint32_t rgba)
{
	uint8_t *_rgba = (uint8_t *)&rgba;
	return ConvertColor<uint8_t>(_rgba[3], _rgba[2], _rgba[1], _rgba[0]);
}

static inline bool MenuItem(const std::string &label, const char *shortcut = NULL, bool selected = false, bool enabled = true)
{
    return MenuItem(label.c_str(), shortcut, selected, enabled);
}

static inline bool BeginMenu(const std::string &label, bool enabled = true)
{
    return BeginMenu(label.c_str(), enabled);
}

static inline bool Begin(const std::string &name, bool *p_open = NULL, ImGuiWindowFlags flags = 0)
{
    return Begin(name.c_str(), p_open, flags);
}

}

namespace UI
{

DEFINE_CPP_STRING_API(Button)

}

struct FontContext
{
    ImFont *Regular{ nullptr };
    ImFont *Medium{ nullptr };
    ImFont *Light{ nullptr };
    ImFont *Demilight{ nullptr };
    ImFont *Bold{ nullptr };
    ImFont *Black{ nullptr };
};

namespace Immortal
{

inline bool IsImGuiMenuPopupOpen()
{
    ImGuiContext *context = ImGui::GetCurrentContext();
    if (!context)
    {
        return false;
    }

    // Context-menu roots are regular Popup windows, not ChildMenu windows.
    // Treat the complete popup stack as a blocker so a root left behind by a
    // dismissed submenu cannot let hover feedback leak through while still
    // preventing ButtonBehavior() from activating viewer controls.
    return ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
}

class Window;
class Device;
enum class Language
{
	Chinese,
    English,
};

template <class T>
struct StyleColorStack
{
public:
    StyleColorStack(std::initializer_list<std::pair<int, T>> &&styles) :
        size{ int(styles.size()) }
    {
        for (auto &[style, value] : styles)
        {
            ImGui::PushStyleColor(style, value);
        }
    }

    ~StyleColorStack()
    {
        ImGui::PopStyleColor(size);
    }

    int size;
};

template <class T>
struct StyleVarStack
{
public:
    StyleVarStack(std::initializer_list<std::pair<int, T>> &&styles) :
        size{ int(styles.size()) }
    {
        for (auto &[style, value] : styles)
        {
            ImGui::PushStyleVar(style, value);
        }
    }

    ~StyleVarStack()
    {
        ImGui::PopStyleVar(size);
    }

    int size;
};

struct CursorStack
{
    CursorStack(const ImVec2 &cursor) :
	    backup{}
    {
		auto window = ImGui::GetCurrentWindow();
		backup = window->DC.CursorPos;
		window->DC.CursorPos = cursor;
    }

    ~CursorStack()
    {
		auto window = ImGui::GetCurrentWindow();
		window->DC.CursorPos = backup;
    }

    ImVec2 backup;
};

struct WindowCursorSwitcher
{
	WindowCursorSwitcher(const ImVec2 &pos)
    {
		_pos = ImGui::GetCursorScreenPos();
		_size = ImGui::GetWindowSize();
		ImGui::SetCursorScreenPos(pos);
    }

    WindowCursorSwitcher(const ImVec2 &pos, const ImVec2 &size) :
	    WindowCursorSwitcher{ pos }
    {
		ImGui::SetWindowSize(size);
    }

    ~WindowCursorSwitcher()
    {
		ImGui::SetCursorScreenPos(_pos);
		ImGui::SetWindowSize(_size);
    }

    ImVec2 _pos;
	ImVec2 _size;
};

struct FontSizeStack
{
public:
	FontSizeStack(ImFont *font) :
	    font{font},
	    fontSize{0.0f}
	{
		ImGui::PushFont(font, 0.0f);
	}

	FontSizeStack(ImFont *font, float fontSize) :
	    font{font},
	    fontSize{fontSize}
	{
		ImGui::PushFont(font, fontSize);
	}

    FontSizeStack(float fontSize) :
	    FontSizeStack{ nullptr, fontSize }
    {

    }

	~FontSizeStack()
	{
		ImGui::PopFont();
	}

	ImFont *font;
	float fontSize;
};

struct DisabledWhen
{
public:
	DisabledWhen(bool condition = true)
	{
		ImGui::BeginDisabled(condition);
	}

	~DisabledWhen()
	{
		ImGui::EndDisabled();
	}
};

class WWindow;
class WDockerSpace;
class RenderContext;
class IMMORTAL_API GuiLayer : public Layer
{
public:
    static constexpr float MinWindowSizeX = 320.0f;
    static constexpr float MinWindowSizeY = 36.0f;

    static FontContext NotoSans;

    static FontContext SimSun;

public:
    GuiLayer(Device *device, Queue *queue, Window *window, Swapchain *swapchain);

    virtual ~GuiLayer();

    virtual void OnAttach() override;

    virtual void OnEvent(Event &e) override;

    virtual void OnDetach() override;

    virtual void Begin();

    virtual void End();

    void SubmitRenderDrawCommands(CommandBuffer *commandBuffer, GPUEvent *gpuEvent, uint64_t syncValue);

    void Render();

    float GetMainFontSize() const { return mainFontSize; }

    float GetMainFrameHeight() const { return mainFrameHeight; }

	void AddChild(Widget *widget);

    void AddPreDockspaceChild(Widget *widget);

    void SetTheme();

    void SetUiLayoutScale(float scale);



    static float LayoutScale()
    {
        return This ? This->uiLayoutScale : 1.0f;
    }

    static float Scale(float pixels)
    {
        return pixels * LayoutScale();
    }

    static ImVec2 Scale(const ImVec2 &pixels)
    {
        return pixels * LayoutScale();
    }

    bool LoadTheme();

    bool SaveTheme();

    static ImFont *AddFont(
        const std::string &path,
        float fontSize,
        const ImWchar *ranges,
        float glyphMinAdvanceX = 0.0f,
        bool mergeMode = false,
        ImVec2 glyphOffset = ImVec2(0.0f, 0.0f));

    void BlockEvent(bool block)
	{
		blockEvents = block;
	}

    ImFont *DemiLight()
    {
        return NotoSans.Demilight;
    }

    ImFont *Bold()
    {
        return NotoSans.Bold;
    }

    BackendAPI GetBackendAPI() const
    {
		return device ? device->GetBackendAPI() : BackendAPI::D3D12;
    }

    void SetScrollEnergy(const ImVec2 &energy)
    {
		scrollEnergy = energy;
    }

    void UpdateTheme();

    static void Inject2Dockspace(Widget *widget)
	{
		SLASSERT(This && "ImGui is not initialized yet!");
		This->AddChild(widget);
	}

    static void InjectBeforeDockspace(Widget *widget)
	{
		SLASSERT(This && "ImGui is not initialized yet!");
		This->AddPreDockspaceChild(widget);
	}

    static bool IsLanguage(Language lang)
    {
		return This->language == lang;
    }

    static bool LoadWindowLayout(const std::string &path);

    static bool SaveWindowLayout(const String &path = {});

protected:
	void __Begin()
	{
		ImGui::NewFrame();
	}

	void __End()
	{
		ImGui::Render();
	}

    void SmoothScroll();

protected:
	Device *device;

    Queue *queue;

    Swapchain *swapchain;

	Window *window;

    std::function<void()> platformSpecificWindow;

    struct
    {
		std::function<void()> NewFrame;
		std::function<void()> ShutDown;
    } platformSpecficWindow;

    Ref<WDockerSpace> dockspace;

    std::vector<Widget *> preDockspaceChildren;

    bool blockEvents = true;

    float time = 0.0f;

    Language language = Language::Chinese;

    static GuiLayer *This;

    URef<WWindow> themeEditor;

    ImVector<ImWchar> fontRanges;

    ImVec2 scrollEnergy = ImVec2(0.0f, 0.0f);

    ImGuiStyle unscaledStyle{};

    bool unscaledStyleReady = false;

    float uiLayoutScale = 1.0f;

    float mainFontSize = 0.0f;

    float mainFrameHeight = 0.0f;

    FileSystem::DirectoryEntry dragDropSources;

    bool pendingExternalFileDrop = false;
};

inline float UiLayoutScale()
{
    return GuiLayer::LayoutScale();
}

inline float UiScaled(float pixels)
{
    return GuiLayer::Scale(pixels);
}

inline ImVec2 UiScaled(const ImVec2 &pixels)
{
    return GuiLayer::Scale(pixels);
}

using SuperGuiLayer = GuiLayer;

namespace Interface
{
    using GuiLayer = SuperGuiLayer;
}

}
