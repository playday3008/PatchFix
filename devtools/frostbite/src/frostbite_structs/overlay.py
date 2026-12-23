"""Parsing of the per-game layout overlay (TOML) and its type-reference grammar.

This module checks the overlay on its own only. Checks against the reflected
types (overlap, bounds, unknown type names) happen where the two are merged.
"""

from __future__ import annotations

import re
import tomllib
from dataclasses import dataclass
from typing import TYPE_CHECKING, Literal, NoReturn

from frostbite_structs._toml import is_array, is_table

if TYPE_CHECKING:
    from pathlib import Path

_BUILTINS = frozenset({"u8", "u16", "u32", "u64", "i8", "i16", "i32", "i64", "f32", "f64", "bool"})
_TOKEN = re.compile(r"\s*(->|[<>\[\](),]|[A-Za-z_][A-Za-z0-9_]*|0[xX][0-9A-Fa-f]+|[0-9]+)")
# A leading zero is refused rather than read as decimal: C would read it as octal.
_COUNT = re.compile(r"[1-9][0-9]*|0[xX][0-9A-Fa-f]+")


def _array_count(token: str) -> int | None:
    """A positive array length, or None when the token is not one."""
    if _COUNT.fullmatch(token) is None:
        return None
    count = int(token, 0)
    return count or None


class OverlayError(Exception):
    """One or more problems found in an overlay or a type reference."""

    def __init__(self, *problems: str) -> None:
        """Join the problems, one per line, as the message."""
        super().__init__("\n".join(problems))
        self.problems: tuple[str, ...] = problems


@dataclass(frozen=True, slots=True)
class TypeRef:
    """A parsed type reference; unused members stay at their defaults."""

    kind: Literal["builtin", "ptr", "array", "named", "fn", "void"]
    name: str | None = None
    target: TypeRef | None = None
    count: int | None = None
    args: tuple[TypeRef, ...] = ()
    ret: TypeRef | None = None


@dataclass(frozen=True, slots=True)
class OverlayField:
    """Parsed overlay data."""

    name: str
    offset: int
    type: TypeRef
    note: str


@dataclass(frozen=True, slots=True)
class VtableSlot:
    """Parsed overlay data."""

    name: str
    index: int
    type: TypeRef
    note: str


@dataclass(frozen=True, slots=True)
class OverlayType:
    """Parsed overlay data."""

    name: str
    size: int | None
    super_name: str | None
    fields: tuple[OverlayField, ...]
    vtable: tuple[VtableSlot, ...]
    note: str


class _Parser:
    def __init__(self, text: str) -> None:
        self._text = text
        self._tokens: list[str] = []
        pos = 0
        stripped = text.rstrip()
        while pos < len(stripped):
            match = _TOKEN.match(stripped, pos)
            if match is None:
                msg = f"invalid type {text!r}: unexpected character at {pos}"
                raise OverlayError(msg)
            self._tokens.append(match.group(1))
            pos = match.end()
        self._pos = 0

    def _fail(self, what: str) -> NoReturn:
        msg = f"invalid type {self._text!r}: {what}"
        raise OverlayError(msg)

    def _peek(self) -> str | None:
        return self._tokens[self._pos] if self._pos < len(self._tokens) else None

    def _take(self) -> str:
        tok = self._peek()
        if tok is None:
            self._fail("unexpected end")
        self._pos += 1
        return tok

    def _expect(self, want: str) -> None:
        got = self._peek()
        if got != want:
            self._fail(f"expected {want!r}, found {got!r}")
        self._pos += 1

    def parse(self) -> TypeRef:
        ref = self._type(allow_void=False)
        if self._peek() is not None:
            self._fail(f"unexpected {self._peek()!r}")
        return ref

    def _type(self, *, allow_void: bool) -> TypeRef:
        ref = self._base(allow_void=allow_void)
        if ref.kind != "void" and self._peek() == "[":
            self._pos += 1
            count_tok = self._take()
            count = _array_count(count_tok)
            if count is None:
                self._fail(
                    f"array length must be a positive decimal or 0x number, not {count_tok!r}"
                )
            self._expect("]")
            return TypeRef("array", target=ref, count=count)
        return ref

    def _base(self, *, allow_void: bool) -> TypeRef:
        tok = self._take()
        if tok == "ptr":
            self._expect("<")
            target = self._type(allow_void=True)
            self._expect(">")
            return TypeRef("ptr", target=target)
        if tok == "fn":
            return self._fn()
        if tok == "void":
            if not allow_void:
                self._fail("void is only valid as a pointer target or return type")
            return TypeRef("void")
        if tok in _BUILTINS:
            return TypeRef("builtin", name=tok)
        if tok[0].isalpha() or tok[0] == "_":
            return TypeRef("named", name=tok)
        return self._fail(f"unexpected {tok!r}")

    def _fn(self) -> TypeRef:
        self._expect("(")
        args: list[TypeRef] = []
        if self._peek() != ")":
            args.append(self._type(allow_void=False))
            while self._peek() == ",":
                self._pos += 1
                args.append(self._type(allow_void=False))
        self._expect(")")
        self._expect("->")
        ret = self._type(allow_void=True)
        return TypeRef("fn", args=tuple(args), ret=ret)


def parse_type_ref(text: str) -> TypeRef:
    """Parse a type reference such as ``ptr<Foo>``, ``u8[0x10]`` or ``fn(ptr<Self>) -> u32``."""
    return _Parser(text).parse()


_TYPE_KEYS = frozenset({"size", "super", "note", "fields", "vtable"})
_FIELD_KEYS = frozenset({"name", "offset", "type", "note"})
_SLOT_KEYS = frozenset({"name", "index", "type", "note"})


def _parse_entry(
    where: str, kind: Literal["fields", "vtable"], entry: dict[str, object], problems: list[str]
) -> tuple[int, TypeRef, str] | None:
    """Validate one entry's keys and values; None when anything was wrong."""
    number_key = "offset" if kind == "fields" else "index"
    allowed = _FIELD_KEYS if kind == "fields" else _SLOT_KEYS
    before = len(problems)
    problems.extend(f"{where}: unknown key {k!r}" for k in entry if k not in allowed)
    number = entry.get(number_key)
    if not isinstance(number, int) or isinstance(number, bool) or number < 0:
        problems.append(f"{where}: '{number_key}' must be a non-negative integer")
    text = entry.get("type")
    ref: TypeRef | None = None
    if not isinstance(text, str):
        problems.append(f"{where}: 'type' must be a string")
    else:
        try:
            ref = parse_type_ref(text)
        except OverlayError as exc:
            problems.extend(f"{where}: {p}" for p in exc.problems)
    if ref is not None and kind == "vtable" and ref.kind != "fn":
        problems.append(f"{where}: vtable slot type must be fn(...) -> ..., not {text!r}")
    note = entry.get("note", "")
    if not isinstance(note, str):
        problems.append(f"{where}: 'note' must be a string")
    if len(problems) != before or ref is None or not isinstance(number, int):
        return None
    return number, ref, str(note)


def _parse_entries(
    tname: str,
    kind: Literal["fields", "vtable"],
    raw: object,
    problems: list[str],
) -> list[tuple[str, int, TypeRef, str]]:
    """Validate one `fields` or `vtable` array; returns (name, number, type, note) rows."""
    rows: list[tuple[str, int, TypeRef, str]] = []
    if not is_array(raw):
        problems.append(f"{tname}: '{kind}' must be an array of tables")
        return rows
    seen: set[str] = set()
    for i, entry in enumerate(raw):
        name = entry.get("name") if is_table(entry) else None
        if not isinstance(name, str) or not is_table(entry):
            problems.append(f"{tname}.{kind}[{i}]: entry needs a string 'name'")
            continue
        where = f"{tname}.{name}"
        if name in seen:
            problems.append(f"{where}: duplicate {'field' if kind == 'fields' else 'slot'} name")
        seen.add(name)
        parsed = _parse_entry(where, kind, entry, problems)
        if parsed is not None:
            rows.append((name, *parsed))
    return rows


def _parse_type(tname: str, table: dict[str, object], problems: list[str]) -> OverlayType:
    problems.extend(f"{tname}: unknown key {k!r}" for k in table if k not in _TYPE_KEYS)
    size: int | None = None
    raw_size = table.get("size", "unknown")
    if raw_size == "unknown":
        size = None
    elif isinstance(raw_size, int) and not isinstance(raw_size, bool) and raw_size >= 0:
        size = raw_size
    else:
        problems.append(f"{tname}: 'size' must be a non-negative integer or \"unknown\"")
    super_name = table.get("super")
    if super_name is not None and not isinstance(super_name, str):
        problems.append(f"{tname}: 'super' must be a string")
        super_name = None
    note = table.get("note", "")
    if not isinstance(note, str):
        problems.append(f"{tname}: 'note' must be a string")
        note = ""
    field_rows = _parse_entries(tname, "fields", table.get("fields", []), problems)
    slot_rows = _parse_entries(tname, "vtable", table.get("vtable", []), problems)
    return OverlayType(
        name=tname,
        size=size,
        super_name=super_name,
        fields=tuple(OverlayField(*row) for row in field_rows),
        vtable=tuple(VtableSlot(*row) for row in slot_rows),
        note=note,
    )


def load_overlay(path: Path) -> dict[str, OverlayType]:
    """Load and validate an overlay file, collecting every problem into one error."""
    try:
        with path.open("rb") as fh:
            data = tomllib.load(fh)
    except (OSError, tomllib.TOMLDecodeError, UnicodeDecodeError) as exc:
        msg = f"{path}: {exc}"
        raise OverlayError(msg) from exc
    problems: list[str] = []
    types: dict[str, OverlayType] = {}
    for tname, table in data.items():
        if not is_table(table):
            problems.append(f"{tname}: must be a table")
            continue
        types[tname] = _parse_type(tname, table, problems)
    if problems:
        raise OverlayError(*problems)
    return types
