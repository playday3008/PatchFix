from frostbite_structs.layouts.base import CppType, Profile, ProfileError

__all__ = ["CppType", "Profile", "ProfileError", "get_profile"]


def get_profile(name: str) -> Profile:
    """Return the layout profile called `name`.

    Raises:
        ProfileError: Unknown profile; the message lists the known names.
    """
    from frostbite_structs.layouts import fb2013  # noqa: PLC0415 - fb2013 imports this package

    profiles = {fb2013.PROFILE.name: fb2013.PROFILE}
    try:
        return profiles[name]
    except KeyError:
        msg = f"unknown profile {name!r}; known: {', '.join(sorted(profiles))}"
        raise ProfileError(msg) from None
