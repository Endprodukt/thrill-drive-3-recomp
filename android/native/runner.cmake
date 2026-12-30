# Included at the end of PS2Recomp's ps2xRuntime/CMakeLists.txt: the game's own modules on Android. They use the Linux
# build's answers to the Windows calls (linux/), with this folder's start, window and touch screen.
get_filename_component(TD3_ROOT "${TD3_ANDROID_DIR}/.." ABSOLUTE)
set(TD3_ANDROID_FILES "${TD3_ANDROID_DIR}/native/start.cpp" "${TD3_ANDROID_DIR}/native/touch.cpp" "${TD3_ANDROID_DIR}/native/window.cpp")
foreach(name base host input keys net resources)
    list(APPEND TD3_ANDROID_FILES "${TD3_ROOT}/linux/${name}.cpp")
endforeach()
target_sources(ps2EntryRunner PRIVATE ${TD3_ANDROID_FILES})
set_source_files_properties(${TD3_ANDROID_FILES} PROPERTIES SKIP_UNITY_BUILD_INCLUSION TRUE SKIP_PRECOMPILE_HEADERS TRUE)
set_source_files_properties("${TD3_ANDROID_DIR}/native/touch.cpp" PROPERTIES COMPILE_OPTIONS "-Wno-macro-redefined")
target_include_directories(ps2EntryRunner PRIVATE "${TD3_ANDROID_DIR}/native" "${TD3_ANDROID_DIR}/native/include" "${TD3_ROOT}/linux" "${TD3_ROOT}/linux/win32" "${libwebp_SOURCE_DIR}/src")
set_property(SOURCE ${RUNNER_MODULE_FILES} APPEND PROPERTY COMPILE_OPTIONS -Wno-c++11-narrowing)
# Java calls SDL_main; SDL's header gives main() that name.
set_source_files_properties(${RUNNER_MAIN_CPP} ${ROOT_MAIN_CPP} PROPERTIES SKIP_UNITY_BUILD_INCLUSION TRUE COMPILE_OPTIONS "-include;SDL3/SDL_main.h")
target_compile_definitions(ps2EntryRunner PRIVATE TD3_SRC_DIR="${TD3_ROOT}/src" TD3_WEBP)
target_link_libraries(ps2EntryRunner PRIVATE SDL3::SDL3 webpdecoder ${CMAKE_DL_LIBS})
# (#pragma comment(lib, ...) names Windows libraries)
target_link_options(ps2EntryRunner PRIVATE -Wl,--no-dependent-libraries)
