# Phase 7/8: DI2 discovery and shadow resolution

Native replacement remains disabled. The supplied PE timestamp is 0x58544921 and image size 0x184D000. Static disassembly of RVA 0x1E150 confirms calls to RVA 0x1CD10, 0x1E050, 0x1DF40 and 0x19FC0. Their archive semantics are not established. Existing fingerprint checks are unchanged.

The runtime catalog now registers vao.json from resolved DI2 mods in existing load order (later wins). Create an empty crabe_probe_vao.txt beside DisneyInfinity2.exe before launching. The existing verified asset hook logs up to 20,000 requests ending in lua, dnax, dct or zip to di2-probe.log, including caller, four opaque arguments, result and size. A qualified archive.zip/member request is checked against the registry in shadow mode only. No filename-only matching or buffer replacement occurs. This probe may miss archive reads that bypass the existing hook. Remove marker to disable tracing. Restart after manifest edits.

Use the existing converter to generate a fixture, then place vao.json and payload in the root of an already enabled DI2 mod. Do not remove working archive replacements until actual VAO replacement is verified. For stock-path discovery, test with no full ZIP overrides. Return the log for analysis. Stock archive hashes are not checked by this build. DI1 and DI3 unchanged.
