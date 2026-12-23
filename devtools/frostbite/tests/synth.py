"""Builds minimal PE32+ (or, with `pe32`, PE32) files for tests."""

import struct

_PAGE = 0x1000
_FILE_ALIGN = 0x200
_HEADERS_SIZE = 0x400


def _align(value: int, alignment: int) -> int:
    return (value + alignment - 1) & ~(alignment - 1)


class _Sec:
    def __init__(self, name: str, va: int, size: int) -> None:
        self.name = name
        self.va = va
        self.size = size
        self.data = bytearray(size)
        # Highest written offset: only that much is stored in the file, so the
        # rest of the section exercises the virtual zero-fill path.
        self.extent = 0
        self.bump = 0


class SynthPE:
    def __init__(self, base: int = 0x140000000, *, pe32: bool = False) -> None:
        self.base = base
        self.pe32 = pe32
        self.pointer_size = 4 if pe32 else 8
        self._sections: list[_Sec] = []
        self._next_rva = _PAGE

    @property
    def size_of_image(self) -> int:
        return self._next_rva

    def add_section(self, name: str, size: int) -> int:
        va = self.base + self._next_rva
        self._sections.append(_Sec(name, va, size))
        self._next_rva += _align(size, _PAGE)
        return va

    def _find(self, va: int, n: int) -> _Sec:
        for sec in self._sections:
            if sec.va <= va and va + n <= sec.va + sec.size:
                return sec
        msg = f"synth: {n} bytes at {va:#x} outside every section"
        raise ValueError(msg)

    def put(self, va: int, data: bytes) -> None:
        sec = self._find(va, len(data))
        off = va - sec.va
        sec.data[off : off + len(data)] = data
        sec.extent = max(sec.extent, off + len(data))

    def ptr(self, value: int) -> bytes:
        """Encode a pointer at this image's width."""
        return value.to_bytes(self.pointer_size, "little")

    def alloc(self, section: str, data: bytes, align: int = 8) -> int:
        sec = next(s for s in self._sections if s.name == section)
        off = _align(sec.bump, align)
        va = sec.va + off
        self.put(va, data)
        sec.bump = off + len(data)
        return va

    def build(self) -> bytes:
        count = len(self._sections)
        # PE32 has a 4-byte BaseOfData before a 4-byte ImageBase, and 4-byte stack and heap
        # sizes, so its optional header (with the 16 data directories) is 0x10 shorter.
        opt_size = 0xE0 if self.pe32 else 0xF0
        machine = 0x14C if self.pe32 else 0x8664
        size_of_image = self._next_rva
        e_lfanew = 0x40
        out = bytearray(_HEADERS_SIZE)
        out[0:2] = b"MZ"
        struct.pack_into("<I", out, 0x3C, e_lfanew)
        out[e_lfanew : e_lfanew + 4] = b"PE\0\0"
        # Machine, NumberOfSections, timestamp, symtab, nsyms, SizeOfOptionalHeader, flags.
        struct.pack_into("<HHIIIHH", out, e_lfanew + 4, machine, count, 0, 0, 0, opt_size, 0x22)
        opt = e_lfanew + 24
        if self.pe32:
            struct.pack_into("<H", out, opt, 0x10B)
            struct.pack_into("<I", out, opt + 28, self.base)
        else:
            struct.pack_into("<H", out, opt, 0x20B)
            struct.pack_into("<Q", out, opt + 24, self.base)
        struct.pack_into("<II", out, opt + 32, _PAGE, _FILE_ALIGN)
        struct.pack_into("<II", out, opt + 56, size_of_image, _HEADERS_SIZE)
        struct.pack_into("<I", out, opt + (92 if self.pe32 else 108), 16)

        table = opt + opt_size
        raw_ptr = _HEADERS_SIZE
        blobs: list[bytes] = []
        for i, sec in enumerate(self._sections):
            raw = _align(sec.extent, _FILE_ALIGN)
            blobs.append(bytes(sec.data[: sec.extent]).ljust(raw, b"\0"))
            struct.pack_into(
                "<8sIIIIIIHHI",
                out,
                table + i * 40,
                sec.name.encode(),
                sec.size,
                sec.va - self.base,
                raw,
                raw_ptr if raw else 0,
                0,
                0,
                0,
                0,
                0x60000020,
            )
            raw_ptr += raw
        return bytes(out) + b"".join(blobs)
