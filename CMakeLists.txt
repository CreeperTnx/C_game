cmake_minimum_required(VERSION 3.16)

project(cgui VERSION 0.1.0 LANGUAGES C)

add_library(cgui STATIC)
target_compile_features(cgui PUBLIC c_std_99)
target_include_directories(
    cgui
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

if(WIN32)
    target_sources(cgui PRIVATE src/cgui_win32.c)
    target_compile_definitions(cgui PRIVATE UNICODE _UNICODE _WIN32_WINNT=0x0601)
    target_link_libraries(cgui PRIVATE user32 gdi32)
elseif(APPLE)
    enable_language(OBJC)
    find_library(COCOA_FRAMEWORK Cocoa REQUIRED)
    target_sources(cgui PRIVATE src/cgui_cocoa.m)
    target_link_libraries(cgui PRIVATE "${COCOA_FRAMEWORK}")
elseif(UNIX)
    find_package(X11 REQUIRED)
    target_sources(cgui PRIVATE src/cgui_x11.c)
    target_link_libraries(cgui PRIVATE X11::X11)
else()
    message(FATAL_ERROR "CGUI supports Windows, Linux, and macOS")
endif()

if(MSVC)
    target_compile_options(cgui PRIVATE /W4)
else()
    target_compile_options(cgui PRIVATE -Wall -Wextra -Wpedantic)
endif()

option(CGUI_BUILD_EXAMPLE "Build the CGUI example application" ON)
if(CGUI_BUILD_EXAMPLE)
    add_executable(cgui_demo examples/demo.c)
    target_link_libraries(cgui_demo PRIVATE cgui)
    if(MSVC)
        target_compile_options(cgui_demo PRIVATE /W4)
    else()
        target_compile_options(cgui_demo PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endif()

include(GNUInstallDirs)
install(TARGETS cgui ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
install(FILES include/cgui.h DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
