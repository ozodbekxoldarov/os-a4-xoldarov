from .base import ChainBackend, InputBackend
from .portal import PortalBackend
from .system_actions import SystemActions
from .uinput_fallback import UInputBackend


def create_backend(cfg: dict, log=print):
    """config.yaml dagi input.backend: auto | portal | uinput | none."""
    kind = cfg["input"]["backend"]
    token = cfg["input"]["token_file"]
    if kind == "none":
        return None
    if kind == "portal":
        return PortalBackend(token, log)
    if kind == "uinput":
        return UInputBackend(log)
    if kind != "auto":
        raise ValueError(f"Noma'lum input.backend: {kind}")
    return ChainBackend([PortalBackend(token, log), UInputBackend(log)], log)


__all__ = ["InputBackend", "ChainBackend", "PortalBackend", "UInputBackend", "SystemActions",
           "create_backend"]
