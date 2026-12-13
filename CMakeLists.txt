cmake_minimum_required(VERSION 3.22)
# cmake_policy(SET CMP0076 OLD)

# CMP0169 (CMake 3.30+) deprecates FetchContent_Populate() with declared
# details, which CMake 4 rejects. Use FetchContent_MakeAvailable() when the
# policy exists; older CMake keeps the same behavior without the policy.
if(POLICY CMP0169)
  cmake_policy(SET CMP0169 NEW)
endif()

set(FLAMESHOT_VERSION 0.1.5)

# SlickShot (standalone fork of Flameshot)
set(GIT_API_URL "https://api.github.com/repos/khentmoba/slickshot/releases/latest")

project(
  flameshot
  VERSION ${FLAMESHOT_VERSION}
  LANGUAGES CXX)
set(PROJECT_NAME_CAPITALIZED "SlickShot")

include(FetchContent)
#Must be set before fetching external content!
#QT_DEFAULT_MAJOR_VERSION used by QHotkey
set(QT_DEFAULT_MAJOR_VERSION 6 CACHE STRING "")
#QT_VERSION_MAJOR used by Flameshot and QtColorWidgets
set(QT_VERSION_MAJOR 6 CACHE STRING "")
#BUILD_SHARED_LIBS used by QHotkey and QtColorWidgets
option(BUILD_SHARED_LIBS OFF)
#QHOTKEY_INSTALL used by QHotkey; must be disabled on Windows
if(WIN32)
set(QHOTKEY_INSTALL OFF CACHE BOOL "qHotkey install")
endif()

#Needed due to linker error with QtColorWidget
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# Control Flow Guard. Both flags are required: /guard:cf instruments the code,
# /GUARD:CF marks the image. Above add_subdirectory() so vendored targets get it too.
if(MSVC)
  add_compile_options(/guard:cf)
  add_link_options(/GUARD:CF)
endif()

# Dependency can be fetched via flatpak builder
if(EXISTS "${CMAKE_SOURCE_DIR}/external/Qt-Color-Widgets/CMakeLists.txt")
  add_subdirectory("${CMAKE_SOURCE_DIR}/external/Qt-Color-Widgets" EXCLUDE_FROM_ALL)
else()
  FetchContent_Declare(
    qtColorWidgets
    GIT_REPOSITORY https://gitlab.com/mattbas/Qt-Color-Widgets.git
    GIT_TAG 5d52e907e50dc88cf969b41cea44665ff6c475b1
  )
  FetchContent_MakeAvailable(qtColorWidgets)

  # Workaround for duplicate GUID in the Windows WIX installer. On Windows the
  # vendored dependency used to be added with add_subdirectory(...
  # EXCLUDE_FROM_ALL) so it would not contribute install rules/GUIDs to the
  # package. MakeAvailable adds the subdirectory itself, so restore that effect
  # after population instead of calling the deprecated FetchContent_Populate().
  if(WIN32)
    set_property(DIRECTORY "${qtcolorwidgets_SOURCE_DIR}" PROPERTY EXCLUDE_FROM_ALL TRUE)
    if(TARGET QtColorWidgets)
      set_target_properties(QtColorWidgets PROPERTIES EXCLUDE_FROM_ALL TRUE)
    endif()
  endif()
endif()

# This can be read from ${PROJECT_NAME} after project() is called
if(APPLE)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "Minimum OS X deployment version")
endif()


# Configuration options
set(DEFAULT_USE_PORTABLE_CONFIG FALSE)
if(WIN32)
  set(DEFAULT_USE_PORTABLE_CONFIG TRUE)
  # For Windows RC file.
  add_definitions(-DFLAMESHOT_VERSION_MAJOR=${CMAKE_PROJECT_VERSION_MAJOR})
  add_definitions(-DFLAMESHOT_VERSION_MINOR=${CMAKE_PROJECT_VERSION_MINOR})
  add_definitions(-DFLAMESHOT_VERSION_BUGFIX=${CMAKE_PROJECT_VERSION_PATCH})
  add_definitions(-DFLAMESHOT_VERSION_BUILD=1)
  add_definitions(-DFLAMESHOT_VERSION_STRING="${PROJECT_VERSION}")
elseif(APPLE)
  set(Qt6_DIR "$(brew --prefix qt6)/lib/cmake/Qt6/" CACHE PATH "directory where Qt6Config.cmake exists.")
endif()
set(USE_PORTABLE_CONFIG
  ${DEFAULT_USE_PORTABLE_CONFIG}
  CACHE BOOL "Store config in application folder")
if(USE_PORTABLE_CONFIG)
add_compile_definitions(USE_PORTABLE_CONFIG)
endif()

option(FLAMESHOT_DEBUG_CAPTURE "Enable mode to make debugging easier" OFF)
option(USE_MONOCHROME_ICON "Build using monochrome icon as default" OFF)
option(GENERATE_TS "Regenerate translation source files" OFF)
option(USE_KDSINGLEAPPLICATION "Use KDSingleApplication library" ON)
option(USE_BUNDLED_KDSINGLEAPPLICATION "Use a bundled version of the KDSingleApplication library" ${USE_KDSINGLEAPPLICATION})
option(USE_LAUNCHER_ABSOLUTE_PATH "Use absolute path for the desktop launcher" ON)
option(USE_WAYLAND_CLIPBOARD "USE KF Gui Wayland Clipboard" OFF)
option(DISABLE_UPDATE_CHECKER "Disable check for updates" OFF)
option(ENABLE_IMGUR "Enable Imgur Uploader" OFF)

if(ENABLE_IMGUR)
  add_compile_definitions(ENABLE_IMGUR)
endif()

if(DISABLE_UPDATE_CHECKER)
  add_compile_definitions(DISABLE_UPDATE_CHECKER)
endif()

include(cmake/StandardProjectSettings.cmake)

add_library(project_options INTERFACE)
target_compile_features(project_options INTERFACE cxx_std_20)

add_library(project_warnings INTERFACE)

# enable cache system
include(cmake/Cache.cmake)

# standard compiler warnings
include(cmake/CompilerWarnings.cmake)
set_project_warnings(project_warnings)

# sanitizer options if supported by compiler
include(cmake/Sanitizers.cmake)
enable_sanitizers(project_options)

if(USE_KDSINGLEAPPLICATION)
  if(USE_BUNDLED_KDSINGLEAPPLICATION)
    set(KDSingleApplication_EXAMPLES OFF CACHE BOOL "Don't build the examples")
    set(KDSingleApplication_STATIC ON CACHE BOOL "Build static versions of the libraries")

    # Check if KDSingleApplication is available locally
    if(EXISTS "${CMAKE_SOURCE_DIR}/external/KDSingleApplication/CMakeLists.txt")
      add_subdirectory("${CMAKE_SOURCE_DIR}/external/KDSingleApplication" EXCLUDE_FROM_ALL)
    else()
      FetchContent_Declare(
        kdsingleApplication
        GIT_REPOSITORY https://github.com/KDAB/KDSingleApplication.git
        # Audit R8: pinned to the v1.2.1 commit SHA (a movable tag would
        # silently change vendored code on a re-tagged upstream release).
        GIT_TAG af804b1eede9708d1c1ca46fd0e8a0c58a4d1116
      )
      FetchContent_MakeAvailable(kdsingleApplication)

      # Same workaround as QtColorWidgets above: EXCLUDE_FROM_ALL keeps
      # this vendored dependency's install() rules (headers/libs/docs)
      # out of `cmake --install`, so neither the portable ZIP nor a
      # manual install + makensis build stages dev files the release
      # workflow would otherwise have to strip by hand.
      if(WIN32)
        set_property(DIRECTORY "${kdsingleapplication_SOURCE_DIR}" PROPERTY EXCLUDE_FROM_ALL TRUE)
        if(TARGET KDSingleApplication)
          set_target_properties(KDSingleApplication PROPERTIES EXCLUDE_FROM_ALL TRUE)
        endif()
      endif()
    endif()
  else()
    find_package(KDSingleApplication-qt6 REQUIRED)
  endif()
endif()

# allow for static analysis options (include after kdsingleApplication because
# of potential conflict if ENABLE_QT_DEPRECATION_CHECK is used)
include(cmake/StaticAnalyzers.cmake)

# ToDo: Check if this is used anywhere
option(BUILD_STATIC_LIBS ON)

if(WIN32 OR APPLE)
  FetchContent_Declare(
    qHotKey
    GIT_REPOSITORY https://github.com/flameshot-org/QHotkey
    # Pinned (was floating `master`): keep builds reproducible and immune
    # to silent upstream breakage, like the other two FetchContent deps.
    GIT_TAG d7063877c14d5ae2b489dc70bbe02e76a43bf38b
  )
  FetchContent_MakeAvailable(QHotKey)
endif()

add_subdirectory(src)

include(CTest)
if(BUILD_TESTING)
  add_subdirectory(tests)
endif()

# CPack
set(CPACK_PACKAGE_VENDOR "khentmoba")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Powerful yet simple to use screenshot software.")
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/khentmoba/slickshot")
set(CPACK_PACKAGE_CONTACT "SlickShot developers <https://github.com/khentmoba/slickshot/issues>")
set(CPACK_PACKAGE_ICON "${CMAKE_SOURCE_DIR}/data/img/app/slickshot.svg") # TODO: Can any generator make
# use of this?
set(CPACK_PACKAGE_DESCRIPTION_FILE "${CMAKE_SOURCE_DIR}/README.md") # TODO: Where is this used? Do we need a better
# source?

if(WIN32)
  # Include all dynamically linked runtime libraries such as MSVCRxxx.dll
  include(InstallRequiredSystemLibraries)

  # The portable zip is the only CPack output. The installer is built from the
  # install tree by packaging/win-installer/SlickShot.nsi.
  set(CPACK_PACKAGE_FILE_NAME "${PROJECT_NAME}-${PROJECT_VERSION}-win64")
  set(CPACK_GENERATOR ZIP)
elseif(APPLE)
  set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY 0)
  set(CPACK_PACKAGE_FILE_NAME "${PROJECT_NAME}-${PROJECT_VERSION}-osx")
  set(CPACK_GENERATOR ZIP)
else()
  set(CPACK_PACKAGE_FILE_NAME "${PROJECT_NAME}-${PROJECT_VERSION}-linux")
  set(CPACK_GENERATOR TGZ)
  set(CPACK_SOURCE_GENERATOR TGZ)
endif()

include(CPack)
