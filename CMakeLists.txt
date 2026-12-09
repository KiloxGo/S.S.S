cmake_minimum_required(VERSION 3.25)
project(sss VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if (NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif ()
if (MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options(/utf-8 /permissive- /Zc:__cplusplus $<$<COMPILE_LANGUAGE:C,CXX>:/MP>)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
endif ()

include(cmake/dependencies.cmake)
include(cmake/embed.cmake)

# core: platform clients, knowledge-base sync and storage. No UI.
file(GLOB CORE_SOURCES CONFIGURE_DEPENDS src/core/*.cpp)
add_library(core STATIC ${CORE_SOURCES})
target_include_directories(core PUBLIC src)
target_link_libraries(core PUBLIC ${SSS_CURL} nlohmann_json::nlohmann_json)
target_compile_definitions(core PUBLIC SSS_VERSION="${PROJECT_VERSION}")
if (WIN32)
    target_link_libraries(core PUBLIC crypt32 shell32 ole32)
endif ()
if (MSVC)
    target_compile_options(core PRIVATE /W4)
else ()
    target_compile_options(core PRIVATE -Wall -Wextra)
endif ()

# Agent-facing command line and MCP server.
add_executable(sss-cli src/cli/main.cpp src/cli/Mcp.cpp)
target_link_libraries(sss-cli PRIVATE core)

# Vendored Dear ImGui + FreeType, exactly as b-music builds them.
set(FT ${CMAKE_CURRENT_SOURCE_DIR}/third_party/freetype)
set(FT_SOURCES ${FT}/src/base/ftbase.c ${FT}/src/base/ftbbox.c ${FT}/src/base/ftbitmap.c ${FT}/src/base/ftinit.c
        ${FT}/src/base/ftmm.c ${FT}/src/base/ftsynth.c ${FT}/src/autofit/autofit.c ${FT}/src/gzip/ftgzip.c
        ${FT}/src/sfnt/sfnt.c ${FT}/src/smooth/smooth.c ${FT}/src/truetype/truetype.c)
if (WIN32)
    list(APPEND FT_SOURCES ${FT}/builds/windows/ftsystem.c ${FT}/builds/windows/ftdebug.c)
else ()
    list(APPEND FT_SOURCES ${FT}/src/base/ftsystem.c ${FT}/src/base/ftdebug.c ${FT}/src/cff/cff.c
            ${FT}/src/psaux/psaux.c ${FT}/src/pshinter/pshinter.c ${FT}/src/psnames/psnames.c)
endif ()
add_library(freetype STATIC ${FT_SOURCES})
target_include_directories(freetype PUBLIC ${FT}/include PRIVATE third_party/freetype-config)
target_compile_definitions(freetype PRIVATE FT2_BUILD_LIBRARY "FT_CONFIG_MODULES_H=<sss-ftmodule.h>"
        _CRT_NONSTDC_NO_WARNINGS)

set(IM ${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui)
add_library(imgui STATIC ${IM}/imgui.cpp ${IM}/imgui_draw.cpp ${IM}/imgui_tables.cpp ${IM}/imgui_widgets.cpp
        ${IM}/misc/freetype/imgui_freetype.cpp ${IM}/backends/imgui_impl_opengl3.cpp
        $<IF:$<BOOL:${WIN32}>,${IM}/backends/imgui_impl_win32.cpp,${IM}/backends/imgui_impl_sdl3.cpp>)
target_include_directories(imgui PUBLIC ${IM} ${IM}/backends)
target_compile_definitions(imgui PUBLIC IMGUI_DISABLE_DEMO_WINDOWS IMGUI_DISABLE_DEBUG_TOOLS
        IMGUI_DISABLE_DEFAULT_FONT IMGUI_ENABLE_FREETYPE IMGUI_USE_WCHAR32)
target_link_libraries(imgui PUBLIC freetype)
if (WIN32)
    target_link_libraries(imgui PUBLIC imm32 opengl32)
else ()
    target_link_libraries(imgui PUBLIC ${SSS_SDL})
endif ()

embed_files(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/generated/Fonts.cpp NAMESPACE Fonts FILES
        text assets/fonts/SSTRg.TTF
        icons assets/fonts/lucide.ttf)

# GUI: everything under src/ui and src/app, with one window shell per platform.
file(GLOB UI_SOURCES CONFIGURE_DEPENDS src/app/*.cpp src/ui/*.cpp)
if (WIN32)
    list(FILTER UI_SOURCES EXCLUDE REGEX "/WindowSdl\\.cpp$")
    set(RESOURCES src/app.rc)
else ()
    list(FILTER UI_SOURCES EXCLUDE REGEX "/WindowWin32\\.cpp$")
    set(RESOURCES "")
endif ()
add_executable(sss WIN32 src/main.cpp ${UI_SOURCES} ${RESOURCES} ${CMAKE_CURRENT_BINARY_DIR}/generated/Fonts.cpp)
target_link_libraries(sss PRIVATE core imgui)
if (WIN32)
    target_link_libraries(sss PRIVATE dwmapi uxtheme)
    if (MSVC)
        set_target_properties(sss PROPERTIES LINK_FLAGS "/ENTRY:mainCRTStartup")
    endif ()
elseif (APPLE)
    target_link_libraries(sss PRIVATE "-framework OpenGL")
endif ()
if (MSVC)
    target_compile_options(sss PRIVATE /W3)
endif ()

# The agent skill ships next to the executables; the app can install it into ~/.claude/skills.
add_custom_command(TARGET sss POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/skill $<TARGET_FILE_DIR:sss>/skill)

option(SSS_TESTS "Build core tests" ON)
if (SSS_TESTS)
    enable_testing()
    add_executable(sss-tests tests/tests.cpp)
    target_link_libraries(sss-tests PRIVATE core)
    add_test(NAME core COMMAND sss-tests)
endif ()
