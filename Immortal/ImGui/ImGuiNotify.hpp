/**
 * @file ImGuiNotify.hpp
 * @brief A header-only library for creating toast notifications with ImGui.
 * 
 * Based on imgui-notify by patrickcjk
 * https://github.com/patrickcjk/imgui-notify
 * 
 * @version 0.0.3 by TyomaVader
 * @date 07.07.2024
 */

#ifndef IMGUI_NOTIFY
#define IMGUI_NOTIFY

#pragma once

#include <algorithm>
#include <array>
#include <cfloat>
#include <chrono>			// For the notifications timed dissmiss
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>		// For storing the code, which executest on the button click in the notification
#include <string>
#include <vector>			// Vector for storing notifications list

#ifdef _WIN32
extern "C" __declspec(dllimport) int __stdcall MessageBeep(unsigned int uType);
#endif

#include "imgui.h"
#include "imgui_internal.h"

#include "IconsFontAwesome6.h"









/**
 * CONFIGURATION SECTION Start
*/

#define NOTIFY_MAX_MSG_LENGTH				4096		// Max message content length
#define NOTIFY_PADDING_X					16.f		// Work-area X padding
#define NOTIFY_PADDING_Y					16.f		// Work-area Y padding
#define NOTIFY_PADDING_MESSAGE_Y			8.f			// Padding Y between each message
#define NOTIFY_FADE_IN_OUT_TIME				180			// Fade in and out duration
#define NOTIFY_DEFAULT_DISMISS				3000		// Auto dismiss after X ms (default, applied only of no data provided in constructors)
#define NOTIFY_OPACITY						0.98f		// 0-1 Toast opacity
#define NOTIFY_USE_SEPARATOR 				false 		// If true, a separator will be rendered between the title and the content
#define NOTIFY_USE_DISMISS_BUTTON			true		// If true, a dismiss button will be rendered in the top right corner of the toast
#define NOTIFY_RENDER_LIMIT					5			// Max number of toasts rendered at the same time. Set to 0 for unlimited

// Warning: Requires ImGui docking with multi-viewport enabled
#define NOTIFY_RENDER_OUTSIDE_MAIN_WINDOW	true		// If true, the notifications will be rendered in the corner of the monitor, otherwise in the corner of the main window

/**
 * CONFIGURATION SECTION End
*/








static const ImGuiWindowFlags NOTIFY_DEFAULT_TOAST_FLAGS = ImGuiWindowFlags_AlwaysAutoResize |
    ImGuiWindowFlags_NoDecoration |
    ImGuiWindowFlags_NoNav |
    ImGuiWindowFlags_NoBringToFrontOnFocus |
    ImGuiWindowFlags_NoFocusOnAppearing |
    ImGuiWindowFlags_NoSavedSettings |
    ImGuiWindowFlags_NoDocking |
    ImGuiWindowFlags_NoMove;

#define NOTIFY_NULL_OR_EMPTY(str)		(!str || !strlen(str))
#define NOTIFY_FORMAT(fn, format, ...)	if (format) {va_list args; va_start(args, format); fn(format, args, ##__VA_ARGS__); va_end(args);}

enum class ImGuiToastType : uint8_t
{
    None,
    Success,
    Warning,
    Error,
    Info,
    COUNT
};

enum class ImGuiToastPhase : uint8_t
{
    FadeIn,
    Wait,
    FadeOut,
    Expired,
    COUNT
};

enum class ImGuiToastPos : uint8_t
{
    TopLeft,
    TopCenter,
    TopRight,
    BottomLeft,
    BottomCenter,
    BottomRight,
    Center,
    COUNT
};

/**
 * @brief A class for creating toast notifications with ImGui.
 */
class ImGuiToast
{
private:
    ImGuiWindowFlags							flags = NOTIFY_DEFAULT_TOAST_FLAGS;

    ImGuiToastType								type = ImGuiToastType::None;
    char										title[NOTIFY_MAX_MSG_LENGTH];
    char										content[NOTIFY_MAX_MSG_LENGTH];

    int											dismissTime = NOTIFY_DEFAULT_DISMISS;
    std::chrono::steady_clock::time_point		creationTime = std::chrono::steady_clock::now();
    bool                                        paused = false;
    std::chrono::steady_clock::time_point      pauseStartTime{};

    std::function<void()>						onButtonPress = nullptr; // A lambda variable, which will be executed when button in notification is pressed
    char 										buttonLabel[NOTIFY_MAX_MSG_LENGTH];

private:
    // Setters

    inline void setTitle(const char* format, va_list args)
    {
        vsnprintf(this->title, sizeof(this->title), format, args);
    }

    inline void setContent(const char* format, va_list args)
    {
        vsnprintf(this->content, sizeof(this->content), format, args);
    }

    inline void setButtonLabel(const char* format, va_list args)
    {
        vsnprintf(this->buttonLabel, sizeof(this->buttonLabel), format, args);
    }

public:

    /**
     * @brief Set the title of the toast notification.
     * 
     * @param format The format string for the title.
     * @param ... The arguments for the format string.
     */
    inline void setTitle(const char* format, ...)
    {
        NOTIFY_FORMAT(this->setTitle, format);
    }

    /**
     * @brief Set the content of the toast notification.
     * 
     * @param format The format string for the content.
     * @param ... The arguments for the format string.
     */
    inline void setContent(const char* format, ...)
    {
        NOTIFY_FORMAT(this->setContent, format);
    }

    /**
     * @brief Set the type of the toast notification.
     * 
     * @param type The type of the toast notification.
     */
    inline void setType(const ImGuiToastType& type)
    {
        IM_ASSERT(type < ImGuiToastType::COUNT);
        this->type = type;
    };

    /**
     * @brief Set the ImGui window flags for the notification.
     * 
     * @param flags ImGui window flags to set.
    */
    inline void setWindowFlags(const ImGuiWindowFlags& flags)
    {
        this->flags = flags;
    }

    inline void setPaused(bool paused)
    {
        if (this->paused == paused)
        {
            return;
        }

        const auto now = std::chrono::steady_clock::now();
        if (paused)
        {
            this->pauseStartTime = now;
        }
        else
        {
            // Resume from the same lifetime position at which hovering began.
            this->creationTime += now - this->pauseStartTime;
        }
        this->paused = paused;
    }

    /**
     * @brief Set the function to run on the button click in the notification.
     * 
     * @param onButtonPress std::fuction or lambda expression, which contains the code for execution.
    */
    inline void setOnButtonPress(const std::function<void()>& onButtonPress)
    {
        this->onButtonPress = onButtonPress;
    }

    /**
     * @brief Set the label for the button in the notification.
     * 
     * @param format The format string for the label.
     * @param ... The arguments for the format string.
    */
    inline void setButtonLabel(const char* format, ...)
    {
        NOTIFY_FORMAT(this->setButtonLabel, format);
    }

public:
    // Getters

    /**
     * @brief Get the title of the toast notification.
     * 
     * @return const char* The title of the toast notification.
     */
    inline const char* getTitle() const
    {
        return this->title;
    };

    /**
     * @brief Get the default title of the toast notification based on its type.
     * 
     * @return const char* The default title of the toast notification.
     */
    inline const char* getDefaultTitle() const
    {
        if (!strlen(this->title))
        {
            switch (this->type)
            {
            case ImGuiToastType::None:
                return nullptr;
            case ImGuiToastType::Success:
                return "Success";
            case ImGuiToastType::Warning:
                return "Warning";
            case ImGuiToastType::Error:
                return "Error";
            case ImGuiToastType::Info:
                return "Info";
            default:
                return nullptr;
            }
        }

        return this->title;
    };

    /**
     * @brief Get the type of the toast notification.
     * 
     * @return ImGuiToastType The type of the toast notification.
     */
    inline ImGuiToastType getType() const
    {
        return this->type;
    };

    /**
     * @brief Get the color of the toast notification based on its type.
     * 
     * @return ImVec4 The color of the toast notification.
     */
    inline ImVec4 getColor() const
    {
        switch (this->type)
        {
        case ImGuiToastType::None:
            return {0.74f, 0.76f, 0.80f, 1.0f};
        case ImGuiToastType::Success:
            return {0.30f, 0.76f, 0.50f, 1.0f};
        case ImGuiToastType::Warning:
            return {0.94f, 0.67f, 0.20f, 1.0f};
        case ImGuiToastType::Error:
            return {0.93f, 0.36f, 0.38f, 1.0f};
        case ImGuiToastType::Info:
            return {0.31f, 0.62f, 0.94f, 1.0f};
        default:
            return {0.74f, 0.76f, 0.80f, 1.0f};
        }
    }

    /**
     * @brief Get the icon of the toast notification based on its type.
     * 
     * @return const char* The icon of the toast notification.
     */
    inline const char* getIcon() const
    {
        switch (this->type)
        {
        case ImGuiToastType::None:
            return nullptr;
        case ImGuiToastType::Success:
            return ICON_FA_CIRCLE_CHECK; // Font Awesome 6
        case ImGuiToastType::Warning:
            return ICON_FA_TRIANGLE_EXCLAMATION; // Font Awesome 6
        case ImGuiToastType::Error:
            return ICON_FA_CIRCLE_EXCLAMATION; // Font Awesome 6
        case ImGuiToastType::Info:
            return ICON_FA_CIRCLE_INFO; // Font Awesome 6
        default:
            return nullptr;
        }
    }

    /**
     * @brief Get the content of the toast notification.
     * 
     * @return char* The content of the toast notification.
     */
    inline char* getContent()
    {
        return this->content;
    };

    inline const char* getContent() const
    {
        return this->content;
    };

    /**
     * @brief Get the elapsed time in milliseconds since the creation of the object.
     * 
     * @return int64_t The elapsed time in milliseconds.
     * @throws An exception with the message "Unsupported platform" if the platform is not supported.
     */
    inline std::chrono::nanoseconds getElapsedTime() const
    {
        const auto now = this->paused ? this->pauseStartTime : std::chrono::steady_clock::now();
        return std::chrono::duration_cast<std::chrono::nanoseconds>(now - this->creationTime);
    }

    /**
     * @brief Get the current phase of the toast notification based on the elapsed time since its creation.
     * 
     * @return ImGuiToastPhase The current phase of the toast notification.
     *         - ImGuiToastPhase::FadeIn: The notification is fading in.
     *         - ImGuiToastPhase::Wait: The notification is waiting to be dismissed.
     *         - ImGuiToastPhase::FadeOut: The notification is fading out.
     *         - ImGuiToastPhase::Expired: The notification has expired and should be removed.
     */
    inline ImGuiToastPhase getPhase() const
    {
        const int64_t elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(getElapsedTime()).count();

        if (elapsed > NOTIFY_FADE_IN_OUT_TIME + this->dismissTime + NOTIFY_FADE_IN_OUT_TIME)
        {
            return ImGuiToastPhase::Expired;
        } else 
        if (elapsed > NOTIFY_FADE_IN_OUT_TIME + this->dismissTime)
        {
            return ImGuiToastPhase::FadeOut;
        } else 
        if (elapsed > NOTIFY_FADE_IN_OUT_TIME)
        {
            return ImGuiToastPhase::Wait;
        } else
        {
            return ImGuiToastPhase::FadeIn;
        }
    }

    /**
     * Returns the percentage of fade for the notification.
     * @return The percentage of fade for the notification.
     */
    inline float getFadePercent() const
    {
        const ImGuiToastPhase phase = getPhase();
        const int64_t elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(getElapsedTime()).count();

        float visibility = 1.0f;

        if (phase == ImGuiToastPhase::FadeIn)
        {
            visibility = (float)elapsed / (float)NOTIFY_FADE_IN_OUT_TIME;
        } else 
        if (phase == ImGuiToastPhase::FadeOut)
        {
            visibility = 1.0f - (((float)elapsed - (float)NOTIFY_FADE_IN_OUT_TIME - (float)this->dismissTime) / (float)NOTIFY_FADE_IN_OUT_TIME);
        } else
        if (phase == ImGuiToastPhase::Expired)
        {
            visibility = 0.0f;
        }

        visibility = ImClamp(visibility, 0.0f, 1.0f);
        visibility = visibility * visibility * (3.0f - 2.0f * visibility);
        return visibility * NOTIFY_OPACITY;
    }

    inline float getLifePercent() const
    {
        const int64_t elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(getElapsedTime()).count();
        const int64_t duration = ImMax(1, NOTIFY_FADE_IN_OUT_TIME * 2 + this->dismissTime);
        return 1.0f - ImClamp((float)elapsed / (float)duration, 0.0f, 1.0f);
    }

    /**
     * @return ImGui window flags for the notification.
    */
    inline ImGuiWindowFlags getWindowFlags() const
    {
        return this->flags;
    }

    /**
     * @return The function, which is executed on the button click in the notification.
    */
    inline std::function<void()> getOnButtonPress() const
    {
        return this->onButtonPress;
    }

    /**
     * @return The label on the button in notification.
    */
    inline const char* getButtonLabel() const
    {
        return this->buttonLabel;
    }

public:
    // Constructors

    /**
     * @brief Creates a new ImGuiToast object with the specified type and dismiss time.
     * 
     * @param type The type of the toast.
     * @param dismissTime The time in milliseconds after which the toast should be dismissed. Default is NOTIFY_DEFAULT_DISMISS.
     */
    ImGuiToast(ImGuiToastType type, int dismissTime = NOTIFY_DEFAULT_DISMISS)
    {
        IM_ASSERT(type < ImGuiToastType::COUNT);

        this->type = type;
        this->dismissTime = dismissTime;

        this->creationTime = std::chrono::steady_clock::now();

        memset(this->title, 0, sizeof(this->title));
        memset(this->content, 0, sizeof(this->content));
        memset(this->buttonLabel, 0, sizeof(this->buttonLabel));
    }

    /**
     * @brief Constructor for creating an ImGuiToast object with a specified type and message format.
     * 
     * @param type The type of the toast message.
     * @param format The format string for the message.
     * @param ... The variable arguments to be formatted according to the format string.
     */
    ImGuiToast(ImGuiToastType type, const char* format, ...) : ImGuiToast(type)
    {
        NOTIFY_FORMAT(this->setContent, format);
    }

    /**
     * @brief Constructor for creating a new ImGuiToast object with a specified type, dismiss time, and content format.
     * 
     * @param type The type of the toast message.
     * @param dismissTime The time in milliseconds before the toast message is dismissed.
     * @param format The format string for the content of the toast message.
     * @param ... The variable arguments to be formatted according to the format string.
     */
    ImGuiToast(ImGuiToastType type, int dismissTime, const char* format, ...) : ImGuiToast(type, dismissTime)
    {
        NOTIFY_FORMAT(this->setContent, format);
    }

    /**
     * @brief Constructor for creating a new ImGuiToast object with a specified type, dismiss time, title format, content format and a button.
     * 
     * @param type The type of the toast message.
     * @param dismissTime The time in milliseconds before the toast message is dismissed.
     * @param buttonLabel The label for the button.
     * @param onButtonPress The lambda function to be executed when the button is pressed.
     * @param format The format string for the content of the toast message.
     * @param ... The variable arguments to be formatted according to the format string.
     */
    ImGuiToast(ImGuiToastType type, int dismissTime, const char* buttonLabel, const std::function<void()>& onButtonPress, const char* format, ...) : ImGuiToast(type, dismissTime)
    {
        NOTIFY_FORMAT(this->setContent, format);

        this->onButtonPress = onButtonPress;
        this->setButtonLabel(buttonLabel);
    }
};

namespace ImGui
{
    inline std::vector<ImGuiToast> notifications;
    inline ImFont* notificationIconFont = nullptr;
    inline std::array<std::string, static_cast<size_t>(ImGuiToastType::COUNT)> notificationTypeTitles;

    inline void SetNotificationIconFont(ImFont* font)
    {
        notificationIconFont = font;
    }

    inline void SetNotificationTypeTitle(ImGuiToastType type, const char* title)
    {
        const size_t index = static_cast<size_t>(type);
        if (index >= notificationTypeTitles.size())
        {
            return;
        }

        notificationTypeTitles[index] = title ? title : "";
    }

    inline const char* GetNotificationTitle(const ImGuiToast& toast)
    {
        if (!NOTIFY_NULL_OR_EMPTY(toast.getTitle()))
        {
            return toast.getTitle();
        }

        const size_t index = static_cast<size_t>(toast.getType());
        if (index < notificationTypeTitles.size() && !notificationTypeTitles[index].empty())
        {
            return notificationTypeTitles[index].c_str();
        }

        return toast.getDefaultTitle();
    }

    inline void PlayToastNotificationSound(const ImGuiToast& toast)
    {
#ifdef _WIN32
        static auto lastInfoBeep = std::chrono::steady_clock::time_point{};
        static auto lastWarningBeep = std::chrono::steady_clock::time_point{};
        static auto lastErrorBeep = std::chrono::steady_clock::time_point{};

        unsigned int sound = 0;
        std::chrono::steady_clock::time_point* lastBeep = nullptr;
        switch (toast.getType())
        {
        case ImGuiToastType::Info:
            sound = 0x00000040U;
            lastBeep = &lastInfoBeep;
            break;
        case ImGuiToastType::Warning:
            sound = 0x00000030U;
            lastBeep = &lastWarningBeep;
            break;
        case ImGuiToastType::Error:
            sound = 0x00000010U;
            lastBeep = &lastErrorBeep;
            break;
        default:
            return;
        }

        const auto now = std::chrono::steady_clock::now();
        if (lastBeep->time_since_epoch().count() != 0 &&
            now - *lastBeep < std::chrono::milliseconds{ 300 })
        {
            return;
        }

        *lastBeep = now;
        ::MessageBeep(sound);
#else
        (void)toast;
#endif
    }

    /**
     * Inserts a new notification into the notification queue.
     * @param toast The notification to be inserted.
     */
    inline void InsertNotification(const ImGuiToast& toast)
    {
        PlayToastNotificationSound(toast);
        notifications.push_back(toast);
    }

    /**
     * @brief Removes a notification from the list of notifications.
     * 
     * @param index The index of the notification to remove.
     */
    inline void RemoveNotification(size_t index)
    {
        if (index >= notifications.size())
        {
            return;
        }

        notifications.erase(notifications.begin() + index);
    }

    /**
     * Renders all notifications in the notifications vector.
     * Each notification is rendered as a toast window with a title, content and an optional icon.
     * If a notification is expired, it is removed from the vector.
     */
    inline void RenderNotifications()
    {
        for (size_t i = 0; i < notifications.size();)
        {
            if (notifications[i].getPhase() == ImGuiToastPhase::Expired)
            {
                RemoveNotification(i);
                continue;
            }
            ++i;
        }

        ImGuiViewport* mainViewport = GetMainViewport();
        ImVec2 workPos = mainViewport->WorkPos;
        ImVec2 workSize = mainViewport->WorkSize;

        #if NOTIFY_RENDER_OUTSIDE_MAIN_WINDOW
            const int mainMonitorId = static_cast<ImGuiViewportP*>(mainViewport)->PlatformMonitor;
            ImGuiPlatformIO& platformIO = GetPlatformIO();
            if (mainMonitorId >= 0 && mainMonitorId < platformIO.Monitors.Size)
            {
                workPos = platformIO.Monitors[mainMonitorId].WorkPos;
                workSize = platformIO.Monitors[mainMonitorId].WorkSize;
            }
        #endif

        size_t firstVisible = 0;
        #if NOTIFY_RENDER_LIMIT > 0
            if (notifications.size() > NOTIFY_RENDER_LIMIT)
            {
                firstVisible = notifications.size() - NOTIFY_RENDER_LIMIT;
            }
        #endif

        for (size_t i = 0; i < firstVisible; ++i)
        {
            notifications[i].setPaused(false);
        }

        const float availableWidth = ImMax(1.0f, workSize.x - NOTIFY_PADDING_X * 2.0f);
        const float toastWidth = ImMin(400.0f, availableWidth);
        float height = 0.0f;

        for (size_t i = firstVisible; i < notifications.size();)
        {
            ImGuiToast* currentToast = &notifications[i];
            const char* icon = currentToast->getIcon();
            const char* title = GetNotificationTitle(*currentToast);
            const char* content = currentToast->getContent();
            const char* buttonLabel = currentToast->getButtonLabel();
            const std::function<void()> action = currentToast->getOnButtonPress();
            const float opacity = currentToast->getFadePercent();
            const float visibility = ImClamp(opacity / NOTIFY_OPACITY, 0.0f, 1.0f);
            const ImVec4 semanticColor = currentToast->getColor();

            const float bodyWrapWidth = ImMax(40.0f, toastWidth - 128.0f);
            float estimatedBodyHeight = 0.0f;
            if (!NOTIFY_NULL_OR_EMPTY(title))
            {
                estimatedBodyHeight += CalcTextSize(title, nullptr, false, bodyWrapWidth).y;
            }
            if (!NOTIFY_NULL_OR_EMPTY(content))
            {
                estimatedBodyHeight += (!NOTIFY_NULL_OR_EMPTY(title) ? 4.0f : 0.0f) +
                    CalcTextSize(content, nullptr, false, bodyWrapWidth).y;
            }
            if (action != nullptr && !NOTIFY_NULL_OR_EMPTY(buttonLabel))
            {
                estimatedBodyHeight += 36.0f;
            }
            const float estimatedHeight = ImMax(60.0f, ImMax(32.0f, estimatedBodyHeight) + 28.0f);

            char windowName[64];
            std::snprintf(windowName, sizeof(windowName), "##Toast_%zu", i);

            const float slideOffset = (1.0f - visibility) * 12.0f;
            SetNextWindowPos(
                ImVec2{
                    workPos.x + workSize.x - NOTIFY_PADDING_X,
                    workPos.y + workSize.y - NOTIFY_PADDING_Y - height + slideOffset
                },
                ImGuiCond_Always,
                ImVec2{ 1.0f, 1.0f });
            SetNextWindowSizeConstraints(
                ImVec2{ toastWidth, estimatedHeight },
                ImVec2{ toastWidth, FLT_MAX });
            SetNextWindowBgAlpha(opacity);

            PushStyleVar(ImGuiStyleVar_Alpha, opacity);
            PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{ 16.0f, 14.0f });
            PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
            PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
            PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2{ 8.0f, 4.0f });
            PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2{ 10.0f, 6.0f });
            PushStyleVar(ImGuiStyleVar_FrameRounding, 4.0f);
            PushStyleColor(ImGuiCol_WindowBg, ImVec4{ 0.105f, 0.110f, 0.120f, 1.0f });
            PushStyleColor(ImGuiCol_Border, ImVec4{ 1.0f, 1.0f, 1.0f, 0.10f });
            PushStyleColor(ImGuiCol_Text, ImVec4{ 0.96f, 0.965f, 0.975f, 1.0f });
            PushStyleColor(ImGuiCol_TextDisabled, ImVec4{ 0.70f, 0.72f, 0.76f, 1.0f });
            PushStyleColor(ImGuiCol_Button, ImVec4{ 1.0f, 1.0f, 1.0f, 0.0f });
            PushStyleColor(ImGuiCol_ButtonHovered, ImVec4{ 1.0f, 1.0f, 1.0f, 0.08f });
            PushStyleColor(ImGuiCol_ButtonActive, ImVec4{ 1.0f, 1.0f, 1.0f, 0.12f });

            ImGuiWindowFlags windowFlags = currentToast->getWindowFlags();
            if (!NOTIFY_USE_DISMISS_BUTTON && action == nullptr)
            {
                windowFlags |= ImGuiWindowFlags_NoInputs;
            }

            bool dismissPressed = false;
            bool actionPressed = false;
            bool toastHovered = false;
            if (Begin(windowName, nullptr, windowFlags))
            {
                BringWindowToDisplayFront(GetCurrentWindow());

                PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2{ 6.0f, 0.0f });
                const ImGuiTableFlags layoutFlags = ImGuiTableFlags_SizingFixedFit |
                    ImGuiTableFlags_NoSavedSettings |
                    ImGuiTableFlags_NoPadOuterX;
                if (BeginTable("##ToastLayout", 3, layoutFlags))
                {
                    TableSetupColumn("##ToastIcon", ImGuiTableColumnFlags_WidthFixed, 32.0f);
                    TableSetupColumn("##ToastBody", ImGuiTableColumnFlags_WidthStretch);
                    TableSetupColumn("##ToastDismiss", ImGuiTableColumnFlags_WidthFixed, NOTIFY_USE_DISMISS_BUTTON ? 28.0f : 0.0f);
                    TableNextRow();

                    TableSetColumnIndex(0);
                    if (!NOTIFY_NULL_OR_EMPTY(icon))
                    {
                        Dummy(ImVec2{ 32.0f, 32.0f });
                        const ImVec2 iconRectMin = GetItemRectMin();
                        const ImVec2 iconRectMax = GetItemRectMax();
                        const ImVec2 iconCenter{
                            (iconRectMin.x + iconRectMax.x) * 0.5f,
                            (iconRectMin.y + iconRectMax.y) * 0.5f
                        };

                        ImVec4 iconSurface = semanticColor;
                        iconSurface.w = 0.14f * visibility;
                        GetWindowDrawList()->AddCircleFilled(
                            iconCenter,
                            14.0f,
                            ColorConvertFloat4ToU32(iconSurface));

                        ImFont* iconFont = notificationIconFont ? notificationIconFont : GetFont();
                        PushFont(iconFont);
                        const ImVec2 iconSize = CalcTextSize(icon);
                        const float iconFontSize = GetFontSize();
                        PopFont();

                        ImVec4 iconColor = semanticColor;
                        iconColor.w = visibility;
                        GetWindowDrawList()->AddText(
                            iconFont,
                            iconFontSize,
                            ImVec2{
                                ImFloor(iconCenter.x - iconSize.x * 0.5f),
                                ImFloor(iconCenter.y - iconSize.y * 0.5f)
                            },
                            ColorConvertFloat4ToU32(iconColor),
                            icon);
                    }

                    TableSetColumnIndex(1);
                    if (!NOTIFY_NULL_OR_EMPTY(title))
                    {
                        PushTextWrapPos(GetCursorPosX() + GetContentRegionAvail().x);
                        TextUnformatted(title);
                        PopTextWrapPos();
                    }

                    if (!NOTIFY_NULL_OR_EMPTY(content))
                    {
                        if (!NOTIFY_NULL_OR_EMPTY(title))
                        {
                            Dummy(ImVec2{ 0.0f, 4.0f });
                        }
                        PushStyleColor(ImGuiCol_Text, GetStyleColorVec4(ImGuiCol_TextDisabled));
                        PushTextWrapPos(GetCursorPosX() + GetContentRegionAvail().x);
                        TextUnformatted(content);
                        PopTextWrapPos();
                        PopStyleColor();
                    }

                    if (action != nullptr && !NOTIFY_NULL_OR_EMPTY(buttonLabel))
                    {
                        Dummy(ImVec2{ 0.0f, 8.0f });
                        const float actionAvailableWidth = ImMax(1.0f, GetContentRegionAvail().x);
                        const float actionWidth = ImMin(
                            CalcTextSize(buttonLabel).x + 20.0f,
                            actionAvailableWidth);
                        const ImGuiTableFlags actionFlags = ImGuiTableFlags_SizingStretchProp |
                            ImGuiTableFlags_NoSavedSettings |
                            ImGuiTableFlags_NoPadOuterX |
                            ImGuiTableFlags_NoPadInnerX;
                        if (BeginTable("##ToastActionLayout", 2, actionFlags))
                        {
                            TableSetupColumn("##ToastActionSpacer", ImGuiTableColumnFlags_WidthStretch);
                            TableSetupColumn("##ToastActionButton", ImGuiTableColumnFlags_WidthFixed, actionWidth);
                            TableNextRow();
                            TableSetColumnIndex(1);
                            PushStyleColor(ImGuiCol_Button, ImVec4{ 0.10f, 0.46f, 0.82f, 0.90f });
                            PushStyleColor(ImGuiCol_ButtonHovered, ImVec4{ 0.12f, 0.52f, 0.90f, 0.96f });
                            PushStyleColor(ImGuiCol_ButtonActive, ImVec4{ 0.08f, 0.40f, 0.74f, 1.0f });
                            actionPressed = Button(buttonLabel, ImVec2{ actionWidth, 28.0f });
                            PopStyleColor(3);
                            EndTable();
                        }
                    }

                    TableSetColumnIndex(2);
                    #if NOTIFY_USE_DISMISS_BUTTON
                        PushID("ToastDismiss");
                        if (notificationIconFont)
                        {
                            PushFont(notificationIconFont);
                        }
                        dismissPressed = Button(ICON_FA_XMARK, ImVec2{ 28.0f, 28.0f });
                        if (notificationIconFont)
                        {
                            PopFont();
                        }
                        PopID();
                    #endif

                    EndTable();
                }
                PopStyleVar();

                ImDrawList* drawList = GetWindowDrawList();
                const ImVec2 windowPos = GetWindowPos();
                const ImVec2 windowSize = GetWindowSize();
                const ImVec2 windowMax{ windowPos.x + windowSize.x, windowPos.y + windowSize.y };
                toastHovered = IsMouseHoveringRect(windowPos, windowMax, false);
                currentToast->setPaused(toastHovered);
                ImVec4 accent = semanticColor;
                accent.w = 0.95f * visibility;
                drawList->AddRectFilled(
                    ImVec2{ windowPos.x, windowPos.y + 8.0f },
                    ImVec2{ windowPos.x + 3.0f, windowPos.y + windowSize.y - 8.0f },
                    ColorConvertFloat4ToU32(accent),
                    1.5f);

                const float progressInset = 8.0f;
                const float progressWidth = ImMax(0.0f, windowSize.x - progressInset * 2.0f);
                const float progressY = windowPos.y + windowSize.y - 2.0f;
                drawList->AddRectFilled(
                    ImVec2{ windowPos.x + progressInset, progressY },
                    ImVec2{ windowPos.x + progressInset + progressWidth * currentToast->getLifePercent(), progressY + 2.0f },
                    ColorConvertFloat4ToU32(accent),
                    1.0f);
            }

            const float toastHeight = GetWindowHeight();
            End();

            currentToast->setPaused(toastHovered);

            PopStyleColor(7);
            PopStyleVar(7);

            if (dismissPressed)
            {
                RemoveNotification(i);
                continue;
            }

            height += toastHeight + NOTIFY_PADDING_MESSAGE_Y;

            if (actionPressed && action)
            {
                action();
            }

            ++i;
        }
    }
}

#define IMGUI_NOTIFY(level, s, format, ...) ImGui::InsertNotification({ImGuiToastType::level, s * 1000, format, __VA_ARGS__ });

#endif
