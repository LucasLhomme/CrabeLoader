# Direct3D 9 backend — first integration

## v0.8 failure and v0.9 correction

The first in-game test produced repeated `D3DERR_DEVICELOST` errors while creating the temporary discovery device after the game had already started. No renderer hooks or window procedure were installed, explaining the absent F5 overlay. The user also reported inability to Alt-Tab and force-closed the game; the precise cause of that behavior is not established. Installed v0.8 was rolled back to v0.7 and its ASI/log preserved under FailedD3D9.

v0.9 discovers the device methods once during the pre-entry bootstrap, before game device creation. Failure disables the renderer for that launch; there is no background discovery retry loop. The test host now exercises discovery before its own device creation. In-game fullscreen behavior remains unverified. This prototype draws native diagnostics; it does not execute Lua from EndScene/Present. Future Lua UI integration must use the existing script-thread command-buffer/replay design.

The DI2 diagnostic ASI v0.8 adds a standalone D3D9 renderer using the existing ImGui 1.90.9 dependency. The established CrabeLoader D3D11 renderer is unchanged. Backend code accepts a draw callback so the existing overlay can be connected later without mixing Lua execution into rendering.

Implemented: device-method discovery using a hidden temporary device, guarded MinHook installation/rollback, EndScene rendering, Present frame tracking, Reset invalidation/recreation, F5 toggling, Win32 window-procedure chaining, serialized ImGui access, client-to-render-target input scaling, and cleanup for a stopped renderer.

The test overlay has Main, Console and VFS tabs. Console displays diagnostic snapshots; command entry and VFS are not connected. CrabeMenu actions are not yet ported. Window-message input capture is implemented; DirectInput gameplay suppression remains pending. No game native functions are called from the renderer.

Local hidden-window GPU smoke test covers first-frame initialization, F5 toggling, rendering callbacks, mouse messages, a device Reset with an 800x600 render target, coordinate sizing and shutdown. Actual DI2 menu/Toy Box rendering, Alt-Tab, fullscreen changes, cursor behavior and device loss still need in-game testing. Multiple swap chains and D3D9Ex are not claimed as supported.

The existing intro skip, Lua probe and resumable inventories remain in the ASI. Source currently lives in the DI2LoaderPort workspace; this is not yet the full fork's renderer selection/integration.
