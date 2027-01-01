cmake_minimum_required(VERSION 3.20)
project(wt_freecam LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_library(minhook STATIC
    third_party/minhook/src/buffer.c
    third_party/minhook/src/hook.c
    third_party/minhook/src/trampoline.c
    third_party/minhook/src/hde/hde64.c
)

target_include_directories(minhook PUBLIC third_party/minhook/include)
if(MSVC)
    target_compile_options(minhook PRIVATE /W0)
endif()

add_library(imgui STATIC
    third_party/imgui/imgui.cpp
    third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_tables.cpp
    third_party/imgui/imgui_widgets.cpp
    third_party/imgui/backends/imgui_impl_win32.cpp
    third_party/imgui/backends/imgui_impl_dx11.cpp
    third_party/imgui/backends/imgui_impl_dx12.cpp
)

target_include_directories(imgui PUBLIC
    third_party/imgui
    third_party/imgui/backends
)

if(MSVC)
    target_compile_options(imgui PRIVATE /W0 /EHsc)
    target_compile_definitions(imgui PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
endif()

add_library(wt_freecam_core STATIC
    src/memory_utils.cpp
    src/detour.cpp
    src/resolver.cpp
    src/esp.cpp
    src/admin.cpp
)

target_include_directories(wt_freecam_core PUBLIC src)
target_link_libraries(wt_freecam_core PUBLIC minhook user32)

if(MSVC)
    target_compile_options(wt_freecam_core PRIVATE /W4 /permissive- /EHsc /utf-8)
    target_compile_definitions(wt_freecam_core PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
endif()

add_library(wt_freecam SHARED
    src/ui_widgets.cpp
    src/overlay.cpp
    src/dllmain.cpp
)

target_link_libraries(wt_freecam PRIVATE wt_freecam_core imgui dxgi d3d11 d3d12)

if(MSVC)
    target_compile_options(wt_freecam PRIVATE /W4 /permissive- /EHsc /utf-8)
endif()

add_executable(wt_freecam_tests
    tests/test_freecam_core.cpp
)

target_link_libraries(wt_freecam_tests PRIVATE wt_freecam_core)

if(MSVC)
    target_compile_options(wt_freecam_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
endif()
