"""Reflection layout of the 2013-era x64 Frostbite (verified on NFS14.exe v1.4.0.0)."""

from frostbite_structs.image import Image, ImageError
from frostbite_structs.layouts.base import CppType, Profile, ProfileError
from frostbite_structs.model import EnumValue, Field, Kind, Type

# Type code -> kind, from `(TypeInfoData.flags >> 4) & 0x1F`.
KIND_CODES: dict[int, Kind] = {
    0: Kind.VOID,
    1: Kind.DBOBJECT,
    2: Kind.VALUE,
    3: Kind.CLASS,
    4: Kind.ARRAY,
    5: Kind.FIXED_ARRAY,
    6: Kind.STRING,
    7: Kind.CSTRING,
    8: Kind.ENUM,
    9: Kind.FILEREF,
    10: Kind.BOOLEAN,
    11: Kind.INT8,
    12: Kind.UINT8,
    13: Kind.INT16,
    14: Kind.UINT16,
    15: Kind.INT32,
    16: Kind.UINT32,
    17: Kind.INT64,
    18: Kind.UINT64,
    19: Kind.FLOAT32,
    20: Kind.FLOAT64,
    21: Kind.GUID,
    22: Kind.SHA1,
    23: Kind.RESOURCEREF,
}
_FIELD_STRIDE = 0x18
_MAX_ARRAY_NESTING = 8

_OPAQUE = CppType("const void *", 8, 8)
_POINTER = CppType("const void *", 8, 8)

_BUILTINS: dict[Kind, CppType] = {
    Kind.BOOLEAN: CppType("bool", 1, 1),
    Kind.INT8: CppType("std::int8_t", 1, 1),
    Kind.UINT8: CppType("std::uint8_t", 1, 1),
    Kind.INT16: CppType("std::int16_t", 2, 2),
    Kind.UINT16: CppType("std::uint16_t", 2, 2),
    Kind.INT32: CppType("std::int32_t", 4, 4),
    Kind.UINT32: CppType("std::uint32_t", 4, 4),
    Kind.INT64: CppType("std::int64_t", 8, 8),
    Kind.UINT64: CppType("std::uint64_t", 8, 8),
    Kind.FLOAT32: CppType("float", 4, 4),
    Kind.FLOAT64: CppType("double", 8, 8),
    Kind.CSTRING: CppType("const char *", 8, 8),
    Kind.FILEREF: _OPAQUE,
    Kind.RESOURCEREF: _OPAQUE,
    # Reflection reports these as embedded objects, not handles (NFS14: 32 and 16 bytes).
    Kind.STRING: CppType("std::array<std::byte, 32>", 32, 8),
    Kind.DBOBJECT: CppType("std::array<std::byte, 16>", 16, 8),
    Kind.GUID: CppType("std::array<std::byte, 16>", 16, 4),
    Kind.SHA1: CppType("std::array<std::byte, 20>", 20, 1),
}


def _kind(image: Image, info: int, ti: int) -> Kind:
    code = (image.u16(info + 8) >> 4) & 0x1F
    kind = KIND_CODES.get(code)
    if kind is None:
        name = image.cstr(image.u64(info)) if image.u64(info) else "<unnamed>"
        msg = f"type {name!r} at {ti:#x}: unknown kind code {code}"
        raise ProfileError(msg)
    return kind


def _type_name(image: Image, ti: int, depth: int = 0) -> str:
    """Name a type; unnamed arrays are named after their element."""
    info = image.u64(ti)
    if _kind(image, info, ti) is Kind.ARRAY:
        if depth >= _MAX_ARRAY_NESTING:
            msg = f"array type at {ti:#x} nests more than {_MAX_ARRAY_NESTING} deep"
            raise ProfileError(msg)
        elem = image.u64(info + 0x20)
        return f"{_type_name(image, elem, depth + 1) if elem else ''}[]"
    name_ptr = image.u64(info)
    if not name_ptr:
        msg = f"type at {ti:#x} has no name"
        raise ProfileError(msg)
    return image.cstr(name_ptr)


def _field_type_name(image: Image, ptr: int) -> str | None:
    return _type_name(image, ptr) if ptr else None


def _fields(image: Image, table: int, count: int) -> tuple[Field, ...]:
    if not table:
        return ()
    out: list[Field] = []
    for i in range(count):
        at = table + i * _FIELD_STRIDE
        out.append(
            Field(
                image.cstr(image.u64(at)),
                image.u16(at + 0xA),
                _field_type_name(image, image.u64(at + 0x10)),
                image.u16(at + 8),
            )
        )
    return tuple(out)


def _enum_values(image: Image, table: int, count: int) -> tuple[EnumValue, ...]:
    if not table:
        return ()
    return tuple(
        EnumValue(
            image.cstr(image.u64(table + i * _FIELD_STRIDE)),
            image.s32(table + i * _FIELD_STRIDE + 0x10),
        )
        for i in range(count)
    )


def _read_type(image: Image, ti: int) -> Type:
    info = image.u64(ti)
    kind = _kind(image, info, ti)
    module = image.u64(info + 0x10)
    namespace = image.cstr(image.u64(module)) if module and image.u64(module) else None
    size = image.u16(info + 0xA)
    alignment = image.u8(info + 0x18)
    count = image.u8(info + 0x19)
    super_name: str | None = None
    fields: tuple[Field, ...] = ()
    values: tuple[EnumValue, ...] = ()
    element: str | None = None
    if kind is Kind.CLASS:
        # A hierarchy root names itself as its super type.
        super_ti = image.u64(info + 0x20)
        super_name = None if super_ti == ti else _field_type_name(image, super_ti)
        fields = _fields(image, image.u64(info + 0x30), count)
    elif kind is Kind.VALUE:
        fields = _fields(image, image.u64(info + 0x28), count)
    elif kind is Kind.ENUM:
        values = _enum_values(image, image.u64(info + 0x20), count)
    elif kind is Kind.ARRAY:
        element = _field_type_name(image, image.u64(info + 0x20))
    return Type(
        ti,
        _type_name(image, ti),
        namespace,
        kind,
        size,
        alignment,
        super_name,
        fields,
        values,
        element,
    )


def read_types(image: Image, list_global: int) -> list[Type]:
    """Walk the TypeInfo list whose head pointer is stored at `list_global`.

    Raises:
        ProfileError: A pointer leaves the image, the list loops, or a type is malformed.
    """
    types: list[Type] = []
    seen: set[int] = set()
    at = list_global
    try:
        ti = image.u64(list_global)
        while ti:
            if ti in seen:
                msg = f"type list cycle: {ti:#x} reached twice (after {len(types)} types)"
                raise ProfileError(msg)
            seen.add(ti)
            at = ti
            types.append(_read_type(image, ti))
            ti = image.u64(ti + 8)
    except ImageError as exc:
        msg = f"cannot read type list at {at:#x}: {exc}"
        raise ProfileError(msg) from exc
    return types


PROFILE = Profile(
    name="fb2013",
    read_types=read_types,
    builtins=_BUILTINS,
    pointer=_POINTER,
    polymorphic_classes=True,
)
