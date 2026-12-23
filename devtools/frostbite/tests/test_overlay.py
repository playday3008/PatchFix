from pathlib import Path

import pytest

from frostbite_structs.overlay import (
    OverlayError,
    OverlayField,
    OverlayType,
    TypeRef,
    VtableSlot,
    load_overlay,
    parse_type_ref,
)

U32 = TypeRef("builtin", name="u32")
U64 = TypeRef("builtin", name="u64")
VOID = TypeRef("void")


def test_parse_type_refs() -> None:
    assert parse_type_ref("u32") == U32
    assert parse_type_ref("ptr<ComponentCollection>") == TypeRef(
        "ptr", target=TypeRef("named", name="ComponentCollection")
    )
    assert parse_type_ref("ptr<void>") == TypeRef("ptr", target=VOID)
    assert parse_type_ref("f32[4]") == TypeRef(
        "array", target=TypeRef("builtin", name="f32"), count=4
    )
    assert parse_type_ref("u8[0x10]").count == 16
    fn = parse_type_ref("fn(ptr<Self>, ptr<void>) -> u64")
    assert fn == TypeRef(
        "fn",
        args=(
            TypeRef("ptr", target=TypeRef("named", name="Self")),
            TypeRef("ptr", target=VOID),
        ),
        ret=U64,
    )
    assert parse_type_ref("fn() -> void") == TypeRef("fn", ret=VOID)
    assert parse_type_ref(" ptr < u8 > [ 2 ] ").count == 2


@pytest.mark.parametrize("text", ["ptr<>", "u32[]", "fn(u32", "", "u32 u32", "ptr<u32"])
def test_parse_type_ref_rejects(text: str) -> None:
    with pytest.raises(OverlayError):
        parse_type_ref(text)


def test_load_overlay(tmp_path: Path) -> None:
    path = tmp_path / "overlay.toml"
    path.write_text(
        """
[WheelNFS]
size = "unknown"
fields = [
  { name = "SpinAxis",  offset = 0x228, type = "u32", note = "spin" },
  { name = "SteerAxis", offset = 0x22C, type = "u32", note = "steer" },
]

[Light]
super = "Component"
note = "a light"
vtable = [ { name = "Update", index = 0x2C, type = "fn(ptr<Self>, ptr<void>) -> u64", note = "u" } ]
""",
        encoding="utf-8",
    )
    assert load_overlay(path) == {
        "WheelNFS": OverlayType(
            name="WheelNFS",
            size=None,
            super_name=None,
            fields=(
                OverlayField("SpinAxis", 0x228, U32, "spin"),
                OverlayField("SteerAxis", 0x22C, U32, "steer"),
            ),
            vtable=(),
            note="",
        ),
        "Light": OverlayType(
            name="Light",
            size=None,
            super_name="Component",
            fields=(),
            vtable=(
                VtableSlot(
                    "Update",
                    0x2C,
                    parse_type_ref("fn(ptr<Self>, ptr<void>) -> u64"),
                    "u",
                ),
            ),
            note="a light",
        ),
    }


def test_load_overlay_collects_problems(tmp_path: Path) -> None:
    path = tmp_path / "overlay.toml"
    path.write_text(
        """
[A]
sise = 4
fields = [
  { name = "X", offset = 0, type = "u32" },
  { name = "X", offset = 4, type = "u32" },
]

[B]
vtable = [ { name = "Go", index = 1, type = "u32" } ]
""",
        encoding="utf-8",
    )
    with pytest.raises(OverlayError) as info:
        load_overlay(path)
    assert len(info.value.problems) == 3
    problems = info.value.problems
    assert problems[0].startswith("A:")
    assert "sise" in problems[0]
    assert problems[1].startswith("A.X:")
    assert "duplicate" in problems[1]
    assert problems[2].startswith("B.Go:")
    assert "fn" in problems[2]
    assert str(info.value) == "\n".join(problems)


@pytest.mark.parametrize("text", ["u8[010]", "u8[00]", "u8[0]", "u8[0x0]", "u8[0x]"])
def test_array_count_must_be_positive_decimal_or_hex(text: str) -> None:
    with pytest.raises(OverlayError, match="array length"):
        parse_type_ref(text)


def test_non_utf8_overlay_is_an_overlay_error(tmp_path: Path) -> None:
    path = tmp_path / "overlay.toml"
    path.write_bytes(b'[A]\nnote = "\xff"\n')
    with pytest.raises(OverlayError, match=r"overlay\.toml"):
        load_overlay(path)
