import pytest

from frostbite_structs.layouts import ProfileError
from frostbite_structs.layouts.fb2013 import reflection
from frostbite_structs.model import EnumValue, Field, Kind, Type
from frostbite_structs.overlay import (
    OverlayError,
    OverlayField,
    OverlayType,
    VtableSlot,
    parse_type_ref,
)
from frostbite_structs.resolve import Member, Slot, Struct, resolve

_next_address = iter(range(0x1000, 0x100000, 0x10))


def prim(kind: Kind, size: int) -> Type:
    return Type(next(_next_address), str(kind), "Core", kind, size, size)


PRIMS = (prim(Kind.FLOAT32, 4), prim(Kind.BOOLEAN, 1), prim(Kind.UINT32, 4))


def cls(name: str, size: int, super_name: str | None = None, *fields: Field) -> Type:
    return Type(next(_next_address), name, "Entity", Kind.CLASS, size, 8, super_name, fields)


def fld(name: str, offset: int, type_name: str | None) -> Field:
    return Field(name, offset, type_name, 0)


def ov(
    name: str,
    *fields: OverlayField,
    size: int | None = None,
    super_name: str | None = None,
    vtable: tuple[VtableSlot, ...] = (),
) -> OverlayType:
    return OverlayType(name, size, super_name, fields, vtable, "")


def ofld(name: str, offset: int, type_text: str) -> OverlayField:
    return OverlayField(name, offset, parse_type_ref(type_text), "")


def run(
    types: list[Type], *overlay: OverlayType, external: dict[str, str] | None = None
) -> dict[str, Struct]:
    overlays = {o.name: o for o in overlay}
    return resolve(reflection([*PRIMS, *types], 8), overlays, external or {})


def test_reflected_class_members() -> None:
    structs = run([cls("Base", 0x20), cls("Derived", 0x40, "Base", fld("Speed", 0x30, "Float32"))])
    assert set(structs) == {"Base", "Derived"}
    derived = structs["Derived"]
    assert derived.base == "Base"
    assert derived.origin == "reflected"
    assert derived.members == (Member("Speed", 0x30, 4, 4, "float", "reflected", "", (), ()),)
    assert structs["Base"].has_vtable_ptr
    assert not derived.has_vtable_ptr


def test_reflected_overlap_keeps_first() -> None:
    structs = run(
        [
            cls(
                "Flags",
                0x60,
                None,
                fld("Enabled", 0x50, "Boolean"),
                fld("Visible", 0x50, "Boolean"),
            )
        ]
    )
    (member,) = structs["Flags"].members
    assert member.name == "Enabled"
    assert "Visible" in member.note


def test_unknown_reflected_field_type_becomes_padding() -> None:
    structs = run(
        [
            cls(
                "Holder",
                0x40,
                None,
                fld("Mystery", 0x10, None),
                fld("Ghost", 0x18, "NotAType"),
                fld("Count", 0x20, "Uint32"),
            )
        ]
    )
    holder = structs["Holder"]
    assert [m.name for m in holder.members] == ["Count"]
    assert "Mystery" in holder.note
    assert "Ghost" in holder.note


def test_overlay_adds_fields_to_reflected() -> None:
    structs = run(
        [cls("ComponentCollection", 0x10), cls("ComponentEntity", 0x40)],
        ov("ComponentEntity", ofld("Collection", 0x38, "ptr<ComponentCollection>")),
    )
    entity = structs["ComponentEntity"]
    assert entity.origin == "both"
    (member,) = entity.members
    assert member.spelling == "ComponentCollection *"
    assert member.refs == ("ComponentCollection",)
    assert member.by_value == ()
    assert (member.offset, member.size, member.origin) == (0x38, 8, "overlay")


def test_overlay_errors() -> None:
    types = [cls("Base", 0x20), cls("Derived", 0x40, "Base", fld("Speed", 0x30, "Float32"))]
    bad = ov(
        "Derived",
        ofld("Overlap", 0x30, "u32"),
        ofld("Past", 0x40, "u32"),
        ofld("Misaligned", 0x3A, "u32"),
        ofld("Speed", 0x38, "u8"),
        ofld("Unknown", 0x24, "Nope"),
        ofld("Low", 0x10, "u32"),
        size=0x48,
        super_name="Base",
    )
    with pytest.raises(OverlayError) as info:
        run(types, bad)
    problems = info.value.problems
    assert len(problems) == 8, problems
    expected = [
        "Derived.Overlap: overlaps",
        "Derived.Past: ends at 0x44",
        "Derived.Misaligned: offset 0x3a",
        "Derived.Speed: same name as a reflected field",
        "Derived.Unknown: unknown type 'Nope'",
        "Derived.Low: belongs to Base",
        "Derived: size 0x48",
        "Derived: super",
    ]
    for prefix in expected:
        assert sum(p.startswith(prefix) for p in problems) == 1, (prefix, problems)


def test_overlay_class_by_value_errors() -> None:
    with pytest.raises(OverlayError, match="only held through pointers"):
        run([cls("Thing", 0x20), cls("Owner", 0x40)], ov("Owner", ofld("T", 0x20, "Thing")))


def test_overlay_only_type_unknown_size() -> None:
    structs = run(
        [],
        ov("WheelNFS", ofld("SpinAxis", 0x228, "u32"), ofld("SteerAxis", 0x22C, "u32")),
    )
    wheel = structs["WheelNFS"]
    assert wheel.size is None
    assert wheel.kind == "class"
    assert wheel.origin == "overlay"
    assert not wheel.has_vtable_ptr
    assert [(m.name, m.offset, m.spelling) for m in wheel.members] == [
        ("SpinAxis", 0x228, "std::uint32_t"),
        ("SteerAxis", 0x22C, "std::uint32_t"),
    ]


def test_duplicate_struct_names_error() -> None:
    with pytest.raises(OverlayError, match="Twin: reflected more than once"):
        run([cls("Twin", 0x10), cls("Twin", 0x20)])


def test_overlay_only_super_must_be_known() -> None:
    with pytest.raises(OverlayError, match="Aero: super 'Missing'"):
        run([], ov("Aero", super_name="Missing"))
    with pytest.raises(OverlayError, match="Aero: super 'Float32'"):
        run([], ov("Aero", super_name="Float32"))
    structs = run(
        [cls("Component", 0x30)], ov("Aero", ofld("X", 0x30, "f32"), super_name="Component")
    )
    assert structs["Aero"].base == "Component"
    assert structs["Aero"].members[0].offset == 0x30


def test_vtable_slots() -> None:
    structs = run(
        [cls("Light", 0x100)],
        ov(
            "Light",
            vtable=(
                VtableSlot("Update", 0x2C, parse_type_ref("fn(ptr<Self>, ptr<void>) -> u64"), "n"),
            ),
        ),
    )
    assert structs["Light"].slots == (
        Slot("Update", 0x2C, "UpdateFn", "std::uint64_t (*)(Light *, void *)", "n", ()),
    )


def test_slot_refs_exclude_self() -> None:
    other = cls("Other", 0x10)
    ptr_sig = "fn(ptr<Self>, ptr<Other>, ptr<Other>) -> void"
    structs = run(
        [cls("Light", 0x100), other],
        ov("Light", vtable=(VtableSlot("Poke", 0x10, parse_type_ref(ptr_sig), ""),)),
    )
    assert structs["Light"].slots[0].refs == ("Other",)


def test_external_value_type() -> None:
    transform = Type(0x9000, "LinearTransform", "Core", Kind.VALUE, 0x40, 16)
    structs = run(
        [transform, cls("Spatial", 0x80, None, fld("Transform", 0x40, "LinearTransform"))],
        external={"LinearTransform": "games::nfs::rivals::LinearTransform"},
    )
    assert structs["LinearTransform"].external == "games::nfs::rivals::LinearTransform"
    assert structs["LinearTransform"].members == ()
    (member,) = structs["Spatial"].members
    assert member.spelling == "games::nfs::rivals::LinearTransform"
    assert (member.size, member.alignment) == (0x40, 16)
    assert member.by_value == ("LinearTransform",)


def test_slot_refs_include_return_type() -> None:
    ret = cls("Ret", 0x10)
    sig = "fn(ptr<Self>) -> ptr<Ret>"
    structs = run(
        [cls("Light", 0x100), ret],
        ov("Light", vtable=(VtableSlot("Get", 0x10, parse_type_ref(sig), ""),)),
    )
    assert structs["Light"].slots[0].refs == ("Ret",)


def test_zero_alignment_is_a_profile_bug() -> None:
    base = Type(next(_next_address), "Base", "Entity", Kind.CLASS, 0x10, 0)
    with pytest.raises(ProfileError, match=r"Base.*alignment 0"):
        run([base], ov("Empty", size=0x10, super_name="Base"))


def test_x86_pointer_width() -> None:
    target = cls("Target", 0x8)
    holder = cls("Holder", 0x10, None, fld("Next", 0x4, "Target"))
    ref = reflection([*PRIMS, target, holder], 4)
    structs = resolve(ref, {"Holder": ov("Holder", ofld("Raw", 0x8, "ptr<u8>"))}, {})
    (nxt, raw) = structs["Holder"].members
    assert (nxt.offset, nxt.size, nxt.alignment, nxt.spelling) == (4, 4, 4, "Target *")
    assert (raw.offset, raw.size, raw.alignment) == (8, 4, 4)


def _x86_slots(sig: str) -> dict[str, Struct]:
    ref = reflection([*PRIMS, cls("Light", 0x100)], 4)
    overlay = {"Light": ov("Light", vtable=(VtableSlot("Update", 3, parse_type_ref(sig), ""),))}
    return resolve(ref, overlay, {})


def test_x86_slot_is_fastcall_with_edx() -> None:
    structs = _x86_slots("fn(ptr<Self>, u32) -> u8")
    (slot,) = structs["Light"].slots
    assert slot.spelling == "std::uint8_t (__fastcall *)(Light *, void *edx, std::uint32_t)"
    structs = _x86_slots("fn(ptr<Self>) -> void")
    assert structs["Light"].slots[0].spelling == "void (__fastcall *)(Light *, void *edx)"


@pytest.mark.parametrize("pointer_size", [4, 8])
@pytest.mark.parametrize("ret", ["Vec3", "Guid"])
def test_slot_rejects_aggregate_return(pointer_size: int, ret: str) -> None:
    vec3 = Type(0, "Vec3", "Core", Kind.VALUE, 16, 16, fields=(Field("x", 0, "Float32", 0),))
    guid = Type(0, "Guid", None, Kind.GUID, 16, 4)
    ref = reflection([*PRIMS, guid, vec3, cls("Light", 0x100)], pointer_size)
    sig = parse_type_ref(f"fn(ptr<Self>) -> {ret}")
    overlay = {"Light": ov("Light", vtable=(VtableSlot("Get", 3, sig, ""),))}
    with pytest.raises(OverlayError, match=r"Light\.Get: .*return pointer"):
        resolve(ref, overlay, {})


@pytest.mark.parametrize("pointer_size", [4, 8])
def test_slot_allows_scalar_enum_and_pointer_returns(pointer_size: int) -> None:
    mode = Type(0, "Mode", None, Kind.ENUM, 4, 4, values=(EnumValue("A", 0),))
    ref = reflection([*PRIMS, mode, cls("Light", 0x100)], pointer_size)
    slots = tuple(
        VtableSlot(n, i, parse_type_ref(f"fn(ptr<Self>) -> {r}"), "")
        for i, (n, r) in enumerate([("A", "u32"), ("B", "Mode"), ("C", "ptr<Self>"), ("D", "f32")])
    )
    structs = resolve(ref, {"Light": ov("Light", vtable=slots)}, {})
    assert len(structs["Light"].slots) == len(slots)


@pytest.mark.parametrize("sig", ["fn() -> void", "fn(u32) -> void"])
def test_x86_slot_needs_this_first(sig: str) -> None:
    with pytest.raises(OverlayError, match=r"Light\.Update: x86 virtuals take this first"):
        _x86_slots(sig)
