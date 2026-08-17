cmake_minimum_required(VERSION 3.16 FATAL_ERROR)

project(dad CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(dad src/main.cpp)
target_include_directories(dad PRIVATE src)

if(WIN32)
    # Native Win32/COM drag source: no external dependencies beyond the
    # system-provided ole32/shell32 libraries, so nothing needs to be
    # installed to build this on Windows.
    target_sources(dad PRIVATE src/backend_win32.cpp)
    target_link_libraries(dad PRIVATE ole32 shell32)
    target_compile_definitions(dad PRIVATE UNICODE _UNICODE)

    set_target_properties(dad PROPERTIES WIN32_EXECUTABLE TRUE)
    if(MSVC)
        # Suppress the console window while still entering via main().
        target_link_options(dad PRIVATE /ENTRY:mainCRTStartup)
    endif()
else()
    # Qt-based drag source, covering Linux (X11/Wayland) and macOS.
    set(CMAKE_INCLUDE_CURRENT_DIR ON)
    set(CMAKE_AUTOMOC ON)

    find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)

    target_sources(dad PRIVATE src/backend_qt.cpp)
    target_link_libraries(dad
        PRIVATE
            Qt6::Core
            Qt6::Gui
            Qt6::Widgets
    )
endif()
