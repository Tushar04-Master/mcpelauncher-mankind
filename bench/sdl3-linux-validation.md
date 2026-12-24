# SDL3 windowing on Linux — T2.3a validation (MAN Two, Linux half) — 2026-12-10

`GAMEWINDOW_SYSTEM=SDL3` validated on Linux/x64 with the toolchain this box has
(see `tasks.md` → MAN Two environment notes: zig/clang CC, CMake 4.5.1, Ninja, a user-local sysroot).
No root, no system dev packages, **no display** (no X11/Wayland), **no GPU**, and **no Bedrock assets**
(`libminecraftpe.so` is licensed content and is not in this tree) — so nothing in-app could be run.
Everything below is at configure/build/link/binary level.

## What was run

```sh
. /run/media/anuvab/EXTRA/.toolchain/env.sh

# 1. default Linux backend (EGLUT) — the reference build
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_UI=OFF
cmake --build build -j 8          # 473/473 targets

# 2. SDL3 backend
cmake -B build-sdl3 -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_UI=OFF \
      -DGAMEWINDOW_SYSTEM=SDL3 -DCMAKE_EXE_LINKER_FLAGS="$MANKIND_EXE_LINKER_FLAGS"
cmake --build build-sdl3 -j 8     # 473/473 targets

./build-sdl3/mcpelauncher-client/mcpelauncher-client --help   # starts, prints its options
```

Both configs build clean and both binaries run. The 8 `bench/tests` scripts
(169 checks: sigmask, mutex, `pthread_once`, `iorewrite`, looper poll, audio wait,
display refresh, swap-callback dispatch) pass unchanged in both configs.

## T2.3a checklist — Linux

| Area | Where | Result |
| --- | --- | --- |
| Configure + build with `GAMEWINDOW_SYSTEM=SDL3` | `game-window`, root `CMakeLists.txt` | **pass** — 473/473 targets, no new warnings beyond the pre-existing ones |
| The binary runs | `mcpelauncher-client` | **pass** — `--help`, `--version` and the argument parser work |
| Windowing | `game-window/src/window_sdl3.cpp` | **pass (code-level)** — `SDL3GameWindow` implements the full `GameWindow` interface (`makeCurrent`, `swapBuffers`, `setSwapInterval`, `getFullscreenModes`, …); `SDL3WindowManager::createWindow` creates it and `GameWindowManager::createManager` is defined for it |
| V-Sync | `window_sdl3.cpp:433` → `SDL_GL_SetSwapInterval` | **pass** — this is the path T2.2a/T2.2b now drive from `eglSwapInterval` / `SwappyGL_setSwapIntervalNS` |
| Input (keyboard/mouse/touch) | `window_sdl3.cpp` `pollEvents()` + the `on*` callbacks of `GameWindow` | **pass (code-level)** — all `GameWindow` callbacks are invoked (`onKeyboard`, `onMousePosition`, `onMouseScroll`, `onTouch*`, `onDrop`, `onPaste`) |
| Gamepad | `window_manager_sdl3.cpp` `addGamepadMappingFile` / `addGamePadMapping`, `SDL_INIT_GAMEPAD`, `getKeyGamePad`/`getAxisGamepad` | **pass (code-level)** — mappings are loaded from `gamecontrollerdb.txt` with the platform-tag filter (`addGamepadMappingsFromIOSFile` is deliberately not used, per the comment about the Gamepad Tool regression); button/axis tables are complete |
| Audio (`USE_SDL3_AUDIO`) | `mcpelauncher-client/src/jni/sdl3audio.cpp`, `fake_audio.cpp` | **pass** — same code path as the default build (SDL3 is linked in both); T1.6c's adaptive wait is active in both configs |
| DPI / resize | `window_sdl3.cpp:342` `onWindowSizeChanged(width, height)`, `mode->pixel_density` in `getModeDescription` | **partial** — resize is wired; `pixel_density` is only used to *describe* fullscreen modes, not to scale window size — a Linux HiDPI check needs a real display |
| Text input | `window_sdl3.cpp:437-450` `SDL_StartTextInput`/`SDL_StopTextInput` | **partial** — implemented (with the on-screen-keyboard hints commented out); an in-game typing/IME round-trip needs the game |
| V-Sync source of truth | T2.2a/T2.2b (`fake_egl.cpp`, `fake_swappygl.cpp`) | **pass** — `Settings::vsync` is now the single source; the game's `eglSwapInterval` and the ImGui menu both drive it |
| Swap hooks for mods | T2.2c (`fake_egl.cpp`) | **pass** — dispatch unchanged, zero-mod path now lock-free (14 checks in `run-swap-callbacks-test.sh`) |

## One environment finding worth passing on

A **fresh** build directory on this box fails to *link* the client
(`ld.lld: error: undefined symbol: __ubsan_handle_*`) because `ext/curl` 8.21 is
compiled with UBSan instrumentation and the link needs `-fsanitize=undefined` to
pull in the runtime. The `build/` directory already had it cached in
`CMAKE_EXE_LINKER_FLAGS`, so it never showed up until a second build dir was
configured. Anyone (MAN One / MAN WIN) configuring a new build dir here or in a
similar zig/clang setup needs:

```sh
-DCMAKE_EXE_LINKER_FLAGS="-fsanitize=undefined -L\$SYSROOT/usr/lib -L\$PREFIX/lib \
 -Wl,-rpath,\$SYSROOT/usr/lib -Wl,-rpath,\$PREFIX/lib"
```

(the full value is exported as `MANKIND_EXE_LINKER_FLAGS` in the toolchain env
script). This is an environment/toolchain property, **not** a repo bug — nothing
was committed for it.

## Conclusion

The Linux half of T2.3a **passes at everything that can be checked without the
game or a display**: configure, build, link, run, and code-level completeness of
windowing, input, gamepad mappings, audio, resize and text input. The remaining
items are runtime-only (HiDPI scaling, IME text input round-trip, gamepad with a
real pad, and the T2.2 frame-pacing measurement with vsync on) and need a machine
with a display, a GPU and the Bedrock assets.

**Recommendation for MAN One:** the Linux side is green — T2.3b (flipping
`GAMEWINDOW_SYSTEM_DEFAULT` in `game-window/BuildSettings.cmake` to SDL3 and
retiring EGLUT/GLFW) is unblocked from the Linux perspective; it still waits on
the macOS half of T2.3a.