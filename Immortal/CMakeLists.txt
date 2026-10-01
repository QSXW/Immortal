cmake_minimum_required(VERSION 3.16)

project(Immortal LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Immortal is the reusable SDK. The scene editor and its frame-graph based
# renderer live in the standalone ImmortalEditor project.

set(CORE_FILES
    Immortal.h
    Core.h
    impch.h)

set(ALGORITHM_FILES
    Algorithm/LightArray.h
    Algorithm/LightVector.h
    Algorithm/Rotate.h)

set(FRAMEWORK_FILES
    Framework/Application.cpp
    Framework/Application.h
    Framework/UiPresentScale.cpp
    Framework/UiPresentScale.h
    Framework/Layer.cpp
    Framework/Layer.h
    Framework/LayerStack.cpp
    Framework/LayerStack.h
    Framework/Timer.h
    Framework/Utils.h)

set(GUI_FILES
    GuiLayer.cpp
    GuiLayer.h
    imgui_impl_immortal.cpp
    imgui_impl_immortal.h
    IconsFontAwesome6.h
    ImGuiNotify.hpp
    Utils.h)
list(TRANSFORM GUI_FILES PREPEND "ImGui/")

set(MATH_FILES
   Math/Math.h
   Math/Vector.cpp
   Math/Vector.h)

set(MEMORY_FILES
    Allocator.h
    Memory.cpp
    Memory.h
    MemoryAllocator.cpp
    MemoryAllocator.h
    MemoryResource.cpp
    MemoryResource.h)

list(TRANSFORM MEMORY_FILES PREPEND "Memory/")

set(FS_FILES
    FileSystem/FileSystem.cpp
    FileSystem/FileSystem.h
    FileSystem/RF.h
    FileSystem/Stream.h)

set(FILTER_FILES
    DisplayOrientationFilter.cpp
    DisplayOrientationFilter.h
    DolbyVisionFilter.cpp
    DolbyVisionFilter.h
    Filter.h
    GaussianBlurFilter.cpp
    GaussianBlurFilter.h
    Lut3DFilter.cpp
    Lut3DFilter.h
    ScaleFilter.cpp
    ScaleFilter.h
    Transfer.cpp
    Transfer.h)
list(TRANSFORM FILTER_FILES PREPEND "Filter/")

set(PHYSICS_FILES
    Physics/Physics.cpp
    Physics/Physics.h)

set(SCENE_FILES
    Component.cpp
    Component.h
    Object.h
    EditorCamera.cpp
    EditorCamera.h
    FilterGraphComponent.cpp
    FilterGraphComponent.h
    GameObject.h
    ObserverCamera.cpp
    ObserverCamera.h
    Scene.cpp
    Scene.h
    SceneCamera.cpp
    SceneCamera.h
    SceneSerializer.cpp
    SceneSerializer.h
    ScriptComponent.cpp
    SpriteRendererComponent.cpp
    VideoOutputComponent.cpp
    VideoOutputComponent.h
    VideoPlayerComponent.cpp
    VideoPlayerComponent.h)
list(TRANSFORM SCENE_FILES PREPEND "Scene/")

set(SCRIPT_FILES
    Script/ScriptEngine.cpp
    Script/ScriptEngine.h)

set(STRING_FILES
    String/IString.h
    String/LanguageSettings.cpp
    String/LanguageSettings.h)

set(RENDER_FILES
    Camera.cpp
    Camera.h
    GObject.cpp
    GObject.h
    Graphics.cpp
    Graphics.h
    Material.h
    Mesh.cpp
    Mesh.h
    # Meshlet data is part of the SDK mesh import/upload contract used by
    # Montage. The editor-only meshlet render tasks are outside this target.
    MeshletGenerator.cpp
    MeshletGenerator.h
    OrthographicCamera.cpp
    OrthographicCamera.h
    Render2D.cpp
    Render2D.h)
list(TRANSFORM RENDER_FILES PREPEND "Render/")

set(SYNC_FILES
    Semaphore.h)

set(HELPER_FILES
    Arguments.cpp
    Arguments.h
    json.h
    Platform.h)

set(WIDGET_FILES
    MenuBar.cpp
    MenuBar.h
    Resource.h
    WFileDialog.cpp
    WFileDialog.h
    Widget.cpp
    Widget.h
    WImageButton.h
    WSlider.h)

list(TRANSFORM WIDGET_FILES PREPEND "Widget/")

set(NET_FILES
    Socket.h
    TCP.h
    LTP.h)

if (WIN32)
    list(APPEND NET_FILES
        Win32Socket.cpp)

    list(APPEND HELPER_FILES
        Win32Platform.cpp)

    list(APPEND SYNC_FILES
        Win32Semaphore.cpp)
elseif(APPLE)
    list(APPEND HELPER_FILES
        MacOSPlatform.mm)
elseif(UNIX)
    list(APPEND NET_FILES
        UnixSocket.cpp)

    list(APPEND HELPER_FILES
        LinuxPlatform.cpp)

    list(APPEND SYNC_FILES
        UnixSemaphore.cpp)
endif()

list(TRANSFORM HELPER_FILES  PREPEND "Helper/"          )
list(TRANSFORM NET_FILES     PREPEND "Net/"             )
list(TRANSFORM SYNC_FILES    PREPEND "Sync/"            )

source_group("\\"                  FILES ${CORE_FILES}      )
source_group("Algorithm\\"         FILES ${ALGORITHM_FILES} )
source_group("Framework\\"         FILES ${FRAMEWORK_FILES} )
source_group("Image\\"             FILES ${IMAGE_FILES}     )
source_group("ImGui\\"             FILES ${GUI_FILES}       )
source_group("Math\\"              FILES ${MATH_FILES}      )
source_group("Memory\\"            FILES ${MEMORY_FILES}    )
source_group("FileSystem\\"        FILES ${FS_FILES}        )
source_group("Filter\\"            FILES ${FILTER_FILES}    )
source_group("Physics\\"           FILES ${PHYSICS_FILES}   )
source_group("Render\\"            FILES ${RENDER_FILES}    )
source_group("Scene\\"             FILES ${SCENE_FILES}     )
source_group("Script\\"            FILES ${SCRIPT_FILES}    )
source_group("String\\"            FILES ${STRING_FILES}    )
source_group("Sync\\"              FILES ${SYNC_FILES}      )
source_group("Helper\\"            FILES ${HELPER_FILES}    )
source_group("Widget\\"            FILES ${WIDGET_FILES}    )
source_group("Net\\"               FILES ${NET_FILES}       )

set(PROJECT_FILES
    ${CORE_FILES}
    ${ALGORITHM_FILES}
    ${FRAMEWORK_FILES}
    ${FS_FILES}
    ${FILTER_FILES}
    ${IMAGE_FILES}
    ${GUI_FILES}
    ${INTERFACE_FILES}
    ${MATH_FILES}
    ${MEMORY_FILES}
    ${IO_FILES}
    ${PHYSICS_FILES}
    ${RENDER_FILES}
    ${SCENE_FILES}
    ${SCRIPT_FILES}
    ${STRING_FILES}
    ${SYNC_FILES}
    ${HELPER_FILES}
    ${WIDGET_FILES}
    ${NET_FILES}
)

source_group("\\" FILES ${PROJECT_FILES})

list(TRANSFORM PROJECT_FILES PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")

add_subdirectory(Shared)
add_subdirectory(Audio)
add_subdirectory(Graphics)
add_subdirectory(Vision)

add_library(${PROJECT_NAME} STATIC ${PROJECT_FILES})

# The implementation sources belong to Immortal itself.  Publishing them as
# INTERFACE_SOURCES makes every dependent target compile the entire SDK again,
# which is especially costly for the standalone FluentDesign controls library.
target_sources(${PROJECT_NAME} PRIVATE ${PROJECT_FILES})

target_include_directories(${PROJECT_NAME} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

if (NOT APPLE)
    target_precompile_headers(${PROJECT_NAME} PUBLIC $<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_SOURCE_DIR}/impch.h>)
else()
    target_link_libraries(${PROJECT_NAME} PRIVATE
        "-framework Cocoa"
        "-framework IOKit"
        "-framework CoreFoundation"
        "-framework CoreAudio"
        "-framework AudioToolBox")
endif()

add_subdirectory(slapi)

target_link_libraries(${PROJECT_NAME} PUBLIC
    ImmortalConfig
    slapi
    external
    imgui
    ImmortalAudio
    ImmortalGraphics
    ImmortalVision)

# VideoPlayerComponent and the public FFCodec/FFHardwareContext headers are
# compiled as part of this target.  Keep FFmpeg's include directories and
# link interface visible here as well as through ImmortalVision.
if (TARGET FFmpeg)
    target_link_libraries(${PROJECT_NAME} PUBLIC FFmpeg)
endif()
