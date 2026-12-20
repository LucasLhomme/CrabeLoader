# DI2 health-cheat implementation evidence and limits

The read-only scan found one match each for the existing CrabeMenu health-update instruction sequence and HUD-health read sequence in the measured DI2 Gold executable. The 3.0 Toy Box editor pattern did not match and is not used.

DI2 measured sites:

- Damage calculation starts at RVA 0x01035D76. `addss xmm0,[ebp+8]` applies a health delta. The intercepted instruction at 0x01035D7B is `movss xmm1,[esi+0x0C]`; surrounding instructions compare the resulting health against maximum and store current health at `[esi+8]`.
- HUD health read at RVA 0x00DDAF6E is `movss xmm0,[eax+8]`, followed by division by `[eax+0x0C]`. The hook records component addresses, preserving general registers, flags and all eight XMM registers.
- Exact surrounding bytes plus PE timestamp/image size are checked before creating either hook. Hook failure rolls back both sites. No 3.0 address is used.

Player targeting follows the existing mod's HUD-observation approach, with a stricter confidence threshold: at least eight observations, and twice the next candidate's count. This is still a heuristic. It does not establish actor ownership, split-screen identity or scripted-death coverage. No one-shot-kill feature is enabled from this inference.

Tracking installs only on request. God Mode replaces the selected component's post-delta health with its maximum; other components follow the original path. Refill performs guarded reads/writes against the sampled component. Toggles and targets reset on known mod character swaps and gameplay-state registration. Disabled hooks pass through the original operations.

The standalone Win32 regression test hooks synthetic instruction fixtures using the same naked detours and MinHook trampolines. It checks HUD voting, no protection while disabled, protection of the selected component, unaffected NPC damage, disabling and refilling. These are meaningful native-code checks, not proof of the target heuristic in the actual game. The user subsequently confirmed health tracking and God Mode in gameplay; explicit buttons resolved the checkbox feedback issue.

## v0.19 one-shot extension

The initial release did not include one-shot kills. The new opt-in extension checks that a hero target exists, excludes that component, then checks the IEEE-754 health delta at `[ebp+8]` for a strictly negative finite value. Only that branch sets the calculated result to zero. Healing, positive/negative zero, and unknown-target cases retain normal behavior. God Mode remains independent. The native fixture adds checks for NPC lethal damage, hero exclusion, healing/zero preservation, disable and missing-target guards. Actual one-shot gameplay remains unverified. All non-hero health targets can be affected, not only hostile NPCs.
