cmake_minimum_required(VERSION 3.20)
project(SimInspector LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(IMGUI_DIR "${CMAKE_SOURCE_DIR}/third_party/imgui")

add_library(imgui STATIC
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_demo.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/backends/imgui_impl_win32.cpp
    ${IMGUI_DIR}/backends/imgui_impl_dx11.cpp)
target_include_directories(imgui SYSTEM PUBLIC ${IMGUI_DIR} ${IMGUI_DIR}/backends)
target_link_libraries(imgui PUBLIC d3d11 dxgi d3dcompiler dwmapi)
target_compile_options(imgui PRIVATE /MP)

add_library(common STATIC src/app_window.cpp)
target_include_directories(common PUBLIC src)
target_link_libraries(common PUBLIC imgui)
target_compile_definitions(common PUBLIC UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(common PUBLIC /W4 /utf-8 /permissive- /MP)

add_executable(sim WIN32 src/sim_main.cpp src/scene.cpp)
target_link_libraries(sim PRIVATE common)

# Konsolenprogramm: die Abweichung laeuft in der Konsole mit, das Fenster kommt dazu.
add_executable(inspector src/inspector_main.cpp src/sim_reader.cpp src/poller.cpp
    src/settings.cpp)
target_link_libraries(inspector PRIVATE common winmm)

# Gegen das echte Spiel: gleicher Inspector, andere Datenquelle.
add_executable(rrext src/inspector_main.cpp src/game_reader.cpp src/poller.cpp
    src/settings.cpp)
target_link_libraries(rrext PRIVATE common winmm)
target_compile_definitions(rrext PRIVATE TARGET_GAME)
