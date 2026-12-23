"""The `frostbite-structs` command."""

import argparse
import difflib
import shutil
import subprocess
import sys
from collections.abc import Sequence
from pathlib import Path

from frostbite_structs.config import ConfigError, GameConfig, TypeListSpec, load_config
from frostbite_structs.emit_cpp import EmitError, emit
from frostbite_structs.image import Image, ImageError
from frostbite_structs.layouts import ProfileError, get_profile
from frostbite_structs.overlay import OverlayError, load_overlay
from frostbite_structs.resolve import resolve
from frostbite_structs.select import SelectionError, select

_EXIT_DIFFERS = 1
_EXIT_ERROR = 2
# abs32 is an x86 absolute address, rel32 an x64 RIP-relative displacement.
_ENCODING_POINTER_SIZE = {"abs32": 4, "rel32": 8}


class _CliError(Exception):
    """A problem the user fixes outside the overlay or config."""


def _parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(
        prog="frostbite-structs",
        description="Generate a game's C++ structs header from Frostbite reflection.",
    )
    p.add_argument("config", type=Path, help="game config (TOML)")
    p.add_argument("--dump", type=Path, required=True, help="memory dump of the game executable")
    p.add_argument("--output", type=Path, help="override the config's output path")
    p.add_argument(
        "--check",
        action="store_true",
        help="do not write; exit 1 with a diff if the file would change",
    )
    fmt = p.add_mutually_exclusive_group()
    fmt.add_argument("--clang-format", type=Path, help="clang-format binary (default: PATH)")
    fmt.add_argument("--no-format", action="store_true", help="emit unformatted text")
    return p


def _list_global(image: Image, spec: TypeListSpec) -> int:
    found: int | None = None
    if spec.signature is not None:
        hits = image.find(spec.signature)
        if not hits:
            msg = f"type_list signature {spec.signature!r}: no match in .text"
            raise _CliError(msg)
        if len(hits) > 1:
            where = ", ".join(f"{h:#x}" for h in hits[:8])
            msg = f"type_list signature {spec.signature!r}: {len(hits)} matches ({where})"
            raise _CliError(msg)
        (hit,) = hits
        needs = _ENCODING_POINTER_SIZE[spec.encoding]
        if image.pointer_size != needs:
            msg = (
                f"type_list encoding {spec.encoding} needs pointer size {needs}, "
                f"but the image's pointer size is {image.pointer_size}"
            )
            raise _CliError(msg)
        if spec.encoding == "abs32":
            found = image.u32(hit + spec.disp_at)
        else:
            found = hit + spec.insn_len + image.s32(hit + spec.disp_at)
    if spec.global_va is not None:
        if found is not None and found != spec.global_va:
            msg = (
                f"type_list signature resolves to {found:#x} but global is "
                f"{spec.global_va:#x}; the dump is another build or the config is stale"
            )
            raise _CliError(msg)
        return spec.global_va
    if found is None:
        msg = "type_list has neither global nor signature"
        raise _CliError(msg)
    return found


def _expect_image(image: Image, cfg: GameConfig) -> None:
    if (image.base, image.size_of_image) != (cfg.expect_base, cfg.expect_size_of_image):
        msg = (
            f"dump is base {image.base:#x} size_of_image {image.size_of_image:#x}, "
            f"config expects base {cfg.expect_base:#x} size_of_image "
            f"{cfg.expect_size_of_image:#x}; wrong build"
        )
        raise _CliError(msg)


def _find_clang_format_style(output: Path) -> Path:
    for directory in (output.resolve().parent, *output.resolve().parent.parents):
        candidate = directory / ".clang-format"
        if candidate.is_file():
            return candidate
    msg = f"no .clang-format found above {output}; add one or pass --no-format"
    raise _CliError(msg)


_FORMAT_PASSES = 4


def _clang_format(text: str, output: Path, binary: Path | None) -> str:
    """Format until a pass changes nothing.

    One pass is not always a fixed point: clang-format can realign trailing comments differently
    once the first pass has moved them, and the repo's format check runs it again.
    """
    exe = shutil.which(str(binary) if binary is not None else "clang-format")
    if exe is None:
        msg = f"clang-format not found ({binary or 'PATH'}); install it or pass --no-format"
        raise _CliError(msg)
    style = _find_clang_format_style(output)
    for _ in range(_FORMAT_PASSES):
        result = subprocess.run(  # noqa: S603 - fixed argument list, no shell
            [exe, f"--style=file:{style}", f"--assume-filename={output}"],
            input=text,
            capture_output=True,
            text=True,
            encoding="utf-8",
            check=False,
        )
        if result.returncode != 0:
            msg = f"clang-format failed ({result.returncode}): {result.stderr.strip()}"
            raise _CliError(msg)
        if result.stdout == text:
            return text
        text = result.stdout
    msg = f"clang-format output did not settle after {_FORMAT_PASSES} passes"
    raise _CliError(msg)


def _generate(cfg: GameConfig, image: Image) -> str:
    reflection = get_profile(cfg.profile).read(image, _list_global(image, cfg.type_list))
    overlay = load_overlay(cfg.overlay)
    structs = resolve(reflection, overlay, cfg.external)
    selection = select(structs, cfg.roots)
    line = (
        f"Generated by devtools/frostbite from {cfg.source} ({cfg.profile}) "
        f"and {cfg.overlay.name}. Do not edit; edit the overlay and regenerate."
    )
    banner = (line,)
    return emit(selection, cfg.namespace, banner, cfg.includes, pointer_size=image.pointer_size)


def _run(args: argparse.Namespace) -> int:
    cfg = load_config(args.config)
    output: Path = args.output or cfg.output
    image = Image.from_path(args.dump)
    _expect_image(image, cfg)
    text = _generate(cfg, image)
    if not args.no_format:
        text = _clang_format(text, output, args.clang_format)
    data = text.encode("utf-8")
    if args.check:
        return _check(output, data)
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(data)
    return 0


def _check(output: Path, data: bytes) -> int:
    if not output.is_file():
        sys.stderr.write(f"{output}: does not exist; run without --check to generate it\n")
        return _EXIT_DIFFERS
    current = output.read_bytes()
    if current == data:
        return 0
    diff = difflib.unified_diff(
        current.decode("utf-8", "replace").splitlines(keepends=True),
        data.decode("utf-8").splitlines(keepends=True),
        fromfile=f"{output} (committed)",
        tofile=f"{output} (generated)",
    )
    sys.stderr.writelines(diff)
    return _EXIT_DIFFERS


def main(argv: Sequence[str] | None = None) -> int:
    """Run the command; returns the process exit code (0 ok, 1 --check differs, 2 error)."""
    args = _parser().parse_args(argv)
    try:
        return _run(args)
    except (
        ConfigError,
        ImageError,
        ProfileError,
        OverlayError,
        SelectionError,
        EmitError,
        _CliError,
        OSError,
    ) as exc:
        sys.stderr.write(f"frostbite-structs: {exc}\n")
        return _EXIT_ERROR
