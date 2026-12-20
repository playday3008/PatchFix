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
from frostbite_structs.layouts import ProfileError, fb2013, get_profile
from frostbite_structs.layouts.fb2013 import PROFILE, read_types
from frostbite_structs.model import EnumValue, Field, Kind

FLOAT32 = 19


def _pe() -> tuple[SynthPE, int]:
    pe = SynthPE()
    pe.add_section(".data", 0x10000)
    head = pe.alloc(".data", bytes(8))
    return pe, head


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


def test_unknown_kind_code() -> None:
    pe, head = _pe()
    t = write_primitive(pe, "Weird", 31, 4, 4)
    link(pe, head, [t])
    with pytest.raises(ProfileError, match=r"Weird.*31"):
        read_types(Image.from_bytes(pe.build()), head)


def test_builtins_cover_primitive_kinds() -> None:
    structural = {Kind.CLASS, Kind.VALUE, Kind.ENUM, Kind.ARRAY, Kind.FIXED_ARRAY, Kind.VOID}
    assert set(Kind) - structural <= set(PROFILE.builtins)
    assert get_profile("fb2013") is PROFILE
    with pytest.raises(ProfileError, match="fb2013"):
        get_profile("nope")


def test_kind_codes_follow_the_fb2013_table() -> None:
    expected = [
        "Void", "DbObject", "ValueType", "Class", "Array", "FixedArray", "String", "CString",
        "Enum", "FileRef", "Boolean", "Int8", "Uint8", "Int16", "Uint16", "Int32", "Uint32",
        "Int64", "Uint64", "Float32", "Float64", "Guid", "SHA1", "ResourceRef",
    ]  # fmt: skip
    assert {code: str(kind) for code, kind in fb2013.KIND_CODES.items()} == dict(
        enumerate(expected)
    )
