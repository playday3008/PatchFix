"""Read access to a PE32 or PE32+ memory dump by virtual address."""

import re
import struct
from dataclasses import dataclass
from pathlib import Path
from typing import Self

_PE_MAGIC_32 = 0x10B
_PE_MAGIC_64 = 0x20B
_SECTION_HEADER_SIZE = 40
_HEX_BYTE = re.compile(r"[0-9A-Fa-f]{2}")


class ImageError(Exception):
    """A malformed image or an access outside of it."""


@dataclass(frozen=True, slots=True)
class Section:
    """A mapped section: absolute virtual address and virtual size."""

    name: str
    va: int
    size: int


@dataclass(frozen=True, slots=True)
class _Mapped:
    section: Section
    raw: memoryview  # file bytes; the rest of the virtual size reads as zero


class Image:
    """A PE32 or PE32+ file mapped at its preferred base, readable by absolute VA.

    `pointer_size` is 4 for PE32 and 8 for PE32+.
    """

    base: int
    size_of_image: int
    pointer_size: int
    sections: tuple[Section, ...]

    def __init__(
        self, base: int, size_of_image: int, pointer_size: int, mapped: list[_Mapped]
    ) -> None:
        """Use `from_bytes` or `from_path` instead."""
        self.base = base
        self.size_of_image = size_of_image
        self.pointer_size = pointer_size
        self._mapped = sorted(mapped, key=lambda m: m.section.va)
        self.sections = tuple(m.section for m in self._mapped)

    @classmethod
    def from_bytes(cls, data: bytes) -> Self:
        """Parse a PE32 or PE32+ file; section data is referenced, not copied.

        Raises:
            ImageError: The headers are truncated or not a PE32 or PE32+ image.
        """
        view = memoryview(data)
        try:
            return cls._parse(view)
        except struct.error as exc:
            msg = f"truncated PE headers: {exc}"
            raise ImageError(msg) from exc

    @classmethod
    def from_path(cls, path: Path) -> Self:
        """Read and parse a PE32 or PE32+ file from disk."""
        return cls.from_bytes(path.read_bytes())

    @classmethod
    def _parse(cls, view: memoryview) -> Self:
        if bytes(view[:2]) != b"MZ":
            msg = "missing MZ signature"
            raise ImageError(msg)
        (e_lfanew,) = struct.unpack_from("<I", view, 0x3C)
        if bytes(view[e_lfanew : e_lfanew + 4]) != b"PE\0\0":
            msg = f"missing PE signature at {e_lfanew:#x}"
            raise ImageError(msg)
        nsec, opt_size = struct.unpack_from("<2xH12xH", view, e_lfanew + 4)
        opt = e_lfanew + 24
        (magic,) = struct.unpack_from("<H", view, opt)
        if magic == _PE_MAGIC_64:
            pointer_size = 8
            (base,) = struct.unpack_from("<Q", view, opt + 24)
        elif magic == _PE_MAGIC_32:
            pointer_size = 4
            (base,) = struct.unpack_from("<I", view, opt + 28)
        else:
            msg = f"not a PE32 or PE32+ image (optional header magic {magic:#x})"
            raise ImageError(msg)
        (size_of_image,) = struct.unpack_from("<I", view, opt + 56)

        mapped: list[_Mapped] = []
        table = opt + opt_size
        for i in range(nsec):
            name, vsize, rva, rawsize, rawptr = struct.unpack_from(
                "<8s4I", view, table + i * _SECTION_HEADER_SIZE
            )
            n = min(rawsize, vsize)
            if rawptr + n > len(view):
                msg = f"section {name!r} raw data past end of file"
                raise ImageError(msg)
            section = Section(name.rstrip(b"\0").decode("ascii", "replace"), base + rva, vsize)
            mapped.append(_Mapped(section, view[rawptr : rawptr + n]))
        return cls(base, size_of_image, pointer_size, mapped)

    def read(self, va: int, n: int) -> bytes:
        """Return `n` bytes at `va`, possibly spanning adjacent sections.

        Raises:
            ImageError: Any byte of the range is not mapped.
        """
        if n < 0:
            msg = f"negative read length {n} at {va:#x}"
            raise ImageError(msg)
        out = bytearray()
        cur = va
        end = va + n
        while cur < end:
            m = self._containing(cur)
            if m is None:
                msg = f"read of {n} bytes at {va:#x}: {cur:#x} is not mapped"
                raise ImageError(msg)
            sec = m.section
            off = cur - sec.va
            take = min(end, sec.va + sec.size) - cur
            have = max(0, min(take, len(m.raw) - off))
            out += m.raw[off : off + have]
            out += bytes(take - have)
            cur += take
        return bytes(out)

    def _containing(self, va: int) -> _Mapped | None:
        for m in self._mapped:
            if m.section.va <= va < m.section.va + m.section.size:
                return m
        return None

    def u8(self, va: int) -> int:
        """Read an unsigned 8-bit value."""
        return self.read(va, 1)[0]

    def u16(self, va: int) -> int:
        """Read an unsigned little-endian 16-bit value."""
        return int.from_bytes(self.read(va, 2), "little")

    def u32(self, va: int) -> int:
        """Read an unsigned little-endian 32-bit value."""
        return int.from_bytes(self.read(va, 4), "little")

    def u64(self, va: int) -> int:
        """Read an unsigned little-endian 64-bit value."""
        return int.from_bytes(self.read(va, 8), "little")

    def ptr(self, va: int) -> int:
        """Read a pointer: u32 in a PE32 image, u64 in a PE32+ image."""
        return int.from_bytes(self.read(va, self.pointer_size), "little")

    def s32(self, va: int) -> int:
        """Read a signed little-endian 32-bit value."""
        return int.from_bytes(self.read(va, 4), "little", signed=True)

    def cstr(self, va: int, limit: int = 512) -> str:
        """Read a NUL-terminated string of at most `limit` bytes (terminator excluded).

        Raises:
            ImageError: No terminator within `limit` bytes, or the range is unmapped.
        """
        out = bytearray()
        for i in range(limit):
            b = self.u8(va + i)
            if b == 0:
                return out.decode("utf-8", "replace")
            out.append(b)
        msg = f"unterminated string at {va:#x} (limit {limit})"
        raise ImageError(msg)

    def section(self, name: str) -> Section:
        """Return the section called `name`.

        Raises:
            ImageError: No such section.
        """
        for s in self.sections:
            if s.name == name:
                return s
        msg = f"no section {name!r}"
        raise ImageError(msg)

    def find(self, pattern: str, section: str = ".text") -> list[int]:
        """Return the VAs of every (overlapping) match of an IDA-style byte pattern.

        `?` and `??` match any byte.

        Raises:
            ImageError: No such section, or the pattern is malformed.
        """
        sec = self.section(section)
        parts: list[bytes] = []
        for tok in pattern.split():
            if tok in {"?", "??"}:
                parts.append(b".")
            elif _HEX_BYTE.fullmatch(tok):
                parts.append(re.escape(bytes.fromhex(tok)))
            else:
                msg = f"bad pattern token {tok!r} in {pattern!r}"
                raise ImageError(msg)
        if not parts:
            msg = "empty pattern"
            raise ImageError(msg)
        rx = re.compile(b"".join(parts), re.DOTALL)
        data = self.read(sec.va, sec.size)
        hits: list[int] = []
        pos = 0
        while (m := rx.search(data, pos)) is not None:
            hits.append(sec.va + m.start())
            pos = m.start() + 1
        return hits
