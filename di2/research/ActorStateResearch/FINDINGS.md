# DI2 actor states and hit-reaction research

Stealth uses IgnoredByEnemies (UID 5193), explicitly listed in enemy targeting exclusion masks in startup2.zip/gamedb/core/perceptions_core.lua. StealthInvisible exists but is not the selected AI targeting control. Gameplay validation is pending.

The bridge resolves AddActorStateByName (RVA 0x3484B0), RemoveActorStateByName (0x348500), TestActorStateByName (0x3485C0), and their measured native callees. Masked PE relocation bytes allow ASLR; profile and instruction operands must match before use. State changes run only on the script thread. Disable clears only states added by this bridge. Handle reuse remains a research limitation; an already-set flag does not establish ownership.

Full no-knockdown is NOT implemented. 2.0 lacks 3.0 Unkillable/EnemyUninterruptable ActorState names. ExplosionForceImmune covers a narrower concept and is not offered as the requested full feature. The archive scan found reaction.sx, react.btl.sx and reactioninfo.lua with HitKnockDownCheck and SET_INTERRUPTIBLE, suggesting further tracing of reaction dispatch is needed.

Combat_SetMunitionImpactIgnoreActive (0xA847D0) stores a float timer at combat data +0x838; Combat_GetMunitionImpactIgnoreActive (0xA84770) tests it above zero. Native update at 0x8733F0 counts toward zero and removes state UID 610. This is not yet proven to suppress knockdowns independently of damage and is not exposed as no-fall.

Speed was explicitly excluded from this change. Tests cover native calling conventions, profile-independent ownership behavior, Lua lifecycle error isolation and stealth switching while the overlay is hidden. Neither passing mock tests nor asset names prove the live gameplay effect.
