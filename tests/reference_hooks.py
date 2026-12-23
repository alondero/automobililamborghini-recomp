"""Chooses the hooks that a ROM oracle gets.

The normal oracle has every hook that the port had before the body became guest
source. The oracle of the vanilla guest build (LAMBO_GUEST_VANILLA) has none that
calls a host service. It keeps the fixes that are part of the guest source itself.
"""
import os
import re

# Hooks written as calls, whose work the guest source now does without the host.
GUEST_OWNED = {"lambo_field_car", "vehicle_reference_field_car", "lambo_field_rank_text",
               "lambo_field_standings", "hud_reference_place_text"}


def vanilla():
    return os.environ.get("LAMBO_GUEST_VANILLA") == "1"


def oracle_hooks(hooks):
    """Filter (address, statement) pairs for the guest build under test."""
    hooks = list(hooks)
    if not vanilla():
        return hooks
    return [(pc, code) for pc, code in hooks
            if set(re.findall(r"extern [\w ]+?\b(\w+)(?:\(|;)", code)) <= GUEST_OWNED]
