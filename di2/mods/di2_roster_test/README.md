# DI2 mod roster diagnostic

Adds a separate roster row named `Hulk - Mod Roster Test` using Hulk's existing 2.0 route and custom SKU 2000101. Nothing spawns automatically. In a Toy Box, open F5, Player & Heroes, Refresh character roster, filter `Mod Roster`, select the row and switch. The expected visible model is the ordinary Hulk. Report a failed swap or mismatched model with di2-probe.log.

This verifies registration and routing; it does not add a new model. Native My Collection display, custom-SKU saves, skill trees and progression are not yet validated. For initial testing, use CrabeMenu switching and avoid leveling or skill-tree actions on the diagnostic SKU. Disable the manifest or remove this folder and restart to remove the declaration.
