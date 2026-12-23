"""Writes fb2013 reflection records into a SynthPE, at the image's pointer width `p`."""

import itertools
import struct
from collections.abc import Sequence

from synth import SynthPE

DATA = ".data"
_KIND_CODES = {"value": 2, "class": 3, "array": 4, "enum": 8}


def _str(pe: SynthPE, text: str) -> int:
    return pe.alloc(DATA, text.encode() + b"\0", align=1)


def _module(pe: SynthPE, namespace: str | None) -> int:
    if namespace is None:
        return 0
    return pe.alloc(DATA, pe.ptr(_str(pe, namespace)))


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
    """`tail` maps a pointer slot index `k` (offset `k * p`) to the pointer stored there."""
    p = pe.pointer_size
    info = bytearray(8 * p)
    info[0:p] = pe.ptr(_str(pe, name) if name is not None else 0)
    struct.pack_into("<HH", info, p, code << 4, size)
    info[2 * p : 3 * p] = pe.ptr(_module(pe, namespace))
    struct.pack_into("<BB", info, 3 * p, align, count)
    for slot, value in tail.items():
        info[slot * p : (slot + 1) * p] = pe.ptr(value)
    info_va = pe.alloc(DATA, bytes(info))
    return pe.alloc(DATA, pe.ptr(info_va) + pe.ptr(0) + bytes(p))


def _field_table(pe: SynthPE, fields: Sequence[tuple[str, int, int, int]]) -> int:
    """Fields are (name, offset, type TypeInfo VA or 0, flags)."""
    if not fields:
        return 0
    blob = bytearray()
    for name, offset, type_ti, flags in fields:
        blob += pe.ptr(_str(pe, name)) + struct.pack("<HH", flags, offset)
        blob += bytes(pe.pointer_size - 4) + pe.ptr(type_ti)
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
        tail={4: super_ti, 6: _field_table(pe, fields)},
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
        tail={5: _field_table(pe, fields)},
    )


def write_enum(
    pe: SynthPE,
    name: str,
    namespace: str | None,
    values: Sequence[tuple[str, int]],
    *,
    alignment: int = 4,
) -> int:
    p = pe.pointer_size
    blob = bytearray()
    for vname, value in values:
        blob += pe.ptr(_str(pe, vname)) + bytes(p) + struct.pack("<i", value) + bytes(p - 4)
    table = pe.alloc(DATA, bytes(blob)) if values else 0
    return _typeinfo(
        pe,
        name=name,
        namespace=namespace,
        code=_KIND_CODES["enum"],
        size=4,
        align=alignment,
        count=len(values),
        tail={4: table},
    )


def write_array(pe: SynthPE, element_ti: int) -> int:
    p = pe.pointer_size
    return _typeinfo(
        pe,
        name=None,
        namespace=None,
        code=_KIND_CODES["array"],
        size=p,
        align=p,
        count=0,
        tail={4: element_ti},
    )


def write_primitive(pe: SynthPE, name: str, code: int, size: int, align: int) -> int:
    return _typeinfo(
        pe, name=name, namespace=None, code=code, size=size, align=align, count=0, tail={}
    )


def link(pe: SynthPE, list_global: int, typeinfos: Sequence[int]) -> None:
    """Chain the `next` pointers in order and store the head at `list_global`."""
    for cur, nxt in itertools.pairwise(typeinfos):
        pe.put(cur + pe.pointer_size, pe.ptr(nxt))
    pe.put(list_global, pe.ptr(typeinfos[0] if typeinfos else 0))
