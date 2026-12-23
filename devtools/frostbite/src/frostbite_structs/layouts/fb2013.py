"""Reflection layout of the 2013-era Frostbite, x64 and x86.

Every offset is a multiple of the pointer size `p`, plus a constant where a small field follows
a pointer; both builds share the multiples and the constants.

Verified on:
- NFS14.exe (v1.4.0.0, x64)
- NFS14_x86.exe (v1.4.0.0, x86)

Not every game of the generation shares it: late Battlefield 4 patches store the alignment and
field count at `3p` as two u16 instead of two u8, so they need their own layout.
"""

from collections.abc import Sequence

from frostbite_structs.image import Image, ImageError
from frostbite_structs.layouts.base import CppType, Profile, ProfileError, Reflection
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
_UNRECORDED_VALUE_ALIGNMENT = 255
_MAX_ARRAY_NESTING = 8

# Primitives with a fixed C++ type; size and alignment still come from the dump.
_SCALARS: dict[Kind, str] = {
    Kind.BOOLEAN: "bool",
    Kind.INT8: "std::int8_t",
    Kind.UINT8: "std::uint8_t",
    Kind.INT16: "std::int16_t",
    Kind.UINT16: "std::uint16_t",
    Kind.INT32: "std::int32_t",
    Kind.UINT32: "std::uint32_t",
    Kind.INT64: "std::int64_t",
    Kind.UINT64: "std::uint64_t",
    Kind.FLOAT32: "float",
    Kind.FLOAT64: "double",
    Kind.CSTRING: "const char *",
}
# Primitives that reflection reports as embedded objects of their own size, not as handles.
_OPAQUE = frozenset(
    {Kind.STRING, Kind.DBOBJECT, Kind.FILEREF, Kind.RESOURCEREF, Kind.GUID, Kind.SHA1}
)


class _Layout:
    """Reads the reflection records of one image, at offsets derived from its pointer size `p`."""

    def __init__(self, image: Image) -> None:
        self.image = image
        p = image.pointer_size
        # TypeInfo
        self.ti_next = p
        # TypeInfoData
        self.flags = p
        self.size = p + 2
        self.module = 2 * p
        self.alignment = 3 * p
        self.count = 3 * p + 1
        self.class_super = 4 * p
        self.class_fields = 6 * p
        self.value_fields = 5 * p
        self.enum_table = 4 * p
        self.array_element = 4 * p
        # FieldInfoData, also the enumerator record
        self.field_stride = 3 * p
        self.field_flags = p
        self.field_offset = p + 2
        self.field_type = 2 * p

    def kind(self, info: int, ti: int) -> Kind:
        image = self.image
        code = (image.u16(info + self.flags) >> 4) & 0x1F
        kind = KIND_CODES.get(code)
        if kind is None:
            name = image.cstr(image.ptr(info)) if image.ptr(info) else "<unnamed>"
            msg = f"type {name!r} at {ti:#x}: unknown kind code {code}"
            raise ProfileError(msg)
        return kind

    def type_name(self, ti: int, depth: int = 0) -> str:
        """Name a type; unnamed arrays are named after their element."""
        image = self.image
        info = image.ptr(ti)
        if self.kind(info, ti) is Kind.ARRAY:
            if depth >= _MAX_ARRAY_NESTING:
                msg = f"array type at {ti:#x} nests more than {_MAX_ARRAY_NESTING} deep"
                raise ProfileError(msg)
            elem = image.ptr(info + self.array_element)
            return f"{self.type_name(elem, depth + 1) if elem else ''}[]"
        name_ptr = image.ptr(info)
        if not name_ptr:
            msg = f"type at {ti:#x} has no name"
            raise ProfileError(msg)
        return image.cstr(name_ptr)

    def maybe_name(self, ti: int) -> str | None:
        return self.type_name(ti) if ti else None

    def fields(self, table: int, count: int) -> tuple[Field, ...]:
        image = self.image
        if not table:
            return ()
        out: list[Field] = []
        for i in range(count):
            at = table + i * self.field_stride
            out.append(
                Field(
                    image.cstr(image.ptr(at)),
                    image.u16(at + self.field_offset),
                    self.maybe_name(image.ptr(at + self.field_type)),
                    image.u16(at + self.field_flags),
                )
            )
        return tuple(out)

    def enum_values(self, table: int, count: int) -> tuple[EnumValue, ...]:
        image = self.image
        if not table:
            return ()
        return tuple(
            EnumValue(
                image.cstr(image.ptr(table + i * self.field_stride)),
                image.s32(table + i * self.field_stride + self.field_type),
            )
            for i in range(count)
        )

    def effective_alignment(self, kind: Kind, size: int, recorded: int) -> int:
        """The alignment a type has inside a struct, where the record holds a placeholder.

        Measured on both NFS14 builds; other games of this generation are unverified, and no
        other reflection tool documents these values. The 1823 classes recording 0 have no
        creation function and a vtable, and their sizes are multiples of p; on x64, 690 of them
        are 8 mod 16, on x86 681 are 4 mod 8, so any alignment above p would round those sizes
        up: the alignment is p. (Frosty Toolsuite reads 0 on runtime-only classes as 4, its
        32-bit EBX layout value, not the native alignment.) Every enum records 1 though each
        enum field sits at a multiple of 4. The 29 `*MessageBase` value types record 255; that
        maps to p, but all 29 sizes are multiples of 8, so the x86 dump cannot tell 4 from 8.
        Harmless: nothing embeds those types.
        """
        p = self.image.pointer_size
        if kind is Kind.CLASS and recorded == 0:
            return p
        if kind is Kind.ENUM:
            return size
        if kind is Kind.VALUE and recorded == _UNRECORDED_VALUE_ALIGNMENT:
            return p
        return recorded

    def read_type(self, ti: int) -> Type:
        image = self.image
        info = image.ptr(ti)
        kind = self.kind(info, ti)
        module = image.ptr(info + self.module)
        namespace = image.cstr(image.ptr(module)) if module and image.ptr(module) else None
        count = image.u8(info + self.count)
        super_name: str | None = None
        fields: tuple[Field, ...] = ()
        values: tuple[EnumValue, ...] = ()
        element: str | None = None
        if kind is Kind.CLASS:
            # A hierarchy root names itself as its super type.
            super_ti = image.ptr(info + self.class_super)
            super_name = None if super_ti == ti else self.maybe_name(super_ti)
            fields = self.fields(image.ptr(info + self.class_fields), count)
        elif kind is Kind.VALUE:
            fields = self.fields(image.ptr(info + self.value_fields), count)
        elif kind is Kind.ENUM:
            values = self.enum_values(image.ptr(info + self.enum_table), count)
        elif kind is Kind.ARRAY:
            element = self.maybe_name(image.ptr(info + self.array_element))
        size = image.u16(info + self.size)
        return Type(
            ti,
            self.type_name(ti),
            namespace,
            kind,
            size,
            self.effective_alignment(kind, size, image.u8(info + self.alignment)),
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
    layout = _Layout(image)
    types: list[Type] = []
    seen: set[int] = set()
    at = list_global
    try:
        ti = image.ptr(list_global)
        while ti:
            if ti in seen:
                msg = f"type list cycle: {ti:#x} reached twice (after {len(types)} types)"
                raise ProfileError(msg)
            seen.add(ti)
            at = ti
            types.append(layout.read_type(ti))
            ti = image.ptr(ti + layout.ti_next)
    except ImageError as exc:
        msg = f"cannot read type list at {at:#x}: {exc}"
        raise ProfileError(msg) from exc
    return types


def _builtin(t: Type) -> CppType:
    if t.kind in _SCALARS:
        return CppType(_SCALARS[t.kind], t.size, t.alignment)
    return CppType(f"std::array<std::byte, {t.size}>", t.size, t.alignment)


def reflection(types: Sequence[Type], pointer_size: int) -> Reflection:
    """Bundle `types` with the C++ layout of the primitives they reflect.

    Raises:
        ProfileError: A primitive has size or alignment below 1, CString is not pointer-sized,
            or one primitive kind is reflected twice with different layouts.
    """
    builtins: dict[Kind, CppType] = {}
    for t in types:
        if t.kind not in _SCALARS and t.kind not in _OPAQUE:
            continue
        if t.size < 1 or t.alignment < 1:
            msg = f"{t.name}: {t.kind} has size {t.size}, alignment {t.alignment}"
            raise ProfileError(msg)
        if t.kind is Kind.CSTRING and t.size != pointer_size:
            msg = f"{t.name}: CString is {t.size} bytes but pointers are {pointer_size}"
            raise ProfileError(msg)
        builtin = _builtin(t)
        if builtins.setdefault(t.kind, builtin) != builtin:
            msg = f"{t.name}: {t.kind} reflected twice with different size or alignment"
            raise ProfileError(msg)
    pointer = CppType("const void *", pointer_size, pointer_size)
    return Reflection(tuple(types), builtins, pointer, polymorphic_classes=True)


def read(image: Image, list_global: int) -> Reflection:
    """Read the type list at `list_global` and the primitive layouts it reflects.

    Raises:
        ProfileError: The list cannot be read or its primitives are inconsistent.
    """
    return reflection(read_types(image, list_global), image.pointer_size)


PROFILE = Profile(name="fb2013", read=read)
