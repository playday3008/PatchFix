"""Game-independent description of reflected types."""

from dataclasses import dataclass
from enum import StrEnum


class Kind(StrEnum):
    """Reflected type category, in Frostbite type-code order."""

    VOID = "Void"
    DBOBJECT = "DbObject"
    VALUE = "ValueType"
    CLASS = "Class"
    ARRAY = "Array"
    FIXED_ARRAY = "FixedArray"
    STRING = "String"
    CSTRING = "CString"
    ENUM = "Enum"
    FILEREF = "FileRef"
    BOOLEAN = "Boolean"
    INT8 = "Int8"
    UINT8 = "Uint8"
    INT16 = "Int16"
    UINT16 = "Uint16"
    INT32 = "Int32"
    UINT32 = "Uint32"
    INT64 = "Int64"
    UINT64 = "Uint64"
    FLOAT32 = "Float32"
    FLOAT64 = "Float64"
    GUID = "Guid"
    SHA1 = "SHA1"
    RESOURCEREF = "ResourceRef"


@dataclass(frozen=True, slots=True)
class Field:
    """A reflected member; `type_name` is None when the type pointer is null."""

    name: str
    offset: int
    type_name: str | None
    flags: int


@dataclass(frozen=True, slots=True)
class EnumValue:
    """A reflected enumerator."""

    name: str
    value: int


@dataclass(frozen=True, slots=True)
class Type:
    """One reflected type, identified by the address of its TypeInfo."""

    address: int
    name: str
    namespace: str | None
    kind: Kind
    size: int
    alignment: int
    super_name: str | None = None
    fields: tuple[Field, ...] = ()
    values: tuple[EnumValue, ...] = ()
    element: str | None = None
