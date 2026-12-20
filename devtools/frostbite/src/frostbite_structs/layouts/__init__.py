from frostbite_structs.layouts import fb2013
from frostbite_structs.layouts.base import CppType, Profile, ProfileError, Reflection

__all__ = ["CppType", "Profile", "ProfileError", "Reflection", "get_profile"]


def get_profile(name: str) -> Profile:
    """Return the layout profile called `name`.

    Raises:
        ProfileError: Unknown profile; the message lists the known names.
    """
    profiles = {fb2013.PROFILE.name: fb2013.PROFILE}
    try:
        return profiles[name]
    except KeyError:
        msg = f"unknown profile {name!r}; known: {', '.join(sorted(profiles))}"
        raise ProfileError(msg) from None
