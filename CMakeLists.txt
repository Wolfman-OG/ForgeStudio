cmake_minimum_required(VERSION 3.22)
project(ForgeStudio VERSION 0.17.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 6.2 REQUIRED COMPONENTS Core Network Widgets)
if(UNIX AND NOT APPLE)
    find_package(Vulkan REQUIRED)
    set(FORGESTUDIO_VULKAN Vulkan::Vulkan)
    set(FORGESTUDIO_WORKSPACE src/core/workspace_posix.cpp)
else()
    # Only the headers: Windows loads vulkan-1.dll at run time and macOS has no Vulkan.
    include(FetchContent)
    FetchContent_Declare(vulkan_headers
        GIT_REPOSITORY https://github.com/KhronosGroup/Vulkan-Headers.git
        GIT_TAG v1.3.296
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(vulkan_headers)
    set(FORGESTUDIO_VULKAN Vulkan::Headers)
    if(WIN32)
        set(FORGESTUDIO_WORKSPACE src/core/workspace_win.cpp)
    else()
        set(FORGESTUDIO_WORKSPACE src/core/workspace_posix.cpp)
    endif()
endif()
if(MSVC)
    add_compile_options(/utf-8)
    add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
set(CMAKE_AUTOMOC ON)
include(GNUInstallDirs)

add_library(forgestudio_core STATIC
    src/core/agent.cpp
    src/core/app_options.cpp
    src/core/chat_stream.cpp
    src/core/diff.cpp
    src/core/tools.cpp
    src/core/downloader.cpp
    src/core/hub.cpp
    src/core/locate.cpp
    src/core/manifest.cpp
    src/core/models.cpp
    src/core/programs.cpp
    src/core/provider.cpp
    src/core/runner.cpp
    src/core/server.cpp
    src/core/settings.cpp
    src/core/workspace.cpp
    ${FORGESTUDIO_WORKSPACE}
    src/core/process_group.cpp
    src/core/mcp_client.cpp
    src/core/mcp_tools.cpp
    src/core/runtime.cpp
    src/core/gpu_vulkan.cpp
    src/core/hardware.cpp
)
target_include_directories(forgestudio_core PUBLIC src)
target_link_libraries(forgestudio_core PUBLIC Qt6::Core Qt6::Network ${FORGESTUDIO_VULKAN})

add_library(forgestudio_ui STATIC
    src/ui/chat_panel.cpp
    src/ui/hub_dialog.cpp
    src/ui/main_window.cpp
    src/ui/model_panel.cpp
    src/ui/models_dialog.cpp
    src/ui/online_dialog.cpp
    src/ui/review_panel.cpp
    src/ui/server_panel.cpp
    src/ui/settings_dialog.cpp
    src/ui/theme.cpp
)
target_link_libraries(forgestudio_ui PUBLIC forgestudio_core Qt6::Widgets)
file(GLOB help_images CONFIGURE_DEPENDS RELATIVE ${PROJECT_SOURCE_DIR} help/*.png)

add_executable(forgestudio
    src/main.cpp
    src/ask.cpp
)
qt_add_resources(forgestudio "config"
    PREFIX "/"
    FILES config/llama_runtime.json config/models.json HELP.md ${help_images}
)
target_link_libraries(forgestudio PRIVATE forgestudio_ui)
target_compile_definitions(forgestudio PRIVATE FORGESTUDIO_VERSION="${PROJECT_VERSION}")

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(forgestudio_core PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(forgestudio_ui PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(forgestudio PRIVATE -Wall -Wextra -Wpedantic)
endif()

include(CTest)
if(BUILD_TESTING)
    find_package(Qt6 6.2 REQUIRED COMPONENTS Test)
    add_executable(test_app_options tests/test_app_options.cpp)
    target_link_libraries(test_app_options PRIVATE forgestudio_core Qt6::Test)
    add_test(NAME app_options COMMAND test_app_options)

    add_executable(test_hardware tests/test_hardware.cpp)
    target_link_libraries(test_hardware PRIVATE forgestudio_core Qt6::Test)
    add_test(NAME hardware COMMAND test_hardware)

    add_executable(test_runtime tests/test_runtime.cpp)
    target_link_libraries(test_runtime PRIVATE forgestudio_core Qt6::Test)
    target_compile_definitions(test_runtime PRIVATE SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    add_test(NAME runtime COMMAND test_runtime)

    add_executable(test_server tests/test_server.cpp)
    target_link_libraries(test_server PRIVATE forgestudio_core Qt6::Test)
    target_compile_definitions(test_server PRIVATE SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    add_test(NAME server COMMAND test_server)

    add_executable(test_workspace tests/test_workspace.cpp)
    target_link_libraries(test_workspace PRIVATE forgestudio_core Qt6::Test)
    add_test(NAME workspace COMMAND test_workspace)

    add_executable(test_agent tests/test_agent.cpp)
    target_link_libraries(test_agent PRIVATE forgestudio_core Qt6::Test)
    add_test(NAME agent COMMAND test_agent)

    add_executable(test_programs tests/test_programs.cpp)
    target_link_libraries(test_programs PRIVATE forgestudio_core Qt6::Test)
    add_test(NAME programs COMMAND test_programs)

    add_executable(test_mcp tests/test_mcp.cpp)
    target_link_libraries(test_mcp PRIVATE forgestudio_core Qt6::Test)
    target_compile_definitions(test_mcp PRIVATE SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    add_test(NAME mcp COMMAND test_mcp)

    add_executable(test_hub tests/test_hub.cpp)
    target_link_libraries(test_hub PRIVATE forgestudio_ui Qt6::Test)
    add_test(NAME hub COMMAND test_hub)
    set_tests_properties(hub PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

    add_executable(test_ui tests/test_ui.cpp)
    target_link_libraries(test_ui PRIVATE forgestudio_ui Qt6::Test)
    qt_add_resources(test_ui "guide" PREFIX "/" FILES HELP.md ${help_images})
    target_compile_definitions(test_ui PRIVATE SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    add_test(NAME ui COMMAND test_ui)
    set_tests_properties(ui PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)
endif()

set_target_properties(forgestudio PROPERTIES
    WIN32_EXECUTABLE ON
    MACOSX_BUNDLE ON
    MACOSX_BUNDLE_BUNDLE_NAME ForgeStudio
    MACOSX_BUNDLE_GUI_IDENTIFIER io.github.wolfman-og.forgestudio
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION})

if(WIN32)
    # The C++ runtime DLLs go next to the program, so no separate redistributable is needed.
    set(CMAKE_INSTALL_UCRT_LIBRARIES FALSE)
    include(InstallRequiredSystemLibraries)
endif()

install(TARGETS forgestudio
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    BUNDLE DESTINATION .)

if(UNIX AND NOT APPLE)
    install(FILES packaging/linux/forgestudio.desktop
            DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES packaging/linux/forgestudio.svg
            DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
    install(FILES LICENSE README.md HELP.md
            DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/forgestudio)
    install(DIRECTORY help DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/forgestudio)
    include(packaging/linux/CPackLinux.cmake)
endif()
