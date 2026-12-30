cmake_minimum_required(VERSION 3.16)

project("ImmortalShared" LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(SRC_FILES
    ApplicationPaths.cpp
    ApplicationPaths.h
    Async.cpp
    Async.h
    Coroutine.h
    DLLLoader.cpp
    DLLLoader.h
    IObject.h
    Log.cpp
    Log.h)

set(PROJECT_FILES ${SRC_FILES})

source_group("\\" FILE ${SRC_FILES})

add_library(${PROJECT_NAME} STATIC
    ${PROJECT_FILES})

target_include_directories(${PROJECT_NAME} PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..)

target_link_libraries(${PROJECT_NAME} PUBLIC
    slapi
    spdlog_header_only
    concurrentqueue)

if (WIN32)
    target_link_libraries(${PROJECT_NAME} PRIVATE shell32 ole32 uuid)
endif()

if (NOT APPLE)
    target_precompile_headers(${PROJECT_NAME} PUBLIC $<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_SOURCE_DIR}/SharedPrecompiledHeader.h>)
endif()
