"""Pick the structs a game's header emits and order them so each follows what it needs."""

from __future__ import annotations

import heapq
from dataclasses import dataclass
from typing import TYPE_CHECKING

if TYPE_CHECKING:
    from collections.abc import Mapping, Sequence

    from frostbite_structs.resolve import Struct


class SelectionError(KeyError):
    """A root that names no struct, or by-value dependencies that loop."""

    def __str__(self) -> str:
        """Return the message unquoted; KeyError would repr() it."""
        return str(self.args[0]) if self.args else ""


@dataclass(frozen=True, slots=True)
class Selection:
    """Structs in emit order, and the names only pointed to that need a forward declaration.

    `forward_enums` are the forward names that are enums, declared as such.
    """

    ordered: tuple[Struct, ...]
    forward: tuple[str, ...]
    forward_enums: frozenset[str] = frozenset()


def _needs(s: Struct) -> set[str]:
    """Names that must be complete before `s`: its base and every by-value member type."""
    out = {m_name for m in s.members for m_name in m.by_value}
    if s.base is not None:
        out.add(s.base)
    return out


def _pointed_to(s: Struct) -> set[str]:
    """Names `s` mentions only behind a pointer: member pointees and vtable slot signatures."""
    return {r for m in s.members for r in m.refs} | {r for sl in s.slots for r in sl.refs}


def select(structs: Mapping[str, Struct], roots: Sequence[str]) -> Selection:
    """Choose roots, overlay types and everything they need, dependencies first.

    Raises:
        SelectionError: A root is unknown, or by-value dependencies form a cycle.
    """
    for root in roots:
        if root not in structs:
            msg = f"unknown root type {root!r}"
            raise SelectionError(msg)
    chosen = _closure(structs, roots)

    deps = {n: _needs(structs[n]) for n in chosen}
    dependents: dict[str, list[str]] = {n: [] for n in chosen}
    for n, needed in deps.items():
        for d in needed:
            dependents[d].append(n)
    waiting = {n: len(needed) for n, needed in deps.items()}
    ready = [n for n, count in waiting.items() if count == 0]
    heapq.heapify(ready)
    order: list[str] = []
    while ready:
        name = heapq.heappop(ready)
        order.append(name)
        for user in dependents[name]:
            waiting[user] -= 1
            if waiting[user] == 0:
                heapq.heappush(ready, user)
    if len(order) != len(chosen):
        stuck = {n for n, count in waiting.items() if count > 0}
        _raise_cycle(stuck, deps)

    # External types live in a user header under a qualified name; a bare declaration is wrong.
    forward = {
        r
        for n in chosen
        for r in _pointed_to(structs[n])
        if r not in chosen and (r not in structs or structs[r].external is None)
    }
    enums = frozenset(r for r in forward if r in structs and structs[r].kind == "enum")
    return Selection(tuple(structs[n] for n in order), tuple(sorted(forward)), enums)


def _raise_cycle(stuck: set[str], deps: Mapping[str, set[str]]) -> None:
    """Name the cycle members: drop stuck types nothing stuck depends on until none go."""
    core = set(stuck)
    while True:
        needed = {d for n in core for d in deps[n] if d in core}
        if needed == core:
            break
        core = needed
    msg = "by-value dependency cycle: " + ", ".join(sorted(core))
    raise SelectionError(msg)


def _closure(structs: Mapping[str, Struct], roots: Sequence[str]) -> set[str]:
    pending = [*roots, *(n for n, s in structs.items() if s.origin in ("overlay", "both"))]
    chosen: set[str] = set()
    while pending:
        name = pending.pop()
        if name not in chosen:
            chosen.add(name)
            pending.extend(_needs(structs[name]))
    return chosen
