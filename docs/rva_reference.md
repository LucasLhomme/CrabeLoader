# Engine RVA Reference (`DisneyInfinity3.exe`)

> **Intended Audience:** Standard Lua mods should use the high-level `Crabe.*` and `Game.*` APIs documented in [NativeDB](nativedb.md). This low-level reference is intended for **native `.asi` plugin authors** (`CrabePluginApi` / `HookRegistry`), **`Crabe.Hooks` / `Crabe.Memory`** power users, and **CrabeLoader contributors**.

Community reference of verified Relative Virtual Addresses (RVAs) for **Disney Infinity 3.0: Gold Edition (Steam)** (`TimeDateStamp = 0x5851C5D1`, ImageBase `0x00400000`), organized by engine subsystem.

- **Unique verified RVAs**: `272`
- **Target binary**: `DisneyInfinity3.exe` (Win32 x86)

---

## Script VM, Lua & EvalTree (27)

| Symbol | RVA | Section | Notes |
| :--- | :--- | :--- | :--- |
| `kScriptTableCountOffset` | `0x68CC` | `.text` | struct offset (not a module RVA) |
| `kLuaObjectIndex` | `0x510B0` | `.text` | __thiscall |
| `kLuaObjectGetBoolean` | `0x23B7A0` | `.text` | __thiscall |
| `kScriptSetClipParameterValue` | `0x300B20` | `.text` |  |
| `kScriptSystemRegisterFunction` | `0x3318F0` | `.text` |  |
| `kScriptSystemFindFunction` | `0x331A80` | `.text` |  |
| `kScriptVMPushBool` | `0x331D90` | `.text` |  |
| `kScriptVMPushInt32` | `0x331DC0` | `.text` |  |
| `kScriptVMPushFloat` | `0x331DF0` | `.text` |  |
| `kScriptVMPushString` | `0x331E20` | `.text` |  |
| `kScriptVMPushPointer` | `0x331E50` | `.text` |  |
| `kScriptVMPushVector3` | `0x331E80` | `.text` |  |
| `kScriptVMPopUint32` | `0x331FD0` | `.text` |  |
| `kScriptVMPopFloat` | `0x332040` | `.text` |  |
| `kScriptVMPopVector3` | `0x3320B0` | `.text` |  |
| `kScriptVMPopString` | `0x332140` | `.text` |  |
| `kScriptVMPopActorChecked` | `0x3321B0` | `.text` |  |
| `kScriptVMPopActorHandle` | `0x332200` | `.text` |  |
| `kScriptExecutableInit` | `0x3366F0` | `.text` |  |
| `kScriptSystemInitialize` | `0x336DA0` | `.text` |  |
| `kCurveHandleManagerRetrieveValue` | `0x74A500` | `.text` | __thiscall |
| `kLuaTolStringRva` | `0xF0D5A0` | `.text` | lua_tolstring (__cdecl) |
| `kLuaObjectType` | `0xF0D2D0` | `.text` | __cdecl |
| `kLuaPcallRva` | `0xF0DF60` | `.text` | lua_pcall (__cdecl) |
| `kLuaObjectRelease` | `0xF0E4D0` | `.text` | __cdecl |
| `kLuaLoadBufferRva` | `0xF0EDE0` | `.text` | luaL_loadbuffer (__cdecl) |
| `kGScriptSystem` | `0x1E040D4` | `.data` |  |

## Actors, Players & Locomotion (66)

| Symbol | RVA | Section | Notes |
| :--- | :--- | :--- | :--- |
| `kGamePlayersSetAvatar` | `0x68D680` | `.text` | __thiscall |
| `kAgentSystemGetData` | `0x29ECD0` | `.text` | __cdecl |
| `kAgentSystemEndFrame` | `0x29EF70` | `.text` |  |
| `kNodeStateGetNodeMaster` | `0x2ABCA0` | `.text` | __thiscall |
| `kStateBitmaskTestState` | `0x2F9AB0` | `.text` |  |
| `kCustomBitMaskTestState` | `0x1469200` | `.text` | __thiscall |
| `kActorParmExists` | `0x2FA4A0` | `.text` |  |
| `kActorParmGetString` | `0x2FA720` | `.text` |  |
| `kActorGetTypeName` | `0x2FD9B0` | `.text` |  |
| `kCustomBitMaskGetBitMask` | `0x30A180` | `.text` | __thiscall |
| `kCustomBitMaskManagerGetBitMask` | `0x30F900` | `.text` | CustomBitMaskManager::GetBitMask(cat, name) __thiscall |
| `kActorGetComponent` | `0x344290` | `.text` | __thiscall |
| `kActorGetName` | `0x344F80` | `.text` |  |
| `kActorResizerSetScale` | `0x345120` | `.text` |  |
| `kActorResizerRestoreScale` | `0x3451B0` | `.text` |  |
| `kActorGetActiveComponentInClass` | `0x347410` | `.text` | __thiscall |
| `kActorFromHandle` | `0x34B200` | `.text` | __cdecl |
| `kActorGetSpeed` | `0x34BE60` | `.text` |  |
| `kActorGetFacingVector` | `0x34C150` | `.text` |  |
| `kActorGetRotationX` | `0x34C4B0` | `.text` |  |
| `kActorGetRotationY` | `0x34C580` | `.text` |  |
| `kActorGetRotationZ` | `0x34C5B0` | `.text` |  |
| `kActorSetRotationX` | `0x34C660` | `.text` |  |
| `kActorSetRotationY` | `0x34C6F0` | `.text` |  |
| `kActorSetRotationZ` | `0x34C780` | `.text` |  |
| `kActorRotateToVector` | `0x34C970` | `.text` |  |
| `kActorGetScale` | `0x34CC80` | `.text` |  |
| `kActorScale` | `0x34CCC0` | `.text` |  |
| `kActorMarkForDeathForced` | `0x34F9C0` | `.text` |  |
| `kActorIsAI` | `0x34FA20` | `.text` |  |
| `kActorGetNamedLocatorPositionAndFacing` | `0x359470` | `.text` |  |
| `kIsAvatarValidInPlayset` | `0x9DAE30` | `.text` |  |
| `kKillAllFX` | `0xAA81C0` | `.text` |  |
| `kKill` | `0xF75340` | `.text` |  |
| `kPlayersMaxPlayers` | `0xF77280` | `.text` | __thiscall |
| `kDoDamage` | `0xF79020` | `.text` |  |
| `kAddHealth` | `0xF790C0` | `.text` |  |
| `kGetHealth` | `0xF79200` | `.text` |  |
| `kGetHealthPercentage` | `0xF79250` | `.text` |  |
| `kGetMaxHealth` | `0xF792E0` | `.text` |  |
| `kSetMyHealth` | `0xF79580` | `.text` |  |
| `kResetHealth` | `0xF795E0` | `.text` |  |
| `kPlayersGetMaxPlayers` | `0xF799F0` | `.text` |  |
| `kPlayersGetAvatarFromPlayerId` | `0xF79A10` | `.text` |  |
| `kAvatarInteractionHudAddUIText` | `0xF7E190` | `.text` |  |
| `kAvatarInteractionHudRemoveUIText` | `0xF7E240` | `.text` |  |
| `kPlayersGetPlayerIdFromAvatarImpl` | `0xF84A50` | `.text` | Players::GetPlayerIdFromAvatar (__thiscall) |
| `kPlayersGetPlayerIdFromAvatar` | `0xF86510` | `.text` | ScriptNative wrapper (__cdecl) |
| `kDetermineAvatarCreationKey` | `0xFA4250` | `.text` |  |
| `kChoreographyManagerKillAll` | `0x104BF50` | `.text` |  |
| `kActorPlacedHandleMessageRva` | `0x10F8690` | `.text` |  |
| `kTardisRespawn` | `0x1468D20` | `.text` |  |
| `kKsdProposeOrientation` | `0x146E5B0` | `.text` | __thiscall |
| `kKsdProposeVelocity` | `0x1474720` | `.text` | __thiscall |
| `kActorSetPosition` | `0x1476690` | `.text` |  |
| `kKsdRefresh` | `0x1487040` | `.text` | __thiscall |
| `kAiAvatarCtrlBotName` | `0x18D6438` | `.rdata` |  |
| `kAvatarSuffixText` | `0x18FCA3C` | `.rdata` |  |
| `kSwimmingVtable` | `0x196256C` | `.rdata` |  |
| `kFallbackAvatarText` | `0x19AA29C` | `.rdata` |  |
| `kBitMaskManagerInstance` | `0x1E039C8` | `.data` |  |
| `kPlayersAllControlLockHead` | `0x1E5F530` | `.data` | Player::s_AllPlayerControlLock (0x1E5F518) + m_head (0x18) |
| `kPlayersInstance` | `0x1E5F540` | `.data` |  |
| `kKsdDataType` | `0x1E8E4AC` | `.data` |  |
| `kStateBitmaskDataType` | `0x1E8E5D0` | `.data` |  |
| `kNumLocalPlayers` | `0x1E8E8F0` | `.data` |  |

## Camera & Splines (20)

| Symbol | RVA | Section | Notes |
| :--- | :--- | :--- | :--- |
| `kCurveBSplineGetCurveLength` | `0x3165A0` | `.text` | __thiscall |
| `kCurveBSplineNearestDistance` | `0x3165C0` | `.text` | __thiscall |
| `kCurveBSplineTangentFromDistanceClamped` | `0x3174E0` | `.text` |  |
| `kCurveBSplinePointFromDistance` | `0x3178E0` | `.text` | __thiscall |
| `kCurveBSplineTangentFromDistance` | `0x317B00` | `.text` | __thiscall |
| `kCurveBSplineDistanceFromLineOfSight` | `0x317F00` | `.text` |  |
| `kDataFetchEventFetchDataCurveHandle` | `0xAF2070` | `.text` |  |
| `kPlayersGetCameraScene` | `0xF849C0` | `.text` | __thiscall |
| `kCameraPropertySetFind` | `0x12CA6E0` | `.text` |  |
| `kCameraSceneCastCommon` | `0x12CB340` | `.text` | CommonCameraScene*(CameraScene*) |
| `kCameraSceneGetAvatarTransform` | `0x12E80B0` | `.text` |  |
| `kGetCameraIdFromElement` | `0x1349970` | `.text` |  |
| `kCameraSceneCurrentCamera` | `0x14ADCF0` | `.text` | __thiscall |
| `kCameraInitializeCollisionObject` | `0x14AEB40` | `.text` |  |
| `kCameraInitPenetrationCollisionObject` | `0x14AEBA0` | `.text` |  |
| `kCameraToScreen5` | `0x14B02A0` | `.text` | Camera::ToScreen(world, outScr, outW, outZ, useAspect) |
| `kCameraActiveProperty` | `0x14B7810` | `.text` | Camera::GetActiveCameraProperty(uint32_t) |
| `kCameraGetFov` | `0x14B9B50` | `.text` | __thiscall |
| `kToyBoxCameraSceneVtable` | `0x19342EC` | `.rdata` | ToyBoxCameraScene RTTI vtable |
| `kCurveHandleManagerInstance` | `0x1E03C18` | `.data` |  |

## Collision & Physics (24)

| Symbol | RVA | Section | Notes |
| :--- | :--- | :--- | :--- |
| `kGetFirstValidHandle` | `0x8CC10` | `.text` | __thiscall |
| `kCollisionQueryCreate` | `0x8E720` | `.text` | __cdecl |
| `kCollisionQueryExecute` | `0x8E760` | `.text` | __thiscall |
| `kGetItemPointer` | `0x2183A0` | `.text` | __thiscall |
| `kCollisionQueryAddIgnoreObject` | `0x21F480` | `.text` | __thiscall |
| `kLineCollisionObjectCreate` | `0x23A570` | `.text` |  |
| `kSmartPtrRelease` | `0x23DA40` | `.text` | __thiscall |
| `kActorTriggerAction` | `0x677AB0` | `.text` |  |
| `kElementArrayFree` | `0x2A9F50` | `.text` |  |
| `kActorGetCollisionExtends` | `0x344E80` | `.text` |  |
| `kActorGetCollisionCapsuleExtents` | `0x347F60` | `.text` |  |
| `kSphereCollisionObjectCreate` | `0x792600` | `.text` |  |
| `at<...>()` | `0x892A70` | `.text` | AllowRetriggerOfBeginMove |
| `kAiAvatarDriverTriggerLocalAction` | `0x89D510` | `.text` | __thiscall |
| `kCollisionDataGetCollisionObject` | `0x14627B0` | `.text` | __thiscall |
| `kCollisionCatStatic` | `0x1E044A0` | `.data` |  |
| `kCollisionCatQuery` | `0x1E044B8` | `.data` |  |
| `kCollisionCatWater` | `0x1E04500` | `.data` |  |
| `kCollisionSubsonicCategoryField` | `0x1E04548` | `.data` |  |
| `kCollisionCatPickup` | `0x1E045D0` | `.data` |  |
| `kCollisionCatPenetrable` | `0x1E04630` | `.data` |  |
| `kCollisionCatTrigger` | `0x1E04648` | `.data` |  |
| `kCollisionCatAllActors` | `0x1E04818` | `.data` |  |
| `kCollisionDataType` | `0x1E8E338` | `.data` |  |

## VFS, Serialization & Object Graph (21)

| Symbol | RVA | Section | Notes |
| :--- | :--- | :--- | :--- |
| `kHashCalcChecksum` | `0xB900` | `.text` |  |
| `kOpenGenieFileRva` | `0x1CB10` | `.text` | OpenGenieFile(path, openFlags, arg2, arg3, outArg4) __cdecl (0x01=write, 0x08=loose) |
| `kGeometryNodeCreate` | `0x74700` | `.text` |  |
| `kReadSerializerReadU32` | `0x80990` | `.text` |  |
| `kReadSerializerReadString` | `0x81380` | `.text` |  |
| `kReadSerializerReadBinary` | `0x81680` | `.text` |  |
| `kReadSerializerRegisterCreator` | `0x84420` | `.text` |  |
| `kNodeDefinitionCompare` | `0x2AB890` | `.text` |  |
| `kNodeDefinitionCtor` | `0x2AE840` | `.text` |  |
| `kObjectLoaderRegisterCreator` | `0x2BC220` | `.text` |  |
| `kCreateTheNodeMaster2` | `0x2C8BE0` | `.text` |  |
| `kRegisterOctSerializers` | `0x2CAF10` | `.text` |  |
| `kBooleanNotNodeCreate` | `0x2DF880` | `.text` |  |
| `kDefinitionCreatorsSetAt` | `0x2EAA00` | `.text` |  |
| `kModelPieceSetSceneNode` | `0x375FE0` | `.text` |  |
| `kDefinitionCreatorsLookup` | `0xFCC1F0` | `.text` |  |
| `kIatCreateFileW_Rva` | `0x16E31A8` | `.rdata` |  |
| `kIatCreateFileA_Rva` | `0x16E321C` | `.rdata` |  |
| `kNodeDefinitionVtable` | `0x173FE28` | `.rdata` |  |
| `kReadSerializerCreators` | `0x1BFDD74` | `.data` |  |
| `kDefinitionCreators` | `0x1E02C80` | `.data` |  |

## Rendering, Shaders, UI & Cinematics (7)

| Symbol | RVA | Section | Notes |
| :--- | :--- | :--- | :--- |
| `kFlashLogRva` | `0x3FA50` | `.text` |  |
| `kRendererDefaultTarget` | `0x4C290` | `.text` | Renderer::r_defaultTarget() |
| `kTextureInitFromResource` | `0x625AD0` | `.text` | bool Texture::Initialize(ID3D11Texture2D*) |
| `kTextureDestructor` | `0x6276B0` | `.text` | D3D1x::Texture::~Texture body (__thiscall) |
| `kFadeSystemUpdate` | `0x26D3D0` | `.text` |  |
| `kFadeSystemInstances` | `0x1E012C0` | `.data` |  |
| `kChoreographyManagerSingleton` | `0x1E89324` | `.data` |  |

## Audio & VFX (4)

| Symbol | RVA | Section | Notes |
| :--- | :--- | :--- | :--- |
| `kSkinSwapperStart` | `0xF76D80` | `.text` |  |
| `kSkinSwapperEnd` | `0xF76DB0` | `.text` |  |
| `CAkMusicPBI::SeekOnStarvation` | `0x152C560` | `.text` | CAkMusicPBI vtable slot 13 (+0x34, __thiscall, ret 4) |
| `CAkVPLSrcCbxNode::SeekReturnSite` | `0x15745F2` | `.text` | Return address after slot 13 call (0x15745F0) in CAkVPLSrcCbxNode |

## Core Engine & Memory (103)

| Symbol | RVA | Section | Notes |
| :--- | :--- | :--- | :--- |
| `kOperatorNew` | `0x6E80` | `.text` | Engine_Alloc (__cdecl) |
| `kStringLockAcquire` | `0x186A0` | `.text` |  |
| `kStringLockRelease` | `0x186C0` | `.text` |  |
| `kGatewayAddTag` | `0x3A320` | `.text` | Gateway::AddTag8 (__thiscall) |
| `kMatrix4x4Copy` | `0x45930` | `.text` |  |
| `kPushGeometryCreator` | `0x7F814` | `.text` |  |
| `kPushCellCreator` | `0x7F850` | `.text` |  |
| `kPushCellAssignmentCreator` | `0x7F862` | `.text` |  |
| `kCellAssignmentCreate` | `0x88C90` | `.text` |  |
| `kUpdateCellVisibility` | `0x897A0` | `.text` |  |
| `kCellCreate` | `0x8A4B0` | `.text` |  |
| `kMutexLock` | `0x5ADA30` | `.text` | __thiscall |
| `kMutexUnlock` | `0x5AE6B0` | `.text` | __thiscall |
| `kTimerOwner` | `0x2795E0` | `.text` | __thiscall |
| `kTimerFrameSec` | `0x279730` | `.text` | __thiscall |
| `kZoneIsToyBox` | `0x68AB60` | `.text` |  |
| `kGravityDirection` | `0x28AED0` | `.text` | __thiscall |
| `at<...>()` | `0x28B020` | `.text` |  |
| `kGetNextAgentDataType` | `0x29EC10` | `.text` |  |
| `kInstallEntryPoint` | `0x29EE10` | `.text` |  |
| `kAgentDataFromHandle` | `0x2A1C50` | `.text` | AgentData*(AgentDataHandle) |
| `kRegisterDataType` | `0x2A5D20` | `.text` |  |
| `kImpulseHandlerCtor` | `0x2A7C60` | `.text` |  |
| `kDataFetchHandlerCtor` | `0x2A7CA0` | `.text` |  |
| `kImpulseEventCtor` | `0x2A7D20` | `.text` |  |
| `kDataFetchEventCtor` | `0x2A8D90` | `.text` |  |
| `kCurrentGraphMaster` | `0x2AAE40` | `.text` |  |
| `kFetchDataListNoCast` | `0x2B4390` | `.text` |  |
| `kImpulseEventFireImpulse` | `0x2B4720` | `.text` |  |
| `kImpulseHandlerInitialize` | `0x2C7EF0` | `.text` |  |
| `kDataFetchEventInitialize` | `0x2C7F80` | `.text` |  |
| `kImpulseEventInitialize` | `0x2C7FF0` | `.text` |  |
| `at<...>()` | `0x3473E0` | `.text` |  |
| `kHaveParamsFromCreationKey` | `0x351750` | `.text` |  |
| `kGetACDataFromCreationKey` | `0x3518D0` | `.text` |  |
| `at<...>()` | `0x3554F0` | `.text` |  |
| `kModelPieceInstanceGeometry` | `0x3760C0` | `.text` |  |
| `kModelPieceDeactivate` | `0x3761C0` | `.text` |  |
| `kModelPieceActivate` | `0x379960` | `.text` |  |
| `kIsCharacterAllowedInPlayset` | `0x77F910` | `.text` |  |
| `kMasterAssetCreateFromOct` | `0x385CB0` | `.text` |  |
| `kBipedCOMDataInitRva` | `0x817B60` | `.text` |  |
| `kSecondPicker` | `0x857F70` | `.text` |  |
| `kGetIgpType` | `0x9AB7B0` | `.text` | GetIGPType(uint32_t skuId) __thiscall, ret 4 (avatar=12) |
| `kEnableVisRegionCulling` | `0xCCAD30` | `.text` |  |
| `kRegisterGadgets` | `0xCCE460` | `.text` |  |
| `kPureCallRva` | `0xEB9B85` | `.text` | _purecall (__cdecl) |
| `kIsAlive` | `0xF79170` | `.text` |  |
| `kGetZoneName` | `0xF91040` | `.text` | __thiscall |
| `kGetZoneDataBool` | `0xF9DE80` | `.text` | __thiscall |
| `kGetZoneDataFloat` | `0xF9DFF0` | `.text` | __thiscall |
| `kGetZoneDataString` | `0xF9E0B0` | `.text` | __thiscall |
| `kZoneManagerIsToyBoxZone` | `0xF9E6E0` | `.text` | __thiscall |
| `at<...>()` | `0xFB28D0` | `.text` |  |
| `at<...>()` | `0xFBE450` | `.text` |  |
| `at<...>()` | `0x1010490` | `.text` |  |
| `at<...>()` | `0x102CC20` | `.text` |  |
| `kSendAnimTreeEventInternal` | `0x1044350` | `.text` | __cdecl |
| `at<...>()` | `0x10E6F10` | `.text` |  |
| `kTwoDimensionalModeDataInitRva` | `0x10ED5D0` | `.text` |  |
| `kConnectionsSetAtGrow` | `0x112FA50` | `.text` |  |
| `kAiInteractionManagerGetPartner` | `0x11300A0` | `.text` |  |
| `at<...>()` | `0x14261F0` | `.text` |  |
| `at<...>()` | `0x145FDD0` | `.text` | type 1, heuristic 0 = OVERRIDE |
| `kModeExit` | `0x14601E0` | `.text` |  |
| `at<...>()` | `0x1461110` | `.text` |  |
| `at<...>()` | `0x1461140` | `.text` |  |
| `at<...>()` | `0x1474F50` | `.text` |  |
| `at<...>()` | `0x147A7F0` | `.text` |  |
| `at<...>()` | `0x147E350` | `.text` |  |
| `kGetActualVelocityNative` | `0x148AAB0` | `.text` |  |
| `kGetActualOrientationNative` | `0x148AB50` | `.text` |  |
| `kVelocityBeginFrame` | `0x14A4170` | `.text` |  |
| `kNoNameText` | `0x1729270` | `.rdata` |  |
| `kElementIntVtable` | `0x173F848` | `.rdata` |  |
| `kDataElementFloatVtable` | `0x173F880` | `.rdata` |  |
| `kElementBoolVtable` | `0x173F8B8` | `.rdata` |  |
| `kElementAgentVtable` | `0x173F8F0` | `.rdata` |  |
| `kElementVectorVtable` | `0x173F928` | `.rdata` |  |
| `kBipedCOMDataName` | `0x1C5ECCC` | `.data` |  |
| `kElementVectorClassType` | `0x1D3E42C` | `.data` |  |
| `kElementAgentClassType` | `0x1D3E76C` | `.data` |  |
| `kElementBoolClassType` | `0x1D3E82C` | `.data` |  |
| `kDataElementFloatClassType` | `0x1D3E84C` | `.data` |  |
| `kElementIntClassType` | `0x1D3E86C` | `.data` |  |
| `kTimerPauseContainer` | `0x1D40194` | `.data` |  |
| `kForceAllCellsVisible` | `0x1DAECB9` | `.data` |  |
| `kTimer` | `0x1E018F0` | `.data` |  |
| `kGravityManager` | `0x1E028D0` | `.data` |  |
| `kAllDataTypes` | `0x1E02930` | `.data` |  |
| `kEntryPoints` | `0x1E02934` | `.data` |  |
| `kAgentDataTypeCounter` | `0x1E02A40` | `.data` |  |
| `kZoneManager` | `0x1E5F548` | `.data` |  |
| `at<...>()` | `0x1E5F7E0` | `.data` |  |
| `kControlMapperDataType` | `0x1E60040` | `.data` |  |
| `at<...>()` | `0x1E899D8` | `.data` |  |
| `kExpendablesDataType` | `0x1E89AF8` | `.data` |  |
| `kAiInteractionManagerInstance` | `0x1E89E1C` | `.data` |  |
| `kGameSettingsInstance` | `0x1E8AA24` | `.data` |  |
| `kGravityDataType` | `0x1E8E41C` | `.data` |  |
| `kLocomotionDataType` | `0x1E8E4B8` | `.data` |  |
| `kMovementDataType` | `0x1E8E540` | `.data` |  |
| `Crabe.Memory/Hook` | `0x1E5F518` | `.data` |  |
