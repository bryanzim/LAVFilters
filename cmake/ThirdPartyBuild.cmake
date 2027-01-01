# Native Windows builds of the FFmpeg extras: zlib, bzip2, Speex, OpenCORE AMR,
# dav1d, and libxml2. GnuTLS and its MinGW stack stay out; FFmpeg uses Schannel.

find_program(LAV_MESON NAMES meson meson.exe
    HINTS
        "$ENV{APPDATA}/Python/Python315/Scripts"
        "$ENV{APPDATA}/Python/Python314/Scripts"
        "$ENV{APPDATA}/Python/Python313/Scripts"
        "$ENV{LOCALAPPDATA}/Python/pythoncore-3.15-64/Scripts")
find_program(LAV_NINJA NAMES ninja ninja.exe
    HINTS
        "$ENV{APPDATA}/Python/Python315/Scripts"
        "$ENV{APPDATA}/Python/Python314/Scripts"
        "$ENV{APPDATA}/Python/Python313/Scripts"
        "$ENV{LOCALAPPDATA}/Python/pythoncore-3.15-64/Scripts")
if(NOT LAV_MESON OR NOT LAV_NINJA)
    message(FATAL_ERROR
        "meson and ninja were not found. Install them with: python -m pip install meson ninja")
endif()
cmake_path(GET LAV_MESON PARENT_PATH LAV_MESON_BIN)
cmake_path(GET LAV_NINJA PARENT_PATH LAV_NINJA_BIN)
message(STATUS "Third-party Meson: ${LAV_MESON}")
message(STATUS "Third-party Ninja: ${LAV_NINJA}")

function(lav_add_thirdparty compiler vc_arch)
    set(prefix "${CMAKE_BINARY_DIR}/thirdparty/${compiler}-${vc_arch}")
    set(build_dir "${CMAKE_BINARY_DIR}/thirdparty-build/${compiler}-${vc_arch}")
    file(MAKE_DIRECTORY "${build_dir}")

    set(llvm_path "")
    if(compiler STREQUAL "clang")
        set(llvm_path "set \"PATH=${LAV_LLVM_BIN};%PATH%\"\n")
    endif()
    set(bash_line "\"${LAV_MSYS_BASH}\" --noprofile --norc \"${CMAKE_SOURCE_DIR}/cmake/build_thirdparty_variant.sh\" ${compiler} ${vc_arch} \"${build_dir}\" \"${prefix}\" \"${CMAKE_SOURCE_DIR}\"")

    set(cmd_file "${build_dir}/build.cmd")
    file(WRITE "${cmd_file}"
"@echo off
call \"${LAV_VCVARSALL}\" ${vc_arch} || exit /b 1
set \"PATH=${LAV_MESON_BIN};${LAV_NINJA_BIN};${LAV_NASM_DIR};%PATH%;${LAV_MSYS_BIN}\"
${llvm_path}${bash_line}
exit /b %ERRORLEVEL%
")

    add_custom_target(thirdparty-${compiler}-${vc_arch}
        COMMAND cmd /c "${cmd_file}"
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        COMMENT "Building native third-party libraries ${compiler} ${vc_arch}"
        USES_TERMINAL
        VERBATIM)

    set(LAV_THIRDPARTY_${compiler}_${vc_arch}_PREFIX "${prefix}" PARENT_SCOPE)
endfunction()

lav_add_thirdparty(msvc  x86)
lav_add_thirdparty(msvc  x64)
lav_add_thirdparty(clang x86)
lav_add_thirdparty(clang x64)

add_custom_target(thirdparty-all
    DEPENDS thirdparty-msvc-x86 thirdparty-msvc-x64 thirdparty-clang-x86 thirdparty-clang-x64)
