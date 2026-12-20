"""Writes fb2013 reflection records into a SynthPE."""

import itertools
import struct
from collections.abc import Sequence

from synth import SynthPE

DATA = ".data"
_INFO_SIZE = 0x40
_KIND_CODES = {"value": 2, "class": 3, "array": 4, "enum": 8}


def _str(pe: SynthPE, text: str) -> int:
    return pe.alloc(DATA, text.encode() + b"\0", align=1)


def _ptr(value: int) -> bytes:
    return struct.pack("<Q", value)


def _module(pe: SynthPE, namespace: str | None) -> int:
    if namespace is None:
        return 0
    return pe.alloc(DATA, _ptr(_str(pe, namespace)))


def _typeinfo(  # noqa: PLR0913 - keyword-only record builder
    pe: SynthPE,
    *,
    name: str | None,
    namespace: str | None,
    code: int,
    size: int,
    align: int,
    count: int,
    tail: dict[int, int],
) -> int:
    info = bytearray(_INFO_SIZE)
    struct.pack_into("<Q", info, 0, _str(pe, name) if name is not None else 0)
    struct.pack_into("<HH", info, 8, code << 4, size)
    struct.pack_into("<Q", info, 0x10, _module(pe, namespace))
    struct.pack_into("<BB", info, 0x18, align, count)
    for off, value in tail.items():
        struct.pack_into("<Q", info, off, value)
    info_va = pe.alloc(DATA, bytes(info))
    return pe.alloc(DATA, _ptr(info_va) + _ptr(0) + bytes(8))


def _field_table(pe: SynthPE, fields: Sequence[tuple[str, int, int, int]]) -> int:
    """Fields are (name, offset, type TypeInfo VA or 0, flags)."""
    if not fields:
        return 0
    blob = bytearray()
    for name, offset, type_ti, flags in fields:
        blob += struct.pack("<QHHIQ", _str(pe, name), flags, offset, 0, type_ti)
    return pe.alloc(DATA, bytes(blob))


def write_class(  # noqa: PLR0913, PLR0917 - signature mirrors the record layout
    pe: SynthPE,
    name: str,
    namespace: str | None,
    size: int,
    align: int,
    super_ti: int,
    fields: Sequence[tuple[str, int, int, int]],
    *,
    code: int = _KIND_CODES["class"],
) -> int:
    """Write a class (or, via `code`, any class-shaped record); returns its TypeInfo VA."""
    return _typeinfo(
        pe,
        name=name,
        namespace=namespace,
        code=code,
        size=size,
        align=align,
        count=len(fields),
        tail={0x20: super_ti, 0x30: _field_table(pe, fields)},
    )


def write_value(  # noqa: PLR0913, PLR0917 - signature mirrors the record layout
    pe: SynthPE,
    name: str,
    namespace: str | None,
    size: int,
    align: int,
    fields: Sequence[tuple[str, int, int, int]],
) -> int:
    return _typeinfo(
        pe,
        name=name,
        namespace=namespace,
        code=_KIND_CODES["value"],
        size=size,
        align=align,
        count=len(fields),
        tail={0x28: _field_table(pe, fields)},
    )


def write_enum(
    pe: SynthPE, name: str, namespace: str | None, values: Sequence[tuple[str, int]]
) -> int:
    blob = bytearray()
    for vname, value in values:
        blob += struct.pack("<QQi4x", _str(pe, vname), 0, value)
    table = pe.alloc(DATA, bytes(blob)) if values else 0
    return _typeinfo(
        pe,
        name=name,
        namespace=namespace,
        code=_KIND_CODES["enum"],
        size=4,
        align=4,
        count=len(values),
        tail={0x20: table},
    )


def write_array(pe: SynthPE, element_ti: int) -> int:
    return _typeinfo(
        pe,
        name=None,
        namespace=None,
        code=_KIND_CODES["array"],
        size=8,
        align=8,
        count=0,
        tail={0x20: element_ti},
    )


def write_primitive(pe: SynthPE, name: str, code: int, size: int, align: int) -> int:
    return _typeinfo(
        pe, name=name, namespace=None, code=code, size=size, align=align, count=0, tail={}
    )


def link(pe: SynthPE, list_global: int, typeinfos: Sequence[int]) -> None:
    """Chain the `next` pointers in order and store the head at `list_global`."""
    for cur, nxt in itertools.pairwise(typeinfos):
        pe.put(cur + 8, _ptr(nxt))
    pe.put(list_global, _ptr(typeinfos[0] if typeinfos else 0))
