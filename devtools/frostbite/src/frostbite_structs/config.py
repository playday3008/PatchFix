"""Per-game generator configuration (TOML)."""

import tomllib
from dataclasses import dataclass
from pathlib import Path
from typing import Literal

from frostbite_structs._toml import is_str_list, is_table

_TOP_KEYS = frozenset(
    {
        "profile",
        "namespace",
        "output",
        "overlay",
        "source",
        "includes",
        "expect_image",
        "type_list",
        "emit",
        "external",
    }
)
_TYPE_LIST_KEYS = frozenset({"global", "signature", "encoding", "disp_at", "insn_len"})
_IMAGE_KEYS = frozenset({"base", "size_of_image"})
_EMIT_KEYS = frozenset({"roots"})
_DEFAULT_DISP_AT = 3
_DEFAULT_INSN_LEN = 7


class ConfigError(Exception):
    """One or more problems found in a game config."""

    def __init__(self, *problems: str) -> None:
        """Join the problems, one per line, as the message."""
        super().__init__("\n".join(problems))
        self.problems: tuple[str, ...] = problems


@dataclass(frozen=True, slots=True)
class TypeListSpec:
    """How to find the global that holds the head of the type list.

    In signature mode the unique match `m` gives the global: with `rel32` encoding (x64
    RIP-relative) `m + insn_len + s32(m + disp_at)`, with `abs32` (x86 absolute address)
    `u32(m + disp_at)`.
    """

    global_va: int | None
    signature: str | None
    disp_at: int
    insn_len: int
    encoding: Literal["rel32", "abs32"]


@dataclass(frozen=True, slots=True)
class GameConfig:
    """A validated game config; paths are absolute or relative to the working directory."""

    profile: str
    namespace: str
    output: Path
    overlay: Path
    expect_base: int
    expect_size_of_image: int
    type_list: TypeListSpec
    roots: tuple[str, ...]
    external: dict[str, str]
    source: str
    includes: tuple[str, ...] = ()


class _Reader:
    """Typed access to a TOML table that records every problem instead of raising."""

    def __init__(self, table: dict[str, object], where: str, problems: list[str]) -> None:
        self._table = table
        self._where = where
        self._problems = problems

    def reject_unknown(self, known: frozenset[str]) -> None:
        for key in sorted(set(self._table) - known):
            self._problems.append(f"{self._where}unknown key {key!r}")

    def _value(self, key: str, kind: type, label: str) -> object | None:
        """Return the value, or None after recording a type problem; None if absent."""
        value = self._table.get(key)
        if value is not None and (not isinstance(value, kind) or isinstance(value, bool)):
            self._problems.append(f"{self._where}{key!r} must be {label}")
            return None
        return value

    def _require(self, key: str) -> None:
        if key not in self._table:
            self._problems.append(f"{self._where}missing {key!r}")

    def string(self, key: str, default: str | None = None) -> str:
        """A string; `default` makes it optional, otherwise absence is a problem."""
        if default is None:
            self._require(key)
        value = self._value(key, str, "a string")
        return value if isinstance(value, str) else (default or "")

    def integer(self, key: str) -> int:
        self._require(key)
        value = self._value(key, int, "an integer")
        return value if isinstance(value, int) else 0

    def maybe_integer(self, key: str, default: int | None = None) -> int | None:
        value = self._value(key, int, "an integer")
        return value if isinstance(value, int) else default

    def maybe_string(self, key: str) -> str | None:
        value = self._value(key, str, "a string")
        return value if isinstance(value, str) else None

    def strings(self, key: str, *, required: bool) -> tuple[str, ...]:
        if key not in self._table:
            if required:
                self._problems.append(f"{self._where}missing list {key!r}")
            return ()
        value = self._table[key]
        if not is_str_list(value):
            self._problems.append(f"{self._where}{key!r} must be a list of strings")
            return ()
        return tuple(value)

    def table(self, key: str, *, required: bool) -> dict[str, object]:
        if key not in self._table:
            if required:
                self._problems.append(f"{self._where}missing table {key!r}")
            return {}
        value = self._table[key]
        if not is_table(value):
            self._problems.append(f"{self._where}{key!r} must be a table")
            return {}
        return value


def _type_list(root: _Reader, problems: list[str]) -> TypeListSpec:
    sub = _Reader(root.table("type_list", required=True), "[type_list]: ", problems)
    sub.reject_unknown(_TYPE_LIST_KEYS)
    global_va = sub.maybe_integer("global")
    signature = sub.maybe_string("signature")
    if global_va is None and signature is None:
        problems.append("[type_list]: needs 'global', 'signature' or both")
    disp_at = sub.maybe_integer("disp_at", _DEFAULT_DISP_AT)
    insn_len = sub.maybe_integer("insn_len", _DEFAULT_INSN_LEN)
    encoding = sub.string("encoding", "rel32")
    if encoding not in {"rel32", "abs32"}:
        problems.append(f"[type_list]: 'encoding' must be 'rel32' or 'abs32', not {encoding!r}")
    return TypeListSpec(
        global_va,
        signature,
        _DEFAULT_DISP_AT if disp_at is None else disp_at,
        _DEFAULT_INSN_LEN if insn_len is None else insn_len,
        "abs32" if encoding == "abs32" else "rel32",
    )


def load_config(path: Path) -> GameConfig:
    """Load a game config; relative paths resolve against the config's directory.

    Raises:
        ConfigError: The file is unreadable or malformed; every problem found is listed.
    """
    try:
        with path.open("rb") as fh:
            data = tomllib.load(fh)
    except (OSError, tomllib.TOMLDecodeError, UnicodeDecodeError) as exc:
        msg = f"{path}: {exc}"
        raise ConfigError(msg) from exc
    problems: list[str] = []
    root = _Reader(data, "", problems)
    root.reject_unknown(_TOP_KEYS)
    profile = root.string("profile")
    namespace = root.string("namespace")
    output = root.string("output")
    overlay = root.string("overlay", "overlay.toml")
    source = root.string("source")
    includes = root.strings("includes", required=False)

    image = _Reader(root.table("expect_image", required=True), "expect_image: ", problems)
    image.reject_unknown(_IMAGE_KEYS)
    expect_base = image.integer("base")
    expect_size = image.integer("size_of_image")

    type_list = _type_list(root, problems)
    emit = _Reader(root.table("emit", required=True), "[emit]: ", problems)
    emit.reject_unknown(_EMIT_KEYS)
    roots = emit.strings("roots", required=True)

    external: dict[str, str] = {}
    for key, value in root.table("external", required=False).items():
        if isinstance(value, str):
            external[key] = value
        else:
            problems.append(f"[external]: {key!r} must be a string")

    if problems:
        raise ConfigError(*(f"{path}: {p}" for p in problems))
    here = path.parent
    return GameConfig(
        profile=profile,
        namespace=namespace,
        output=here / output,
        overlay=here / overlay,
        expect_base=expect_base,
        expect_size_of_image=expect_size,
        type_list=type_list,
        roots=roots,
        external=external,
        source=source,
        includes=includes,
    )
