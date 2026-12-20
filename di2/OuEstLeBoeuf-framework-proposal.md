# Où est le bœuf — addon framework proposal

Status: future concept, recorded November 30, 2026. Current priority is porting CrabeLoader to Disney Infinity 2.0 Gold. This proposal does not authorize replacing CrabeLoader or starting a separate framework implementation now.

## Purpose

Expose Disney Infinity's Lua systems through a documented addon API so authors can build UI mods and gameplay tools without dealing with executable addresses or native hooks. The inspiration is World of Warcraft's addon contract: predictable loading, events, UI controls, settings and useful error reporting. WoW addons themselves would not be compatible.

Display name: **Où est le bœuf**. Suggested filesystem/project identifier: `OuEstLeBoeuf`. Suggested Lua namespace: `Boeuf`. These identifiers are proposals, not established APIs.

## Intended capabilities

- Addon discovery, manifests, dependencies, enable/disable configuration and deterministic load order.
- Isolated addon environments with an explicit shared API; isolation is not a security guarantee for untrusted native code or engine functions.
- Verified lifecycle events, such as addon loaded, UI ready, world loaded and player available. Names and triggers must follow observed engine behavior.
- UI windows, text, buttons, sliders, input focus and saved settings.
- Documented wrappers around confirmed native Lua bindings, with game-version capability checks.
- An addon console, API discovery, actionable errors and diagnostics.
- Eventually expose the same categories of options and tools available through CrabeMenu, where supported by the target game. Feature parity must be verified option by option.

## UI approach

Start with an overlay for custom panels. Disney Infinity 2.0 uses Direct3D 9 in the observed runtime; the current CrabeLoader 3.0 overlay uses Direct3D 11. A D3D9 renderer and input integration are needed for 2.0. Integration into the game's native menus is a separate bridge into the existing UI system and requires further research.

## Current evidence

The 2.0 prototype has working ASI loading, a verified intro skip, Lua protected execution, stack restoration, and external Lua file execution. Native gameplay bindings have been observed at the main menu. A resumable inventory can enumerate globals and reachable raw table entries and distinguish Lua/native functions where debug support exists.

The prototype is not a full addon framework. Manifests, general dependency resolution, production lifecycle management, UI rendering, VFS integration and stable addon APIs are not yet implemented in it. Enumeration does not establish function signatures or prove that invoking a native is safe in every state.

## Sequence

1. Finish the CrabeLoader 2.0 foundation and retain 3.0 compatibility.
2. Add and verify D3D9 overlay/input support and an example mod UI.
3. Audit and adapt CrabeMenu options using verified 2.0 APIs; report unsupported features explicitly.
4. Establish reliable lifecycle events, settings and addon APIs.
5. Revisit whether Où est le bœuf should be an addon/API layer on CrabeLoader or a separately maintained framework. Prefer sharing proven infrastructure over duplicating it.

## Compatibility boundaries

Do not carry 3.0 native addresses, object layouts, S9 or multiplayer patches into 2.0 without measurement. Existing 3.0 mods need individual checks. Missing game content cannot be supplied by exposing Lua alone. Preserve source attribution and applicable licenses for reused code.

## Completion criteria for an initial addon release

A documented example addon loads from its own folder, receives verified lifecycle events, creates an interactive panel, saves settings, handles Lua errors, and unloads/restarts predictably. Tests include menu-to-Toy-Box transitions, repeat loads, input focus, display/device changes and unsupported API behavior.
