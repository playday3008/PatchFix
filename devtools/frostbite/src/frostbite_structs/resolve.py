"""Merge reflected types with a game's overlay into C++-ready structs, validating the overlay."""

from __future__ import annotations

from dataclasses import dataclass, replace
from typing import TYPE_CHECKING, Literal

from frostbite_structs.layouts.base import ProfileError
from frostbite_structs.model import EnumValue, Kind, Type
from frostbite_structs.overlay import OverlayError, OverlayType, TypeRef

if TYPE_CHECKING:
    from collections.abc import Mapping, Sequence

    from frostbite_structs.layouts.base import Reflection

_OVERLAY_BUILTINS: dict[str, tuple[str, int]] = {
    "u8": ("std::uint8_t", 1),
    "u16": ("std::uint16_t", 2),
    "u32": ("std::uint32_t", 4),
    "u64": ("std::uint64_t", 8),
    "i8": ("std::int8_t", 1),
    "i16": ("std::int16_t", 2),
    "i32": ("std::int32_t", 4),
    "i64": ("std::int64_t", 8),
    "f32": ("float", 4),
    "f64": ("double", 8),
    "bool": ("bool", 1),
}
_STRUCT_KINDS = frozenset({Kind.CLASS, Kind.VALUE, Kind.ENUM})
_ENUM_SIZE = 4
_X86_POINTER_SIZE = 4


@dataclass(frozen=True, slots=True)
class Member:
    """A data member; `refs` are structs it points to, `by_value` structs it embeds."""

    name: str
    offset: int
    size: int
    alignment: int
    spelling: str
    origin: Literal["reflected", "overlay"]
    note: str
    refs: tuple[str, ...]
    by_value: tuple[str, ...]


@dataclass(frozen=True, slots=True)
class Slot:
    """A typed vtable slot; `spelling` is the function pointer type `alias` names.

    `refs` are the other structs its signature names, sorted.
    """

    name: str
    index: int
    alias: str
    spelling: str
    note: str
    refs: tuple[str, ...]


@dataclass(frozen=True, slots=True)
class Struct:
    """One emitted type; `size` is None for an overlay-only type of unknown size."""

    name: str
    namespace: str | None
    kind: Literal["class", "value", "enum"]
    size: int | None
    alignment: int
    base: str | None
    members: tuple[Member, ...]
    slots: tuple[Slot, ...]
    values: tuple[EnumValue, ...]
    origin: Literal["reflected", "overlay", "both"]
    note: str
    external: str | None
    has_vtable_ptr: bool


@dataclass(frozen=True, slots=True)
class _Spelled:
    spelling: str
    size: int | None
    alignment: int
    refs: tuple[str, ...] = ()
    by_value: tuple[str, ...] = ()


class _RefError(Exception):
    """A type reference that cannot be spelled; the message is the problem text."""


def _join_ptr(inner: str) -> str:
    return f"{inner}*" if inner.endswith("*") else f"{inner} *"


def _overlaps(offset: int, size: int, other: Member) -> bool:
    return offset < other.offset + other.size and other.offset < offset + size


class _Resolver:
    def __init__(
        self,
        reflection: Reflection,
        overlay: Mapping[str, OverlayType],
        external: Mapping[str, str],
    ) -> None:
        self.types = {t.name: t for t in reflection.types}
        self.overlay = overlay
        self.reflection = reflection
        self.external = external
        self.problems: list[str] = []
        self.done: dict[str, Struct | None] = {}
        self.visiting: set[str] = set()

    def run(self, types: Sequence[Type]) -> dict[str, Struct]:
        seen: set[str] = set()
        for t in types:
            if t.kind in _STRUCT_KINDS:
                if t.alignment < 1:
                    msg = f"{t.name}: profile produced alignment {t.alignment}"
                    raise ProfileError(msg)
                if t.name in seen:
                    self.problems.append(f"{t.name}: reflected more than once")
                seen.add(t.name)
        for name, target in self.external.items():
            mapped = self.types.get(name)
            if mapped is None or mapped.kind is not Kind.VALUE:
                self.problems.append(f"{name}: external {target!r} maps no reflected value type")
        for name in self.overlay:
            other = self.types.get(name)
            if other is not None and other.kind not in _STRUCT_KINDS:
                self.problems.append(f"{name}: names a reflected {other.kind} type, not a struct")
        names = [t.name for t in types if t.kind in _STRUCT_KINDS]
        names += [n for n in self.overlay if n not in self.types]
        out = {n: s for n in dict.fromkeys(names) if (s := self.struct(n)) is not None}
        if self.problems:
            raise OverlayError(*self.problems)
        return out

    def struct(self, name: str) -> Struct | None:
        """Build a struct once; None (with a problem recorded) when it cannot be built."""
        if name in self.done:
            return self.done[name]
        if name in self.visiting:
            self.problems.append(f"{name}: contains or derives from itself")
            return None
        self.visiting.add(name)
        t = self.types.get(name)
        built = self.reflected(t) if t is not None else self.overlay_only(self.overlay[name])
        self.visiting.discard(name)
        self.done[name] = built
        return built

    def reflected(self, t: Type) -> Struct:
        ov = self.overlay.get(t.name)
        origin: Literal["reflected", "both"] = "both" if ov is not None else "reflected"
        note = ov.note if ov is not None else ""
        if ov is not None and ov.size is not None and ov.size != t.size:
            self.problems.append(
                f"{t.name}: size {ov.size:#x} differs from the reflected size {t.size:#x}"
            )
        if ov is not None and ov.super_name is not None:
            self.problems.append(f"{t.name}: super is not allowed on a reflected type")
        if t.kind is Kind.ENUM or t.name in self.external:
            if ov is not None and (ov.fields or ov.vtable):
                what = "an enum" if t.kind is Kind.ENUM else "an external type"
                self.problems.append(f"{t.name}: fields and vtable slots cannot go on {what}")
            kind: Literal["enum", "value"] = "enum" if t.kind is Kind.ENUM else "value"
            return Struct(
                name=t.name,
                namespace=t.namespace,
                kind=kind,
                size=t.size,
                alignment=t.alignment,
                base=None,
                members=(),
                slots=(),
                values=t.values,
                origin=origin,
                note=note,
                external=self.external.get(t.name),
                has_vtable_ptr=False,
            )
        start, base, has_vtable_ptr = self.class_layout(t)
        members, gaps = self.reflected_members(t, start)
        if gaps:
            note = "; ".join(filter(None, [note, "padding covers " + ", ".join(gaps)]))
        if ov is not None:
            if ov.vtable and t.kind is not Kind.CLASS:
                self.problems.append(f"{t.name}: vtable slots need a class")
            reflected_names = {f.name for f in t.fields}
            members = self.add_overlay(
                ov, members, start=start, size=t.size, base=base, reflected_names=reflected_names
            )
        return Struct(
            name=t.name,
            namespace=t.namespace,
            kind="class" if t.kind is Kind.CLASS else "value",
            size=t.size,
            alignment=t.alignment,
            base=base,
            members=tuple(sorted(members, key=lambda m: m.offset)),
            slots=self.slots(t.name, ov),
            values=(),
            origin=origin,
            note=note,
            external=None,
            has_vtable_ptr=has_vtable_ptr,
        )

    def class_layout(self, t: Type) -> tuple[int, str | None, bool]:
        """Where own members may start, the base, and whether this is a polymorphic root."""
        if t.kind is not Kind.CLASS:
            return 0, None, False
        if t.super_name is None:
            if self.reflection.polymorphic_classes:
                return self.reflection.pointer.size, None, True
            return 0, None, False
        base_type = self.types.get(t.super_name)
        if base_type is None or base_type.kind is not Kind.CLASS:
            self.problems.append(f"{t.name}: super {t.super_name!r} is not a reflected class")
            return 0, None, False
        return base_type.size, t.super_name, False

    def reflected_members(self, t: Type, start: int) -> tuple[list[Member], list[str]]:
        """Kept members, and the fields left to padding (unknown type, inside the base)."""
        members: list[Member] = []
        gaps: list[str] = []
        for f in t.fields:
            spelled = self.reflected_field(f.type_name)
            if spelled is None or spelled.size is None or f.offset < start:
                gaps.append(f"{f.name} at {f.offset:#x}")
                continue
            for i, kept in enumerate(members):
                if _overlaps(f.offset, spelled.size, kept):
                    shared = (
                        f"{kept.note}, {f.name}" if kept.note else f"shares bytes with {f.name}"
                    )
                    members[i] = replace(kept, note=shared)
                    break
            else:
                members.append(
                    Member(
                        f.name,
                        f.offset,
                        spelled.size,
                        spelled.alignment,
                        spelled.spelling,
                        "reflected",
                        "",
                        spelled.refs,
                        spelled.by_value,
                    )
                )
        return members, gaps

    def reflected_field(self, type_name: str | None) -> _Spelled | None:
        t = self.types.get(type_name) if type_name is not None else None
        if t is None:
            return None
        builtin = self.reflection.builtins.get(t.kind)
        if builtin is not None:
            return _Spelled(builtin.spelling, builtin.size, builtin.alignment)
        pointer = self.reflection.pointer
        match t.kind:
            case Kind.VALUE | Kind.ENUM:
                return self.by_value(t)
            case Kind.CLASS:
                return _Spelled(f"{t.name} *", pointer.size, pointer.alignment, refs=(t.name,))
            case Kind.ARRAY:
                return _Spelled(pointer.spelling, pointer.size, pointer.alignment)
            case _:
                return None

    def by_value(self, t: Type) -> _Spelled:
        """A reflected value type or enum held by value."""
        spelling = self.external.get(t.name, t.name)
        if t.kind is Kind.ENUM:
            return _Spelled(spelling, _ENUM_SIZE, _ENUM_SIZE, by_value=(t.name,))
        return _Spelled(spelling, t.size, t.alignment, by_value=(t.name,))

    def overlay_only(self, ov: OverlayType) -> Struct | None:
        start, alignment, base = 0, 1, None
        if ov.super_name is not None:
            reflected = self.types.get(ov.super_name)
            known = (reflected is None and ov.super_name in self.overlay) or (
                reflected is not None and reflected.kind in _STRUCT_KINDS
            )
            base_struct = self.struct(ov.super_name) if known else None
            if not known:
                self.problems.append(f"{ov.name}: super {ov.super_name!r} is not a known type")
            elif base_struct is not None and (
                base_struct.kind != "class" or base_struct.size is None
            ):
                self.problems.append(
                    f"{ov.name}: super {ov.super_name!r} is not a class of known size"
                )
            elif base_struct is not None and base_struct.size is not None:
                base, start = ov.super_name, base_struct.size
                alignment = base_struct.alignment
        members = self.add_overlay(
            ov, [], start=start, size=ov.size, base=base, reflected_names=set()
        )
        alignment = max([alignment, *(m.alignment for m in members)])
        return Struct(
            name=ov.name,
            namespace=None,
            kind="class",
            size=ov.size,
            alignment=alignment,
            base=base,
            members=tuple(sorted(members, key=lambda m: m.offset)),
            slots=self.slots(ov.name, ov),
            values=(),
            origin="overlay",
            note=ov.note,
            external=None,
            has_vtable_ptr=False,
        )

    def add_overlay(  # noqa: PLR0913  # the layout bounds of the struct being built
        self,
        ov: OverlayType,
        members: list[Member],
        *,
        start: int,
        size: int | None,
        base: str | None,
        reflected_names: set[str],
    ) -> list[Member]:
        out = list(members)
        for f in ov.fields:
            where = f"{ov.name}.{f.name}"
            try:
                spelled = self.spell(f.type, ov.name, through_ptr=False)
            except _RefError as exc:
                self.problems.append(f"{where}: {exc}")
                continue
            assert spelled.size is not None  # noqa: S101  # spell() refuses unsized by-value types
            end = f.offset + spelled.size
            if f.name in reflected_names:
                problem = "same name as a reflected field"
            elif f.offset < start:
                problem = (
                    f"belongs to {base}" if base is not None else "overlaps the vtable pointer"
                )
            elif size is not None and end > size:
                problem = f"ends at {end:#x}, past the size {size:#x}"
            elif f.offset % spelled.alignment:
                problem = f"offset {f.offset:#x} is not aligned to {spelled.alignment}"
            elif clash := next((m for m in out if _overlaps(f.offset, spelled.size, m)), None):
                problem = f"overlaps {clash.name} at {clash.offset:#x}"
            else:
                out.append(
                    Member(
                        f.name,
                        f.offset,
                        spelled.size,
                        spelled.alignment,
                        spelled.spelling,
                        "overlay",
                        f.note,
                        spelled.refs,
                        spelled.by_value,
                    )
                )
                continue
            self.problems.append(f"{where}: {problem}")
        return out

    def slots(self, name: str, ov: OverlayType | None) -> tuple[Slot, ...]:
        if ov is None:
            return ()
        out: list[Slot] = []
        indices: set[int] = set()
        for s in ov.vtable:
            where = f"{name}.{s.name}"
            if s.index in indices:
                self.problems.append(f"{where}: vtable index {s.index:#x} used twice")
            indices.add(s.index)
            try:
                ret = self.spell_ret(s.type.ret, name)
                spelled_args = [self.spell(a, name, through_ptr=False) for a in s.type.args]
                args = [a.spelling for a in spelled_args]
                named = {r for a in (ret, *spelled_args) for r in (*a.refs, *a.by_value)}
            except _RefError as exc:
                self.problems.append(f"{where}: {exc}")
                continue
            if self.is_aggregate(ret):
                # MSVC member functions return aggregates through a hidden return pointer placed
                # after `this`, which no free-function pointer type reproduces on x86 or x64.
                self.problems.append(
                    f"{where}: virtuals return aggregates through a hidden return pointer; "
                    "declare it as an out parameter instead",
                )
                continue
            if self.reflection.pointer.size == _X86_POINTER_SIZE:
                # MSVC x86 virtuals are __thiscall; __fastcall with an unused edx second
                # parameter matches it (this in ecx, callee pops the rest).
                if not s.type.args or s.type.args[0].kind != "ptr":
                    self.problems.append(f"{where}: x86 virtuals take this first")
                    continue
                args.insert(1, "void *edx")
                spelling = f"{ret.spelling} (__fastcall *)({', '.join(args)})"
            else:
                spelling = f"{ret.spelling} (*)({', '.join(args)})"
            refs = tuple(sorted(named - {name}))
            out.append(Slot(s.name, s.index, s.name + "Fn", spelling, s.note, refs))
        return tuple(sorted(out, key=lambda s: s.index))

    def is_aggregate(self, spelled: _Spelled) -> bool:
        """Whether a by-value type is a struct or an opaque byte array rather than a scalar."""
        if spelled.spelling.startswith("std::array<"):
            return True
        return any(
            (t := self.types.get(n)) is None or t.kind is not Kind.ENUM for n in spelled.by_value
        )

    def spell_ret(self, ret: TypeRef | None, self_name: str) -> _Spelled:
        if ret is None or ret.kind == "void":
            return _Spelled("void", None, 1)
        return self.spell(ret, self_name, through_ptr=False)

    def spell(self, ref: TypeRef, self_name: str, *, through_ptr: bool) -> _Spelled:
        """Spell an overlay type; behind a pointer, classes and unsized types are allowed."""
        pointer = self.reflection.pointer
        match ref.kind:
            case "builtin":
                spelling, size = _OVERLAY_BUILTINS[str(ref.name)]
                return _Spelled(spelling, size, size)
            case "void":
                return _Spelled("void", None, 1)
            case "ptr":
                assert ref.target is not None  # noqa: S101  # the parser always sets it
                inner = self.spell(ref.target, self_name, through_ptr=True)
                refs = inner.refs + inner.by_value
                return _Spelled(_join_ptr(inner.spelling), pointer.size, pointer.alignment, refs)
            case "array":
                assert ref.target is not None  # noqa: S101  # the parser always sets it
                elem = self.spell(ref.target, self_name, through_ptr=through_ptr)
                count = int(ref.count or 0)
                total = elem.size * count if elem.size is not None else None
                spelling = f"std::array<{elem.spelling}, {count}>"
                return _Spelled(spelling, total, elem.alignment, elem.refs, elem.by_value)
            case "fn":
                msg = "function types are only valid as vtable slots"
                raise _RefError(msg)
            case "named":
                name = self_name if ref.name == "Self" else str(ref.name)
                return self.spell_named(name, through_ptr=through_ptr)

    def spell_named(self, name: str, *, through_ptr: bool) -> _Spelled:
        t = self.types.get(name)
        if t is None and name not in self.overlay:
            msg = f"unknown type {name!r}"
            raise _RefError(msg)
        if t is not None and t.kind not in _STRUCT_KINDS:
            spelled = self.reflected_field(name)
            if spelled is None:
                msg = f"type {name!r} has no C++ spelling"
                raise _RefError(msg)
            return spelled
        if t is not None and t.kind is Kind.CLASS and not through_ptr:
            msg = f"{name} is a class; class types are only held through pointers"
            raise _RefError(msg)
        spelling = self.external.get(name, name)
        if through_ptr:
            return _Spelled(spelling, None, 1, by_value=(name,))
        if t is not None:
            return self.by_value(t)
        target = self.struct(name)
        if target is None or target.size is None:
            msg = f"by-value type {name!r} has unknown size"
            raise _RefError(msg)
        return _Spelled(spelling, target.size, target.alignment, by_value=(name,))


def resolve(
    reflection: Reflection,
    overlay: Mapping[str, OverlayType],
    external: Mapping[str, str],
) -> dict[str, Struct]:
    """Merge reflection and overlay into structs keyed by name.

    Raises:
        OverlayError: Every problem found in the overlay, the external map or the reflection.
        ProfileError: The profile produced a struct, value type or enum with alignment below 1.
    """
    return _Resolver(reflection, overlay, external).run(reflection.types)
