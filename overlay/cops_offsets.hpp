#pragma once
#include <cstdint>

// =========================================================================
// Critical Ops (Unity 6000.3.29f1, ARM64) Verified External Offsets Header
// Verified from Stage 3 (libunity.so), Stage 8 (libil2cpp.so / O47AB3F02D.dll),
// and Stage 9 (Unity 6000 TransformAccessReadOnly + AimAssistConfigTouch callers).
// =========================================================================

namespace cops {

// libil2cpp.so Global TypeInfo Slots (deref *(Il2CppClass**)(il2cpp + slot) -> +0xB8 static_fields)
inline constexpr uint64_t kRvaMasterSingletonTypeInfo = 0x03369F88ULL; // O47AB3F02D.OFBD8AD077 (.cctor @ 0x1DF4264)
inline constexpr uint64_t kRvaCameraManagerTypeInfo   = 0x03380F48ULL; // O47AB3F02D.O831E6A7D3 (0x1EDEF34)
inline constexpr uint64_t kIl2CppStaticFieldsOff      = 0x000000B8ULL; // Il2CppClass::static_fields

// MasterSingleton_OFBD8AD077 (TD[7816])
inline constexpr uint64_t kMasterStaticInstanceOff    = 0x00000010ULL; // static_fields + 0x10 -> OFBD8AD077*
inline constexpr uint64_t kMasterMatchRegistryOff     = 0x00000030ULL; // O45B1056A2*
inline constexpr uint64_t kMasterCameraManagerOff     = 0x00000038ULL; // O831E6A7D3*
inline constexpr uint64_t kMasterCharDictMgrOff       = 0x00000048ULL; // OE4C081420*

// CameraManager_O831E6A7D3 (TD[6834]) & Native UnityEngine.Camera* (Stage 3 + Stage 9 verified)
inline constexpr uint64_t kCamMgrStaticMat0Off        = 0x00000000ULL; // static Matrix4x4 O86FBD1DD7
inline constexpr uint64_t kCamMgrStaticMat40Off       = 0x00000040ULL; // static Matrix4x4 OAF6286730
inline constexpr uint64_t kCamMgrStaticMat80Off       = 0x00000080ULL; // static Matrix4x4 OD53535BAB
inline constexpr uint64_t kCamMgrFpsCamObjOff         = 0x00000118ULL; // active FPSCamera / Camera component
inline constexpr uint64_t kCamMgrUnityCameraOff       = 0x00000130ULL; // managed UnityEngine.Camera* (O0A039E79F)
inline constexpr uint64_t kNativeCamW2COff            = 0x00000070ULL; // native Camera::worldToCameraMatrix (64B)
inline constexpr uint64_t kNativeCamProjOff           = 0x000000B0ULL; // native Camera::projectionMatrix (64B)
inline constexpr uint64_t kNativeCamPrevVpOff         = 0x000005C8ULL; // native Camera::previousViewProjectionMatrix (64B)

// Unity 6000.3.29f1 TransformAccessReadOnly (Stage 9 verified from libunity.so 0x72D574 -> 0x73120C)
inline constexpr uint32_t kTransformAccessOff         = 0x00000028U;   // native_tr + 0x28 = tr_data, + 0x30 = int32 index
inline constexpr uint32_t kTransformMatricesOff       = 0x00000018U;   // tr_data + 0x18 = p_matrices (ldp x9, x8, [x20, #0x18])
inline constexpr uint32_t kTransformIndicesOff        = 0x00000020U;   // tr_data + 0x20 = p_indices
inline constexpr uint32_t kTransformMatrixStride      = 48U;           // 0x30 bytes per UnityMatrix34

// CharacterDictMgr_OE4C081420 (TD[7244])
inline constexpr uint64_t kCharMgrPlayerViewDictOff   = 0x00000010ULL; // Dictionary<int32, PlayerView*>
inline constexpr uint64_t kCharMgrLocalPlayerIdOff    = 0x00000018ULL; // int32 local player ID
inline constexpr uint64_t kCharMgrLocalViewModelOff   = 0x00000030ULL; // OF979EEA31*
inline constexpr uint64_t kLocalViewModelCharOff      = 0x00000048ULL; // LocalViewModel + 0x48 -> LocalPlayerCharacter*

// PlayerView_OC0B84F4F7 (TD[7047])
inline constexpr uint64_t kPvBaseCharOff              = 0x00000028ULL; // BaseCharacter_OAAFF729A5*
inline constexpr uint64_t kPvModelMecanimOff          = 0x00000030ULL; // CharacterModelMecanim_O41FDC6743*
inline constexpr uint64_t kPvPosAOff                  = 0x00000070ULL; // Vector3 world pos A
inline constexpr uint64_t kPvPosBOff                  = 0x0000007CULL; // Vector3 world pos B
inline constexpr uint64_t kPvInactive8DOff            = 0x0000008DULL; // bool early-out in Update/LateUpdate
inline constexpr uint64_t kPvInactive8EOff            = 0x0000008EULL; // bool early-out in Update/LateUpdate
inline constexpr uint64_t kPvTeamSide91Off            = 0x00000091ULL; // bool synced every frame from OB0318DD4E
inline constexpr uint64_t kPvTr0Off                   = 0x000000B0ULL; // UnityEngine.Transform*
inline constexpr uint64_t kPvTr1Off                   = 0x000000B8ULL; // UnityEngine.Transform*
inline constexpr uint64_t kPvTr2Off                   = 0x000000C0ULL; // UnityEngine.Transform*
inline constexpr uint64_t kPvTr3Off                   = 0x000000C8ULL; // UnityEngine.Transform*

// CharacterModelMecanim_O41FDC6743 (TD[7505])
inline constexpr uint64_t kModelAnimatorOff           = 0x00000028ULL; // UnityEngine.Animator*
inline constexpr uint64_t kModelTrAOff                = 0x00000030ULL; // UnityEngine.Transform*
inline constexpr uint64_t kModelTrBOff                = 0x00000038ULL; // UnityEngine.Transform*

// BaseCharacter_OAAFF729A5 (TD[6291])
inline constexpr uint64_t kCharPlayerIdOff            = 0x000000B8ULL; // int32 player ID
inline constexpr uint64_t kCharTeamSlotOff            = 0x000000BCULL; // int32 team/slot
inline constexpr uint64_t kCharTrD0Off                = 0x000000D0ULL; // UnityEngine.Transform*
inline constexpr uint64_t kCharTrD8Off                = 0x000000D8ULL; // UnityEngine.Transform*
inline constexpr uint64_t kCharTrE0Off                = 0x000000E0ULL; // UnityEngine.Transform*
inline constexpr uint64_t kCharPosF0Off               = 0x000000F0ULL; // Vector3 position
inline constexpr uint64_t kCharActive100Off           = 0x00000100ULL; // bool
inline constexpr uint64_t kCharModelMecanimOff        = 0x00000168ULL; // CharacterModelMecanim*

// LocalPlayerCharacter_O85402ABE0 (TD[6784], inherits BaseCharacter)
inline constexpr uint64_t kLocalWeaponRecoilOff       = 0x00000240ULL; // WeaponRecoilState_O6B2B3AB9F*
inline constexpr uint64_t kRecoilVec2Off              = 0x00000048ULL; // WeaponRecoilState + 0x48 -> Vector2
inline constexpr uint64_t kLocalPitchDegOff           = 0x00000274ULL; // float pitch [-85, +85], negative = UP
inline constexpr uint64_t kLocalYawDegOff             = 0x00000278ULL; // float yaw [-180, +180], positive = RIGHT

// Native AimAssistConfigTouch_O9E7E7ABA9 Getter RVAs in libil2cpp.so (Stage 9 mathematically verified)
// All 5 are 104-byte functions returning s0 = float (safe for 16-byte COW EncodeReturnFloatStub).
inline constexpr uint64_t kRvaAaConeRadius            = 0x01C5D5D8ULL; // O4F4B4170E (+0x50, vanilla 3.0f) -> Cone Radius
inline constexpr uint64_t kRvaAaPullMult              = 0x01C5D40CULL; // O41B67DA61 (+0x40, vanilla 0.5f) -> Rotational Pull Mult
inline constexpr uint64_t kRvaAaFrictionStr           = 0x01C5D6C0ULL; // ODE1AD7048 (+0x18, vanilla 0.3f) -> Friction Strength
inline constexpr uint64_t kRvaAaMaxFriction           = 0x01C5D72CULL; // O2008DCE2E (+0x24, vanilla 0.5f) -> Max Friction Cap (<=0.85!)
inline constexpr uint64_t kRvaAaLockRetention         = 0x01C5D644ULL; // O20ED1FC37 (+0x5C, vanilla 0.5f) -> Lock Retention Sec

} // namespace cops
