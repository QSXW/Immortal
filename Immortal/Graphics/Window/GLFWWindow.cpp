#include "GLFWWindow.h"
#include "GLFWInput.h"
#include "Event/ApplicationEvent.h"
#include "Event/MouseEvent.h"
#include "Event/KeyEvent.h"
#include "Shared/Log.h"

#include <glad/glad.h>
#include <GLFW/glfw3.h>

#ifdef _WIN32
#define GLFW_EXPOSE_NATIVE_WIN32
#endif
#include <GLFW/glfw3native.h>

namespace Immortal
{

static void GLFWErrorCallback(int error, const char *description)
{
    if (error == GLFW_FEATURE_UNAVAILABLE && glfwGetPlatform() == GLFW_PLATFORM_WAYLAND)
    {
        return;
    }
    LOG::ERR("GLFW Error ({0}): {1}", error, description);
}

GLFWWindow::GLFWWindow(Anonymous handle) :
    window{ (GLFWwindow *)handle },
    eventCallback{},
    parent{},
    childWindow{},
    input{},
    owned{},
    fullscreen{ false },
    windowedX{ 0 },
    windowedY{ 0 },
    windowedWidth{ 0 },
    windowedHeight{ 0 }
{
	type = Type::GLFW;
}

GLFWWindow::GLFWWindow(const std::string &title, uint32_t width, uint32_t height, Window *parent, bool initiallyHidden) :
    window{},
    eventCallback{},
    parent{ (GLFWWindow *)parent },
    childWindow{},
    input{},
    owned{ true },
    fullscreen{ false },
    windowedX{ 0 },
    windowedY{ 0 },
    windowedWidth{ 0 },
    windowedHeight{ 0 }
{
	if (parent)
	{
		SLASSERT(parent->GetType() != Type::GLFW && "Invalid parent window type!");
	}
    Construct(title, width, height, initiallyHidden);
}

GLFWWindow::~GLFWWindow()
{
    Shutdown();
}

uint32_t GLFWWindow::GetWidth() const
{
    int width, height;
    glfwGetFramebufferSize(window, &width, &height);
    return width;
}

uint32_t GLFWWindow::GetHeight() const
{
    int width, height;
    glfwGetFramebufferSize(window, &width, &height);
    return height;
}

void GLFWWindow::SetEventCallback(const EventCallbackFunc &callback)
{
    eventCallback = callback;
}

void GLFWWindow::SetTitle(const std::string &title)
{
    glfwSetWindowTitle(window, title.c_str());
}

void GLFWWindow::SetIcon(const std::string &filepath)
{
    // Picture picture = Vision::Read(filepath);
    // if (picture)
    // {
    //     GLFWimage image{};
    //     image.width  = (int)picture.GetWidth();
    //     image.height = (int)picture.GetHeight();
    //     image.pixels = (unsigned char *)picture.GetData();

    //     glfwSetWindowIcon(window, 1, &image);
    // }
}

void GLFWWindow::SelectPlatformType()
{
    int platform = glfwGetPlatform();
    switch (platform)
    {
        case GLFW_PLATFORM_WAYLAND:
            type = Type::Wayland;
            break;

        case GLFW_PLATFORM_X11:
            type = Type::XCB;
            break;

        case GLFW_PLATFORM_COCOA:
            type = Type::Cocoa;
            break;

        default:
            type = Type::GLFW;
            break;
    }
}

void GLFWWindow::Construct(const std::string &title, uint32_t width, uint32_t height, bool initiallyHidden)
{
    if (!parent)
    {
        glfwSetErrorCallback(GLFWErrorCallback);
#ifdef __linux__
        const char *session = getenv("XDG_SESSION_TYPE");
        if (!strcmp(session, "wayland"))
        {
            glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_WAYLAND);
        }
        else if(!strcmp(session, "x11"))
        {
            glfwInitHint(GLFW_X11_XCB_VULKAN_SURFACE, true);
        }
#endif
        auto error = glfwInit();
        ThrowIf(!error, "Failed to initialize GLFW Window!");
    }

    SelectPlatformType();
    //if (GetType() == Type::Cocoa)
    {
        glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    }

    if (width == 0 || height == 0)
    {
		GLFWmonitor *primaryMonitor = glfwGetPrimaryMonitor();
		if (!primaryMonitor)
		{
			LOG::ERR("Failed to get the primary monitor");
			return;
		}

		const GLFWvidmode *videoMode = glfwGetVideoMode(primaryMonitor);
		if (!videoMode)
		{
			LOG::ERR("Failed to get the video mode of the primary monitor");
			return;
		}

        width  = videoMode->width;
		height = videoMode->height;
    }

    glfwWindowHint(GLFW_VISIBLE, initiallyHidden ? GLFW_FALSE : GLFW_TRUE);
    window = glfwCreateWindow((int)width, (int)height, title.c_str(), nullptr, nullptr);

    glfwSetWindowUserPointer(window, this);

    /* Set callbacks */
    glfwSetWindowSizeCallback(window, [](GLFWwindow *window, int width, int height)
    {
        GLFWWindow *This = (GLFWWindow *)(glfwGetWindowUserPointer(window));
        WindowResizeEvent event(width, height);
        This->eventCallback(event);
    });

    /* Set callbacks */
    glfwSetWindowPosCallback(window, [](GLFWwindow *window, int x, int y)
    {
        GLFWWindow *This = (GLFWWindow *)(glfwGetWindowUserPointer(window));
        WindowMoveEvent event(x, y);
        This->eventCallback(event);
    });

    glfwSetWindowCloseCallback(window, [](GLFWwindow* window)
    {
        glfwSetWindowShouldClose(window, GLFW_FALSE);
        GLFWWindow *This = (GLFWWindow *)(glfwGetWindowUserPointer(window));
        WindowCloseEvent event;
        This->eventCallback(event);
    });

    glfwSetWindowFocusCallback(window, [](GLFWwindow *window, int focused)
    {
        GLFWWindow *This = (GLFWWindow *)(glfwGetWindowUserPointer(window));
        if (focused)
        {
            WindowFocusEvent event;
            This->eventCallback(event);
        }
        else
        {
            WindowLostFocusEvent event;
            This->eventCallback(event);
        }
    });

    glfwSetKeyCallback(window, [](GLFWwindow *window, int key, int scancode, int action, int modes)
    {
        GLFWWindow *This = (GLFWWindow *)(glfwGetWindowUserPointer(window));

        switch (action)
        {
            case GLFW_PRESS:
            {
                KeyPressedEvent event(key, 0);
                This->eventCallback(event);
                break;
            }
            case GLFW_RELEASE:
            {
                KeyReleasedEvent event(key);
                This->eventCallback(event);
                break;
            }

            case GLFW_REPEAT:
            {
                KeyPressedEvent event(key, 1);
                This->eventCallback(event);
                break;
            }
        }
    });

    glfwSetMouseButtonCallback(window, [](GLFWwindow *window, int button, int action, int modes)
    {
        GLFWWindow *This = (GLFWWindow *)(glfwGetWindowUserPointer(window));

        switch (action)
        {
            case GLFW_PRESS:
            {
                MouseButtonPressedEvent event((MouseCode)button);
                This->eventCallback(event);
                break;
            }
            case GLFW_RELEASE:
            {
                MouseButtonReleasedEvent event((MouseCode)button);
                This->eventCallback(event);
                break;
            }
        }
    });

    glfwSetScrollCallback(window, [](GLFWwindow *window, double xOffset, double yOffset)
    {
		GLFWWindow *This = (GLFWWindow *)(glfwGetWindowUserPointer(window));

        MouseScrolledEvent event((float)xOffset, (float)yOffset);
		This->eventCallback(event);
    });

    glfwSetCursorPosCallback(window, [](GLFWwindow *window, double xPos, double yPos)
    {
		GLFWWindow *This = (GLFWWindow *)(glfwGetWindowUserPointer(window));

        MouseMoveEvent event((float)xPos, (float)yPos);
		This->eventCallback(event);
    });

    input.reset(new GLFWInput{ this });
    glfwGetWindowPos(window, &windowedX, &windowedY);
    glfwGetWindowSize(window, &windowedWidth, &windowedHeight);
}

void GLFWWindow::Shutdown()
{
    if (!owned)
    {
		return;
    }

    glfwDestroyWindow(window);
	if (!parent)
	{
		glfwTerminate();
	}
}

Anonymous GLFWWindow::GetBackendHandle() const
{
    return (void *)window;
}

Anonymous GLFWWindow::GetPlatformSpecificHandle() const
{
#ifdef _WIN32
    return Anonymous((void *)glfwGetWin32Window(window));
#else
    return nullptr;
#endif
}

void GLFWWindow::Show()
{
    glfwShowWindow(window);
}

void GLFWWindow::SetFullscreen(bool value)
{
    if (!window || fullscreen == value)
    {
        return;
    }

    if (value)
    {
        glfwGetWindowPos(window, &windowedX, &windowedY);
        glfwGetWindowSize(window, &windowedWidth, &windowedHeight);

        GLFWmonitor *monitor = glfwGetPrimaryMonitor();
        int monitorCount = 0;
        GLFWmonitor **monitors = glfwGetMonitors(&monitorCount);
        int64_t largestOverlap = 0;
        for (int i = 0; i < monitorCount; ++i)
        {
            const GLFWvidmode *candidateMode = glfwGetVideoMode(monitors[i]);
            if (!candidateMode)
            {
                continue;
            }
            int x, y;
            glfwGetMonitorPos(monitors[i], &x, &y);
            const int overlapWidth = std::max(0, std::min(windowedX + windowedWidth, x + candidateMode->width) - std::max(windowedX, x));
            const int overlapHeight = std::max(0, std::min(windowedY + windowedHeight, y + candidateMode->height) - std::max(windowedY, y));
            const int64_t overlap = int64_t(overlapWidth) * overlapHeight;
            if (overlap > largestOverlap)
            {
                largestOverlap = overlap;
                monitor = monitors[i];
            }
        }
        if (!monitor)
        {
            return;
        }
        const GLFWvidmode *mode = glfwGetVideoMode(monitor);
        if (!mode)
        {
            return;
        }

        int monitorX, monitorY;
        glfwGetMonitorPos(monitor, &monitorX, &monitorY);
        windowedDecorated = glfwGetWindowAttrib(window, GLFW_DECORATED) == GLFW_TRUE;
        windowedFloating = glfwGetWindowAttrib(window, GLFW_FLOATING) == GLFW_TRUE;
        windowedMaximized = glfwGetWindowAttrib(window, GLFW_MAXIMIZED) == GLFW_TRUE;
        if (windowedMaximized)
        {
            glfwRestoreWindow(window);
            glfwGetWindowPos(window, &windowedX, &windowedY);
            glfwGetWindowSize(window, &windowedWidth, &windowedHeight);
        }

        fullscreen = true;
        glfwSetWindowAttrib(window, GLFW_FLOATING, GLFW_FALSE);
        glfwSetWindowAttrib(window, GLFW_DECORATED, GLFW_FALSE);
        glfwSetWindowMonitor(window, nullptr, monitorX, monitorY, mode->width, mode->height, GLFW_DONT_CARE);
    }
    else
    {
        const int width  = windowedWidth  > 0 ? windowedWidth  : 1280;
        const int height = windowedHeight > 0 ? windowedHeight : 720;
        fullscreen = false;
        glfwSetWindowAttrib(window, GLFW_DECORATED, windowedDecorated ? GLFW_TRUE : GLFW_FALSE);
        glfwSetWindowAttrib(window, GLFW_FLOATING, windowedFloating ? GLFW_TRUE : GLFW_FALSE);
        glfwSetWindowMonitor(window, nullptr, windowedX, windowedY, width, height, GLFW_DONT_CARE);
        if (windowedMaximized)
        {
            glfwMaximizeWindow(window);
        }
    }
}

bool GLFWWindow::IsFullscreen() const
{
    return fullscreen;
}

void GLFWWindow::ProcessEvents()
{
    glfwPollEvents();
}

}
