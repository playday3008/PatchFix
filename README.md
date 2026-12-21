<!-- markdownlint-disable MD024 MD060 -->

# PatchFix

ASI plugin framework that patches game binaries at runtime. All games are built from a single codebase with shared hook infrastructure and per-game specializations. Each game lives in its own directory under `games/<series>/<game>/` with its own README, INI and version.

## Supported Games

| Game | Plugin | Docs | Releases |
|------|--------|------|----------|
| Assassin's Creed Rogue | `AC.Rogue.PatchFix.asi` | [README](games/ac/rogue/README.md) | [`ac-rogue/v*`](https://github.com/playday3008/PatchFix/releases?q=ac-rogue) |
| Assassin's Creed Syndicate | `AC.Syndicate.PatchFix.asi` | [README](games/ac/syndicate/README.md) | [`ac-syndicate/v*`](https://github.com/playday3008/PatchFix/releases?q=ac-syndicate) |
| Tomb Raider (2013) | `TR.2013.PatchFix.asi` | [README](games/tr/2013/README.md) | [`tr-2013/v*`](https://github.com/playday3008/PatchFix/releases?q=tr-2013) |

## Diagnostics

All games include a built-in diagnostics subsystem:

- **Crash reports** with stack traces written to the game directory
- **Minidump generation** for detailed post-mortem analysis
- **Crash journal** tracking hook installation state at time of failure
- **Debugger attach**: VMProtect's `ntdll!DbgUiRemoteBreakin` kill-stub is restored at startup, so debuggers attach normally instead of terminating the game

If you experience a crash, check the game directory for `.log`, `.journal` and `.dmp` (if present) files and include them in bug reports.

## Installation

### Prerequisites

An ASI loader is required. Install one of the following into the game directory:

- [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader/releases)

### Steps

1. Download the latest release for your game (see [Supported Games](#supported-games))
2. Place the `.asi` and `.ini` files into `<path-to-game>/plugins/`
3. Edit the INI file to configure the fixes (options are documented in the game's README)
4. Launch the game

The plugin version is embedded in the DLL: check the log output or file properties to verify which version is installed.

### Steam Deck / Proton

After installing the ASI loader and patch files, add the following to the game's launch options:

```shell
WINEDLLOVERRIDES="version=n,b" %command%
```

Replace `version` with the name of the DLL your ASI loader uses, without `.dll`.

## Building from Source

### Prerequisites

- CMake `3.29`+
- **Windows**: Build Tools for Visual Studio 2026 (or Visual Studio 2026) with the `Desktop development with C++` workload and the `C++ Clang Compiler for Windows` component
- **Linux** (cross-compile): LLVM `22` (`clang`, `clang++`, `lld-link`, `llvm-ar`, `llvm-ranlib`, `llvm-rc`, `llvm-mt`), `ninja`, [msvc-wine](https://github.com/mstorsjo/msvc-wine) installed to `~/.msvc`

All dependencies are fetched automatically by CMake:

- [safetyhook](https://github.com/cursey/safetyhook)
- [Hooking.Patterns](https://github.com/ThirteenAG/Hooking.Patterns)
- [mINI](https://github.com/metayeti/mINI)
- [spdlog](https://github.com/gabime/spdlog)
- [Catch2](https://github.com/catchorg/Catch2) (tests only)

### Windows

Build from a `Developer PowerShell for VS 2026`, which puts Visual Studio's `cmake`, `ninja` and `clang` on `PATH`; `clang` finds the MSVC toolset and Windows SDK for either architecture by itself:

```powershell
cmake --preset windows-x64
cmake --build --preset windows-x64-release
```

Use `windows-x86` / `windows-x86-release` for x86 games.

For editing, use an editor with `clangd`, such as VS Code with the `clangd` and `CMake Tools` extensions: the repo's `.clangd` files point it at each architecture's `compile_commands.json`. Visual Studio's IntelliSense does not use `clangd`.

MSVC's STL accepts only the `clang` version Visual Studio ships (`error STL1000: Unexpected compiler version`). A standalone LLVM install earlier on `PATH` shadows it; remove that from `PATH`, or put `VC\Tools\Llvm\x64\bin` ahead of it.

### Linux (cross-compile via msvc-wine)

```sh
cmake --preset wine-x64
cmake --build --preset wine-x64-release
```

Output: one `.asi` per game in `build/<arch>/bin/Release/` (`x64` or `x86`, per the game's `patchfix_add_game(ARCH ...)`); x86 games build with the `wine-x86` / `windows-x86` presets. To build a single game, pass its target, e.g. `cmake --build --preset wine-x64-release --target ac-rogue`.

### Tests

The presets build the tests; run them per architecture:

```sh
ctest --preset wine-x64-release
```

On Linux the tests run under wine, which has to be installed before configuring (32-bit wine as well for `build/x86`); without it they build but cannot run.

### Lint

The checks CI runs, once both presets are configured:

```sh
find core games tests -type f \( -name '*.cpp' -o -name '*.hpp' \) -print0 | xargs -0 clang-format --dry-run --Werror

cmake --build --preset wine-x64-release --target tidy -- -k 0
cmake --build --preset wine-x86-release --target tidy -- -k 0
```

### Adding a game

1. Create `games/<series>/<game>/` with `src/`, `include/games/<series>/<game>/`, an INI and a README. Optional `tests/*.cpp` are added to the shared test binary.
2. Add a `CMakeLists.txt` there:

   ```cmake
   project(Series.Game
       LANGUAGES CXX
       VERSION 1.0.0
   )

   patchfix_add_game(ARCH x64)
   ```

   The target is named `<series>-<game>`, the plugin `<project name>.PatchFix.asi`.
3. `add_subdirectory()` it from `games/<series>/CMakeLists.txt` (and the series from `games/CMakeLists.txt`).
4. Add a `.clangd` pointing at the build directory of the game's architecture (copy one from a game with the same `ARCH`).
5. Add `<series>/<game>` to the `game` choices in `.github/workflows/release.yml`.

### Frostbite structs

`devtools/frostbite` is a Python tool (uv, stdlib only) that generates a Frostbite game's C++ structs header from the reflection data in a memory dump of the game executable, plus a hand-written overlay for fields and types the reflection does not carry. It never needs IDA.

A game keeps its inputs in `games/<series>/<game>/frostbite/`: `config.toml` (profile, how to find the type list, output path, namespace, root types, the expected image base and size) and `overlay.toml` (our reverse-engineered fields, vtable slots and non-reflected types). The generated header is committed.

```sh
uv sync --all-packages
uv run frostbite-structs games/<series>/<game>/frostbite/config.toml --dump <exe dump>
uv run frostbite-structs games/<series>/<game>/frostbite/config.toml --dump <exe dump> --check
```

Dumps of x64 (PE32+) and x86 (PE32) executables both work; the pointer size, and with it the reflection layout, primitive sizes and vtable stride, comes from the dump. On x86, vtable slots match MSVC `__thiscall` virtuals the way the repo's x86 hooks spell them: `Ret(__fastcall *)(Self *, void *edx, args...)`, with `this` in ecx, an unused edx, and the callee popping the rest; a slot whose first parameter is not a pointer is an overlay error. On both architectures a slot cannot return a struct or opaque value by value, since MSVC member functions return those through a hidden pointer after `this`; declare an out parameter instead. `[type_list]` locates the global that holds the head of the type list: `global` is its address, `signature` a byte pattern that must match exactly once in `.text`; with both, they must agree. `encoding` says how the matched instruction stores the address: `rel32` (the default, an x64 RIP-relative displacement at `disp_at`, relative to the end of the `insn_len`-byte instruction) or `abs32` (an x86 absolute address at `disp_at`). The fb2013 signatures, verified on Need for Speed Rivals v1.4.0.0:

| Build | `signature` | `encoding` | `disp_at` | `insn_len` |
|-------|-------------|------------|-----------|------------|
| x64 | `48 8B 05 ?? ?? ?? ?? 48 89 41 08 48 89 0D ?? ?? ?? ?? 48 8B C1 C3` | `rel32` | 3 | 7 |
| x86 | `A1 ?? ?? ?? ?? 89 41 04 89 0D ?? ?? ?? ?? 8B C1 5D C2 04 00` | `abs32` | 1 | - |

The output goes through `clang-format` with the repo's `.clang-format` (`--no-format` skips that, `--clang-format <path>` picks the binary). `--check` writes nothing and exits 1 with a diff if the committed header differs; exit 2 is any input error (wrong dump, bad overlay, unknown root). The `devtools/*` tools share one uv workspace and lock at the repo root. Tests and lint: `uv run pytest`, `uv run ruff check`, `uv run ruff format --check`, `uv run mypy` from `devtools/frostbite`, and `uv run pyright` (strict, all tools) from the repo root.

To add a tool, make a folder under `devtools/` that is a uv project (its own `pyproject.toml`), then run `uv lock` at the repo root. CI finds it by its `pyproject.toml` and runs the checks above for it. Every non-empty directory under `devtools/` must be a uv project, or uv commands fail.

## Credits

- [**@lnx00**](https://github.com/lnx00): [game-patches](https://github.com/lnx00/game-patches), source of the Syndicate camera smoothing branch
- [**@ThirteenAG**](https://github.com/ThirteenAG): [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader), [Hooking.Patterns](https://github.com/ThirteenAG/Hooking.Patterns)
- [**@cursey**](https://github.com/cursey): [safetyhook](https://github.com/cursey/safetyhook)
- [**@metayeti**](https://github.com/metayeti): [mINI](https://github.com/metayeti/mINI)
- [**@gabime**](https://github.com/gabime): [spdlog](https://github.com/gabime/spdlog)
- [**Catch2 contributors**](https://github.com/catchorg/Catch2/graphs/contributors): [Catch2](https://github.com/catchorg/Catch2)
- [**@WerWolv**](https://github.com/WerWolv): [ImHex](https://github.com/WerWolv/ImHex)
- [**Hex-Rays**](https://hex-rays.com): [IDA Pro](https://hex-rays.com/ida-pro)
- [**@NationalSecurityAgency**](https://github.com/NationalSecurityAgency): [Ghidra](https://github.com/NationalSecurityAgency/ghidra)
- [**x64dbg Contributors**](https://x64dbg.com/#credits): [x64dbg](https://x64dbg.com)

## License

[MIT](LICENSE)
