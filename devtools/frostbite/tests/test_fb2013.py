import pytest
from fb2013_synth import (
    link,
    write_array,
    write_class,
    write_enum,
    write_primitive,
    write_value,
)
from synth import SynthPE

from frostbite_structs.image import Image
from frostbite_structs.layouts import CppType, ProfileError, fb2013, get_profile
from frostbite_structs.layouts.fb2013 import PROFILE
from frostbite_structs.model import EnumValue, Field, Kind, Type

STRING = 6
CSTRING = 7
FLOAT32 = 19
X86_BASE = 0x400000


def _pe(*, pe32: bool = False) -> tuple[SynthPE, int]:
    pe = SynthPE(X86_BASE, pe32=True) if pe32 else SynthPE()
    pe.add_section(".data", 0x10000)
    head = pe.alloc(".data", bytes(8))
    return pe, head


def read_types(image: Image, head: int) -> tuple[Type, ...]:
    return PROFILE.read(image, head).types


def test_reads_class_chain() -> None:
    pe, head = _pe()
    f32 = write_primitive(pe, "Float32", FLOAT32, 4, 4)
    base = write_class(pe, "Base", "game", 0x20, 8, 0, [])
    derived = write_class(pe, "Derived", "game", 0x40, 8, base, [("Speed", 0x30, f32, 0)])
    link(pe, head, [f32, base, derived])
    types = read_types(Image.from_bytes(pe.build()), head)
    by_name = {t.name: t for t in types}
    assert set(by_name) == {"Float32", "Base", "Derived"}
    assert by_name["Derived"].super_name == "Base"
    assert by_name["Derived"].fields == (Field("Speed", 0x30, "Float32", 0),)
    assert by_name["Derived"].namespace == "game"
    assert by_name["Derived"].size == 0x40
    assert by_name["Base"].kind is Kind.CLASS
    assert by_name["Float32"].namespace is None


def test_reads_x86_class_chain() -> None:
    pe, head = _pe(pe32=True)
    f32 = write_primitive(pe, "Float32", FLOAT32, 4, 4)
    base = write_class(pe, "Base", "game", 0x10, 4, 0, [])
    derived = write_class(
        pe, "Derived", "game", 0x20, 4, base, [("Speed", 0x14, f32, 0x2000), ("Hp", 0x18, f32, 0)]
    )
    link(pe, head, [f32, base, derived])
    image = Image.from_bytes(pe.build())
    reflection = PROFILE.read(image, head)
    by_name = {t.name: t for t in reflection.types}
    assert [t.name for t in reflection.types] == ["Float32", "Base", "Derived"]
    assert by_name["Derived"].super_name == "Base"
    assert by_name["Derived"].fields == (
        Field("Speed", 0x14, "Float32", 0x2000),
        Field("Hp", 0x18, "Float32", 0),
    )
    assert by_name["Derived"].namespace == "game"
    assert (by_name["Derived"].size, by_name["Derived"].alignment) == (0x20, 4)
    assert by_name["Base"].super_name is None
    assert reflection.pointer == CppType("const void *", 4, 4)


def test_reads_x86_value_and_enum() -> None:
    pe, head = _pe(pe32=True)
    f32 = write_primitive(pe, "Float32", FLOAT32, 4, 4)
    vec = write_value(pe, "Vec2", "math", 8, 4, [("x", 0, f32, 0), ("y", 4, f32, 0)])
    mode = write_enum(pe, "Mode", "game", [("A", 0), ("B", -1), ("C", 7)])
    arr = write_array(pe, vec)
    link(pe, head, [f32, vec, mode, arr])
    by_name = {t.name: t for t in read_types(Image.from_bytes(pe.build()), head)}
    assert by_name["Vec2"].kind is Kind.VALUE
    assert by_name["Vec2"].fields == (Field("x", 0, "Float32", 0), Field("y", 4, "Float32", 0))
    assert by_name["Mode"].values == (EnumValue("A", 0), EnumValue("B", -1), EnumValue("C", 7))
    assert by_name["Vec2[]"].element == "Vec2"


def test_builtins_from_dump() -> None:
    pe, head = _pe(pe32=True)
    string = write_primitive(pe, "String", STRING, 16, 4)
    cstring = write_primitive(pe, "CString", CSTRING, 4, 4)
    f32 = write_primitive(pe, "Float32", FLOAT32, 4, 4)
    link(pe, head, [string, cstring, f32])
    reflection = PROFILE.read(Image.from_bytes(pe.build()), head)
    assert reflection.builtins == {
        Kind.STRING: CppType("std::array<std::byte, 16>", 16, 4),
        Kind.CSTRING: CppType("const char *", 4, 4),
        Kind.FLOAT32: CppType("float", 4, 4),
    }
    assert reflection.polymorphic_classes


def test_cstring_must_be_pointer_sized() -> None:
    pe, head = _pe(pe32=True)
    link(pe, head, [write_primitive(pe, "CString", CSTRING, 8, 8)])
    with pytest.raises(ProfileError, match=r"CString.*8.*4"):
        PROFILE.read(Image.from_bytes(pe.build()), head)


@pytest.mark.parametrize(("size", "align"), [(4, 0), (0, 4)])
def test_builtin_needs_size_and_alignment(size: int, align: int) -> None:
    pe, head = _pe()
    link(pe, head, [write_primitive(pe, "Float32", FLOAT32, size, align)])
    with pytest.raises(ProfileError, match=rf"Float32.*size {size}, alignment {align}"):
        PROFILE.read(Image.from_bytes(pe.build()), head)


def test_primitive_reflected_twice_must_agree() -> None:
    pe, head = _pe()
    same = [write_primitive(pe, name, FLOAT32, 4, 4) for name in ("Float32", "Float")]
    link(pe, head, same)
    assert PROFILE.read(Image.from_bytes(pe.build()), head).builtins[Kind.FLOAT32].size == 4
    pe, head = _pe()
    link(
        pe,
        head,
        [write_primitive(pe, "Float32", FLOAT32, 4, 4), write_primitive(pe, "Wide", FLOAT32, 8, 8)],
    )
    with pytest.raises(ProfileError, match=r"Wide: Float32 reflected twice"):
        PROFILE.read(Image.from_bytes(pe.build()), head)


def test_self_super_is_a_root_class() -> None:
    pe, head = _pe()
    root = write_class(pe, "Root", "game", 0x10, 8, 0, [])
    pe.put(Image.from_bytes(pe.build()).u64(root) + 0x20, root.to_bytes(8, "little"))
    link(pe, head, [root])
    (typ,) = read_types(Image.from_bytes(pe.build()), head)
    assert typ.super_name is None


def test_reads_value_and_enum() -> None:
    pe, head = _pe()
    f32 = write_primitive(pe, "Float32", FLOAT32, 4, 4)
    vec = write_value(
        pe, "Vec3", "math", 0x10, 16, [("x", 0, f32, 0), ("y", 4, f32, 0), ("z", 8, f32, 0)]
    )
    mode = write_enum(pe, "Mode", "game", [("A", 0), ("B", -1)])
    link(pe, head, [f32, vec, mode])
    by_name = {t.name: t for t in read_types(Image.from_bytes(pe.build()), head)}
    assert by_name["Vec3"].kind is Kind.VALUE
    assert by_name["Vec3"].alignment == 16
    assert [f.offset for f in by_name["Vec3"].fields] == [0, 4, 8]
    assert by_name["Mode"].kind is Kind.ENUM
    assert by_name["Mode"].values == (EnumValue("A", 0), EnumValue("B", -1))


def test_array_named_from_element() -> None:
    pe, head = _pe()
    f32 = write_primitive(pe, "Float32", FLOAT32, 4, 4)
    vec = write_value(pe, "Vec3", None, 0x10, 16, [("x", 0, f32, 0)])
    arr = write_array(pe, vec)
    holder = write_class(pe, "Holder", None, 8, 8, 0, [("Items", 0, arr, 0)])
    link(pe, head, [f32, vec, arr, holder])
    by_name = {t.name: t for t in read_types(Image.from_bytes(pe.build()), head)}
    assert by_name["Vec3[]"].kind is Kind.ARRAY
    assert by_name["Vec3[]"].element == "Vec3"
    assert by_name["Holder"].fields[0].type_name == "Vec3[]"


def test_null_field_type() -> None:
    pe, head = _pe()
    cls = write_class(pe, "C", None, 8, 8, 0, [("Mystery", 0, 0, 0)])
    link(pe, head, [cls])
    (t,) = read_types(Image.from_bytes(pe.build()), head)
    assert t.fields[0].type_name is None


def test_cycle_stops() -> None:
    pe, head = _pe()
    a = write_class(pe, "A", None, 8, 8, 0, [])
    b = write_class(pe, "B", None, 8, 8, 0, [])
    link(pe, head, [a, b])
    pe.put(b + 8, a.to_bytes(8, "little"))
    with pytest.raises(ProfileError, match=rf"cycle.*{a:#x}"):
        read_types(Image.from_bytes(pe.build()), head)


def test_pointer_outside_image() -> None:
    pe, head = _pe()
    a = write_class(pe, "A", None, 8, 8, 0, [])
    link(pe, head, [a])
    bad = 0x7FF000000000
    pe.put(a + 8, bad.to_bytes(8, "little"))
    with pytest.raises(ProfileError, match=f"{bad:#x}"):
        read_types(Image.from_bytes(pe.build()), head)


@pytest.mark.parametrize("code", [24, 31])
def test_unknown_kind_code(code: int) -> None:
    pe, head = _pe()
    t = write_primitive(pe, "Weird", code, 4, 4)
    link(pe, head, [t])
    with pytest.raises(ProfileError, match=rf"Weird.*{code}"):
        read_types(Image.from_bytes(pe.build()), head)


def test_builtins_cover_primitive_kinds() -> None:
    structural = {Kind.CLASS, Kind.VALUE, Kind.ENUM, Kind.ARRAY, Kind.FIXED_ARRAY, Kind.VOID}
    sizes = {Kind.BOOLEAN: 1, Kind.INT8: 1, Kind.UINT8: 1, Kind.INT16: 2, Kind.UINT16: 2}
    sizes |= {Kind.INT32: 4, Kind.UINT32: 4, Kind.FLOAT32: 4, Kind.STRING: 32, Kind.DBOBJECT: 16}
    sizes |= {Kind.GUID: 16, Kind.SHA1: 20}
    pe, head = _pe()
    prims = [
        write_primitive(pe, str(kind), code, sizes.get(kind, 8), min(sizes.get(kind, 8), 8))
        for code, kind in fb2013.KIND_CODES.items()
        if kind not in structural
    ]
    link(pe, head, prims)
    builtins = PROFILE.read(Image.from_bytes(pe.build()), head).builtins
    assert set(builtins) == set(Kind) - structural
    assert builtins[Kind.FILEREF] == CppType("std::array<std::byte, 8>", 8, 8)
    assert builtins[Kind.UINT64] == CppType("std::uint64_t", 8, 8)
    assert get_profile("fb2013") is PROFILE
    with pytest.raises(ProfileError, match="fb2013"):
        get_profile("nope")


@pytest.mark.parametrize(("pe32", "pointer"), [(False, 8), (True, 4)])
def test_alignment_rules(*, pe32: bool, pointer: int) -> None:
    pe, head = _pe(pe32=pe32)
    runtime = write_class(pe, "Runtime", "game", 0x10, 0, 0, [])
    wide = write_class(pe, "Wide", "game", 0x20, 16, 0, [])
    mode = write_enum(pe, "Mode", "game", [("A", 0)], alignment=1)
    message = write_value(pe, "FooMessageBase", "game", 0x10, 255, [])
    packed = write_value(pe, "Packed", "game", 0x10, 8, [])
    link(pe, head, [runtime, wide, mode, message, packed])
    by_name = {t.name: t for t in read_types(Image.from_bytes(pe.build()), head)}
    assert by_name["Runtime"].alignment == pointer
    assert by_name["Wide"].alignment == 16
    assert by_name["Mode"].alignment == 4
    assert by_name["FooMessageBase"].alignment == pointer
    assert by_name["Packed"].alignment == 8


def test_kind_codes_follow_the_fb2013_table() -> None:
    expected = [
        "Void", "DbObject", "ValueType", "Class", "Array", "FixedArray", "String", "CString",
        "Enum", "FileRef", "Boolean", "Int8", "Uint8", "Int16", "Uint16", "Int32", "Uint32",
        "Int64", "Uint64", "Float32", "Float64", "Guid", "SHA1", "ResourceRef",
    ]  # fmt: skip
    assert {code: str(kind) for code, kind in fb2013.KIND_CODES.items()} == dict(
        enumerate(expected)
    )
