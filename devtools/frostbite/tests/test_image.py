import pytest
from synth import SynthPE

from frostbite_structs.image import Image, ImageError


def _image(pe: SynthPE) -> Image:
    return Image.from_bytes(pe.build())


def test_maps_sections() -> None:
    pe = SynthPE()
    pe.add_section(".text", 0x1000)
    data_va = pe.add_section(".data", 0x2000)
    img = _image(pe)
    assert img.section(".data").va == data_va
    assert img.section(".data").size == 0x2000
    assert img.base == 0x140000000
    assert img.size_of_image == 0x4000
    assert [s.name for s in img.sections] == [".text", ".data"]
    assert img.pointer_size == 8


def test_pe32() -> None:
    pe = SynthPE(0x400000, pe32=True)
    va = pe.add_section(".data", 0x1000)
    pe.put(va, bytes.fromhex("01 02 03 04 05 06 07 08"))
    img = _image(pe)
    assert img.pointer_size == 4
    assert img.base == 0x400000
    assert img.size_of_image == 0x2000
    assert img.section(".data").va == va == 0x401000
    assert img.ptr(va) == 0x04030201


def test_ptr_is_u64_on_pe32_plus() -> None:
    pe = SynthPE()
    va = pe.add_section(".data", 0x1000)
    pe.put(va, bytes.fromhex("01 02 03 04 05 06 07 08"))
    assert _image(pe).ptr(va) == 0x0807060504030201


def test_unknown_section_raises() -> None:
    pe = SynthPE()
    pe.add_section(".text", 0x1000)
    with pytest.raises(ImageError, match=r"\.rdata"):
        _image(pe).section(".rdata")


def test_reads_little_endian() -> None:
    pe = SynthPE()
    va = pe.add_section(".data", 0x1000)
    pe.put(va, bytes.fromhex("01 02 03 04 05 06 07 08"))
    pe.put(va + 8, b"\xff\xff\xff\xff")
    img = _image(pe)
    assert img.u8(va) == 0x01
    assert img.u16(va) == 0x0201
    assert img.u32(va) == 0x04030201
    assert img.u64(va) == 0x0807060504030201
    assert img.s32(va + 8) == -1
    assert img.u32(va + 8) == 0xFFFFFFFF


def test_cstr() -> None:
    pe = SynthPE()
    va = pe.add_section(".data", 0x1000)
    pe.put(va, b"Name\0")
    assert _image(pe).cstr(va) == "Name"


def test_cstr_unterminated_raises() -> None:
    pe = SynthPE()
    va = pe.add_section(".data", 0x1000)
    pe.put(va, b"Names")
    with pytest.raises(ImageError, match=hex(va)):
        _image(pe).cstr(va, limit=4)


def test_read_outside_raises() -> None:
    pe = SynthPE()
    va = pe.add_section(".data", 0x800)
    img = _image(pe)
    with pytest.raises(ImageError, match=hex(img.base - 1)):
        img.read(img.base - 1, 1)
    gap = va + 0x7FF
    with pytest.raises(ImageError, match=hex(gap)):
        img.read(gap, 2)


def test_virtual_tail_is_zero() -> None:
    pe = SynthPE()
    va = pe.add_section(".data", 0x1000)
    pe.put(va, b"\x11\x22")
    img = _image(pe)
    assert img.read(va, 4) == b"\x11\x22\x00\x00"
    assert img.read(va + 0xFF0, 0x10) == bytes(0x10)


def test_find_wildcards() -> None:
    pe = SynthPE()
    va = pe.add_section(".text", 0x1000)
    pe.put(va + 0x10, bytes.fromhex("48 8B 05 11 22 33 44 C3"))
    pe.put(va + 0x80, bytes.fromhex("48 8B 05 00 00 00 00 C3"))
    pe.put(va + 0x90, bytes.fromhex("48 8B 05 00 00 00 00 C4"))
    img = _image(pe)
    assert img.find("48 8B 05 ? ? ? ? C3") == [va + 0x10, va + 0x80]
    assert img.find("48 8B 05 ?? ?? ?? ?? C3") == [va + 0x10, va + 0x80]
    assert img.find("DE AD BE EF") == []


def test_find_overlapping_and_other_section() -> None:
    pe = SynthPE()
    pe.add_section(".text", 0x1000)
    va = pe.add_section(".data", 0x1000)
    pe.put(va, b"\xaa\xaa\xaa")
    assert _image(pe).find("AA AA", section=".data") == [va, va + 1]
