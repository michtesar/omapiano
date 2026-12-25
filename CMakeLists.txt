cmake_minimum_required(VERSION 3.21)
project(omapiano VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 Test)
find_package(PkgConfig REQUIRED)
pkg_check_modules(PIPEWIRE REQUIRED IMPORTED_TARGET libpipewire-0.3)
pkg_check_modules(ALSA REQUIRED IMPORTED_TARGET alsa)

pkg_check_modules(FLUIDSYNTH REQUIRED IMPORTED_TARGET fluidsynth)

# The sound engine knows nothing of Qt, so the tools and its tests build fast.
set(engine_sources src/engine.cpp src/effects.cpp)
add_library(omapiano_engine STATIC ${engine_sources})
set_target_properties(omapiano_engine PROPERTIES AUTOMOC OFF)
target_include_directories(omapiano_engine PUBLIC src)
target_link_libraries(omapiano_engine PUBLIC PkgConfig::FLUIDSYNTH)
target_compile_options(omapiano_engine PRIVATE -O3 -Wall -Wextra)

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB omapiano_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM omapiano_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
foreach(source ${engine_sources})
  list(REMOVE_ITEM omapiano_sources ${CMAKE_SOURCE_DIR}/${source})
endforeach()
add_library(omapiano_core STATIC ${omapiano_sources})
target_include_directories(omapiano_core PUBLIC src)
target_link_libraries(omapiano_core PUBLIC
  omapiano_engine PkgConfig::PIPEWIRE PkgConfig::ALSA
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2)
target_compile_definitions(omapiano_core PUBLIC OMAPIANO_VERSION="${PROJECT_VERSION}")
target_compile_options(omapiano_core PUBLIC -Wall -Wextra)

add_executable(omapiano src/main.cpp src/resources.qrc)
target_link_libraries(omapiano PRIVATE omapiano_core)

# Renders the engine to a WAV file and times it. Not installed.
add_executable(omapiano-render tools/render.cpp)
set_target_properties(omapiano-render PROPERTIES AUTOMOC OFF)
target_link_libraries(omapiano-render PRIVATE omapiano_engine)

# Shrinks the downloaded piano; bin/get-piano runs it.
add_executable(slim-piano tools/slim-piano.cpp)
set_target_properties(slim-piano PROPERTIES AUTOMOC OFF)
target_compile_options(slim-piano PRIVATE -Wall -Wextra)

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(omapiano_tests tests/omapiano_tests.cpp src/resources.qrc)
target_link_libraries(omapiano_tests PRIVATE omapiano_core Qt6::Test)
add_test(NAME omapiano_tests COMMAND omapiano_tests)
set_tests_properties(omapiano_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)
add_executable(engine_tests tests/engine_tests.cpp)
target_link_libraries(engine_tests PRIVATE omapiano_engine Qt6::Test)
add_test(NAME engine_tests COMMAND engine_tests)

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS omapiano RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/omapiano.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES share/omapiano.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/omapiano)
