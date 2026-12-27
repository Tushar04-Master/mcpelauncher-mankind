cmake_minimum_required(VERSION 3.0...4.0)

enable_language(C CXX ASM)

# T3.1a (MAN Two) — the project standard is C++20 now.  The root, libjnivm and
# mcpelauncher-core are MAN Two's; the client and libc-shim were pinned back to
# 17 while their C++20 fallout was open — that landed (MAN One, 2026-12-27), so
# the whole tree builds as C++20 again.
set(CMAKE_CXX_STANDARD 20)

# C++20 makes CMake scan the sources for modules, which needs the
# clang-scan-deps binary.  This project uses no modules, and a toolchain
# without the scanner (zig's C++ driver here) cannot build the tree at all
# when the scan is on, so keep it off unless the binary is actually there.
if(NOT DEFINED CMAKE_CXX_SCAN_FOR_MODULES AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    find_program(MANKIND_CLANG_SCAN_DEPS clang-scan-deps)
    if(NOT MANKIND_CLANG_SCAN_DEPS)
        set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
    endif()
endif()

set(IS_64BIT FALSE)
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(IS_64BIT TRUE)
endif()

set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fno-delete-null-pointer-checks")

set(CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)

string(TIMESTAMP BUILD_TIMESTAMP "%Y%m%d-%H%M%S" UTC)

set(IS_ARM_BUILD FALSE)
set(IS_ARMHF_BUILD FALSE)
if(${CMAKE_SYSTEM_PROCESSOR} MATCHES "arm" OR ${CMAKE_SYSTEM_PROCESSOR} MATCHES "aarch64")
    set(IS_ARM_BUILD TRUE)
    set(IS_ARMHF_BUILD TRUE)
elseif(BUILD_X86)
    set(CMAKE_ASM_FLAGS "${CMAKE_ASM_FLAGS} -m32")
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -m32")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -m32")
    if(APPLE)
        set(CMAKE_LIBRARY_ARCHITECTURE "i386-apple-darwin")
        set(CMAKE_CXX_COMPILER_TARGET "i686-apple-darwin")
    else()
        set(CMAKE_LIBRARY_ARCHITECTURE "i386-linux-gnu")
        set(CMAKE_CXX_COMPILER_TARGET "i686-linux-gnu")
    endif()
endif()

# T3.1c (Linux half, MAN Two) — Clang + ThinLTO and an x86-64-v2 baseline.
# MAN One owns the macOS half.  This extends T1.1c's LTO flag: ThinLTO when the
# compiler is clang (or -flto with gcc), and -march=x86-64-v2 when the target is
# a 64-bit x86 Linux build.  x86-64-v2 needs a Nehalem / Bulldozer (or newer)
# CPU — older x86-64 chips would hit SIGILL, so packagers for such machines
# configure with -DMANKIND_LTO=OFF.
# A flag is appended only once, so re-running the configure cannot duplicate it.
option(MANKIND_LTO "Build with ThinLTO and an x86-64-v2 baseline where the compiler and the target support it" ON)
if(MANKIND_LTO)
    set(MANKIND_LTO_FLAGS "")
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        set(MANKIND_LTO_FLAGS "-flto=thin")
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU")
        set(MANKIND_LTO_FLAGS "-flto")
    endif()
    if(NOT MANKIND_LTO_FLAGS STREQUAL "")
        foreach(flag ${MANKIND_LTO_FLAGS})
            string(FIND "${CMAKE_C_FLAGS}" "${flag}" pos_c)
            if(pos_c EQUAL -1)
                set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} ${flag}")
            endif()
            string(FIND "${CMAKE_CXX_FLAGS}" "${flag}" pos_cxx)
            if(pos_cxx EQUAL -1)
                set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} ${flag}")
            endif()
            string(FIND "${CMAKE_EXE_LINKER_FLAGS}" "${flag}" pos_exe)
            if(pos_exe EQUAL -1)
                set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} ${flag}")
            endif()
            string(FIND "${CMAKE_SHARED_LINKER_FLAGS}" "${flag}" pos_shared)
            if(pos_shared EQUAL -1)
                set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} ${flag}")
            endif()
        endforeach()
    endif()
    # T1.1c (macOS half, MAN One): the Apple Silicon baseline ISA. Every
    # Apple Silicon chip is M1 or newer, so -mcpu=apple-m1 is a safe baseline
    # for arm64 macOS builds; it is gated behind MANKIND_LTO like the Linux
    # march flag, so generic builds (-DMANKIND_LTO=OFF) stay portable. Intel
    # macOS (-m32 paths, x86_64) is never touched.
    if(NOT BUILD_X86 AND APPLE AND IS_ARM_BUILD)
        include(CheckCXXCompilerFlag)
        check_cxx_compiler_flag("-mcpu=apple-m1" HAVE_MCPU_APPLE_M1)
        if(HAVE_MCPU_APPLE_M1)
            foreach(flag_var CMAKE_C_FLAGS CMAKE_CXX_FLAGS)
                string(FIND "${${flag_var}}" "-mcpu=apple-m1" pos)
                if(pos EQUAL -1)
                    set(${flag_var} "${${flag_var}} -mcpu=apple-m1")
                endif()
            endforeach()
            message(STATUS "MANKIND_LTO: -mcpu=apple-m1 baseline enabled for arm64 macOS")
        endif()
    endif()

    # The Linux baseline ISA only applies to a 64-bit x86 Linux build; never to
    # the -m32 path above, to arm builds, or to macOS (handled above).
    if(NOT BUILD_X86 AND NOT IS_ARM_BUILD AND NOT APPLE AND IS_64BIT
            AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$")
        include(CheckCXXCompilerFlag)
        # The standard spelling of the x86-64-v2 baseline.  Zig spells the same
        # target with underscores, so try that spelling too when the compiler
        # rejects the standard one (zig is used as the C/C++ compiler here).
        set(MANKIND_MARCH_FLAG "")
        check_cxx_compiler_flag("-march=x86-64-v2" HAVE_MARCH_X86_64_V2)
        if(HAVE_MARCH_X86_64_V2)
            set(MANKIND_MARCH_FLAG "-march=x86-64-v2")
        else()
            check_cxx_compiler_flag("-march=x86_64_v2" HAVE_MARCH_X86_64_V2_ZIG)
            if(HAVE_MARCH_X86_64_V2_ZIG)
                set(MANKIND_MARCH_FLAG "-march=x86_64_v2")
            endif()
        endif()
        if(NOT MANKIND_MARCH_FLAG STREQUAL "")
            string(FIND "${CMAKE_C_FLAGS}" "${MANKIND_MARCH_FLAG}" pos_c)
            if(pos_c EQUAL -1)
                set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} ${MANKIND_MARCH_FLAG}")
            endif()
            string(FIND "${CMAKE_CXX_FLAGS}" "${MANKIND_MARCH_FLAG}" pos_cxx)
            if(pos_cxx EQUAL -1)
                set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} ${MANKIND_MARCH_FLAG}")
            endif()
            message(STATUS "MANKIND_LTO: ${MANKIND_MARCH_FLAG} baseline enabled")
        endif()
    endif()
endif()

set(DEB_OS_NAME "none" CACHE STRING "Specifies the target OS for building the debs (ubuntu-xenial, ubuntu-bionic, ubuntu-disco)")
mark_as_advanced(DEB_OS_NAME)

find_program(GIT_EXEC git)
mark_as_advanced(GIT_EXEC ADVANCED)
function(git_commit_hash DIR OUT_VAL)
    if (GIT_EXEC)
        execute_process(
                COMMAND ${GIT_EXEC} log -1 --format=%h
                WORKING_DIRECTORY ${DIR}
                OUTPUT_VARIABLE OUTPUT
                OUTPUT_STRIP_TRAILING_WHITESPACE
        )
        set(${OUT_VAL} ${OUTPUT} PARENT_SCOPE)
    else()
        set(${OUT_VAL} "" PARENT_SCOPE)
    endif()
endfunction()
git_commit_hash(${CMAKE_SOURCE_DIR} MANIFEST_GIT_COMMIT_HASH)

option(BUILD_CLIENT "Enables building of the client launcher." ON)
option(BUILD_UI "Enables building of the client ui requires qt." ON)
option(BUILD_TESTING "Build tests for cll-telemetry (requires GTest)" OFF)

if (APPLE)
    set(NATIVES_PATH_DIR "${CMAKE_SOURCE_DIR}/mcpelauncher-mac-bin")
    set(NATIVES_PATH_LIB_DIR "${NATIVES_PATH_DIR}/lib")
else()
    set(NATIVES_PATH_DIR "${CMAKE_SOURCE_DIR}/mcpelauncher-linux-bin")
    set(NATIVES_PATH_LIB_DIR "${NATIVES_PATH_DIR}/lib")
endif()

option(ENABLE_DEV_PATHS "Enables lookup in source directories for misc files required by the launcher. This should be disabled for package builds." ON)
if (ENABLE_DEV_PATHS)
    add_definitions(-DDEV_EXTRA_PATHS="${NATIVES_PATH_DIR}:${CMAKE_BINARY_DIR}/gamecontrollerdb")
endif()
if (APPLE)
    option(MACOS_PROVISION_ANGLE "Provision ANGLE frameworks for macOS development builds" ON)
endif()

option(USE_OWN_CURL "Builds CURL as an ExternalProject dependency" ON)
if (USE_OWN_CURL)
    include(ext/curl.cmake)
endif()

include(ext/json.cmake)

option(USE_GAMECONTROLLERDB "Downloads gamecontrollerdb.txt from gabomdq/SDL_GameControllerDB" ON)
if (USE_GAMECONTROLLERDB AND BUILD_CLIENT)
    include(ext/gamepad_mappings.cmake)
endif()

# T1.1a (re-done 2026-12-27 after T1.1b landed): ON routes the *game's*
# allocator imports - which resolve through the libc-shim symbol tables - to
# snmalloc via shim::set_allocator_hooks, while the host keeps
# libsystem_malloc. The old T1.1a attempt crashed because it compiled
# snmalloc's global operator new override into the client (launcher-side
# pointers freed by host dylibs through libsystem); that override is gone.
# Verified on macOS/arm64: MC 1.21.114.1 boots and runs 60 s, a process
# sample shows the game's allocations landing in
# snmalloc::CoreAllocator::small_alloc, and a 50 s MCPelauncher_ALLOC_CANARY=1
# run reports zero heap-boundary violations. World save/load cycles still
# need a user session; -DUSE_SNMALLOC=OFF remains the fallback.
option(USE_SNMALLOC "Route the game's allocations to snmalloc (host keeps the system allocator)" ON)
option(USE_SDL3_AUDIO "Always use SDL audio" ON)

if (BUILD_CLIENT)
    if (USE_SNMALLOC)
        include(ext/snmalloc.cmake)
    endif()

    include(game-window/BuildSettings.cmake)
    if (USE_SDL3_AUDIO OR GAMEWINDOW_SYSTEM STREQUAL "SDL3")
        if(NOT GAMEWINDOW_SYSTEM STREQUAL "SDL3")
            set(SDL_WAYLAND OFF CACHE BOOL "" FORCE)
            set(SDL_JOYSTICK OFF CACHE BOOL "" FORCE)
            set(SDL_VIRTUAL_JOYSTICK OFF CACHE BOOL "" FORCE)
            set(SDL_OFFSCREEN OFF CACHE BOOL "" FORCE)
            set(SDL_POWER OFF CACHE BOOL "" FORCE)
            set(SDL_GPU OFF CACHE BOOL "" FORCE)
            set(SDL_HAPTIC OFF CACHE BOOL "" FORCE)
        endif()
        include(ext/sdl3.cmake)
    endif()
    if (GAMEWINDOW_SYSTEM STREQUAL "EGLUT")
        # T2.3b: EGLUT is deprecated (SDL3 is the default since 2026-12-27).
        # It still builds for now; the cleanup commit removes the wiring.
        message(WARNING "GAMEWINDOW_SYSTEM=EGLUT is deprecated - use SDL3 (the default). EGLUT will be removed in a future cleanup commit.")
        add_subdirectory(eglut)
        add_subdirectory(linux-gamepad)
    elseif (GAMEWINDOW_SYSTEM STREQUAL "GLFW")
        # T2.3b: GLFW is deprecated (SDL3 is the default since 2026-12-27).
        message(WARNING "GAMEWINDOW_SYSTEM=GLFW is deprecated - use SDL3 (the default). GLFW will be removed in a future cleanup commit.")
        include(ext/glfw.cmake)
    endif()
endif()

option(BUILD_WEBVIEW "Build webview for xboxlive login" ON)
if (BUILD_WEBVIEW AND BUILD_UI)
    add_subdirectory(mcpelauncher-webview)
endif()

if (APPLE)
    add_subdirectory(osx-elf-header)
    add_subdirectory(epoll-shim)
endif()

if (BUILD_CLIENT)
    add_subdirectory(logger)
    add_subdirectory(base64)
    add_subdirectory(file-util)
    add_subdirectory(properties-parser)
    add_subdirectory(arg-parser)

    add_subdirectory(mcpelauncher-linker)
    add_subdirectory(libc-shim)
    # MSA is only required with the client
    add_subdirectory(simple-ipc)
    add_subdirectory(daemon-utils/client)
    add_subdirectory(daemon-utils/server)
    add_subdirectory(msa-daemon-client)

    add_subdirectory(file-picker)
    add_subdirectory(game-window)

    add_subdirectory(cll-telemetry)

    add_subdirectory(minecraft-imported-symbols)
    add_subdirectory(mcpelauncher-common)
    add_subdirectory(mcpelauncher-core)
    add_subdirectory(mcpelauncher-apkinfo)
    add_subdirectory(axml-parser)
endif()

if (BUILD_CLIENT)
    add_subdirectory(android-support-headers)
    set(JNIVM_ENABLE_RETURN_NON_ZERO ON CACHE BOOL "" FORCE)
    set(JNIVM_FAKE_JNI_MINECRAFT_LINUX_COMPAT ON CACHE BOOL "" FORCE)
    add_subdirectory(libjnivm)
    add_subdirectory(mcpelauncher-client)

    # T3.3a/T3.3c (MAN Two) — build the Rust crates of the workspace and link
    # them into the client through their cbindgen C ABIs.  MAN One adds its crate
    # (T3.3b) by appending to MANKIND_RUST_CRATES below, and MAN WIN the Windows
    # targets; neither edits this block.
    #
    # Each entry is the crate directory name (the .a is <crate with - → _>.a, the
    # cbindgen header <crate with - → _>.h - cargo's naming for both).
    set(MANKIND_RUST_CRATES
            mcpelauncher-services
            mcpelauncher-assets
            mcpelauncher-ipc
    )
    option(MANKIND_RUST_SERVICES "Build the Rust service layer and link it into the client" ON)
    if(MANKIND_RUST_SERVICES)
        find_program(CARGO_EXECUTABLE cargo)
        if(NOT CARGO_EXECUTABLE)
            message(WARNING "MANKIND_RUST_SERVICES is ON but cargo was not found, the Rust service layer is skipped - configure with -DMANKIND_RUST_SERVICES=OFF to silence this")
        else()
            set(MANKIND_RUST_TARGET_TRIPLE "")
            if(APPLE)
                if(CMAKE_OSX_ARCHITECTURES MATCHES "arm64")
                    set(MANKIND_RUST_TARGET_TRIPLE "aarch64-apple-darwin")
                elseif(CMAKE_OSX_ARCHITECTURES MATCHES "x86_64")
                    set(MANKIND_RUST_TARGET_TRIPLE "x86_64-apple-darwin")
                endif()
            elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
                if(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
                    set(MANKIND_RUST_TARGET_TRIPLE "aarch64-unknown-linux-gnu")
                elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^arm" AND NOT IS_64BIT)
                    set(MANKIND_RUST_TARGET_TRIPLE "armv7-unknown-linux-gnueabihf")
                elseif(IS_64BIT)
                    set(MANKIND_RUST_TARGET_TRIPLE "x86_64-unknown-linux-gnu")
                endif()
            endif()
            if(MANKIND_RUST_TARGET_TRIPLE STREQUAL "")
                message(WARNING "no Rust target triple is known for ${CMAKE_SYSTEM_NAME}/${CMAKE_SYSTEM_PROCESSOR}, the Rust service layer is skipped")
            else()
                set(MANKIND_RUST_CARGO_TARGET_DIR ${CMAKE_BINARY_DIR}/rust)
                set(MANKIND_RUST_HEADER_DIR ${MANKIND_RUST_CARGO_TARGET_DIR}/include)
                file(MAKE_DIRECTORY ${MANKIND_RUST_HEADER_DIR})
                # Toolchain requirements, per platform (documented for packagers):
                #   macOS arm64/x64 : rustup target add aarch64-apple-darwin / x86_64-apple-darwin
                #   Linux arm64/x64 : rustup target add aarch64-unknown-linux-gnu / x86_64-unknown-linux-gnu
                #   Linux armhf     : rustup target add armv7-unknown-linux-gnueabihf
                #   Windows (MAN WIN's share): rustup target add x86_64-pc-windows-msvc / aarch64-pc-windows-msvc
                foreach(MANKIND_RUST_CRATE ${MANKIND_RUST_CRATES})
                    string(REPLACE "-" "_" MANKIND_RUST_LIB_NAME ${MANKIND_RUST_CRATE})
                    set(MANKIND_RUST_LIB ${MANKIND_RUST_CARGO_TARGET_DIR}/${MANKIND_RUST_TARGET_TRIPLE}/release/lib${MANKIND_RUST_LIB_NAME}.a)
                    set(MANKIND_RUST_HEADER ${MANKIND_RUST_HEADER_DIR}/${MANKIND_RUST_LIB_NAME}.h)
                    # The sources have to be named as dependencies: without them
                    # ninja has no way to know that editing a Rust file has to
                    # rebuild the staticlib and the header, and it happily keeps
                    # the stale ones.
                    add_custom_command(
                            OUTPUT ${MANKIND_RUST_LIB} ${MANKIND_RUST_HEADER}
                            DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${MANKIND_RUST_CRATE}/Cargo.toml
                            ${CMAKE_CURRENT_SOURCE_DIR}/${MANKIND_RUST_CRATE}/src/lib.rs
                            ${CMAKE_CURRENT_SOURCE_DIR}/${MANKIND_RUST_CRATE}/build.rs
                            COMMAND ${CMAKE_COMMAND} -E env CARGO_TARGET_DIR=${MANKIND_RUST_CARGO_TARGET_DIR}
                            ${CARGO_EXECUTABLE} build --release --manifest-path ${CMAKE_CURRENT_SOURCE_DIR}/${MANKIND_RUST_CRATE}/Cargo.toml
                            --target ${MANKIND_RUST_TARGET_TRIPLE}
                            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
                            COMMENT "Building ${MANKIND_RUST_CRATE} (${MANKIND_RUST_TARGET_TRIPLE})"
                            VERBATIM)
                    add_custom_target(mankind_rust_${MANKIND_RUST_LIB_NAME} DEPENDS ${MANKIND_RUST_LIB} ${MANKIND_RUST_HEADER})
                    # Plain signature, like the submodule's own
                    # target_link_libraries calls for this target - CMake rejects a mix
                    # of the two signatures on one target.
                    target_link_libraries(mcpelauncher-client ${MANKIND_RUST_LIB})
                    target_include_directories(mcpelauncher-client PRIVATE ${MANKIND_RUST_HEADER_DIR})
                    add_dependencies(mcpelauncher-client mankind_rust_${MANKIND_RUST_LIB_NAME})
                endforeach()
            endif()
        endif()
    endif()
    if (APPLE)
        # The patched GLFW dlopens libEGL.dylib by leaf name. Match upstream's
        # app-bundle rpath so it resolves from the development Frameworks dir.
        set_property(TARGET mcpelauncher-client APPEND PROPERTY BUILD_RPATH "@loader_path/../Frameworks")
        if (ENABLE_DEV_PATHS AND MACOS_PROVISION_ANGLE)
            add_custom_target(macos-angle-frameworks
                    COMMAND "${CMAKE_SOURCE_DIR}/bench/fetch-angle-macos.sh"
                            --build-dir "${CMAKE_BINARY_DIR}" --archs "${CMAKE_OSX_ARCHITECTURES}"
                    COMMENT "Provisioning macOS ANGLE frameworks"
                    VERBATIM)
            add_dependencies(mcpelauncher-client macos-angle-frameworks)
        endif()
    endif()
endif()
if (BUILD_CLIENT OR BUILD_UI)
    add_subdirectory(mcpelauncher-errorwindow)
endif()

install(DIRECTORY ${NATIVES_PATH_LIB_DIR} COMPONENT mcpelauncher-bin-libs DESTINATION share/mcpelauncher PATTERN "*"
        PERMISSIONS OWNER_EXECUTE OWNER_WRITE OWNER_READ GROUP_EXECUTE GROUP_READ WORLD_EXECUTE WORLD_READ)

option(MSA_DAEMON_PATH "Additional paths in which the MSA daemon should be looked in. Relative to the application directory." )
if (MSA_DAEMON_PATH)
    target_compile_definitions(mcpelauncher-client PRIVATE -DMSA_DAEMON_PATH="${MSA_DAEMON_PATH}")
endif()
