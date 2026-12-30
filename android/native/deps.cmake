# Included by PS2Recomp's ps2xRuntime/CMakeLists.txt in place of its own raylib, ImGui and rlImGui: raylib on SDL3 with
# OpenGL ES 3 (raylib's own Android window has no gamepad API to speak of), and ImGui for the menu.
set(SDL_SHARED ON CACHE BOOL "" FORCE)
set(SDL_STATIC OFF CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_CAMERA OFF CACHE BOOL "" FORCE)
if(NOT EXISTS "${TD3_SDL_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "SDL3's source is missing: ${TD3_SDL_DIR} (tools/android/build.sh or tools/build_android.ps1 fetches it)")
endif()
enable_language(C)
add_subdirectory("${TD3_SDL_DIR}" "${CMAKE_BINARY_DIR}/SDL3")

function(td3_fetch name url tag)
    FetchContent_Declare(${name} GIT_REPOSITORY "${url}" GIT_TAG "${tag}" GIT_SHALLOW TRUE)
    FetchContent_GetProperties(${name})
    if(NOT ${name}_POPULATED)
        FetchContent_Populate(${name})
    endif()
    set(${name}_SOURCE_DIR "${${name}_SOURCE_DIR}" PARENT_SCOPE)
endfunction()

td3_fetch(raylib https://github.com/raysan5/raylib.git 5.5)
add_library(raylib STATIC "${raylib_SOURCE_DIR}/src/rcore.c" "${raylib_SOURCE_DIR}/src/rshapes.c" "${raylib_SOURCE_DIR}/src/rtextures.c"
    "${raylib_SOURCE_DIR}/src/rtext.c" "${raylib_SOURCE_DIR}/src/rmodels.c" "${raylib_SOURCE_DIR}/src/raudio.c" "${raylib_SOURCE_DIR}/src/utils.c")
target_include_directories(raylib PUBLIC "${raylib_SOURCE_DIR}/src" PRIVATE "${TD3_SDL_DIR}/include/SDL3")
# (rcore.c knows OpenGL ES 2 only, whose glDrawBuffers was an extension)
target_compile_definitions(raylib PRIVATE PLATFORM_DESKTOP_SDL _GNU_SOURCE glDrawBuffersEXT=glDrawBuffers PUBLIC GRAPHICS_API_OPENGL_ES3)
target_compile_options(raylib PRIVATE -w -O2 -fno-strict-aliasing)
target_link_libraries(raylib PUBLIC SDL3::SDL3 GLESv3 EGL OpenSLES log android m)

td3_fetch(imgui https://github.com/ocornut/imgui.git v1.92.7-docking)
add_library(imgui STATIC "${imgui_SOURCE_DIR}/imgui.cpp" "${imgui_SOURCE_DIR}/imgui_draw.cpp" "${imgui_SOURCE_DIR}/imgui_tables.cpp"
    "${imgui_SOURCE_DIR}/imgui_widgets.cpp" "${imgui_SOURCE_DIR}/imgui_demo.cpp")
target_include_directories(imgui PUBLIC "${imgui_SOURCE_DIR}")

td3_fetch(rlimgui https://github.com/raylib-extras/rlImGui.git Raylib_5_5)
add_library(rlImGui STATIC "${rlimgui_SOURCE_DIR}/rlImGui.cpp")
target_include_directories(rlImGui PUBLIC "${rlimgui_SOURCE_DIR}")
target_link_libraries(rlImGui PUBLIC raylib imgui)

# WebP pictures in texture packs
foreach(part ANIM_UTILS CWEBP DWEBP GIF2WEBP IMG2WEBP VWEBP WEBPINFO WEBPMUX EXTRAS)
    set(WEBP_BUILD_${part} OFF CACHE BOOL "" FORCE)
endforeach()
td3_fetch(libwebp https://github.com/webmproject/libwebp.git v1.5.0)
add_subdirectory("${libwebp_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/libwebp" EXCLUDE_FROM_ALL)
