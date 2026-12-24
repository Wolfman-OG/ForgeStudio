cmake_minimum_required(VERSION 3.24)
project(ForgeStudio VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Widgets)
set(CMAKE_AUTOMOC ON)
include(GNUInstallDirs)

add_library(forgestudio_core STATIC src/core/app_options.cpp)
target_include_directories(forgestudio_core PUBLIC src)
target_link_libraries(forgestudio_core PUBLIC Qt6::Core)

add_executable(forgestudio
    src/main.cpp
    src/ui/main_window.cpp
)
target_link_libraries(forgestudio PRIVATE forgestudio_core Qt6::Widgets)
target_compile_definitions(forgestudio PRIVATE FORGESTUDIO_VERSION="${PROJECT_VERSION}")

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(forgestudio_core PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(forgestudio PRIVATE -Wall -Wextra -Wpedantic)
endif()

include(CTest)
if(BUILD_TESTING)
    find_package(Qt6 6.4 REQUIRED COMPONENTS Test)
    add_executable(test_app_options tests/test_app_options.cpp)
    target_link_libraries(test_app_options PRIVATE forgestudio_core Qt6::Test)
    add_test(NAME app_options COMMAND test_app_options)
endif()

install(TARGETS forgestudio RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

if(UNIX AND NOT APPLE)
    install(FILES packaging/linux/forgestudio.desktop
            DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES LICENSE README.md
            DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/forgestudio)
    include(packaging/linux/CPackLinux.cmake)
endif()
