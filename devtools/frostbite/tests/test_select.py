from dataclasses import replace

import pytest

from frostbite_structs.resolve import Member, Slot, Struct
from frostbite_structs.select import Selection, SelectionError, select


def mem(
    name: str, *, refs: tuple[str, ...] = (), by_value: tuple[str, ...] = (), offset: int = 0
) -> Member:
    return Member(name, offset, 8, 8, "T", "reflected", "", refs, by_value)


def struct(
    name: str,
    *members: Member,
    base: str | None = None,
    origin: str = "reflected",
) -> Struct:
    return Struct(
        name=name,
        namespace=None,
        kind="class",
        size=0x40,
        alignment=8,
        base=base,
        members=members,
        slots=(),
        values=(),
        origin=origin,  # type: ignore[arg-type]  # the tests pass only the three valid literals
        note="",
        external=None,
        has_vtable_ptr=False,
    )


def world() -> dict[str, Struct]:
    return {
        s.name: s
        for s in (
            struct("Base"),
            struct("Vec3"),
            struct("Target"),
            struct("Unused"),
            struct("Derived", mem("pos", by_value=("Vec3",)), base="Base"),
            struct("Holder", mem("target", refs=("Target",))),
        )
    }


def names(sel: Selection) -> list[str]:
    return [s.name for s in sel.ordered]


def test_closure_and_order() -> None:
    sel = select(world(), ["Derived"])
    assert names(sel) == ["Base", "Vec3", "Derived"]
    assert sel.forward == ()


def test_pointer_targets_forward_declared() -> None:
    sel = select(world(), ["Holder"])
    assert names(sel) == ["Holder"]
    assert sel.forward == ("Target",)


def test_pointer_target_in_closure_is_not_forward() -> None:
    sel = select(world(), ["Holder", "Target"])
    assert names(sel) == ["Holder", "Target"]
    assert sel.forward == ()


def test_overlay_types_always_selected() -> None:
    structs = world()
    structs["Patched"] = struct("Patched", origin="both")
    structs["Only"] = struct("Only", origin="overlay")
    sel = select(structs, ["Vec3"])
    assert names(sel) == ["Only", "Patched", "Vec3"]


def test_unknown_root_errors() -> None:
    with pytest.raises(SelectionError, match="Nope") as err:
        select(world(), ["Nope"])
    assert isinstance(err.value, KeyError)
    assert str(err.value) == "unknown root type 'Nope'"


def test_order_is_deterministic() -> None:
    structs = world()
    expected = select(structs, ["Derived", "Holder"])
    items = list(structs.items())
    for shift in range(len(items)):
        rotated = items[shift:] + items[:shift]
        for order in (rotated, rotated[::-1]):
            assert select(dict(order), ["Holder", "Derived"]) == expected


def test_by_value_cycle_errors() -> None:
    structs = {
        s.name: s
        for s in (
            struct("A", mem("b", by_value=("B",))),
            struct("B", mem("a", by_value=("A",))),
            struct("C", mem("a", by_value=("A",))),
        )
    }
    with pytest.raises(SelectionError, match="A, B") as err:
        select(structs, ["C"])
    assert "C" not in str(err.value)


def test_pointer_cycle_is_fine() -> None:
    structs = {
        s.name: s
        for s in (
            struct("A", mem("b", refs=("B",))),
            struct("B", mem("a", refs=("A",))),
        )
    }
    sel = select(structs, ["A"])
    assert names(sel) == ["A"]
    assert sel.forward == ("B",)


def test_external_pointer_target_is_not_forward() -> None:
    structs = world()
    structs["Mat"] = replace(struct("Mat"), kind="value", external="ext::Mat")
    structs["Holder"] = struct("Holder", mem("target", refs=("Target", "Mat")))
    sel = select(structs, ["Holder"])
    assert sel.forward == ("Target",)


def test_slot_refs_are_forward_declared() -> None:
    structs = world()
    structs["Holder"] = replace(
        structs["Holder"],
        members=(),
        slots=(Slot("Poke", 0x10, "PokeFn", "void (*)(Other *)", "", ("Other",)),),
    )
    structs["Other"] = struct("Other")
    sel = select(structs, ["Holder"])
    assert names(sel) == ["Holder"]
    assert sel.forward == ("Other",)


def test_enum_pointer_targets_are_marked() -> None:
    structs = world()
    structs["Mode"] = replace(struct("Mode"), kind="enum")
    structs["Holder"] = struct("Holder", mem("target", refs=("Target", "Mode")))
    sel = select(structs, ["Holder"])
    assert sel.forward == ("Mode", "Target")
    assert sel.forward_enums == frozenset({"Mode"})
