"""Type guards for values read from parsed TOML."""

from typing import TypeIs


def is_table(value: object) -> TypeIs[dict[str, object]]:
    """Whether `value` is a TOML table (TOML keys are always strings)."""
    return isinstance(value, dict)


def is_array(value: object) -> TypeIs[list[object]]:
    """Whether `value` is a TOML array."""
    return isinstance(value, list)


def is_str_list(value: object) -> TypeIs[list[str]]:
    """Whether `value` is a TOML array holding only strings."""
    return is_array(value) and all(isinstance(v, str) for v in value)
