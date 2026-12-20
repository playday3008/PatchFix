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
class Profile:
    """Everything that differs between engine generations."""

    name: str
    read_types: Callable[[Image, int], list[Type]]
    builtins: Mapping[Kind, CppType]
    pointer: CppType
    polymorphic_classes: bool
