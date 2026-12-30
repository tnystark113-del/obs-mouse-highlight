cmake_minimum_required(VERSION 3.16)

project(obs-mouse-highlight VERSION 1.3.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)

option(ENABLE_QT "Build the Qt 6 control dock (requires Qt 6 matching OBS)" ON)

# -----------------------------------------------------------------------------
# OBS SDK
#
# OBS_SDK_DIR must contain:
#   include/   libobs headers (obs.h, util/, graphics/ ...), obs-frontend-api.h,
#              and obsconfig.h
#   lib/       obs.lib + obs-frontend-api.lib   (MSVC)
#              libobs.a + libobs-frontend-api.a (MinGW)
# scripts/make-sdk.ps1 builds exactly that from an official OBS release.
# -----------------------------------------------------------------------------
set(OBS_SDK_DIR "" CACHE PATH "Folder with include/ and lib/ of the OBS SDK")

if(NOT OBS_SDK_DIR)
  message(FATAL_ERROR "Set -DOBS_SDK_DIR=<path>. Create it with scripts/make-sdk.ps1 (see README).")
endif()

foreach(_name obs obs-frontend-api)
  find_library(_lib_${_name} NAMES ${_name} lib${_name} PATHS "${OBS_SDK_DIR}/lib" NO_DEFAULT_PATH)
  if(NOT _lib_${_name})
    message(FATAL_ERROR "Could not find ${_name} import library in ${OBS_SDK_DIR}/lib")
  endif()
  add_library(OBS::${_name} UNKNOWN IMPORTED)
  set_target_properties(OBS::${_name} PROPERTIES
    IMPORTED_LOCATION "${_lib_${_name}}"
    INTERFACE_INCLUDE_DIRECTORIES "${OBS_SDK_DIR}/include")
endforeach()

# -----------------------------------------------------------------------------
add_library(${PROJECT_NAME} MODULE
  src/plugin-main.cpp
  src/actions/actions.cpp
  src/actions/frontend_init.cpp
  src/audio/click_sound_source.cpp
  src/config/presets.cpp
  src/desktop/desktop_overlay.cpp
  src/desktop/desktop_renderer.cpp
  src/engine/highlight_engine.cpp
  src/filter/highlight_filter.cpp
  src/input/input_service.cpp
  src/overlay/overlay_source.cpp
  src/render/annotation.cpp
  src/render/osd_text.cpp
  src/render/ripple_pool.cpp
  src/render/spotlight.cpp
  src/util/key_labels.cpp
  src/util/monitors.cpp
  src/ui/dock.cpp
  src/ui/settings_model.cpp
  src/ui/settings_window.cpp
  src/module.def)

target_compile_definitions(${PROJECT_NAME} PRIVATE
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00
  PLUGIN_VERSION="${PROJECT_VERSION}")

target_link_libraries(${PROJECT_NAME} PRIVATE
  OBS::obs OBS::obs-frontend-api gdiplus ole32 shell32 user32 gdi32 comdlg32)

if(ENABLE_QT)
  find_package(Qt6 REQUIRED COMPONENTS Widgets)
  target_compile_definitions(${PROJECT_NAME} PRIVATE MH_WITH_QT)
  target_link_libraries(${PROJECT_NAME} PRIVATE Qt6::Widgets)
endif()

if(MSVC)
  target_compile_options(${PROJECT_NAME} PRIVATE /W4 /wd4100 /utf-8)
else()
  target_compile_options(${PROJECT_NAME} PRIVATE -Wall -Wextra -Wno-unused-parameter)
  if(MINGW)
    # Self-contained DLL: do not depend on the MinGW runtime being installed.
    target_link_options(${PROJECT_NAME} PRIVATE -static -static-libgcc -static-libstdc++)
  endif()
endif()

set_target_properties(${PROJECT_NAME} PROPERTIES PREFIX "")

# -----------------------------------------------------------------------------
# Install layouts
#   <prefix>/obs-33/obs-mouse-highlight/            OBS 33+ plugin folder layout
#   <prefix>/legacy/obs-plugins/64bit/              OBS 32 (and 33 legacy) layout
#   <prefix>/legacy/data/obs-plugins/obs-mouse-highlight/
# -----------------------------------------------------------------------------
install(TARGETS ${PROJECT_NAME}
        RUNTIME DESTINATION obs-33/${PROJECT_NAME} COMPONENT obs33
        LIBRARY DESTINATION obs-33/${PROJECT_NAME} COMPONENT obs33)
install(DIRECTORY data/ DESTINATION obs-33/${PROJECT_NAME}/data COMPONENT obs33)

install(TARGETS ${PROJECT_NAME}
        RUNTIME DESTINATION legacy/obs-plugins/64bit COMPONENT legacy
        LIBRARY DESTINATION legacy/obs-plugins/64bit COMPONENT legacy)
install(DIRECTORY data/ DESTINATION legacy/data/obs-plugins/${PROJECT_NAME} COMPONENT legacy)
