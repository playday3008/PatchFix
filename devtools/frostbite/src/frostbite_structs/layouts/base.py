"""Types shared by every layout profile."""

from collections.abc import Callable, Mapping
from dataclasses import dataclass

from frostbite_structs.image import Image
from frostbite_structs.model import Kind, Type


class ProfileError(Exception):
    """A reflection list that cannot be read, or an unknown profile."""


@dataclass(frozen=True, slots=True)
class CppType:
    """How a reflected primitive is spelled in C++, with its layout."""

    spelling: str
    size: int
    alignment: int


@dataclass(frozen=True, slots=True)
class Reflection:
    """The types read from one dump, with the C++ layout of its primitives and pointers.

    `builtins` covers only the primitive kinds the dump reflects.
    """

    types: tuple[Type, ...]
    builtins: Mapping[Kind, CppType]
    pointer: CppType
    polymorphic_classes: bool


@dataclass(frozen=True, slots=True)
class Profile:
    """How one engine generation lays out its reflection; `read` takes the list head global."""

    name: str
    read: Callable[[Image, int], Reflection]
