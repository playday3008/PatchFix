"""Render a Selection as a C++ header: structs, enums and typed vtables with layout asserts."""

from __future__ import annotations

import re
from dataclasses import dataclass
from typing import TYPE_CHECKING

if TYPE_CHECKING:
    from collections.abc import Callable, Iterable, Sequence

    from frostbite_structs.resolve import Struct
    from frostbite_structs.select import Selection

_INDENT = "    "
_NON_IDENT = re.compile(r"[^0-9A-Za-z_]+")
_DOC_SPECIAL = re.compile(r"[\\@#<]")
_KEYWORDS = frozenset(
    [
        "alignas",
        "alignof",
        "and",
        "and_eq",
        "asm",
        "auto",
        "bitand",
        "bitor",
        "bool",
        "break",
        "case",
        "catch",
        "char",
        "char8_t",
        "char16_t",
        "char32_t",
        "class",
        "compl",
        "concept",
        "const",
        "consteval",
        "constexpr",
        "constinit",
        "const_cast",
        "continue",
        "co_await",
        "co_return",
        "co_yield",
        "decltype",
        "default",
        "delete",
        "do",
        "double",
        "dynamic_cast",
        "else",
        "enum",
        "explicit",
        "export",
        "extern",
        "false",
        "float",
        "for",
        "friend",
        "goto",
        "if",
        "inline",
        "int",
        "long",
        "mutable",
        "namespace",
        "new",
        "noexcept",
        "not",
        "not_eq",
        "nullptr",
        "operator",
        "or",
        "or_eq",
        "private",
        "protected",
        "public",
        "register",
        "reinterpret_cast",
        "requires",
        "return",
        "short",
        "signed",
        "sizeof",
        "static",
        "static_assert",
        "static_cast",
        "struct",
        "switch",
        "template",
        "this",
        "thread_local",
        "throw",
        "true",
        "try",
        "typedef",
        "typeid",
        "typename",
        "union",
        "unsigned",
        "using",
        "virtual",
        "void",
        "volatile",
        "wchar_t",
        "while",
        "xor",
        "xor_eq",
    ]
)
_ORIGIN = {
    "reflected": "Reflected.",
    "overlay": "From overlay.",
    "both": "Reflected; fields from overlay.",
}
# Names stay as reflected, so some are reserved (`_GoalType_Count`) or reuse a base field's name;
# offsetof on a polymorphic struct is conditionally supported and fine on the targeted compilers.
_DIAGNOSTICS_PUSH = (
    "#pragma clang diagnostic push",
    '#pragma clang diagnostic ignored "-Winvalid-offsetof"',
    '#pragma clang diagnostic ignored "-Wreserved-identifier"',
    '#pragma clang diagnostic ignored "-Wshadow-field"',
)
_DIAGNOSTICS_POP = "#pragma clang diagnostic pop"
_ENUM_NOLINT = "// NOLINTNEXTLINE(performance-enum-size)"
# An external type may carry default member initializers, which makes the implicit constructor of
# every struct holding it by value non-trivial. The structs overlay game memory and are never
# constructed, so the check does not apply.
_INIT_NOLINT = "// NOLINTNEXTLINE(cppcoreguidelines-pro-type-member-init)"


class EmitError(Exception):
    """Two names that become the same C++ identifier in one scope."""


def cpp_ident(name: str) -> str:
    """Escape a reflected name into a C++ identifier; valid names come back unchanged.

    Each run of invalid characters becomes one `_`, so `A::B` is `A_B`, not the reserved `A__B`.
    """
    out = _NON_IDENT.sub("_", name)
    if not out or out[0].isdigit():
        out = "_" + out
    return out + "_" if out in _KEYWORDS else out


def _hex(value: int) -> str:
    return f"0x{value:02X}"


def _doc_text(text: str) -> list[str]:
    """Doxygen-safe comment lines, one per line of `text`, with command characters escaped.

    A line ending in a backslash would splice the next source line into the comment, so an
    escaped trailing backslash is closed with an empty HTML comment, which Doxygen drops.
    """
    out: list[str] = []
    for line in text.splitlines() or [""]:
        escaped = _DOC_SPECIAL.sub(lambda m: "\\" + m.group(0), line.rstrip())
        out.append(escaped + "<!---->" if escaped.endswith("\\") else escaped)
    return out


def _banner_lines(entry: str) -> list[str]:
    """Plain `//` lines; a trailing backslash would splice the next line into the comment."""
    return [f"// {line.rstrip(' \t\\')}".rstrip() for line in entry.splitlines() or [""]]


def _is_alignas(alignment: int) -> bool:
    """Whether `alignment` needs `alignas`: a power of two above 1.

    Profiles deliver effective alignments, never the engine's placeholders. Alignment 1 needs
    no `alignas`, and `alignas` rejects a value that is not a power of two.
    """
    return alignment > 1 and alignment & (alignment - 1) == 0


def _check_unique(scope: str, pairs: Iterable[tuple[str, str]]) -> None:
    """Raise if two (original, identifier) pairs share an identifier."""
    seen: dict[str, str] = {}
    for original, ident in pairs:
        if ident in seen:
            msg = f"{scope}: {seen[ident]!r} and {original!r} both become {ident!r}"
            raise EmitError(msg)
        seen[ident] = original


@dataclass(frozen=True, slots=True)
class _Decl:
    """One data member line; `offset` is None for padding, which gets no comment or assert."""

    spelling: str
    name: str
    offset: int | None
    note: str = ""
    overlay: bool = False

    @property
    def comment(self) -> list[str] | None:
        """The trailing comment's lines: offset, origin when it is the overlay, and the note."""
        if self.offset is None:
            return None
        head = _hex(self.offset) + (" (overlay)" if self.overlay else "")
        if not self.note:
            return [head]
        first, *rest = _doc_text(self.note)
        return [f"{head}: {first}", *rest]


def _decl_lines(decls: Sequence[_Decl]) -> list[str]:
    """Declarations with aligned names and per-run aligned trailing comments, as clang-format."""
    split: list[tuple[str, int]] = []
    for d in decls:
        base = d.spelling.rstrip("* ")
        split.append((base, d.spelling[len(base) :].count("*")))
    column = max(len(base) + 1 + stars for base, stars in split)
    texts = [
        base.ljust(column - stars) + "*" * stars + d.name + ";"
        for (base, stars), d in zip(split, decls, strict=True)
    ]
    lines: list[str] = []
    run: list[tuple[str, list[str]]] = []

    def flush() -> None:
        width = max((len(text) for text, _ in run), default=0)
        for text, (first, *rest) in run:
            lines.append(f"{text.ljust(width)} ///< {first}")
            lines.extend(f"{' ' * width} ///< {more}".rstrip() for more in rest)
        run.clear()

    for text, d in zip(texts, decls, strict=True):
        if (comment := d.comment) is not None:
            run.append((text, comment))
            continue
        flush()
        lines.append(text)
    flush()
    return [_INDENT * 2 + line for line in lines]


def _pad(offset: int, size: int) -> _Decl:
    return _Decl(f"std::array<std::byte, {_hex(size)}>", f"_pad{offset:02X}", None)


class _Emitter:
    def __init__(self, selection: Selection, namespace: str, pointer_size: int) -> None:
        self.selection = selection
        self.namespace = namespace
        self.pointer_size = pointer_size
        self.by_name = {s.name: s for s in selection.ordered if s.external is None}
        self.late = self.late_forward()
        self.holds_external = self.external_holders()
        names = sorted({*self.by_name, *selection.forward})
        self.idents = {n: cpp_ident(n) for n in names}
        vtables = [(f"{s.name} vtable", self.idents[s.name] + "Vtable") for s in self.with_slots()]
        _check_unique(f"namespace {namespace}", [*self.idents.items(), *vtables])
        renamed = sorted((n for n, i in self.idents.items() if n != i), key=len, reverse=True)
        self.rename = (
            re.compile("|".join(rf"(?<![\w:]){re.escape(n)}(?!\w)" for n in renamed))
            if renamed
            else None
        )

    def with_slots(self) -> list[Struct]:
        return [s for s in self.selection.ordered if s.slots and s.external is None]

    def external_holders(self) -> set[str]:
        """Structs that contain an external type by value, directly or through members and bases."""
        held = {s.name for s in self.selection.ordered if s.external is not None}
        holders: set[str] = set()
        changed = True
        while changed:
            changed = False
            for s in self.by_name.values():
                if s.name in holders:
                    continue
                if (s.base in held) or any(n in held for m in s.members for n in m.by_value):
                    holders.add(s.name)
                    held.add(s.name)
                    changed = True
        return holders

    def late_forward(self) -> set[str]:
        """Selected structs pointed to before their definition, which need a declaration."""
        index = {s.name: i for i, s in enumerate(self.selection.ordered) if s.external is None}
        late: set[str] = set()
        for i, s in enumerate(self.selection.ordered):
            refs = {r for m in s.members for r in m.refs} | {r for sl in s.slots for r in sl.refs}
            late |= {r for r in refs if index.get(r, -1) > i}
        return late

    def spell(self, spelling: str) -> str:
        if self.rename is None:
            return spelling
        return self.rename.sub(lambda m: self.idents[m.group(0)], spelling)

    def hiding(self, members: Iterable[str]) -> Callable[[str], str]:
        """Qualify the types that member names of one struct body hide (`Realm Realm;`)."""
        hidden = sorted(set(members) & set(self.idents.values()), key=len, reverse=True)
        if not hidden:
            return lambda spelling: spelling
        pattern = re.compile("|".join(rf"(?<![\w:]){re.escape(n)}(?!\w)" for n in hidden))
        return lambda spelling: pattern.sub(lambda m: f"::{self.namespace}::{m.group(0)}", spelling)

    def blocks(self) -> list[list[str]]:
        out: list[list[str]] = []
        forward = sorted({*self.selection.forward, *self.late})
        if forward:
            out.append([self.forward_decl(n) for n in forward])
        for s in self.selection.ordered:
            if s.external is not None:
                out.append(self.external(s, s.external))
            elif s.kind == "enum":
                out.append(self.enum(s))
            else:
                out.append(self.struct(s))
                if s.slots:
                    out.append(self.vtable(s))
        return out

    def forward_decl(self, name: str) -> str:
        target = self.by_name.get(name)
        if name in self.selection.forward_enums or (target is not None and target.kind == "enum"):
            return f"{_INDENT}enum class {self.idents[name]} : std::int32_t;"
        return f"{_INDENT}struct {self.idents[name]};"

    def external(self, s: Struct, spelling: str) -> list[str]:
        out: list[str] = []
        if s.size is not None:
            out.append(f"static_assert({_hex(s.size)} == sizeof({spelling}));")
        out.append(f"static_assert({_hex(s.alignment)} == alignof({spelling}));")
        return [_INDENT + line for line in out]

    def doc(self, s: Struct) -> list[str]:
        where = f"{s.namespace}::{s.name}" if s.namespace else s.name
        base = f" : {s.base}" if s.base else ""
        size = f"size {_hex(s.size)}" if s.size is not None else "size unknown"
        text = f"{where}{base}, {size}. {_ORIGIN[s.origin]}"
        if s.note:
            text += "\n" + s.note
        return [f"/// {line}".rstrip() for line in _doc_text(text)]

    def enum(self, s: Struct) -> list[str]:
        ident = self.idents[s.name]
        names = [cpp_ident(v.name) for v in s.values]
        _check_unique(f"enum {s.name}", zip((v.name for v in s.values), names, strict=True))
        width = max(map(len, names), default=0)
        body = [
            f"{_INDENT}{n.ljust(width)} = {v.value}," for n, v in zip(names, s.values, strict=True)
        ]
        out = [*self.doc(s), _ENUM_NOLINT, f"enum class {ident} : std::int32_t {{", *body, "};"]
        if s.size is not None:
            out.append(f"static_assert({_hex(s.size)} == sizeof({ident}));")
        return [_INDENT + line for line in out]

    def struct(self, s: Struct) -> list[str]:
        ident = self.idents[s.name]
        decls: list[_Decl] = []
        pairs: list[tuple[str, str]] = []
        cursor = 0
        qualify = self.hiding(cpp_ident(m.name) for m in s.members)
        if s.has_vtable_ptr:
            decls.append(_Decl("const void *", "vtable", 0))
            pairs.append(("vtable", "vtable"))
            cursor = self.pointer_size
        elif s.base is not None:
            cursor = self.by_name[s.base].size or 0
        for m in s.members:
            if m.offset > cursor:
                decls.append(_pad(cursor, m.offset - cursor))
            spelling = qualify(self.spell(m.spelling))
            overlay = m.origin == "overlay"
            decls.append(_Decl(spelling, cpp_ident(m.name), m.offset, m.note, overlay))
            pairs.append((m.name, decls[-1].name))
            cursor = m.offset + m.size
        if s.size is not None and s.size > cursor:
            decls.append(_pad(cursor, s.size - cursor))
        pairs += [(d.name, d.name) for d in decls if d.offset is None]
        _check_unique(f"struct {s.name}", pairs)

        align = f"alignas({s.alignment}) " if s.kind == "value" and _is_alignas(s.alignment) else ""
        base = f" : {self.idents[s.base]}" if s.base is not None else ""
        nolint = [_INIT_NOLINT] if s.name in self.holds_external else []
        head = [*self.doc(s), *nolint, f"struct {align}{ident}{base} {{"]
        out = [_INDENT + line for line in head]
        out += _decl_lines(decls) if decls else []
        out.append(f"{_INDENT}}};")
        if s.size is not None:
            out.append(f"{_INDENT}static_assert({_hex(s.size)} == sizeof({ident}));")
        out += [
            f"{_INDENT}static_assert({_hex(d.offset)} == offsetof({ident}, {d.name}));"
            for d in decls
            if d.offset is not None
        ]
        return out

    def vtable(self, s: Struct) -> list[str]:
        ident = self.idents[s.name] + "Vtable"
        aliases = [cpp_ident(sl.alias) for sl in s.slots]
        qualify = self.hiding([*aliases, *(cpp_ident(sl.name) for sl in s.slots)])
        usings: list[str] = []
        run: list[tuple[str, str]] = []

        def flush() -> None:
            width = max((len(alias) for alias, _ in run), default=0)
            usings.extend(f"using {alias.ljust(width)} = {spelling};" for alias, spelling in run)
            run.clear()

        decls: list[_Decl] = []
        cursor = 0
        for sl, alias in zip(s.slots, aliases, strict=True):
            if sl.note:
                flush()
                usings.extend(f"/// {line}".rstrip() for line in _doc_text(sl.note))
            run.append((alias, qualify(self.spell(sl.spelling))))
            if sl.index > cursor:
                spelling = f"std::array<const void *, {_hex(sl.index - cursor)}>"
                decls.append(_Decl(spelling, f"_pad{cursor * self.pointer_size:02X}", None))
            decls.append(_Decl(alias, cpp_ident(sl.name), sl.index * self.pointer_size))
            cursor = sl.index + 1
        flush()
        originals = [*(sl.alias for sl in s.slots), *(sl.name for sl in s.slots)]
        idents = [*aliases, *(d.name for d in decls if d.offset is not None)]
        pads = [(d.name, d.name) for d in decls if d.offset is None]
        _check_unique(f"vtable of {s.name}", [*zip(originals, idents, strict=True), *pads])

        out = [f"{_INDENT}/// Vtable of {s.name}.", f"{_INDENT}struct {ident} {{"]
        out += [_INDENT * 2 + line for line in usings]
        out += ["", *_decl_lines(decls), f"{_INDENT}}};"]
        out += [
            f"{_INDENT}static_assert({_hex(d.offset)} == offsetof({ident}, {d.name}));"
            for d in decls
            if d.offset is not None
        ]
        return out


def emit(
    selection: Selection,
    namespace: str,
    banner: Sequence[str],
    includes: Sequence[str] = (),
    *,
    pointer_size: int,
) -> str:
    """Render the header text; `includes` are user headers that define the external types.

    `pointer_size` is the target's: the width of the vtable pointer and of every vtable slot.

    Raises:
        EmitError: Two names in one scope escape to the same C++ identifier.
    """
    blocks = _Emitter(selection, namespace, pointer_size).blocks()
    body = "\n\n".join("\n".join(block) for block in blocks)
    c_headers = (
        ("cstddef", "std::byte" in body or "offsetof" in body),
        ("cstdint", "std::int" in body or "std::uint" in body),
    )
    groups = [[h for h, used in c_headers if used], ["array"] if "std::array<" in body else []]
    out = [line for entry in banner for line in _banner_lines(entry)]
    out += ["#pragma once", ""]
    for group in groups:
        if group:
            out += [*(f"#include <{h}>" for h in group), ""]
    if includes:
        out += [*(f'#include "{path}"' for path in includes), ""]
    out.append(f"namespace {namespace} {{")
    if body:
        out += [*_DIAGNOSTICS_PUSH, "", body, "", _DIAGNOSTICS_POP]
    out.append(f"}} // namespace {namespace}")
    return "\n".join(out) + "\n"
