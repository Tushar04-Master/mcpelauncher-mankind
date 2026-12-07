# AGENTS.md

## Codebase Navigation & Review Rules
- When a `.codegraph/` index exists in the repo, use the `code-review-graph` / `codegraph` MCP tools (`query_graph`, `get_impact_radius`, `detect_changes`, `get_review_context`, `explore`) BEFORE reading whole files or running broad grep searches, and only read full source files after identifying the exact target functions or blast radius from the knowledge graph.
- **This repo currently has no `.codegraph/` index**, so that rule is dormant: fall back to Read/Grep/Glob for code navigation. Indexing is the user's decision (`codegraph init` in the repo root); do not create, edit, or commit anything under `.codegraph/` yourself.
- Never read or search inside `build/`, `ext/`, `sdl3/`, `imgui/`, or `.codegraph/`.

Fork of `minecraft-linux/mcpelauncher-manifest` ("Project MANKIND"). Default branch: `ng`.
The launcher runs the Android `libminecraftpe.so` on Linux/macOS via ELF loading + ABI shims.
`plan.md` is the active work plan (perf/architecture) with concrete file:line targets across submodules — check it before proposing changes.

## Repo structure — read before editing

- This superproject contains almost **no code**: nearly every top-level directory is a **git submodule** (own repo, detached HEAD). Root `CMakeLists.txt` only wires them together.
- To change code: edit + commit **inside the submodule** (create a branch first — HEAD is detached), then commit the updated submodule pointer here. Never amend or squash submodule history from the superproject.
- Fresh clone needs `git submodule update --init --recursive`. `sdl3`, `imgui`, and `mcpelauncher-webview` may be uninitialized — the default build fails without `sdl3` (`USE_SDL3_AUDIO=ON`).
- Submodules hold local work. Never run `git submodule update --force`, `reset --hard`, or repo-wide cleanups here — check `git status` per submodule first.
- The Qt UI (login/download) is a **separate repo** (`mcpelauncher-ui-manifest`), not in this tree.

## Build

CMake, out-of-source, C++17. There is no single canonical build command; typical configure:

```
cmake -B build -DCMAKE_BUILD_TYPE=Release [-DBUILD_UI=OFF] [-DGAMEWINDOW_SYSTEM=SDL3]
cmake --build build
```

Non-obvious options (root `CMakeLists.txt`):

- `BUILD_UI` (ON) — Qt6 (Core/Quick/Widgets) is required when ON (errorwindow, webview). Use `-DBUILD_UI=OFF` for a client-only build without Qt.
- `GAMEWINDOW_SYSTEM` — `EGLUT` (default Linux), `GLFW` (default macOS), or `SDL3`.
- `USE_SDL3_AUDIO` (ON) — pulls the `sdl3` submodule even when not using SDL3 windowing.
- `USE_SNMALLOC` (OFF) — `plan.md` phase 1 turns this ON and routes libc-shim mallocs through it.
- `USE_OWN_CURL` (ON) — builds curl as ExternalProject (network at configure/build). `ext/*.cmake` downloads several deps (json, snmalloc, glfw, gamecontrollerdb) at configure time.
- `ENABLE_DEV_PATHS` (ON) — launcher looks for natives in source dirs; **OFF for package builds**.
- `BUILD_TESTING` (OFF) — only enables cll-telemetry GTest tests (needs system GTest).
- Vendored `sdl3`/`imgui` are built from the submodules; `imgui` overlay is auto-skipped if the directory is missing (`USE_IMGUI`).

## Tests & verification

- There is **no repo-wide test suite**. The practical verification is: does it configure and compile.
- Only tests: `cll-telemetry` (`-DBUILD_TESTING=ON`, GTest) and `libjnivm`'s `JNIVMTests` (its own CMake).
- CI (`.github/workflows/ci.yml`) just reuses external `minecraft-linux/appimage-builder` and `macos-builder` workflows on `ng` — no lint/typecheck step exists; don't invent one.

## Architecture map (where the real work happens)

- `mcpelauncher-client` — the main executable; `src/main.cpp` bootstraps everything. Fake Android layer: `fake_egl`, `fake_looper`, `fake_assetmanager`, `jni/*`, `gl_core_patch`, `fake_swappygl`.
- `libc-shim` — bionic(Android) libc/pthread/fs to host shims (hot path).
- `mcpelauncher-linker` + `mcpelauncher-core` — ELF loader/relocator for `libminecraftpe.so`.
- `libjnivm` — JNI VM used for the game's Java calls (options `JNIVM_ENABLE_RETURN_NON_ZERO`, `JNIVM_FAKE_JNI_MINECRAFT_LINUX_COMPAT` are force-set by root CMake).
- `game-window` — windowing abstraction (EGLUT/GLFW/SDL3 backends); `epoll-shim`/`osx-elf-header` are macOS-only.
- `mcpelauncher-linux-bin` / `mcpelauncher-mac-bin` — prebuilt native libs installed to `share/mcpelauncher`; don't expect to rebuild those.
