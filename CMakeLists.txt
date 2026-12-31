cmake_minimum_required(VERSION 3.16)
project(expedition VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 6.4 REQUIRED COMPONENTS Widgets Network PrintSupport)
find_package(Qt6 QUIET COMPONENTS DBus GuiPrivate Multimedia Svg)
find_package(PkgConfig QUIET)
include(GNUInstallDirs)

# The windows' look, shared with the other apps of Darwinism.
add_subdirectory(aqua)

# Pages come from an engine behind src/WebEngine.h: WebKit, by way of WebKitGTK
# (every distribution has it, WPE few), and Chromium by way of Qt WebEngine, as a
# module the user can choose. It takes one of them to build the browser.
option(EXPEDITION_CHROMIUM "Build the module for Chromium if Qt WebEngine is there" ON)
if(PkgConfig_FOUND)
    pkg_check_modules(WEBKIT QUIET IMPORTED_TARGET webkit2gtk-4.1>=2.42)
    pkg_check_modules(EXPEDITION_WAYLAND QUIET IMPORTED_TARGET wayland-client)
endif()
# Qt's private headers and Wayland are for DirectSurface.
set(EXPEDITION_WEBKIT OFF)
if(WEBKIT_FOUND AND EXPEDITION_WAYLAND_FOUND AND TARGET Qt6::GuiPrivate)
    set(EXPEDITION_WEBKIT ON)
endif()
if(EXPEDITION_CHROMIUM OR NOT EXPEDITION_WEBKIT)
    find_package(Qt6 QUIET COMPONENTS WebEngineWidgets)
endif()
if(NOT EXPEDITION_WEBKIT AND NOT TARGET Qt6::WebEngineWidgets)
    message(FATAL_ERROR "No web engine. Install the development files of WebKitGTK (webkit2gtk4.1-devel, webkit2gtk-4.1), Wayland and Qt's private headers.")
endif()

add_executable(darwinism-expedition
    src/main.cpp
    src/Address.cpp
    src/AddressField.cpp
    src/Artwork.cpp
    src/Blocker.cpp
    src/Backdrop.cpp
    src/BrowserWindow.cpp
    src/Danger.cpp
    src/FilterRules.cpp
    src/FirstBookmarks.cpp
    src/FolderMenu.cpp
    src/Icons.cpp
    src/KeptPicture.cpp
    src/Layout.cpp
    src/Library.cpp
    src/Notice.cpp
    src/Panels.cpp
    src/Pictures.cpp
    src/Preferences.cpp
    src/Prompt.cpp
    src/Reader.cpp
    src/Scroller.cpp
    src/Settings.cpp
    src/Sidebar.cpp
    src/Slide.cpp
    src/StartPage.cpp
    src/Strips.cpp
    src/TabGrid.cpp
    src/TabOverview.cpp
    src/TabRow.cpp
    src/WebEngine.cpp)
target_compile_definitions(darwinism-expedition PRIVATE QT_NO_CAST_FROM_ASCII DARWINISM_APPS_VERSION="${PROJECT_VERSION}")
target_compile_options(darwinism-expedition PRIVATE -Wall -Wextra)
# Makes mistakes in here harder to take advantage of.
set_target_properties(darwinism-expedition PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_options(darwinism-expedition PRIVATE -fstack-protector-strong $<$<CONFIG:Release>:-U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=2>)
target_link_options(darwinism-expedition PRIVATE -pie -Wl,-z,relro -Wl,-z,now -Wl,-z,noexecstack)
target_link_libraries(darwinism-expedition PRIVATE darwinism-aqua Qt6::PrintSupport)
qt_add_resources(darwinism-expedition scripts PREFIX / BASE src FILES src/scripts/youtube.js)
qt_add_resources(darwinism-expedition reader PREFIX /reader BASE third_party/readability
    FILES third_party/readability/Readability.js third_party/readability/Readability-readerable.js)
if(EXPEDITION_WEBKIT)
    target_sources(darwinism-expedition PRIVATE src/DirectSurface.cpp src/WebKitBackend.cpp src/WebKitView.cpp)
    target_compile_definitions(darwinism-expedition PRIVATE HAVE_WEBKIT)
    target_link_libraries(darwinism-expedition PRIVATE PkgConfig::WEBKIT Qt6::GuiPrivate PkgConfig::EXPEDITION_WAYLAND ${CMAKE_DL_LIBS})
endif()
set(EXPEDITION_MODULES ${CMAKE_INSTALL_LIBDIR}/expedition)
target_compile_definitions(darwinism-expedition PRIVATE EXPEDITION_MODULES="../${EXPEDITION_MODULES}")
if(TARGET Qt6::WebEngineWidgets)
    # The module uses the browser's own classes, so the program has to offer them.
    set_target_properties(darwinism-expedition PROPERTIES ENABLE_EXPORTS ON)
    add_library(expedition-chromium MODULE src/QtWebBackend.cpp src/RequestRules.cpp)
    set_target_properties(expedition-chromium PROPERTIES PREFIX "")
    target_compile_definitions(expedition-chromium PRIVATE QT_NO_CAST_FROM_ASCII)
    target_compile_options(expedition-chromium PRIVATE -Wall -Wextra -fstack-protector-strong)
    target_include_directories(expedition-chromium PRIVATE aqua/src)
    target_link_libraries(expedition-chromium PRIVATE darwinism-expedition Qt6::WebEngineWidgets Qt6::PrintSupport)
    install(TARGETS expedition-chromium LIBRARY DESTINATION ${EXPEDITION_MODULES})
    message(STATUS "Chromium can be chosen as the engine")
endif()
install(TARGETS darwinism-expedition RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES data/darwinism-expedition.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)

option(BUILD_EXPEDITION_TESTS "Tests of Expedition's address and library code" OFF)
if(BUILD_EXPEDITION_TESTS)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    enable_testing()
    add_executable(expedition-tests tests/test-expedition.cpp src/Address.cpp src/Danger.cpp
        src/FilterRules.cpp src/Library.cpp src/RequestRules.cpp src/Scroller.cpp src/Settings.cpp)
    target_include_directories(expedition-tests PRIVATE src)
    target_link_libraries(expedition-tests PRIVATE Qt6::Gui Qt6::Network Qt6::Test)
    add_test(NAME expedition-tests COMMAND expedition-tests)
endif()
