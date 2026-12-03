cmake_minimum_required(VERSION 3.25)
project(kwin-effect-smoke LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(QT_DEFAULT_MAJOR_VERSION 6)

find_package(ECM REQUIRED NO_MODULE)
list(APPEND CMAKE_MODULE_PATH ${ECM_MODULE_PATH})
set(QT_MAJOR_VERSION 6)
include(KDEInstallDirs6)
find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets DBus Quick)
find_package(KF6 REQUIRED COMPONENTS CoreAddons Config)
find_package(KWin REQUIRED)

set(SHADER_DIR ${CMAKE_CURRENT_SOURCE_DIR}/shaders)
file(GLOB SHADER_FILES ${SHADER_DIR}/*)
add_custom_command(
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/smoke_shaders_generated.hpp
    COMMAND ${CMAKE_COMMAND} -DSOURCE_DIR=${SHADER_DIR}
            -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/smoke_shaders_generated.hpp
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_shaders.cmake
    DEPENDS ${SHADER_FILES} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_shaders.cmake
    VERBATIM)

add_library(kwin_effect_smoke MODULE
    src/smokeeffect.cpp
    src/main.cpp
    src/hyprimate/window/smoke/Smoke.cpp
    src/hyprimate/window/smoke/SmokeTransit.cpp
    src/hyprimate/window/smoke/SmokeMaterial.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/smoke_shaders_generated.hpp)
target_include_directories(kwin_effect_smoke PRIVATE
    src src/hyprimate ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(kwin_effect_smoke PRIVATE KWin::kwin Qt6::Core Qt6::Gui KF6::CoreAddons KF6::ConfigCore)
set_target_properties(kwin_effect_smoke PROPERTIES PREFIX "" OUTPUT_NAME "hyprsmoke")

install(TARGETS kwin_effect_smoke DESTINATION ${KDE_INSTALL_PLUGINDIR}/kwin/effects/plugins)

# System Settings page (Desktop Effects -> Smoke -> configure)
find_package(KF6 REQUIRED COMPONENTS KCMUtils WidgetsAddons)
add_library(kwin_hyprsmoke_config MODULE src/config/smokeconfig.cpp)
target_include_directories(kwin_hyprsmoke_config PRIVATE src)
target_link_libraries(kwin_hyprsmoke_config PRIVATE
    Qt6::Widgets Qt6::DBus KF6::KCMUtils KF6::ConfigCore KF6::CoreAddons KF6::WidgetsAddons)
set_target_properties(kwin_hyprsmoke_config PROPERTIES PREFIX "")
install(TARGETS kwin_hyprsmoke_config DESTINATION ${KDE_INSTALL_PLUGINDIR}/kwin/effects/configs)
