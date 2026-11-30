# Skill-tree availability policies

Mods can disable skill-tree navigation for characters without supplying fake
progression data. Existing characters without a policy retain their native behavior.

```lua
Crabe.VirtualReader.exposeCharacter({
    Name = "example_avatar",
    DisplayName = "Example",
    Icon = "HUD_PlayerIcons_Default",
    SkillTree = { enabled = false, message = "Skill tree not implemented yet." },
})
```

`addCharacter` and `editCharacter` also accept `SkillTree`. Availability is
independent of `ProgressionTree`: disabling navigation does not erase an existing
tree or alter upgrades. Put identity fields before nested metadata in literal
declarations for compatibility with the existing gateway registry scanner.

For a declaration guarded by `findCharacter`, register the policy outside the
guard so it also applies when the catalog already contains the character:

```lua
Crabe.SkillTree.setPolicy("example_avatar", {
    enabled = false, message = "Skill tree not implemented yet.",
})
```

`getPolicy(name)` returns a copy, or nil for an unconfigured name. Names are
case-insensitive. `enabled=true` restores native navigation. Registrations are
owned by the current mod; revoking that owner removes its registrations, exposing
the previous provider. Registrations made by character injection without a mod
owner belong to core for the lifetime of that Lua state, like other core registrations.

`Crabe.SkillTree.supportsAvailabilityPolicies` identifies supporting builds.
The version number alone cannot distinguish earlier development builds.

## Reusable action and event

`requestUnavailable(screen, selectedCharacter?, playerId?)` returns `blocked,
popupHandle`. If blocked, the caller must not open the native skill tree. Supply
the selected character when browsing a different character; otherwise the action
resolves the requesting player's active avatar, using the host only when no player
is supplied by the screen or caller. The screen must support native AddScreen and
CallScreen for the default popup.

```lua
Crabe.SkillTree.onUnavailable(function(context)
    -- context.character, playerId, screen, message and handled
    -- Set context.handled=true after providing a custom response.
end)
```

This subscribes to `Crabe.Events` event `skillTreeUnavailable`; existing off/revoke
semantics apply. Without a handled response, the loader opens its native popup.
Listener/popup errors never fall through to the unsupported tree-opening handler.

## Scope and verification

The Lua API wraps PauseMenu.SelectItem, character inspection GoToSkillTree, and
shared Screen.AddScreen/CallScreen for known skill-tree transition names. Hooks
are idempotent, install on class load, and retry for late or reloaded classes.
No C++ gameplay logic or per-character names are added to the loader.

Automated tests exercise six example characters across four routes, ordinary
characters, target players, selected-character precedence, events, ownership and
reinstallation. Native-engine/kiosk routes bypassing these Lua methods, actual
popup dismissal and split-screen layout still require in-game verification.
This API is not yet a universal missing-progression crash guard.
