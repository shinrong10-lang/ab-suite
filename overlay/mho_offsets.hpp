#pragma once
#include <cstdint>

// =========================================================================
// BYTE Engineering — Monster Hunter Outlanders (UE5.5 ARM64) Offsets Header
// Package      : com.garena.game.mho (libUnreal.so)
// Game Version : 1.1.6.0.3581939 (versionCode=3581939)
// Map Verified : Forest_WP
// Drop directly into: overlay/mho_offsets.hpp
// =========================================================================

namespace mho {

// Static RVAs inside REAL libUnreal.so (.bss vault)
inline constexpr uint64_t kRvaFNamePoolCurBlock    = 0x141F2A00ULL; // [VERIFIED LIVE] FNamePool Entries.CurrentBlock (PLAINTEXT)
inline constexpr uint64_t kRvaFNamePoolBlocks      = 0x141F2A08ULL; // [VERIFIED LIVE] FNamePool Entries.Blocks[0] (PLAINTEXT)
inline constexpr uint64_t kRvaGUObjectArrayObjs    = 0x1424D468ULL; // [VERIFIED LIVE] TUObjectArray::Objects
inline constexpr uint64_t kRvaGWorld               = 0x14413C58ULL; // [VERIFIED LIVE] UWorld*

// FNamePool & GUObjectArray decoding parameters
inline constexpr uint32_t kFNameHeaderBytes        = 2U;
inline constexpr uint32_t kFNameLenShift           = 6U;
inline constexpr uint32_t kFNameStride             = 2U;
inline constexpr uint8_t  kFNameXorKey             = 0x00U;
inline constexpr uint32_t kUObjectChunkSize        = 65536U;
inline constexpr uint32_t kUObjectItemStride       = 24U;

// UObject Header (TiMi swapped Outer=+0x18 / Name=+0x20)
inline constexpr uint64_t kUObjectClassPrivate     = 0x00000010ULL; // [VERIFIED LIVE]
inline constexpr uint64_t kUObjectOuterPrivate     = 0x00000018ULL; // [VERIFIED LIVE]
inline constexpr uint64_t kUObjectNamePrivate      = 0x00000020ULL; // [VERIFIED LIVE]

// UE5.5 FField / UStruct Reflection Layout
inline constexpr uint64_t kUStructSuperStruct      = 0x00000040ULL; // [VERIFIED LIVE]
inline constexpr uint64_t kUStructChildProperties  = 0x00000050ULL; // [VERIFIED LIVE]
inline constexpr uint32_t kFFieldClass             = 0x00000008U;   // [VERIFIED LIVE]
inline constexpr uint32_t kFFieldNext              = 0x00000018U;   // [VERIFIED LIVE]
inline constexpr uint32_t kFFieldName              = 0x00000020U;   // [VERIFIED LIVE]
inline constexpr uint32_t kFPropOffset             = 0x00000060U;   // [VERIFIED LIVE]
inline constexpr uint32_t kFBoolByteMask           = 0x0000006EU;   // [VERIFIED LIVE]

// World / Level / GameInstance / Controller / Camera (UE5.5 LWC double)
inline constexpr uint64_t kWorldPersistentLevel    = 0x00000030ULL; // [VERIFIED LIVE]
inline constexpr uint64_t kWorldLevels             = 0x00000188ULL; // [VERIFIED LIVE]
inline constexpr uint64_t kWorldGameState          = 0x00000170ULL; // [VERIFIED LIVE]
inline constexpr uint64_t kWorldOwningGameInst     = 0x000001F8ULL; // [VERIFIED LIVE]
inline constexpr uint64_t kLevelActorsArray        = 0x000000A0ULL; // [VERIFIED LIVE]
inline constexpr uint64_t kGameInstLocalPlayers    = 0x00000038ULL; // [VERIFIED LIVE]
inline constexpr uint64_t kLocalPlayerController   = 0x00000030ULL; // [VERIFIED LIVE]
inline constexpr uint64_t kControllerAckPawn       = 0x00000440ULL; // [VERIFIED LIVE]
inline constexpr uint64_t kControllerCamManager    = 0x00000450ULL; // [VERIFIED LIVE]
inline constexpr uint64_t kControllerPlayerState   = 0x000003A0ULL; // [VERIFIED LIVE]
inline constexpr uint64_t kCamMgrPovPrimary        = 0x000016D0ULL; // [VERIFIED LIVE] CameraCachePrivate.POV
inline constexpr uint64_t kCamMgrPovFallback       = 0x00000440ULL; // [VERIFIED LIVE] ViewTarget.POV
inline constexpr uint64_t kPovFovOff               = 0x00000030ULL; // [VERIFIED LIVE] double[3] Loc + double[3] Rot + float FOV
inline constexpr uint32_t kLwcIsDouble             = 1U;

// Actor / SceneComponent / Character
inline constexpr uint64_t kActorTimeDilation       = 0x0000007CULL; // [VERIFIED LIVE] AActor::CustomTimeDilation (float)
inline constexpr uint64_t kActorRootComponent      = 0x000001D0ULL; // [VERIFIED LIVE]
inline constexpr uint64_t kSceneRelLocation        = 0x00000150ULL; // [VERIFIED LIVE] double[3]
inline constexpr uint64_t kSceneRelRotation        = 0x00000168ULL; // [VERIFIED LIVE] double[3]
inline constexpr uint64_t kCharacterMesh           = 0x00000418ULL; // [VERIFIED LIVE] DKMasterComponent
inline constexpr uint64_t kMeshBoneArray           = 0x00000748ULL; // [VERIFIED LIVE] double-buffered UE5 FTransform TArray

// Local Hunter Components (BP_MHCharacter_C)
inline constexpr uint64_t kCharAttrComp            = 0x00001028ULL; // [VERIFIED LIVE] MHTsAttributeComponent_C
inline constexpr uint64_t kCharSurvivalComp        = 0x000011D0ULL; // [VERIFIED LIVE] MHPlayerSurvivalStateComponent_C
inline constexpr uint64_t kSurvivalMaxWeight       = 0x000000C4ULL; // [VERIFIED LIVE] float
inline constexpr uint64_t kSurvivalCurrWeight      = 0x000000C8ULL; // [VERIFIED LIVE] float

// Monster Components (MHMonsterBase / MHMonster_C)
inline constexpr uint64_t kMonsterIdNative         = 0x00000C68ULL; // [VERIFIED LIVE] FString
inline constexpr uint64_t kMonsterIsBoss           = 0x00000CA0ULL; // [VERIFIED LIVE] bool
inline constexpr uint64_t kMonsterIsSmall          = 0x0000138CULL; // [VERIFIED LIVE] bool
inline constexpr uint64_t kMonsterAttrComp         = 0x00001300ULL; // [VERIFIED LIVE] MHMonsterAttributeComponent_C
inline constexpr uint64_t kMonsterBreakPartComp    = 0x00001250ULL; // [VERIFIED LIVE] MonsterBreakablePartComponent_C
inline constexpr uint64_t kBreakPartBonus          = 0x000000ECULL; // [VERIFIED LIVE] float BreakableBonus
inline constexpr uint64_t kMonsterStateViewComp    = 0x000012B8ULL; // [VERIFIED LIVE] MHMonsterStateViewComponent_C
inline constexpr uint64_t kStateViewBrokenParts    = 0x00000190ULL; // [VERIFIED LIVE] TArray BrokenPartDatas
inline constexpr uint64_t kMonsterAdlComp          = 0x000012E8ULL; // [VERIFIED LIVE] BP_ADLStateMachineComponent_C
inline constexpr uint64_t kAdlMoveSpeedMult        = 0x000002A8ULL; // [VERIFIED LIVE] double MoveSpeedMultipy
inline constexpr uint64_t kMonsterAttackSpeed      = 0x000013E8ULL; // [VERIFIED LIVE] double CurAttackSpeed

// Shared AttributeCollection (MHAttributeComponent) & EArashiAttribute float indices
inline constexpr uint64_t kAttrCollectionOff       = 0x00001ED8ULL; // [VERIFIED LIVE] float[714+]
inline constexpr uint32_t kAttrIdxAttack           = 1U;
inline constexpr uint32_t kAttrIdxDefence          = 2U;
inline constexpr uint32_t kAttrIdxMaxHealth        = 3U;
inline constexpr uint32_t kAttrIdxAffinityRate     = 6U;
inline constexpr uint32_t kAttrIdxAffinityDamage   = 8U;
inline constexpr uint32_t kAttrIdxBonusDamage      = 11U;
inline constexpr uint32_t kAttrIdxPhysDmgPct       = 13U;
inline constexpr uint32_t kAttrIdxDmgPct           = 16U;
inline constexpr uint32_t kAttrIdxDmgResPct        = 17U;
inline constexpr uint32_t kAttrIdxWaterDmg         = 108U;
inline constexpr uint32_t kAttrIdxFireDmg          = 124U;
inline constexpr uint32_t kAttrIdxIceDmg           = 141U;
inline constexpr uint32_t kAttrIdxThunderDmg       = 159U;
inline constexpr uint32_t kAttrIdxDragonDmg        = 177U;
inline constexpr uint32_t kAttrIdxStaminaMax       = 240U;
inline constexpr uint32_t kAttrIdxHealth           = 241U;
inline constexpr uint32_t kAttrIdxRedHealth        = 242U;
inline constexpr uint32_t kAttrIdxCombineEnergy    = 249U;
inline constexpr uint32_t kAttrIdxCombineEnergyMax = 250U;
inline constexpr uint32_t kAttrIdxBowEnergy        = 265U;
inline constexpr uint32_t kAttrIdxHbgBulletNum     = 292U;
inline constexpr uint32_t kAttrIdxStamina          = 322U;
inline constexpr uint32_t kAttrIdxSatiationMax     = 326U;
inline constexpr uint32_t kAttrIdxSatiation        = 327U;
inline constexpr uint32_t kAttrIdxPetStamina       = 336U;
inline constexpr uint32_t kAttrIdxGliderEnergy     = 361U;
inline constexpr uint32_t kAttrIdxGliderEnergyMax  = 362U;
inline constexpr uint32_t kAttrIdxCurRage          = 475U;
inline constexpr uint32_t kAttrIdxCurMonStamina    = 477U;
inline constexpr uint32_t kAttrIdxMaxRage          = 539U;
inline constexpr uint32_t kAttrIdxMaxMonStamina    = 541U;
inline constexpr uint32_t kAttrIdxPhysDmgRatio     = 667U;

} // namespace mho
