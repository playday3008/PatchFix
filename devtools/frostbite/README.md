# frostbite-structs

Generates a Frostbite game's C++ structs header from the reflection data in a memory dump of the game executable, plus a hand-written overlay for the fields and types the reflection does not carry. Part of the [PatchFix](../../README.md) devtools; Python (uv, stdlib only), no IDA needed.

## Usage

From the repo root:

```sh
uv sync --all-packages
uv run frostbite-structs games/<series>/<game>/frostbite/config.toml --dump <exe dump>
uv run frostbite-structs games/<series>/<game>/frostbite/config.toml --dump <exe dump> --check
```

The output goes through `clang-format` with the repo's `.clang-format` (`--no-format` skips that, `--clang-format <path>` picks the binary). `--check` writes nothing and exits 1 with a diff if the committed header differs. Exit 2 is any input error: wrong dump, bad config or overlay, unknown root type.

## Inputs

A game keeps its inputs in `games/<series>/<game>/frostbite/`, and the generated header is committed:

- `config.toml`: the profile, how to find the type list, the output path, the C++ namespace, the root types, includes for external types, and the expected image base and size (a dump of another build is refused).
- `overlay.toml`: our reverse-engineered fields, vtable slots and non-reflected types. It is validated against the reflection before anything is written.

## Profiles

| Profile | Generation | Verified on |
|---------|------------|-------------|
| `fb2013` | Frostbite 2013 (Frosty Toolsuite's "2013.2") | Need for Speed Rivals v1.4.0.0, x64 and x86 |

Late Battlefield 4 patches store the alignment and field count as u16 rather than u8 and need their own layout. The alignments `fb2013` derives where the reflection records a placeholder (classes 0, enums 1, `*MessageBase` 255) are measured on Need for Speed Rivals only.

## Dumps and architectures

Dumps of x64 (PE32+) and x86 (PE32) executables both work. The pointer size, and with it the reflection layout, primitive sizes and vtable stride, comes from the dump; generate each architecture from its own dump.

## Finding the type list

`[type_list]` locates the global that holds the head of the type list:

- `global`: its address.
- `signature`: a byte pattern that must match exactly once in `.text`. With both keys, they must agree.
- `encoding`: how the matched instruction stores the address. `rel32` (the default) is an x64 RIP-relative displacement at `disp_at`, relative to the end of the `insn_len`-byte instruction; `abs32` is an x86 absolute address at `disp_at`. The encoding must match the dump's pointer size.

The `fb2013` signatures, verified on Need for Speed Rivals v1.4.0.0:

| Build | `signature` | `encoding` | `disp_at` | `insn_len` |
|-------|-------------|------------|-----------|------------|
| x64 | `48 8B 05 ?? ?? ?? ?? 48 89 41 08 48 89 0D ?? ?? ?? ?? 48 8B C1 C3` | `rel32` | 3 | 7 |
| x86 | `A1 ?? ?? ?? ?? 89 41 04 89 0D ?? ?? ?? ?? 8B C1 5D C2 04 00` | `abs32` | 1 | - |

## Vtable slots

Overlay vtable slots become typed vtable structs. On x86 they match MSVC `__thiscall` virtuals the way the repo's x86 hooks spell them: `Ret(__fastcall *)(Self *, void *edx, args...)`, with `this` in ecx, an unused edx, and the callee popping the rest; a slot whose first parameter is not a pointer is an overlay error. On both architectures a slot cannot return a struct or opaque value by value, since MSVC member functions return those through a hidden pointer after `this`; declare an out parameter instead.

## Development

From `devtools/frostbite`: `uv run pytest`, `uv run ruff check`, `uv run ruff format --check`, `uv run mypy`. From the repo root: `uv run pyright` (strict, all devtools).
