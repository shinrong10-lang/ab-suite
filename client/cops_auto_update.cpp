// BYTE Engineering — Critical Ops (Unity 6000.3.29f1 ARM64) Auto-Offset Updater v1.0
// Strictly 100% READ-ONLY (BYTE_IOC_INFO / BYTE_IOC_READ / BYTE_IOC_BATCH_READ — zero writes).
// Layer 3/4 deviceless nf_sockopt compatible (mirrors ab_auto_update.cpp / update_ab_offsets.sh).
//
// Engines:
//   A) libunity.so  .text ARM64 decoder: Transform::get_position -> TransformAccessReadOnly (+0x28/+0x18/+0x20/48B)
//      + Camera::get_main -> GetTagManager() -> g_TagManager* (.bss)
//   B) libil2cpp.so .text ARM64 decoder: CameraManager::WriteMat80 (TypeInfo*, static_fields +0xB8, Mat80 +0x80,
//      FPSCamera +0x118, UnityCamera +0x130), BaseCharacter State/CheckFlag -> PlayerView::Update xref
//      (BaseChar +0x28, ModelMecanim +0x30, Inactive +0x8D/+0x8E, TeamSide +0x91, CharTrD8 +0xD8),
//      LocalPlayerCharacter::AddLookAngles (Pitch +0x274, Yaw +0x278), and AimAssistConfigTouch::.ctor + 5 getters
//   C) Live RO memory verifier: MasterSingleton TypeInfo -> static_fields +0x10 -> CameraManager (+0x38) &
//      CharacterDictMgr (+0x48) -> PlayerView Dictionary (+0x10), live Matrix4x4 & native Camera (+0x70/+0xB0/+0x5C8)

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <elf.h>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>
#include <unistd.h>

#include "byte_mem_client.hpp"

namespace {

class DualLog {
public:
    bool Open(const std::string& path) {
        if (path.empty()) return false;
        fp_ = std::fopen(path.c_str(), "wb");
        return fp_ != nullptr;
    }
    ~DualLog() { if (fp_) std::fclose(fp_); }

    void Printf(const char* fmt, ...) {
        char buf[4096];
        va_list ap;
        va_start(ap, fmt);
        int n = std::vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);
        if (n <= 0) return;
        const size_t len = std::min<size_t>(static_cast<size_t>(n), sizeof(buf) - 1U);
        std::fwrite(buf, 1, len, stdout);
        if (fp_) std::fwrite(buf, 1, len, fp_);
        std::fflush(stdout);
        if (fp_) std::fflush(fp_);
    }

private:
    FILE* fp_ = nullptr;
};

struct FieldVal {
    uint64_t val = 0;
    bool verified = false;
    std::string note;
};

struct DiscoveredCopsOffsets {
    std::string pkg = "com.criticalforceentertainment.criticalops";
    std::string unity_mod = "libunity.so";
    std::string il2cpp_mod = "libil2cpp.so";
    std::string game_version = "unknown";
    std::string version_code = "0";
    std::string timestamp;

    // Global TypeInfo Slots (libil2cpp.so)
    FieldVal rva_master_singleton_ti  { 0x03369F88ULL, false, "O47AB3F02D.OFBD8AD077 TypeInfo*" };
    FieldVal rva_camera_manager_ti    { 0x03380F48ULL, false, "O47AB3F02D.O831E6A7D3 TypeInfo*" };
    FieldVal il2cpp_static_fields_off { 0x000000B8ULL, false, "Il2CppClass::static_fields" };

    // MasterSingleton_OFBD8AD077
    FieldVal master_static_inst_off   { 0x00000010ULL, false, "MasterSingleton static_fields + 0x10 -> instance*" };
    FieldVal master_match_reg_off     { 0x00000030ULL, false, "MasterSingleton::MatchRegistry*" };
    FieldVal master_cam_mgr_off       { 0x00000038ULL, false, "MasterSingleton::CameraManager*" };
    FieldVal master_char_dict_mgr_off { 0x00000048ULL, false, "MasterSingleton::CharacterDictMgr*" };

    // CameraManager_O831E6A7D3 & Native UnityEngine.Camera*
    FieldVal cam_mgr_static_mat0_off  { 0x00000000ULL, false, "CameraManager static Matrix4x4 +0x00" };
    FieldVal cam_mgr_static_mat40_off { 0x00000040ULL, false, "CameraManager static Matrix4x4 +0x40" };
    FieldVal cam_mgr_static_mat80_off { 0x00000080ULL, false, "CameraManager static Matrix4x4 +0x80" };
    FieldVal cam_mgr_fps_cam_off      { 0x00000118ULL, false, "CameraManager::FPSCamera component" };
    FieldVal cam_mgr_unity_cam_off    { 0x00000130ULL, false, "CameraManager::UnityEngine.Camera*" };
    FieldVal native_cam_w2c_off       { 0x00000070ULL, false, "native Camera::worldToCameraMatrix (64B)" };
    FieldVal native_cam_proj_off      { 0x000000B0ULL, false, "native Camera::projectionMatrix (64B)" };
    FieldVal native_cam_prev_vp_off   { 0x000005C8ULL, false, "native Camera::previousViewProjectionMatrix (64B)" };

    // Unity 6000.3.29f1 TransformAccessReadOnly (libunity.so)
    FieldVal tr_access_off            { 0x00000028ULL, false, "native_tr + 0x28 = tr_data, + 0x30 = index" };
    FieldVal tr_matrices_off          { 0x00000018ULL, false, "tr_data + 0x18 = p_matrices" };
    FieldVal tr_indices_off           { 0x00000020ULL, false, "tr_data + 0x20 = p_indices" };
    uint32_t tr_matrix_stride         = 48U;

    // Extra Unity anchors (diagnostics + native fallback)
    FieldVal unity_rva_tr_get_pos     { 0x0072D574ULL, false, "libunity.so Transform::get_position" };
    FieldVal unity_rva_tr_helper      { 0x0073120CULL, false, "libunity.so TransformAccessReadOnly::GetPosition" };
    FieldVal unity_rva_cam_get_main   { 0x006A1C44ULL, false, "libunity.so Camera::get_main" };
    FieldVal unity_rva_tag_mgr_ptr    { 0x015FFB40ULL, false, "libunity.so g_TagManager*" };

    // CharacterDictMgr_OE4C081420
    FieldVal char_mgr_pv_dict_off     { 0x00000010ULL, false, "Dictionary<int32, PlayerView*>" };
    FieldVal char_mgr_local_pid_off   { 0x00000018ULL, false, "int32 local player ID" };
    FieldVal char_mgr_local_vm_off    { 0x00000030ULL, false, "LocalViewModel*" };
    FieldVal local_vm_char_off        { 0x00000048ULL, false, "LocalViewModel + 0x48 -> LocalPlayerCharacter*" };

    // PlayerView_OC0B84F4F7
    FieldVal pv_base_char_off         { 0x00000028ULL, false, "BaseCharacter*" };
    FieldVal pv_model_mecanim_off     { 0x00000030ULL, false, "CharacterModelMecanim*" };
    FieldVal pv_pos_a_off             { 0x00000070ULL, false, "Vector3 world pos A" };
    FieldVal pv_pos_b_off             { 0x0000007CULL, false, "Vector3 world pos B" };
    FieldVal pv_inactive_8d_off       { 0x0000008DULL, false, "bool early-out 1" };
    FieldVal pv_inactive_8e_off       { 0x0000008EULL, false, "bool early-out 2" };
    FieldVal pv_team_side_91_off      { 0x00000091ULL, false, "bool team side synced from OB0318DD4E" };
    FieldVal pv_tr0_off               { 0x000000B0ULL, false, "UnityEngine.Transform* slot 0" };
    FieldVal pv_tr1_off               { 0x000000B8ULL, false, "UnityEngine.Transform* slot 1" };
    FieldVal pv_tr2_off               { 0x000000C0ULL, false, "UnityEngine.Transform* slot 2" };
    FieldVal pv_tr3_off               { 0x000000C8ULL, false, "UnityEngine.Transform* slot 3" };

    // CharacterModelMecanim_O41FDC6743
    FieldVal model_animator_off       { 0x00000028ULL, false, "UnityEngine.Animator*" };
    FieldVal model_tr_a_off           { 0x00000030ULL, false, "UnityEngine.Transform* A" };
    FieldVal model_tr_b_off           { 0x00000038ULL, false, "UnityEngine.Transform* B" };

    // BaseCharacter_OAAFF729A5
    FieldVal char_player_id_off       { 0x000000B8ULL, false, "int32 player ID" };
    FieldVal char_team_slot_off       { 0x000000BCULL, false, "int32 team/slot" };
    FieldVal char_tr_d0_off           { 0x000000D0ULL, false, "UnityEngine.Transform* D0" };
    FieldVal char_tr_d8_off           { 0x000000D8ULL, false, "UnityEngine.Transform* D8" };
    FieldVal char_tr_e0_off           { 0x000000E0ULL, false, "UnityEngine.Transform* E0" };
    FieldVal char_pos_f0_off          { 0x000000F0ULL, false, "Vector3 position" };
    FieldVal char_active_100_off      { 0x00000100ULL, false, "bool active" };
    FieldVal char_model_mecanim_off   { 0x00000168ULL, false, "CharacterModelMecanim*" };

    // LocalPlayerCharacter_O85402ABE0
    FieldVal local_weapon_recoil_off  { 0x00000240ULL, false, "WeaponRecoilState*" };
    FieldVal recoil_vec2_off          { 0x00000048ULL, false, "WeaponRecoilState + 0x48 -> Vector2" };
    FieldVal local_pitch_deg_off      { 0x00000274ULL, false, "float pitch [-85, +85]" };
    FieldVal local_yaw_deg_off        { 0x00000278ULL, false, "float yaw [-180, +180]" };

    // AimAssistConfigTouch_O9E7E7ABA9 Getter RVAs in libil2cpp.so
    FieldVal rva_aa_cone_radius       { 0x01C5D5D8ULL, false, "Cone Radius (+0x50, vanilla 3.0f)" };
    FieldVal rva_aa_pull_mult         { 0x01C5D40CULL, false, "Rotational Pull Mult (+0x40, vanilla 0.5f)" };
    FieldVal rva_aa_friction_str      { 0x01C5D6C0ULL, false, "Friction Strength (+0x18, vanilla 0.3f)" };
    FieldVal rva_aa_max_friction      { 0x01C5D72CULL, false, "Max Friction Cap (+0x24, vanilla 0.5f)" };
    FieldVal rva_aa_lock_retention    { 0x01C5D644ULL, false, "Lock Retention Sec (+0x5C, vanilla 0.5f)" };

    // Internal decoded anchor RVAs (used for cross-referencing)
    FieldVal rva_cam_mgr_write_mat    { 0x01EDEF28ULL, false, "CameraManager::WriteMat80" };
    FieldVal rva_char_check_flag      { 0x01E3CE8CULL, false, "BaseCharacter::CheckFlag" };
    FieldVal rva_char_state_hp_off    { 0x00000088ULL, false, "CharStateStruct::m_Health" };
    FieldVal rva_char_state_alive_off { 0x000000D1ULL, false, "CharStateStruct::m_AliveBool" };
    FieldVal rva_local_add_look       { 0x01EC88A0ULL, false, "LocalPlayerCharacter::AddLookAngles" };
    FieldVal rva_aa_ctor              { 0x01C5D478ULL, false, "AimAssistConfigTouch::.ctor" };

    // Live health flags for strict CoreVerified=1 gating
    bool live_master_verified         = false;
    bool live_cam_matrix_verified     = false;
    bool live_pv_dict_verified        = false;
    bool live_tag_mgr_verified        = false;
};

static std::string CurrentTimestampUtc() {
    const std::time_t now = std::time(nullptr);
    struct tm tm_buf{};
    gmtime_r(&now, &tm_buf);
    char buf[64];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S UTC", &tm_buf);
    return std::string(buf);
}

static std::string FormatStatusComment(const FieldVal& fv) {
    return std::string("// [") + (fv.verified ? "VERIFIED LIVE" : "FALLBACK") + "] " + fv.note;
}

static int CountVerifiedFields(const DiscoveredCopsOffsets& o, int& out_total, bool& out_core_ok) {
    const FieldVal* fields[] = {
        &o.rva_master_singleton_ti, &o.rva_camera_manager_ti, &o.il2cpp_static_fields_off,
        &o.master_static_inst_off, &o.master_match_reg_off, &o.master_cam_mgr_off, &o.master_char_dict_mgr_off,
        &o.cam_mgr_static_mat0_off, &o.cam_mgr_static_mat40_off, &o.cam_mgr_static_mat80_off,
        &o.cam_mgr_fps_cam_off, &o.cam_mgr_unity_cam_off,
        &o.native_cam_w2c_off, &o.native_cam_proj_off, &o.native_cam_prev_vp_off,
        &o.tr_access_off, &o.tr_matrices_off, &o.tr_indices_off,
        &o.char_mgr_pv_dict_off, &o.char_mgr_local_pid_off, &o.char_mgr_local_vm_off, &o.local_vm_char_off,
        &o.pv_base_char_off, &o.pv_model_mecanim_off, &o.pv_inactive_8d_off, &o.pv_inactive_8e_off, &o.pv_team_side_91_off,
        &o.char_player_id_off, &o.char_team_slot_off, &o.char_tr_d8_off,
        &o.local_pitch_deg_off, &o.local_yaw_deg_off,
        &o.rva_aa_cone_radius, &o.rva_aa_pull_mult, &o.rva_aa_friction_str, &o.rva_aa_max_friction, &o.rva_aa_lock_retention
    };
    out_total = static_cast<int>(sizeof(fields) / sizeof(fields[0]));
    int ok = 0;
    for (const FieldVal* fv : fields) if (fv->verified) ok++;

    // CoreVerified requires live Unity TransformAccess + CameraManager TypeInfo/Mat80 + static_fields + PlayerView/BaseChar
    out_core_ok = o.tr_access_off.verified &&
                  o.tr_matrices_off.verified &&
                  o.rva_camera_manager_ti.verified &&
                  o.il2cpp_static_fields_off.verified &&
                  o.cam_mgr_static_mat80_off.verified &&
                  o.char_player_id_off.verified &&
                  o.pv_base_char_off.verified &&
                  (o.rva_master_singleton_ti.verified || o.live_master_verified);
    return ok;
}

static bool WriteHeaderHpp(const std::string& path, const DiscoveredCopsOffsets& o) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;

    int tot = 0; bool core_ok = false;
    const int ok = CountVerifiedFields(o, tot, core_ok);

    std::fprintf(f, "#pragma once\n#include <cstdint>\n\n");
    std::fprintf(f, "// =========================================================================\n");
    std::fprintf(f, "// BYTE Engineering — Critical Ops (Unity 6000.3.29f1 ARM64) Auto-Generated Offsets\n");
    std::fprintf(f, "// Package      : %s (%s + %s)\n", o.pkg.c_str(), o.il2cpp_mod.c_str(), o.unity_mod.c_str());
    std::fprintf(f, "// Game Version : %s (versionCode=%s)\n", o.game_version.c_str(), o.version_code.c_str());
    std::fprintf(f, "// Verified     : %d/%d (CoreVerified=%d)\n", ok, tot, core_ok ? 1 : 0);
    std::fprintf(f, "// Generated At : %s (100%% Read-Only Auto-Updater v1.0)\n", o.timestamp.c_str());
    std::fprintf(f, "// Drop directly into: overlay/cops_offsets.hpp\n");
    std::fprintf(f, "// =========================================================================\n\n");

    std::fprintf(f, "namespace cops {\n\n");

    auto emit64 = [&](const char* name, const FieldVal& fv) {
        std::fprintf(f, "inline constexpr uint64_t %-28s = 0x%08llXULL; %s\n",
                     name, static_cast<unsigned long long>(fv.val), FormatStatusComment(fv).c_str());
    };
    auto emit32 = [&](const char* name, const FieldVal& fv) {
        std::fprintf(f, "inline constexpr uint32_t %-28s = 0x%08XU;   %s\n",
                     name, static_cast<uint32_t>(fv.val), FormatStatusComment(fv).c_str());
    };

    std::fprintf(f, "// libil2cpp.so Global TypeInfo Slots (deref *(Il2CppClass**)(il2cpp + slot) -> +0xB8 static_fields)\n");
    emit64("kRvaMasterSingletonTypeInfo", o.rva_master_singleton_ti);
    emit64("kRvaCameraManagerTypeInfo",   o.rva_camera_manager_ti);
    emit64("kIl2CppStaticFieldsOff",      o.il2cpp_static_fields_off);

    std::fprintf(f, "\n// MasterSingleton_OFBD8AD077\n");
    emit64("kMasterStaticInstanceOff",    o.master_static_inst_off);
    emit64("kMasterMatchRegistryOff",     o.master_match_reg_off);
    emit64("kMasterCameraManagerOff",     o.master_cam_mgr_off);
    emit64("kMasterCharDictMgrOff",       o.master_char_dict_mgr_off);

    std::fprintf(f, "\n// CameraManager_O831E6A7D3 & Native UnityEngine.Camera*\n");
    emit64("kCamMgrStaticMat0Off",        o.cam_mgr_static_mat0_off);
    emit64("kCamMgrStaticMat40Off",       o.cam_mgr_static_mat40_off);
    emit64("kCamMgrStaticMat80Off",       o.cam_mgr_static_mat80_off);
    emit64("kCamMgrFpsCamObjOff",         o.cam_mgr_fps_cam_off);
    emit64("kCamMgrUnityCameraOff",       o.cam_mgr_unity_cam_off);
    emit64("kNativeCamW2COff",            o.native_cam_w2c_off);
    emit64("kNativeCamProjOff",           o.native_cam_proj_off);
    emit64("kNativeCamPrevVpOff",         o.native_cam_prev_vp_off);

    std::fprintf(f, "\n// Unity 6000.3.29f1 TransformAccessReadOnly\n");
    emit32("kTransformAccessOff",         o.tr_access_off);
    emit32("kTransformMatricesOff",       o.tr_matrices_off);
    emit32("kTransformIndicesOff",        o.tr_indices_off);
    std::fprintf(f, "inline constexpr uint32_t %-28s = %uU;           // 0x%X bytes per UnityMatrix34\n",
                 "kTransformMatrixStride", o.tr_matrix_stride, o.tr_matrix_stride);

    std::fprintf(f, "\n// CharacterDictMgr_OE4C081420\n");
    emit64("kCharMgrPlayerViewDictOff",   o.char_mgr_pv_dict_off);
    emit64("kCharMgrLocalPlayerIdOff",    o.char_mgr_local_pid_off);
    emit64("kCharMgrLocalViewModelOff",   o.char_mgr_local_vm_off);
    emit64("kLocalViewModelCharOff",      o.local_vm_char_off);

    std::fprintf(f, "\n// PlayerView_OC0B84F4F7\n");
    emit64("kPvBaseCharOff",              o.pv_base_char_off);
    emit64("kPvModelMecanimOff",          o.pv_model_mecanim_off);
    emit64("kPvPosAOff",                  o.pv_pos_a_off);
    emit64("kPvPosBOff",                  o.pv_pos_b_off);
    emit64("kPvInactive8DOff",            o.pv_inactive_8d_off);
    emit64("kPvInactive8EOff",            o.pv_inactive_8e_off);
    emit64("kPvTeamSide91Off",            o.pv_team_side_91_off);
    emit64("kPvTr0Off",                   o.pv_tr0_off);
    emit64("kPvTr1Off",                   o.pv_tr1_off);
    emit64("kPvTr2Off",                   o.pv_tr2_off);
    emit64("kPvTr3Off",                   o.pv_tr3_off);

    std::fprintf(f, "\n// CharacterModelMecanim_O41FDC6743\n");
    emit64("kModelAnimatorOff",           o.model_animator_off);
    emit64("kModelTrAOff",                o.model_tr_a_off);
    emit64("kModelTrBOff",                o.model_tr_b_off);

    std::fprintf(f, "\n// BaseCharacter_OAAFF729A5\n");
    emit64("kCharPlayerIdOff",            o.char_player_id_off);
    emit64("kCharTeamSlotOff",            o.char_team_slot_off);
    emit64("kCharTrD0Off",                o.char_tr_d0_off);
    emit64("kCharTrD8Off",                o.char_tr_d8_off);
    emit64("kCharTrE0Off",                o.char_tr_e0_off);
    emit64("kCharPosF0Off",               o.char_pos_f0_off);
    emit64("kCharActive100Off",           o.char_active_100_off);
    emit64("kCharModelMecanimOff",        o.char_model_mecanim_off);

    std::fprintf(f, "\n// LocalPlayerCharacter_O85402ABE0 (inherits BaseCharacter)\n");
    emit64("kLocalWeaponRecoilOff",       o.local_weapon_recoil_off);
    emit64("kRecoilVec2Off",              o.recoil_vec2_off);
    emit64("kLocalPitchDegOff",           o.local_pitch_deg_off);
    emit64("kLocalYawDegOff",             o.local_yaw_deg_off);

    std::fprintf(f, "\n// Native AimAssistConfigTouch_O9E7E7ABA9 Getter RVAs in libil2cpp.so\n");
    emit64("kRvaAaConeRadius",            o.rva_aa_cone_radius);
    emit64("kRvaAaPullMult",              o.rva_aa_pull_mult);
    emit64("kRvaAaFrictionStr",           o.rva_aa_friction_str);
    emit64("kRvaAaMaxFriction",           o.rva_aa_max_friction);
    emit64("kRvaAaLockRetention",         o.rva_aa_lock_retention);

    std::fprintf(f, "\n} // namespace cops\n");
    std::fclose(f);
    return true;
}

static bool WriteSourceCpp(const std::string& path, const DiscoveredCopsOffsets& o) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;

    std::fprintf(f, "// =========================================================================\n");
    std::fprintf(f, "// BYTE Engineering — Critical Ops Auto-Generated Offsets Source (.cpp)\n");
    std::fprintf(f, "// Package      : %s (%s + %s)\n", o.pkg.c_str(), o.il2cpp_mod.c_str(), o.unity_mod.c_str());
    std::fprintf(f, "// Game Version : %s (versionCode=%s)\n", o.game_version.c_str(), o.version_code.c_str());
    std::fprintf(f, "// Generated At : %s (100%% Read-Only Auto-Updater v1.0)\n", o.timestamp.c_str());
    std::fprintf(f, "// =========================================================================\n\n");
    std::fprintf(f, "#include <cstdint>\n\nnamespace cops_offsets {\n\n");
    std::fprintf(f, "extern const char* const kTargetPackage = \"%s\";\n", o.pkg.c_str());
    std::fprintf(f, "extern const char* const kIl2CppModule  = \"%s\";\n", o.il2cpp_mod.c_str());
    std::fprintf(f, "extern const char* const kUnityModule   = \"%s\";\n", o.unity_mod.c_str());
    std::fprintf(f, "extern const char* const kGameVersion   = \"%s\";\n\n", o.game_version.c_str());

    auto emit64 = [&](const char* name, const FieldVal& fv) {
        std::fprintf(f, "extern const uint64_t %-28s = 0x%08llXULL; %s\n",
                     name, static_cast<unsigned long long>(fv.val), FormatStatusComment(fv).c_str());
    };
    auto emit32 = [&](const char* name, const FieldVal& fv) {
        std::fprintf(f, "extern const uint32_t %-28s = 0x%08XU;   %s\n",
                     name, static_cast<uint32_t>(fv.val), FormatStatusComment(fv).c_str());
    };

    emit64("kRvaMasterSingletonTypeInfo", o.rva_master_singleton_ti);
    emit64("kRvaCameraManagerTypeInfo",   o.rva_camera_manager_ti);
    emit64("kIl2CppStaticFieldsOff",      o.il2cpp_static_fields_off);
    emit64("kMasterStaticInstanceOff",    o.master_static_inst_off);
    emit64("kMasterMatchRegistryOff",     o.master_match_reg_off);
    emit64("kMasterCameraManagerOff",     o.master_cam_mgr_off);
    emit64("kMasterCharDictMgrOff",       o.master_char_dict_mgr_off);
    emit64("kCamMgrStaticMat0Off",        o.cam_mgr_static_mat0_off);
    emit64("kCamMgrStaticMat40Off",       o.cam_mgr_static_mat40_off);
    emit64("kCamMgrStaticMat80Off",       o.cam_mgr_static_mat80_off);
    emit64("kCamMgrFpsCamObjOff",         o.cam_mgr_fps_cam_off);
    emit64("kCamMgrUnityCameraOff",       o.cam_mgr_unity_cam_off);
    emit64("kNativeCamW2COff",            o.native_cam_w2c_off);
    emit64("kNativeCamProjOff",           o.native_cam_proj_off);
    emit64("kNativeCamPrevVpOff",         o.native_cam_prev_vp_off);
    emit32("kTransformAccessOff",         o.tr_access_off);
    emit32("kTransformMatricesOff",       o.tr_matrices_off);
    emit32("kTransformIndicesOff",        o.tr_indices_off);
    std::fprintf(f, "extern const uint32_t %-28s = %uU;\n", "kTransformMatrixStride", o.tr_matrix_stride);
    emit64("kCharMgrPlayerViewDictOff",   o.char_mgr_pv_dict_off);
    emit64("kCharMgrLocalPlayerIdOff",    o.char_mgr_local_pid_off);
    emit64("kCharMgrLocalViewModelOff",   o.char_mgr_local_vm_off);
    emit64("kLocalViewModelCharOff",      o.local_vm_char_off);
    emit64("kPvBaseCharOff",              o.pv_base_char_off);
    emit64("kPvModelMecanimOff",          o.pv_model_mecanim_off);
    emit64("kPvPosAOff",                  o.pv_pos_a_off);
    emit64("kPvPosBOff",                  o.pv_pos_b_off);
    emit64("kPvInactive8DOff",            o.pv_inactive_8d_off);
    emit64("kPvInactive8EOff",            o.pv_inactive_8e_off);
    emit64("kPvTeamSide91Off",            o.pv_team_side_91_off);
    emit64("kPvTr0Off",                   o.pv_tr0_off);
    emit64("kPvTr1Off",                   o.pv_tr1_off);
    emit64("kPvTr2Off",                   o.pv_tr2_off);
    emit64("kPvTr3Off",                   o.pv_tr3_off);
    emit64("kModelAnimatorOff",           o.model_animator_off);
    emit64("kModelTrAOff",                o.model_tr_a_off);
    emit64("kModelTrBOff",                o.model_tr_b_off);
    emit64("kCharPlayerIdOff",            o.char_player_id_off);
    emit64("kCharTeamSlotOff",            o.char_team_slot_off);
    emit64("kCharTrD0Off",                o.char_tr_d0_off);
    emit64("kCharTrD8Off",                o.char_tr_d8_off);
    emit64("kCharTrE0Off",                o.char_tr_e0_off);
    emit64("kCharPosF0Off",               o.char_pos_f0_off);
    emit64("kCharActive100Off",           o.char_active_100_off);
    emit64("kCharModelMecanimOff",        o.char_model_mecanim_off);
    emit64("kLocalWeaponRecoilOff",       o.local_weapon_recoil_off);
    emit64("kRecoilVec2Off",              o.recoil_vec2_off);
    emit64("kLocalPitchDegOff",           o.local_pitch_deg_off);
    emit64("kLocalYawDegOff",             o.local_yaw_deg_off);
    emit64("kRvaAaConeRadius",            o.rva_aa_cone_radius);
    emit64("kRvaAaPullMult",              o.rva_aa_pull_mult);
    emit64("kRvaAaFrictionStr",           o.rva_aa_friction_str);
    emit64("kRvaAaMaxFriction",           o.rva_aa_max_friction);
    emit64("kRvaAaLockRetention",         o.rva_aa_lock_retention);

    std::fprintf(f, "\n} // namespace cops_offsets\n");
    std::fclose(f);
    return true;
}

static bool WriteOffsetsIni(const std::string& path, const DiscoveredCopsOffsets& o) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    int tot = 0; bool core_ok = false;
    const int ok = CountVerifiedFields(o, tot, core_ok);
    std::fprintf(f, "# Critical Ops Runtime Profile (%s / %s)\n", o.game_version.c_str(), o.timestamp.c_str());
    std::fprintf(f, "# LiveVerified=%d/%d CoreVerified=%d\n", ok, tot, core_ok ? 1 : 0);
    auto kv = [&](const char* k, uint64_t v) {
        std::fprintf(f, "%s=0x%llX\n", k, static_cast<unsigned long long>(v));
    };
    std::fprintf(f, "updater_ver=10\n");
    std::fprintf(f, "CoreVerified=%d\n", core_ok ? 1 : 0);
    std::fprintf(f, "game_version=%s\n", o.game_version.c_str());

    kv("kRvaMasterSingletonTypeInfo", o.rva_master_singleton_ti.val);
    kv("kRvaCameraManagerTypeInfo",   o.rva_camera_manager_ti.val);
    kv("kIl2CppStaticFieldsOff",      o.il2cpp_static_fields_off.val);
    kv("kMasterStaticInstanceOff",    o.master_static_inst_off.val);
    kv("kMasterMatchRegistryOff",     o.master_match_reg_off.val);
    kv("kMasterCameraManagerOff",     o.master_cam_mgr_off.val);
    kv("kMasterCharDictMgrOff",       o.master_char_dict_mgr_off.val);
    kv("kCamMgrStaticMat0Off",        o.cam_mgr_static_mat0_off.val);
    kv("kCamMgrStaticMat40Off",       o.cam_mgr_static_mat40_off.val);
    kv("kCamMgrStaticMat80Off",       o.cam_mgr_static_mat80_off.val);
    kv("kCamMgrFpsCamObjOff",         o.cam_mgr_fps_cam_off.val);
    kv("kCamMgrUnityCameraOff",       o.cam_mgr_unity_cam_off.val);
    kv("kNativeCamW2COff",            o.native_cam_w2c_off.val);
    kv("kNativeCamProjOff",           o.native_cam_proj_off.val);
    kv("kNativeCamPrevVpOff",         o.native_cam_prev_vp_off.val);
    kv("kTransformAccessOff",         o.tr_access_off.val);
    kv("kTransformMatricesOff",       o.tr_matrices_off.val);
    kv("kTransformIndicesOff",        o.tr_indices_off.val);
    kv("kTransformMatrixStride",      o.tr_matrix_stride);
    kv("kCharMgrPlayerViewDictOff",   o.char_mgr_pv_dict_off.val);
    kv("kCharMgrLocalPlayerIdOff",    o.char_mgr_local_pid_off.val);
    kv("kCharMgrLocalViewModelOff",   o.char_mgr_local_vm_off.val);
    kv("kLocalViewModelCharOff",      o.local_vm_char_off.val);
    kv("kPvBaseCharOff",              o.pv_base_char_off.val);
    kv("kPvModelMecanimOff",          o.pv_model_mecanim_off.val);
    kv("kPvPosAOff",                  o.pv_pos_a_off.val);
    kv("kPvPosBOff",                  o.pv_pos_b_off.val);
    kv("kPvInactive8DOff",            o.pv_inactive_8d_off.val);
    kv("kPvInactive8EOff",            o.pv_inactive_8e_off.val);
    kv("kPvTeamSide91Off",            o.pv_team_side_91_off.val);
    kv("kPvTr0Off",                   o.pv_tr0_off.val);
    kv("kPvTr1Off",                   o.pv_tr1_off.val);
    kv("kPvTr2Off",                   o.pv_tr2_off.val);
    kv("kPvTr3Off",                   o.pv_tr3_off.val);
    kv("kModelAnimatorOff",           o.model_animator_off.val);
    kv("kModelTrAOff",                o.model_tr_a_off.val);
    kv("kModelTrBOff",                o.model_tr_b_off.val);
    kv("kCharPlayerIdOff",            o.char_player_id_off.val);
    kv("kCharTeamSlotOff",            o.char_team_slot_off.val);
    kv("kCharTrD0Off",                o.char_tr_d0_off.val);
    kv("kCharTrD8Off",                o.char_tr_d8_off.val);
    kv("kCharTrE0Off",                o.char_tr_e0_off.val);
    kv("kCharPosF0Off",               o.char_pos_f0_off.val);
    kv("kCharActive100Off",           o.char_active_100_off.val);
    kv("kCharModelMecanimOff",        o.char_model_mecanim_off.val);
    kv("kLocalWeaponRecoilOff",       o.local_weapon_recoil_off.val);
    kv("kRecoilVec2Off",              o.recoil_vec2_off.val);
    kv("kLocalPitchDegOff",           o.local_pitch_deg_off.val);
    kv("kLocalYawDegOff",             o.local_yaw_deg_off.val);
    kv("kRvaAaConeRadius",            o.rva_aa_cone_radius.val);
    kv("kRvaAaPullMult",              o.rva_aa_pull_mult.val);
    kv("kRvaAaFrictionStr",           o.rva_aa_friction_str.val);
    kv("kRvaAaMaxFriction",           o.rva_aa_max_friction.val);
    kv("kRvaAaLockRetention",         o.rva_aa_lock_retention.val);

    std::fclose(f);
    return true;
}

// ============================================================================
// /proc/<pid>/maps + ELF64 Module Cluster & Page-Safe Memory Reader
// ============================================================================
struct MapSegment {
    uint64_t start = 0;
    uint64_t end = 0;
    uint64_t file_off = 0;
    std::string perms;
    std::string path;

    bool IsWritable() const { return perms.size() >= 2 && perms[1] == 'w'; }
    bool IsExec() const { return perms.size() >= 3 && perms[2] == 'x'; }
    uint64_t Size() const { return (end > start) ? (end - start) : 0; }
};

struct ModuleCluster {
    uint64_t base = 0;
    uint64_t file_end = 0;
    uint64_t bss_end = 0;
    bool has_exec = false;
    std::vector<MapSegment> exec_segs;
    std::vector<MapSegment> ro_segs;
    std::vector<MapSegment> writable_segs;
};

static bool PathEndsWithModule(const std::string& path, const std::string& mod_name) {
    if (path.size() < mod_name.size()) return false;
    if (path == mod_name) return true;
    const size_t pos = path.size() - mod_name.size();
    return path[pos - 1] == '/' && path.compare(pos, mod_name.size(), mod_name) == 0;
}

static bool ParseMapsLine(const std::string& line, MapSegment& out) {
    std::istringstream iss(line);
    std::string rng, perms, off_s, dev, ino;
    if (!(iss >> rng >> perms >> off_s >> dev >> ino)) return false;
    const size_t dash = rng.find('-');
    if (dash == std::string::npos) return false;
    out.start = std::strtoull(rng.substr(0, dash).c_str(), nullptr, 16);
    out.end = std::strtoull(rng.substr(dash + 1).c_str(), nullptr, 16);
    out.perms = perms;
    out.file_off = std::strtoull(off_s.c_str(), nullptr, 16);
    std::string rest;
    std::getline(iss, rest);
    const size_t first = rest.find_first_not_of(" \t\r\n");
    if (first != std::string::npos) {
        const size_t last = rest.find_last_not_of(" \t\r\n");
        out.path = rest.substr(first, last - first + 1);
    } else {
        out.path.clear();
    }
    return out.end > out.start;
}

static std::vector<MapSegment> ReadProcMaps(int32_t pid) {
    std::vector<MapSegment> segs;
    char path[64];
    std::snprintf(path, sizeof(path), "/proc/%d/maps", pid);
    std::ifstream f(path);
    if (!f.is_open()) return segs;
    std::string line;
    while (std::getline(f, line)) {
        MapSegment seg;
        if (ParseMapsLine(line, seg)) segs.push_back(std::move(seg));
    }
    return segs;
}

static bool ResolveRealModuleCluster(const std::vector<MapSegment>& all_maps,
                                     const std::string& mod_name,
                                     ModuleCluster& out_real) {
    out_real = {};
    std::vector<size_t> idxs;
    for (size_t i = 0; i < all_maps.size(); ++i) {
        if (PathEndsWithModule(all_maps[i].path, mod_name)) idxs.push_back(i);
    }
    if (idxs.empty()) return false;

    std::vector<std::vector<size_t>> clusters;
    for (size_t idx : idxs) {
        const auto& seg = all_maps[idx];
        bool start_new = clusters.empty();
        if (!start_new) {
            const auto& prev = all_maps[clusters.back().back()];
            const uint64_t gap = (seg.start >= prev.end) ? (seg.start - prev.end) : UINT64_MAX;
            if (gap > (64ULL << 20)) start_new = true;
            else if (seg.file_off == 0 && prev.file_off == 0 && !prev.IsExec() && prev.Size() >= (16ULL << 20))
                start_new = true;
        }
        if (start_new) clusters.emplace_back();
        clusters.back().push_back(idx);
    }

    uint64_t best_span = 0;
    for (const auto& cl : clusters) {
        ModuleCluster mc{};
        mc.base = all_maps[cl.front()].start;
        mc.file_end = all_maps[cl.back()].end;
        mc.bss_end = mc.file_end;
        for (size_t idx : cl) {
            const auto& seg = all_maps[idx];
            if (seg.IsExec()) { mc.has_exec = true; mc.exec_segs.push_back(seg); }
            else if (seg.IsWritable()) mc.writable_segs.push_back(seg);
            else if (!seg.perms.empty() && seg.perms[0] == 'r') mc.ro_segs.push_back(seg);
        }
        if (!mc.has_exec) continue;
        const uint64_t span = mc.file_end - mc.base;
        if (span > best_span) { best_span = span; out_real = std::move(mc); }
    }
    return out_real.base != 0;
}

static void AttachElfPtLoadBss(const byte_mem::Client& cli,
                               const std::vector<MapSegment>& all_maps,
                               uint32_t page_size,
                               ModuleCluster& mc) {
    bool attached_any = false;
    Elf64_Ehdr ehdr{};
    const bool ehdr_ok = (cli.Read<Elf64_Ehdr>(mc.base, ehdr) ||
                          cli.ReadTextPatch(mc.base, &ehdr, sizeof(ehdr))) &&
                         std::memcmp(ehdr.e_ident, ELFMAG, SELFMAG) == 0 &&
                         ehdr.e_ident[EI_CLASS] == ELFCLASS64 &&
                         ehdr.e_phnum > 0 && ehdr.e_phnum <= 32 &&
                         ehdr.e_phentsize == sizeof(Elf64_Phdr);

    if (ehdr_ok) {
        std::vector<Elf64_Phdr> phdrs(ehdr.e_phnum);
        const uint32_t pbytes = static_cast<uint32_t>(phdrs.size() * sizeof(Elf64_Phdr));
        if (cli.ReadRaw(mc.base + ehdr.e_phoff, phdrs.data(), pbytes) ||
            cli.ReadTextPatch(mc.base + ehdr.e_phoff, phdrs.data(), pbytes)) {
            const uint64_t pg = (page_size >= 4096U) ? static_cast<uint64_t>(page_size) : 4096ULL;
            const uint64_t mask = pg - 1ULL;
            for (const auto& ph : phdrs) {
                if (ph.p_type != PT_LOAD || ph.p_memsz <= ph.p_filesz) continue;
                const uint64_t s = (mc.base + ph.p_vaddr + ph.p_filesz + mask) & ~mask;
                const uint64_t e = (mc.base + ph.p_vaddr + ph.p_memsz + mask) & ~mask;
                if (e <= s || (e - s) > (128ULL << 20)) continue;
                bool covered = false;
                for (const auto& ex : mc.writable_segs) {
                    if (ex.start <= s && ex.end >= e) { covered = true; break; }
                }
                if (!covered) {
                    mc.writable_segs.push_back(MapSegment{ s, e, 0, "rw-p", "[elf:PT_LOAD.bss]" });
                    if (e > mc.bss_end) mc.bss_end = e;
                    attached_any = true;
                }
            }
        }
    }

    if (!attached_any) {
        uint64_t cursor = mc.file_end;
        uint64_t added = 0;
        for (const auto& m : all_maps) {
            if (m.start < cursor) continue;
            if ((m.start - cursor) > (64ULL << 10)) break;
            if (!m.IsWritable() || m.IsExec()) break;
            const bool is_bss = m.path.empty() || m.path == "[anon]" || m.path.find("[anon:.bss") == 0;
            if (!is_bss || added + m.Size() > (128ULL << 20)) break;
            mc.writable_segs.push_back(MapSegment{ m.start, m.end, 0, m.perms, "[maps:anon.bss]" });
            cursor = m.end;
            if (m.end > mc.bss_end) mc.bss_end = m.end;
            added += m.Size();
        }
    }
}

struct MemoryRegionBuf {
    uint64_t start = 0;
    uint64_t size = 0;
    std::vector<uint8_t> data;
    std::vector<uint8_t> page_valid;
    uint32_t page_size = 4096;
    uint32_t resident = 0;
};

static bool ReadRegionPageSafe(const byte_mem::Client& cli, uint64_t start, uint64_t size,
                               uint32_t page_size, MemoryRegionBuf& out) {
    out = {};
    out.start = start;
    out.size = size;
    out.page_size = (page_size >= 4096U) ? page_size : 4096U;
    if (out.size == 0 || out.size > (192ULL << 20)) return false;

    out.data.assign(static_cast<size_t>(out.size), 0U);
    const uint32_t total_pages = static_cast<uint32_t>((out.size + out.page_size - 1U) / out.page_size);
    out.page_valid.assign(total_pages, 0U);

    std::vector<byte_batch_item> batch;
    batch.reserve(BYTE_MAX_BATCH_OPS);
    for (uint32_t p0 = 0; p0 < total_pages; p0 += BYTE_MAX_BATCH_OPS) {
        batch.clear();
        const uint32_t cnt = std::min<uint32_t>(BYTE_MAX_BATCH_OPS, total_pages - p0);
        for (uint32_t i = 0; i < cnt; ++i) {
            const uint64_t off = static_cast<uint64_t>(p0 + i) * out.page_size;
            byte_batch_item it{};
            it.target_addr = out.start + off;
            it.user_buf = reinterpret_cast<uint64_t>(out.data.data() + off);
            it.size = static_cast<uint32_t>(std::min<uint64_t>(out.page_size, out.size - off));
            batch.push_back(it);
        }
        if (cli.BatchRead(batch)) {
            for (uint32_t i = 0; i < cnt; ++i) {
                if (batch[i].status == 0) { out.page_valid[p0 + i] = 1U; out.resident++; }
            }
        }
    }
    return out.resident > 0;
}

static inline bool IsValidPtr(uint64_t raw) {
    const uint64_t u = byte_mem::Client::UntagUserPtr(raw);
    return u >= 0x10000000ULL && u < 0x0001000000000000ULL && (u & 0x7ULL) == 0ULL;
}

// ============================================================================
// ARM64 Instruction Decoders (AArch64 ELF64)
// ============================================================================
struct ExecImageView {
    uint64_t mod_base = 0;
    std::vector<MemoryRegionBuf> segs;

    bool ReadU32Rva(uint64_t rva, uint32_t& out) const {
        const uint64_t va = mod_base + rva;
        for (const auto& s : segs) {
            if (va >= s.start && (va + 4ULL) <= (s.start + s.size)) {
                const size_t off = static_cast<size_t>(va - s.start);
                const uint32_t pg = static_cast<uint32_t>(off / s.page_size);
                if (pg < s.page_valid.size() && s.page_valid[pg]) {
                    std::memcpy(&out, s.data.data() + off, 4);
                    return true;
                }
            }
        }
        return false;
    }

    bool ReadInsnsRva(uint64_t rva, size_t count, std::vector<uint32_t>& out) const {
        out.resize(count);
        for (size_t i = 0; i < count; ++i) {
            if (!ReadU32Rva(rva + i * 4ULL, out[i])) return false;
        }
        return true;
    }
};

static inline int64_t SignExtend(uint64_t val, int bits) {
    const uint64_t mask = 1ULL << (bits - 1);
    return static_cast<int64_t>((val ^ mask) - mask);
}

static inline bool IsB(uint32_t i)   { return (i & 0xFC000000U) == 0x14000000U; }
static inline bool IsBL(uint32_t i)  { return (i & 0xFC000000U) == 0x94000000U; }
static inline bool IsRet(uint32_t i) { return i == 0xD65F03C0U; }

static inline uint64_t DecodeBranch26Target(uint64_t pc_rva, uint32_t insn) {
    return static_cast<uint64_t>(static_cast<int64_t>(pc_rva) + (SignExtend(insn & 0x03FFFFFFU, 26) << 2));
}

static inline bool IsAdrp(uint32_t i, uint32_t& rd, uint64_t pc_rva, uint64_t& out_page) {
    if ((i & 0x9F000000U) != 0x90000000U) return false;
    rd = i & 0x1FU;
    const uint64_t immlo = (i >> 29) & 0x3ULL;
    const uint64_t immhi = (i >> 5) & 0x7FFFFULL;
    out_page = static_cast<uint64_t>(static_cast<int64_t>(pc_rva & ~0xFFFULL) + (SignExtend((immhi << 2) | immlo, 21) << 12));
    return true;
}

static inline bool IsAddImm64(uint32_t i, uint32_t& rd, uint32_t& rn, uint32_t& imm) {
    if ((i & 0xFF000000U) != 0x91000000U) return false;
    rd = i & 0x1FU; rn = (i >> 5) & 0x1FU;
    imm = ((i >> 10) & 0xFFFU) << (((i >> 22) & 1U) ? 12U : 0U);
    return true;
}

static inline bool IsLdrImm64(uint32_t i, uint32_t& rt, uint32_t& rn, uint32_t& imm) {
    if ((i & 0xFFC00000U) != 0xF9400000U) return false;
    rt = i & 0x1FU; rn = (i >> 5) & 0x1FU; imm = ((i >> 10) & 0xFFFU) * 8U;
    return true;
}

static inline bool IsLdrImm32(uint32_t i, uint32_t& rt, uint32_t& rn, uint32_t& imm) {
    if ((i & 0xFFC00000U) != 0xB9400000U) return false;
    rt = i & 0x1FU; rn = (i >> 5) & 0x1FU; imm = ((i >> 10) & 0xFFFU) * 4U;
    return true;
}

static inline bool IsLdrbImm(uint32_t i, uint32_t& rt, uint32_t& rn, uint32_t& imm) {
    if ((i & 0xFFC00000U) != 0x39400000U) return false;
    rt = i & 0x1FU; rn = (i >> 5) & 0x1FU; imm = (i >> 10) & 0xFFFU;
    return true;
}

static inline bool IsLdrFpS(uint32_t i, uint32_t& rt, uint32_t& rn, uint32_t& imm) {
    if ((i & 0xFFC00000U) != 0xBD400000U) return false;
    rt = i & 0x1FU; rn = (i >> 5) & 0x1FU; imm = ((i >> 10) & 0xFFFU) * 4U;
    return true;
}

static inline bool IsLdp64(uint32_t i, uint32_t& rt1, uint32_t& rt2, uint32_t& rn, int32_t& imm) {
    if ((i & 0xFFC00000U) != 0xA9400000U) return false;
    rt1 = i & 0x1FU; rn = (i >> 5) & 0x1FU; rt2 = (i >> 10) & 0x1FU;
    imm = static_cast<int32_t>(SignExtend((i >> 15) & 0x7FU, 7) * 8);
    return true;
}

static inline bool IsLdpSimdQ(uint32_t i, uint32_t& rt1, uint32_t& rt2, uint32_t& rn, int32_t& imm) {
    if ((i & 0xFFC00000U) != 0xAD400000U) return false;
    rt1 = i & 0x1FU; rn = (i >> 5) & 0x1FU; rt2 = (i >> 10) & 0x1FU;
    imm = static_cast<int32_t>(SignExtend((i >> 15) & 0x7FU, 7) * 16);
    return true;
}

static inline bool IsStpSimdQ(uint32_t i, uint32_t& rt1, uint32_t& rt2, uint32_t& rn, int32_t& imm) {
    if ((i & 0xFFC00000U) != 0xAD000000U) return false;
    rt1 = i & 0x1FU; rn = (i >> 5) & 0x1FU; rt2 = (i >> 10) & 0x1FU;
    imm = static_cast<int32_t>(SignExtend((i >> 15) & 0x7FU, 7) * 16);
    return true;
}

static inline bool IsCbz64(uint32_t i, uint32_t& rt) {
    if ((i & 0xFF000000U) != 0xB4000000U) return false;
    rt = i & 0x1FU;
    return true;
}

static inline bool IsMovReg64(uint32_t i, uint32_t& rd, uint32_t& rm) {
    if ((i & 0xFFE0FFE0U) != 0xAA0003E0U) return false;
    rd = i & 0x1FU; rm = (i >> 16) & 0x1FU;
    return true;
}

static inline bool IsMovz32(uint32_t i, uint32_t& rd, uint32_t& imm16, uint32_t& hw) {
    if ((i & 0xFF800000U) != 0x52800000U) return false;
    rd = i & 0x1FU; imm16 = (i >> 5) & 0xFFFFU; hw = (i >> 21) & 0x3U;
    return true;
}

static inline bool IsMovk32(uint32_t i, uint32_t& rd, uint32_t& imm16, uint32_t& hw) {
    if ((i & 0xFF800000U) != 0x72800000U) return false;
    rd = i & 0x1FU; imm16 = (i >> 5) & 0xFFFFU; hw = (i >> 21) & 0x3U;
    return true;
}

static inline bool IsFaddS(uint32_t i, uint32_t& rd, uint32_t& rn, uint32_t& rm) {
    if ((i & 0xFFE0FC00U) != 0x1E202800U) return false;
    rd = i & 0x1FU; rn = (i >> 5) & 0x1FU; rm = (i >> 16) & 0x1FU;
    return true;
}

static inline bool IsFsubS(uint32_t i, uint32_t& rd, uint32_t& rn, uint32_t& rm) {
    if ((i & 0xFFE0FC00U) != 0x1E203800U) return false;
    rd = i & 0x1FU; rn = (i >> 5) & 0x1FU; rm = (i >> 16) & 0x1FU;
    return true;
}

static inline bool IsEor32(uint32_t i, uint32_t& rd, uint32_t& rn, uint32_t& rm) {
    if ((i & 0xFFE0FC00U) != 0x4A000000U) return false;
    rd = i & 0x1FU; rn = (i >> 5) & 0x1FU; rm = (i >> 16) & 0x1FU;
    return true;
}

static inline bool IsStrPreX30(uint32_t i) {
    return (i & 0xFFE00FFFU) == 0xF8000FFEU && ((i >> 20) & 1U) == 1U;
}

static inline bool IsStpPreX30(uint32_t i) {
    return (i & 0xFFC003FFU) == 0xA98003FEU && ((i >> 21) & 1U) == 1U;
}

static inline bool IsSubSpImm(uint32_t i) {
    return (i & 0xFF0003FFU) == 0xD10003FFU;
}

static bool DecodeAdrpLdrSlot(const uint32_t* code, size_t start_idx, size_t end_idx,
                              uint64_t seg_rva_base, uint32_t target_reg, uint64_t& out_rva) {
    for (size_t k = start_idx; k < end_idx; ++k) {
        uint32_t rd = 0; uint64_t page = 0;
        if (!IsAdrp(code[k], rd, seg_rva_base + static_cast<uint64_t>(k) * 4ULL, page)) continue;
        if (target_reg != 0xFFU && rd != target_reg) continue;
        for (size_t j = k + 1; j <= k + 6 && j < end_idx; ++j) {
            uint32_t lrt = 0, lrn = 0, limm = 0;
            if (IsLdrImm64(code[j], lrt, lrn, limm) && lrn == rd && (target_reg == 0xFFU || lrt == target_reg)) {
                out_rva = page + limm;
                return true;
            }
        }
    }
    return false;
}

// ============================================================================
// ENGINE A — libunity.so ARM64 Decoder (TransformAccessReadOnly + g_TagManager)
// ============================================================================
static void ScanLibUnity(const ExecImageView& img, DiscoveredCopsOffsets& out, DualLog& log) {
    bool found_tr = false, found_cam = false;

    for (const auto& seg : img.segs) {
        if (seg.size < 64) continue;
        const size_t n_insns = static_cast<size_t>(seg.size / 4ULL);
        const uint32_t* code = reinterpret_cast<const uint32_t*>(seg.data.data());
        const uint64_t seg_rva_base = seg.start - img.mod_base;

        for (size_t idx = 0; idx + 20 < n_insns; ++idx) {
            const uint32_t pg = static_cast<uint32_t>((idx * 4ULL) / seg.page_size);
            if (pg >= seg.page_valid.size() || !seg.page_valid[pg]) {
                idx = static_cast<size_t>((static_cast<uint64_t>(pg + 1U) * seg.page_size) / 4ULL) - 1U;
                continue;
            }
            const uint64_t pc_rva = seg_rva_base + static_cast<uint64_t>(idx) * 4ULL;

            // A1: Transform::get_position (0x72D574) -> TransformAccessReadOnly::GetPosition (0x73120C)
            if (!found_tr) {
                uint32_t rt0, rn0, imm_c, rd1, rm1, rt2, rd3, rn3, imm_acc;
                if (IsLdrImm64(code[idx], rt0, rn0, imm_c) && rn0 == 0 && imm_c >= 0x20 && imm_c <= 0x60 &&
                    IsMovReg64(code[idx + 1], rd1, rm1) && rd1 == 1 && rm1 == 8 &&
                    IsCbz64(code[idx + 2], rt2) && rt2 == rt0 &&
                    IsAddImm64(code[idx + 3], rd3, rn3, imm_acc) && rd3 == 2 && rn3 == 0 && imm_acc >= 0x18 && imm_acc <= 0x50 &&
                    IsB(code[idx + 4])) {

                    const uint64_t helper_rva = DecodeBranch26Target(pc_rva + 16ULL, code[idx + 4]);
                    std::vector<uint32_t> h;
                    if (img.ReadInsnsRva(helper_rva, 32, h)) {
                        uint32_t stride = 0, hier_mat = 0;
                        bool has_ldp = false;
                        for (size_t k = 0; k < h.size(); ++k) {
                            uint32_t a, b, c; int32_t si;
                            if (!stride && IsMovz32(h[k], a, b, c) && c == 0 && (b == 0x30 || b == 0x28 || b == 0x38))
                                stride = b;
                            if (!has_ldp && IsLdp64(h[k], a, b, c, si) && c == 20 && si >= 0x10 && si <= 0x40) {
                                hier_mat = static_cast<uint32_t>(si);
                                has_ldp = true;
                            }
                        }
                        if (has_ldp && stride >= 0x28) {
                            found_tr = true;
                            out.unity_rva_tr_get_pos = { pc_rva, true, "libunity.so Transform::get_position" };
                            out.unity_rva_tr_helper  = { helper_rva, true, "libunity.so TransformAccessReadOnly::GetPosition" };
                            out.tr_access_off        = { imm_acc, true, "native_tr + off = tr_data, +8 = index" };
                            out.tr_matrices_off      = { hier_mat, true, "tr_data + off = p_matrices" };
                            out.tr_indices_off       = { hier_mat + 8U, true, "tr_data + off = p_indices" };
                            out.tr_matrix_stride     = stride;
                            log.Printf("[OK] libunity TransformAccess: fn=0x%08llX helper=0x%08llX access=+0x%llX mat=+0x%llX idx=+0x%llX stride=%u\n",
                                       static_cast<unsigned long long>(pc_rva),
                                       static_cast<unsigned long long>(helper_rva),
                                       static_cast<unsigned long long>(out.tr_access_off.val),
                                       static_cast<unsigned long long>(out.tr_matrices_off.val),
                                       static_cast<unsigned long long>(out.tr_indices_off.val),
                                       out.tr_matrix_stride);
                        }
                    }
                }
            }

            // A2: Camera::get_main (0x6A1C44) -> GetTagManager (0x5A0D5C) -> g_TagManager* (0x15FFB40)
            if (!found_cam) {
                uint32_t rd1, imm1, hw1, rt3, rt4, rn4, imm4;
                if (IsBL(code[idx]) &&
                    IsMovz32(code[idx + 1], rd1, imm1, hw1) && rd1 == 1 && hw1 == 0 && imm1 == 5U &&
                    IsBL(code[idx + 2]) &&
                    IsCbz64(code[idx + 3], rt3) && rt3 == 0 &&
                    IsLdrImm64(code[idx + 4], rt4, rn4, imm4) && rn4 == 0 && imm4 == 8U) {

                    const uint64_t get_tm_rva = DecodeBranch26Target(pc_rva, code[idx]);
                    std::vector<uint32_t> tm_fn;
                    if (img.ReadInsnsRva(get_tm_rva, 4, tm_fn)) {
                        uint32_t ard = 0, lrt = 0, lrn = 0, limm = 0; uint64_t page = 0;
                        if (IsAdrp(tm_fn[0], ard, get_tm_rva, page) &&
                            IsLdrImm64(tm_fn[1], lrt, lrn, limm) && lrt == 0 && lrn == ard &&
                            IsRet(tm_fn[2])) {
                            found_cam = true;
                            out.unity_rva_cam_get_main = { pc_rva, true, "libunity.so Camera::get_main" };
                            out.unity_rva_tag_mgr_ptr  = { page + limm, true, "libunity.so g_TagManager*" };
                            log.Printf("[OK] libunity Camera::get_main=0x%08llX g_TagManager*=0x%08llX\n",
                                       static_cast<unsigned long long>(pc_rva),
                                       static_cast<unsigned long long>(out.unity_rva_tag_mgr_ptr.val));
                        }
                    }
                }
            }
            if (found_tr && found_cam) return;
        }
    }
}

// ============================================================================
// ENGINE B — libil2cpp.so ARM64 Structural Decoder (Obfuscation-Proof)
// ============================================================================
static void ScanLibIl2Cpp(const ExecImageView& img, DiscoveredCopsOffsets& out, DualLog& log) {
    bool found_cam_mat = false;
    bool found_char_state = false;
    bool found_char_check = false;
    bool found_local_look = false;
    bool found_aa_ctor = false;

    for (const auto& seg : img.segs) {
        if (seg.size < 128) continue;
        const size_t n_insns = static_cast<size_t>(seg.size / 4ULL);
        const uint32_t* code = reinterpret_cast<const uint32_t*>(seg.data.data());
        const uint64_t seg_rva_base = seg.start - img.mod_base;

        for (size_t idx = 0; idx + 24 < n_insns; ++idx) {
            const uint32_t pg = static_cast<uint32_t>((idx * 4ULL) / seg.page_size);
            if (pg >= seg.page_valid.size() || !seg.page_valid[pg]) {
                idx = static_cast<size_t>((static_cast<uint64_t>(pg + 1U) * seg.page_size) / 4ULL) - 1U;
                continue;
            }
            const uint64_t pc_rva = seg_rva_base + static_cast<uint64_t>(idx) * 4ULL;

            // B1: CameraManager::WriteMat80 (0x1EDEF28) -> TypeInfo*, static_fields (+0xB8), Mat80 (+0x80),
            //     immediately followed by GetFpsCam (+0x118) & Next2 (+0x130 UnityEngine.Camera*)
            if (!found_cam_mat && idx >= 14 && idx + 56 < n_insns) {
                uint32_t rt0, rn0, imm0, qa1, qa2, qan, qb1, qb2, qbn, sf_rt, sf_rn, sf_off, sa1, sa2, san, sb1, sb2, sbn;
                int32_t qai, qbi, sai, sbi;
                if (IsLdrImm64(code[idx], rt0, rn0, imm0) && imm0 == 0 &&
                    IsLdpSimdQ(code[idx + 1], qa1, qa2, qan, qai) && qai == 0x20 &&
                    IsLdpSimdQ(code[idx + 2], qb1, qb2, qbn, qbi) && qbi == 0x00 && qbn == qan &&
                    IsLdrImm64(code[idx + 3], sf_rt, sf_rn, sf_off) && sf_rn == rt0 && sf_off >= 0x80 && sf_off <= 0x100 &&
                    IsStpSimdQ(code[idx + 5], sa1, sa2, san, sai) && san == sf_rt && sai >= 0 &&
                    IsStpSimdQ(code[idx + 6], sb1, sb2, sbn, sbi) && sbn == sf_rt && sbi == sai + 0x20) {

                    size_t fn_idx = idx;
                    for (size_t back = 1; back <= 20 && idx >= back; ++back) {
                        if (IsStpPreX30(code[idx - back])) { fn_idx = idx - back; break; }
                    }
                    uint64_t ti_slot = 0;
                    if (DecodeAdrpLdrSlot(code, fn_idx, idx, seg_rva_base, rn0, ti_slot)) {
                        found_cam_mat = true;
                        out.rva_cam_mgr_write_mat    = { seg_rva_base + static_cast<uint64_t>(fn_idx) * 4ULL, true, "CameraManager::WriteMat80" };
                        out.rva_camera_manager_ti    = { ti_slot, true, "CameraManager TypeInfo* slot" };
                        out.il2cpp_static_fields_off = { sf_off, true, "Il2CppClass::static_fields" };
                        out.cam_mgr_static_mat80_off = { static_cast<uint64_t>(sai), true, "CameraManager static Matrix4x4 +0x80" };
                        if (sai >= 0x80) {
                            out.cam_mgr_static_mat40_off = { static_cast<uint64_t>(sai - 0x40), true, "CameraManager static Matrix4x4 +0x40" };
                            out.cam_mgr_static_mat0_off  = { static_cast<uint64_t>(sai - 0x80), true, "CameraManager static Matrix4x4 +0x00" };
                        }
                        // Next1 (O67471597B): str x30; ldr x0, [x0, #0x118]; cbz x0
                        for (size_t fwd = 7; fwd <= 14; ++fwd) {
                            uint32_t crt, crn, cimm, czrt;
                            if (IsStrPreX30(code[idx + fwd]) &&
                                IsLdrImm64(code[idx + fwd + 1], crt, crn, cimm) && crt == 0 && crn == 0 && cimm >= 0x40 && cimm <= 0x280 &&
                                IsCbz64(code[idx + fwd + 2], czrt) && czrt == 0) {
                                out.cam_mgr_fps_cam_off = { cimm, true, "CameraManager::FPSCamera component" };
                                break;
                            }
                        }
                        // Next2 (OD30968C63): ldr x22, [x21, #0x130] -> managed UnityEngine.Camera*
                        for (size_t fwd = 20; fwd <= 55; ++fwd) {
                            uint32_t urt, urn, uimm;
                            if (IsLdrImm64(code[idx + fwd], urt, urn, uimm) && urt == 22 && urn == 21 && uimm >= 0x80 && uimm <= 0x280) {
                                out.cam_mgr_unity_cam_off = { uimm, true, "CameraManager::UnityEngine.Camera*" };
                                break;
                            }
                        }
                        log.Printf("[OK] CameraManager TypeInfo*=0x%08llX static_fields=+0x%llX Mat80=+0x%llX FpsCam=+0x%llX UnityCam=+0x%llX\n",
                                   static_cast<unsigned long long>(ti_slot),
                                   static_cast<unsigned long long>(sf_off),
                                   static_cast<unsigned long long>(out.cam_mgr_static_mat80_off.val),
                                   static_cast<unsigned long long>(out.cam_mgr_fps_cam_off.val),
                                   static_cast<unsigned long long>(out.cam_mgr_unity_cam_off.val));
                    }
                }
            }

            // B2: BaseCharacter StateBool (0x1E3C9E0) + GetStateStruct (0x1E3C9F4) + StateHp (0x1E3CA5C) -> PlayerId (+0xB8)
            if (!found_char_state && idx + 40 < n_insns) {
                uint32_t brt, brn, bimm;
                if (IsStrPreX30(code[idx]) && IsBL(code[idx + 1]) &&
                    IsLdrbImm(code[idx + 2], brt, brn, bimm) && brt == 0 && brn == 0 && bimm >= 0x40 && bimm <= 0x200 &&
                    IsRet(code[idx + 4])) {
                    const uint64_t gs_rva = DecodeBranch26Target(pc_rva + 4ULL, code[idx + 1]);
                    if (gs_rva == pc_rva + 20ULL) {
                        for (size_t fwd = 12; fwd <= 38 && idx + fwd + 4 < n_insns; ++fwd) {
                            uint32_t frt, frn, fimm;
                            if (IsStrPreX30(code[idx + fwd]) && IsBL(code[idx + fwd + 1]) &&
                                DecodeBranch26Target(pc_rva + (fwd + 1ULL) * 4ULL, code[idx + fwd + 1]) == gs_rva &&
                                IsLdrFpS(code[idx + fwd + 2], frt, frn, fimm) && frt == 0 && frn == 0 &&
                                IsRet(code[idx + fwd + 4])) {
                                found_char_state = true;
                                out.rva_char_state_alive_off = { bimm, true, "CharStateStruct::m_AliveBool" };
                                out.rva_char_state_hp_off    = { fimm, true, "CharStateStruct::m_Health" };
                                for (size_t k = idx + 5; k < idx + fwd; ++k) {
                                    uint32_t rt, rn, imm;
                                    if (IsLdrImm32(code[k], rt, rn, imm) && rt == 1 && rn == 19 && imm >= 0x40 && imm <= 0x200) {
                                        out.char_player_id_off = { imm, true, "BaseCharacter::m_PlayerId (int32)" };
                                        out.char_team_slot_off = { imm + 4ULL, true, "BaseCharacter::m_TeamSlot (int32)" };
                                        break;
                                    }
                                }
                                log.Printf("[OK] BaseCharacter GetStateStruct=0x%08llX PlayerId=+0x%llX HP=+0x%llX Alive=+0x%llX\n",
                                           static_cast<unsigned long long>(gs_rva),
                                           static_cast<unsigned long long>(out.char_player_id_off.val),
                                           static_cast<unsigned long long>(fimm),
                                           static_cast<unsigned long long>(bimm));
                                break;
                            }
                        }
                    }
                }
            }

            // B3: BaseCharacter::CheckFlag (0x1E3CE8C) anchor for PlayerView::Update xref
            if (!found_char_check && idx >= 10 && idx + 22 < n_insns) {
                uint32_t mrd, mrm, rt2, rn2, gs_off, cz3, rt4, rn4, in_off, cz5, rt7, rn7, fl_off;
                if (IsMovReg64(code[idx], mrd, mrm) && mrd == 0 && mrm == 19 &&
                    IsBL(code[idx + 1]) &&
                    IsLdrImm64(code[idx + 2], rt2, rn2, gs_off) && rt2 == 8 && rn2 == 19 && gs_off >= 0x20 && gs_off <= 0x140 &&
                    IsCbz64(code[idx + 3], cz3) && cz3 == 8 &&
                    IsLdrImm64(code[idx + 4], rt4, rn4, in_off) && rt4 == 8 && rn4 == 8 && in_off >= 0x10 && in_off <= 0x100 &&
                    IsCbz64(code[idx + 5], cz5) && cz5 == 8 &&
                    IsLdrImm64(code[idx + 7], rt7, rn7, fl_off) && rt7 == 0 && rn7 == 8 && fl_off >= 0x100 && fl_off <= 0x1000) {
                    bool has_eor = false;
                    for (size_t k = 8; k < 20; ++k) {
                        uint32_t erd, ern, erm;
                        if (IsEor32(code[idx + k], erd, ern, erm) && ern == 19 && erm == 8) { has_eor = true; break; }
                    }
                    if (has_eor) {
                        size_t fn_idx = idx;
                        for (size_t back = 1; back <= 16 && idx >= back; ++back) {
                            if (IsStrPreX30(code[idx - back])) { fn_idx = idx - back; break; }
                        }
                        found_char_check = true;
                        out.rva_char_check_flag = { seg_rva_base + static_cast<uint64_t>(fn_idx) * 4ULL, true, "BaseCharacter::CheckFlag" };
                        log.Printf("[OK] BaseCharacter::CheckFlag=0x%08llX\n",
                                   static_cast<unsigned long long>(out.rva_char_check_flag.val));
                    }
                }
            }

            // B4: LocalPlayerCharacter::AddLookAngles (0x1EC88A0) -> Pitch (+0x274), Yaw (+0x278)
            if (!found_local_look) {
                uint32_t s2_rt, s2_rn, yaw_off, s3_rt, s3_rn, pitch_off, mr1, mm1, mr2, mm2, fa_d, fa_n, fa_m, fs_d, fs_n, fs_m;
                if (IsStpPreX30(code[idx]) &&
                    IsLdrFpS(code[idx + 1], s2_rt, s2_rn, yaw_off) && s2_rt == 2 && s2_rn == 0 &&
                    IsLdrFpS(code[idx + 2], s3_rt, s3_rn, pitch_off) && s3_rt == 3 && s3_rn == 0 &&
                    (yaw_off == pitch_off + 4U || pitch_off == yaw_off + 4U) &&
                    IsMovReg64(code[idx + 3], mr1, mm1) && mr1 == 19 && mm1 == 0 &&
                    IsMovReg64(code[idx + 4], mr2, mm2) && mr2 == 1 && mm2 == 31 &&
                    IsFaddS(code[idx + 5], fa_d, fa_n, fa_m) && fa_d == 0 && fa_n == 0 && fa_m == 2 &&
                    IsFsubS(code[idx + 6], fs_d, fs_n, fs_m) && fs_d == 1 && fs_n == 3 && fs_m == 1) {
                    found_local_look = true;
                    out.rva_local_add_look  = { pc_rva, true, "LocalPlayerCharacter::AddLookAngles" };
                    out.local_pitch_deg_off = { pitch_off, true, "float pitch [-85, +85]" };
                    out.local_yaw_deg_off   = { yaw_off, true, "float yaw [-180, +180]" };
                    log.Printf("[OK] LocalPlayer::AddLookAngles=0x%08llX Pitch=+0x%llX Yaw=+0x%llX\n",
                               static_cast<unsigned long long>(pc_rva),
                               static_cast<unsigned long long>(pitch_off),
                               static_cast<unsigned long long>(yaw_off));
                }
            }

            // B5: AimAssistConfigTouch::.ctor (0x1C5D478) + nearby 5 ObscuredFloat getters
            if (!found_aa_ctor && idx >= 15 && idx + 50 < n_insns) {
                uint32_t r0, imm0, hw0, r1, imm1, hw1;
                if (IsMovz32(code[idx], r0, imm0, hw0) && hw0 == 0 && imm0 == 0x999AU &&
                    IsMovk32(code[idx + 2], r1, imm1, hw1) && r1 == r0 && hw1 == 1 && imm1 == 0x3E99U) {
                    bool has_05 = false, has_30 = false;
                    for (size_t k = 3; k < 48; ++k) {
                        uint32_t rd, im, hw;
                        if (IsMovz32(code[idx + k], rd, im, hw) && hw == 1) {
                            if (im == 0x3F00U) has_05 = true;
                            if (im == 0x4040U) has_30 = true;
                        }
                    }
                    if (has_05 && has_30) {
                        size_t fn_idx = idx;
                        for (size_t back = 1; back <= 20 && idx >= back; ++back) {
                            if (IsSubSpImm(code[idx - back])) { fn_idx = idx - back; break; }
                        }
                        found_aa_ctor = true;
                        out.rva_aa_ctor = { seg_rva_base + static_cast<uint64_t>(fn_idx) * 4ULL, true, "AimAssistConfigTouch::.ctor" };

                        // Scan [-0x120 .. +0x380] around .ctor for the 5 ObscuredFloat getters (104-byte sub sp,#0x40 functions loading [x19, #off])
                        const size_t scan_lo = (fn_idx > 72) ? (fn_idx - 72) : 0;
                        const size_t scan_hi = std::min<size_t>(n_insns - 24, fn_idx + 240);
                        for (size_t g = scan_lo; g < scan_hi; ++g) {
                            if (g == fn_idx || !IsSubSpImm(code[g])) continue;
                            // Check if this getter reads one of the 5 ObscuredFloat offsets on x19 within 26 insns
                            for (size_t k = 8; k < 26 && g + k < n_insns; ++k) {
                                uint32_t rt, rn, off;
                                if (IsLdrImm64(code[g + k], rt, rn, off) && rn == 19) {
                                    const uint64_t grva = seg_rva_base + static_cast<uint64_t>(g) * 4ULL;
                                    if (off == 0x18 && !out.rva_aa_friction_str.verified)
                                        out.rva_aa_friction_str = { grva, true, "Friction Strength (+0x18, vanilla 0.3f)" };
                                    else if (off == 0x40 && !out.rva_aa_pull_mult.verified)
                                        out.rva_aa_pull_mult = { grva, true, "Rotational Pull Mult (+0x40, vanilla 0.5f)" };
                                    else if (off == 0x50 && !out.rva_aa_cone_radius.verified)
                                        out.rva_aa_cone_radius = { grva, true, "Cone Radius (+0x50, vanilla 3.0f)" };
                                    break;
                                }
                                // Unaligned +0x24 and +0x5C use LDUR x*, [x19, #simm9] (0xF8400000)
                                if ((code[g + k] & 0xFFE00C00U) == 0xF8400000U && (((code[g + k] >> 5) & 0x1FU) == 19U)) {
                                    const int32_t soff = static_cast<int32_t>(SignExtend((code[g + k] >> 12) & 0x1FFU, 9));
                                    const uint64_t grva = seg_rva_base + static_cast<uint64_t>(g) * 4ULL;
                                    if (soff == 0x24 && !out.rva_aa_max_friction.verified)
                                        out.rva_aa_max_friction = { grva, true, "Max Friction Cap (+0x24, vanilla 0.5f)" };
                                    else if (soff == 0x5C && !out.rva_aa_lock_retention.verified)
                                        out.rva_aa_lock_retention = { grva, true, "Lock Retention Sec (+0x5C, vanilla 0.5f)" };
                                    break;
                                }
                            }
                        }
                        log.Printf("[OK] AimAssistConfigTouch .ctor=0x%08llX Cone=0x%08llX Pull=0x%08llX Fric=0x%08llX MaxFric=0x%08llX Lock=0x%08llX\n",
                                   static_cast<unsigned long long>(out.rva_aa_ctor.val),
                                   static_cast<unsigned long long>(out.rva_aa_cone_radius.val),
                                   static_cast<unsigned long long>(out.rva_aa_pull_mult.val),
                                   static_cast<unsigned long long>(out.rva_aa_friction_str.val),
                                   static_cast<unsigned long long>(out.rva_aa_max_friction.val),
                                   static_cast<unsigned long long>(out.rva_aa_lock_retention.val));
                    }
                }
            }
        }
    }

    // B6: Second pass — locate PlayerView::Update via BL xref to BaseCharacter::CheckFlag
    if (out.rva_char_check_flag.verified) {
        const uint64_t target_check = out.rva_char_check_flag.val;
        bool found_pv = false;
        for (const auto& seg : img.segs) {
            if (seg.size < 128 || found_pv) break;
            const size_t n_insns = static_cast<size_t>(seg.size / 4ULL);
            const uint32_t* code = reinterpret_cast<const uint32_t*>(seg.data.data());
            const uint64_t seg_rva_base = seg.start - img.mod_base;

            for (size_t idx = 16; idx + 75 < n_insns; ++idx) {
                const uint32_t pg = static_cast<uint32_t>((idx * 4ULL) / seg.page_size);
                if (pg >= seg.page_valid.size() || !seg.page_valid[pg]) {
                    idx = static_cast<size_t>((static_cast<uint64_t>(pg + 1U) * seg.page_size) / 4ULL) - 1U;
                    continue;
                }
                if (!IsBL(code[idx])) continue;
                const uint64_t pc_rva = seg_rva_base + static_cast<uint64_t>(idx) * 4ULL;
                if (DecodeBranch26Target(pc_rva, code[idx]) != target_check) continue;

                uint32_t crt, crn, c_off, czrt, mrd, mrm, frt, frn, tf_off;
                if (IsLdrImm64(code[idx - 3], crt, crn, c_off) && crt == 0 && crn == 19 &&
                    IsCbz64(code[idx - 2], czrt) && czrt == 0 &&
                    IsMovReg64(code[idx - 1], mrd, mrm) && mrd == 1 && mrm == 31 &&
                    IsLdrbImm(code[idx + 1], frt, frn, tf_off) && frn == 19) {

                    found_pv = true;
                    out.pv_base_char_off    = { c_off, true, "PlayerView::BaseCharacter*" };
                    out.pv_team_side_91_off = { tf_off, true, "PlayerView::TeamSide bool" };

                    for (size_t b = 4; b <= 12 && idx >= b; ++b) {
                        uint32_t rt, rn, imm;
                        if (IsLdrbImm(code[idx - b], rt, rn, imm) && rn == 19 && imm >= 0x60 && imm <= 0xB0) {
                            out.pv_inactive_8e_off = { imm, true, "PlayerView::Inactive 8E" };
                            out.pv_inactive_8d_off = { imm - 1ULL, true, "PlayerView::Inactive 8D" };
                            break;
                        }
                    }
                    for (size_t f = 6; f < 32 && idx + f < n_insns; ++f) {
                        uint32_t rt, rn, imm;
                        if (IsLdrImm64(code[idx + f], rt, rn, imm) && rt == 0 && rn == 19 && imm != c_off && imm >= 0x20 && imm <= 0x60) {
                            out.pv_model_mecanim_off = { imm, true, "PlayerView::CharacterModelMecanim*" };
                            break;
                        }
                    }
                    for (size_t f = 40; f < 75 && idx + f + 3 < n_insns; ++f) {
                        uint32_t trt, trn, toff, tcz, tmr, tmm;
                        if (IsLdrImm64(code[idx + f], trt, trn, toff) && trt == 0 && trn == 8 && toff >= 0x80 && toff <= 0x200 &&
                            IsCbz64(code[idx + f + 1], tcz) && tcz == 0 &&
                            IsMovReg64(code[idx + f + 2], tmr, tmm) && tmr == 1 && tmm == 31 &&
                            IsBL(code[idx + f + 3])) {
                            out.char_tr_d8_off = { toff, true, "BaseCharacter::Transform* D8" };
                            out.char_tr_d0_off = { toff - 8ULL, true, "BaseCharacter::Transform* D0" };
                            out.char_tr_e0_off = { toff + 8ULL, true, "BaseCharacter::Transform* E0" };
                            break;
                        }
                    }
                    log.Printf("[OK] PlayerView::Update BaseChar=+0x%llX Model=+0x%llX Inact=+0x%llX/+0x%llX Team=+0x%llX CharTr=+0x%llX\n",
                               static_cast<unsigned long long>(out.pv_base_char_off.val),
                               static_cast<unsigned long long>(out.pv_model_mecanim_off.val),
                               static_cast<unsigned long long>(out.pv_inactive_8d_off.val),
                               static_cast<unsigned long long>(out.pv_inactive_8e_off.val),
                               static_cast<unsigned long long>(out.pv_team_side_91_off.val),
                               static_cast<unsigned long long>(out.char_tr_d8_off.val));
                    break;
                }
            }
        }
    }
}

// ============================================================================
// ENGINE C — Live Memory Verification (MasterSingleton, CameraManager, Native Cam)
// Strictly 100% READ-ONLY!
// ============================================================================
static bool IsPlausibleMatrix4x4(const float m[16]) {
    float abs_sum = 0.0f;
    int nz = 0;
    for (int i = 0; i < 16; ++i) {
        if (!std::isfinite(m[i]) || std::fabs(m[i]) > 1.0e7f) return false;
        const float a = std::fabs(m[i]);
        abs_sum += a;
        if (a > 1.0e-5f) nz++;
    }
    if (nz < 6 || abs_sum < 0.5f) return false;
    const float r3 = std::fabs(m[12]) + std::fabs(m[13]) + std::fabs(m[14]) + std::fabs(m[15]);
    const float c3 = std::fabs(m[3])  + std::fabs(m[7])  + std::fabs(m[11]) + std::fabs(m[15]);
    return (r3 > 0.05f || c3 > 0.05f);
}

static inline bool IsValidAnyPtr(uint64_t raw) {
    const uint64_t u = byte_mem::Client::UntagUserPtr(raw);
    return u >= 0x10000000ULL && u < 0x0001000000000000ULL;
}

static uint64_t ResolveTypeInfoGotAware(const byte_mem::Client& cli, uint64_t il2cpp_base,
                                        uint64_t slot_rva, uint64_t sf_off, uint64_t& out_sf,
                                        std::string* out_name = nullptr) {
    out_sf = 0;
    if (out_name) out_name->clear();
    uint64_t p1 = 0;
    if (!cli.Read<uint64_t>(il2cpp_base + slot_rva, p1) || !IsValidPtr(p1)) return 0;
    p1 = byte_mem::Client::UntagUserPtr(p1);
    auto check = [&](uint64_t cls, uint64_t& sf, std::string& nm) -> bool {
        sf = 0; nm.clear();
        if (!IsValidPtr(cls)) return false;
        uint64_t img = 0, np = 0, s = 0;
        cli.Read<uint64_t>(cls + 0x00ULL, img);
        cli.Read<uint64_t>(cls + 0x10ULL, np);
        cli.Read<uint64_t>(cls + sf_off, s);
        img = byte_mem::Client::UntagUserPtr(img);
        np  = byte_mem::Client::UntagUserPtr(np);
        s   = byte_mem::Client::UntagUserPtr(s);
        if (IsValidPtr(s)) sf = s;
        if (IsValidAnyPtr(np)) {
            char nb[32]{};
            if (cli.ReadRaw(np, nb, 31) && nb[0] >= 0x21 && nb[0] <= 0x7E && nb[1] >= 0x20 && nb[1] <= 0x7E) {
                nb[31] = '\0';
                nm = nb;
                return true;
            }
        }
        return IsValidPtr(img) && sf != 0;
    };
    uint64_t p2 = 0;
    if (cli.Read<uint64_t>(p1, p2) && IsValidPtr(p2)) {
        p2 = byte_mem::Client::UntagUserPtr(p2);
        uint64_t sf = 0; std::string nm;
        if (check(p2, sf, nm)) { out_sf = sf; if (out_name) *out_name = nm; return p2; }
    }
    uint64_t sf = 0; std::string nm;
    if (check(p1, sf, nm)) { out_sf = sf; if (out_name) *out_name = nm; return p1; }
    return 0;
}

struct LiveProbeAnchors {
    uint64_t cam_klass = 0;
    uint64_t ms_klass = 0;
    uint64_t master_inst = 0;
    uint64_t cam_mgr = 0;
    uint64_t char_dict_mgr = 0;
    uint64_t local_char = 0;
};

static void VerifyLivePointers(const byte_mem::Client& cli,
                               uint64_t il2cpp_base,
                               uint64_t unity_base,
                               DiscoveredCopsOffsets& out,
                               LiveProbeAnchors& anchors,
                               DualLog& log) {
    // 1. CameraManager static_fields Matrix4x4 (+0x00 / +0x40 / +0x80) — unaligned-name GOT-aware!
    uint64_t sf = 0; std::string cam_nm;
    const uint64_t cam_klass = ResolveTypeInfoGotAware(
        cli, il2cpp_base, out.rva_camera_manager_ti.val, out.il2cpp_static_fields_off.val, sf, &cam_nm);
    anchors.cam_klass = cam_klass;
    if (cam_klass != 0 && sf != 0) {
        log.Printf("[LIVE] CameraManager Il2CppClass=0x%llx name='%s' sf=0x%llx\n",
                   static_cast<unsigned long long>(cam_klass), cam_nm.c_str(),
                   static_cast<unsigned long long>(sf));
        float m80[16] = {};
        if (cli.ReadRaw(sf + out.cam_mgr_static_mat80_off.val, m80, sizeof(m80)) && IsPlausibleMatrix4x4(m80)) {
            out.live_cam_matrix_verified = true;
            out.cam_mgr_static_mat80_off.verified = true;
            log.Printf("[LIVE] CameraManager static Mat80 ACTIVE (m00=%.3f m11=%.3f m32=%.3f m33=%.3f)\n",
                       m80[0], m80[5], m80[14], m80[15]);
        }
    }

    // 2. MasterSingleton -> static_fields + 0x10 -> instance -> CameraManager (+0x38) & CharacterDictMgr (+0x48)
    uint64_t ms_sf = 0; std::string ms_nm;
    const uint64_t ms_klass = ResolveTypeInfoGotAware(
        cli, il2cpp_base, out.rva_master_singleton_ti.val, out.il2cpp_static_fields_off.val, ms_sf, &ms_nm);
    if (ms_klass != 0 && ms_sf != 0) {
        log.Printf("[LIVE] MasterSingleton Il2CppClass=0x%llx name='%s' sf=0x%llx\n",
                   static_cast<unsigned long long>(ms_klass), ms_nm.c_str(),
                   static_cast<unsigned long long>(ms_sf));
        uint64_t ms_inst = 0;
        if (cli.Read<uint64_t>(ms_sf + out.master_static_inst_off.val, ms_inst) && IsValidPtr(ms_inst)) {
            ms_inst = byte_mem::Client::UntagUserPtr(ms_inst);
            anchors.ms_klass = ms_klass;
            anchors.master_inst = ms_inst;
            out.live_master_verified = true;
            out.rva_master_singleton_ti.verified = true;
            out.master_static_inst_off.verified = true;

            // Verify CameraManager* (+0x38) klass matches cam_klass
            for (uint64_t off : { 0x38ULL, 0x30ULL, 0x40ULL, 0x48ULL, 0x28ULL, 0x50ULL }) {
                uint64_t sub = 0, sub_cls = 0;
                if (cli.Read<uint64_t>(ms_inst + off, sub) && IsValidPtr(sub) &&
                    cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(sub), sub_cls) &&
                    byte_mem::Client::UntagUserPtr(sub_cls) == cam_klass) {
                    anchors.cam_mgr = byte_mem::Client::UntagUserPtr(sub);
                    out.master_cam_mgr_off = { off, true, "MasterSingleton::CameraManager* (Live Class Match)" };
                    // Also check managed UnityEngine.Camera* (+0x130) -> native m_CachedPtr (+0x10) -> matrices (+0x70/+0xB0/+0x5C8)
                    uint64_t ucam = 0, ncam = 0;
                    if (cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(sub) + out.cam_mgr_unity_cam_off.val, ucam) && IsValidPtr(ucam) &&
                        cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(ucam) + 0x10ULL, ncam) && IsValidPtr(ncam)) {
                        ncam = byte_mem::Client::UntagUserPtr(ncam);
                        float w2c[16] = {}, proj[16] = {}, pvp[16] = {};
                        if (cli.ReadRaw(ncam + out.native_cam_w2c_off.val, w2c, sizeof(w2c)) && IsPlausibleMatrix4x4(w2c))
                            out.native_cam_w2c_off.verified = true;
                        if (cli.ReadRaw(ncam + out.native_cam_proj_off.val, proj, sizeof(proj)) && IsPlausibleMatrix4x4(proj))
                            out.native_cam_proj_off.verified = true;
                        if (cli.ReadRaw(ncam + out.native_cam_prev_vp_off.val, pvp, sizeof(pvp)) && IsPlausibleMatrix4x4(pvp))
                            out.native_cam_prev_vp_off.verified = true;
                    }
                    break;
                }
            }

            // Verify CharacterDictMgr* (+0x48) -> PlayerView Dictionary (+0x10)
            uint64_t cdm = 0, dict = 0;
            if (cli.Read<uint64_t>(ms_inst + out.master_char_dict_mgr_off.val, cdm) && IsValidPtr(cdm)) {
                cdm = byte_mem::Client::UntagUserPtr(cdm);
                anchors.char_dict_mgr = cdm;
                out.master_char_dict_mgr_off.verified = true;
                if (cli.Read<uint64_t>(cdm + out.char_mgr_pv_dict_off.val, dict) && IsValidPtr(dict)) {
                    out.char_mgr_pv_dict_off.verified = true;
                    out.live_pv_dict_verified = true;
                }
                int32_t lpid = -1;
                if (cli.Read<int32_t>(cdm + out.char_mgr_local_pid_off.val, lpid) && lpid >= 0 && lpid < 10000000) {
                    out.char_mgr_local_pid_off.verified = true;
                }
                uint64_t lvm = 0, lchar = 0;
                if (cli.Read<uint64_t>(cdm + out.char_mgr_local_vm_off.val, lvm) && IsValidPtr(lvm)) {
                    out.char_mgr_local_vm_off.verified = true;
                    if (cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(lvm) + out.local_vm_char_off.val, lchar) && IsValidPtr(lchar)) {
                        out.local_vm_char_off.verified = true;
                        anchors.local_char = byte_mem::Client::UntagUserPtr(lchar);
                    }
                }
            }
            log.Printf("[LIVE] MasterSingleton=0x%llx CamMgr=+0x%llX CharDictMgr=+0x%llX PvDict=%d NativeCam(W2C=%d Proj=%d PrevVP=%d)\n",
                       static_cast<unsigned long long>(ms_inst),
                       static_cast<unsigned long long>(out.master_cam_mgr_off.val),
                       static_cast<unsigned long long>(out.master_char_dict_mgr_off.val),
                       out.live_pv_dict_verified ? 1 : 0,
                       out.native_cam_w2c_off.verified ? 1 : 0,
                       out.native_cam_proj_off.verified ? 1 : 0,
                       out.native_cam_prev_vp_off.verified ? 1 : 0);
        }
    }

    // 3. libunity.so g_TagManager live pointer check
    uint64_t tm = 0;
    if (cli.Read<uint64_t>(unity_base + out.unity_rva_tag_mgr_ptr.val, tm) && IsValidPtr(tm)) {
        out.live_tag_mgr_verified = true;
        out.unity_rva_tag_mgr_ptr.verified = true;
        log.Printf("[LIVE] libunity g_TagManager=0x%llx\n",
                   static_cast<unsigned long long>(byte_mem::Client::UntagUserPtr(tm)));
    }
}


// ============================================================================
// Engine D: 100% Read-Only Silent Aim / Fire-Ray & Code/Data Cave Probe
//   1) Scans libil2cpp.so RO + RX for unobfuscated Unity 6000 icall strings
//      (PhysicsScene::Internal_Raycast*, SphereCast, RaycastAll, ViewportPointToRay,
//       Transform::get_forward) and climbs 3 caller hops (L0 -> L1 -> L2 -> L3)
//      directly into Critical Ops game weapon-fire code.
//   2) Scans libil2cpp.so RX for LocalPlayerCharacter +0x274/+0x278 (Pitch/Yaw),
//      +0x240 (WeaponRecoilState), +0x1B8 (AimAssistController), and AddLookAngles callers.
//   3) Reflects live Il2CppClass method tables on LocalPlayerCharacter, CameraManager,
//      AimAssistController, WeaponRecoilState, and equipped Weapon sub-objects,
//      cross-matching method RVAs against Raycast / Pitch-Yaw / Recoil hits.
//   4) Maps executable .text padding caves and RW .bss data caves for COW trampolines.
// ============================================================================
static bool IsStrFpS(uint32_t i, uint32_t& rt, uint32_t& rn, uint32_t& imm) {
    if ((i & 0xFFC00000U) != 0xBD000000U) return false;
    rt = i & 0x1FU;
    rn = (i >> 5) & 0x1FU;
    imm = ((i >> 10) & 0xFFFU) * 4U;
    return true;
}

static bool IsStrImm32(uint32_t i, uint32_t& rt, uint32_t& rn, uint32_t& imm) {
    if ((i & 0xFFC00000U) != 0xB9000000U) return false;
    rt = i & 0x1FU;
    rn = (i >> 5) & 0x1FU;
    imm = ((i >> 10) & 0xFFFU) * 4U;
    return true;
}

static uint64_t FindFuncStartInSeg(const uint32_t* code, size_t idx, uint64_t seg_rva_base) {
    const size_t max_back = std::min<size_t>(idx, 220U);
    size_t best_stp = idx;
    bool got_stp = false;
    for (size_t back = 0; back <= max_back; ++back) {
        const size_t cur = idx - back;
        const uint32_t w = code[cur];
        if (back > 0 && (IsRet(w) || w == 0x00000000U || w == 0xD4200000U)) {
            // Instruction immediately after RET/zero/BRK is the function entry (skip NOP padding)
            size_t ent = cur + 1;
            while (ent < idx && (code[ent] == 0xD503201FU || code[ent] == 0x00000000U)) ++ent;
            return seg_rva_base + static_cast<uint64_t>(ent) * 4ULL;
        }
        if (IsStpPreX30(w) || IsStrPreX30(w) || (IsSubSpImm(w) && cur > 0 && IsRet(code[cur - 1]))) {
            best_stp = cur;
            got_stp = true;
            // If immediately preceded by RET/B/NOP/zero, this is definitely the entry
            if (cur > 0) {
                const uint32_t prev = code[cur - 1];
                if (IsRet(prev) || IsB(prev) || prev == 0xD503201FU || prev == 0x00000000U) {
                    return seg_rva_base + static_cast<uint64_t>(cur) * 4ULL;
                }
            }
        }
    }
    if (got_stp) return seg_rva_base + static_cast<uint64_t>(best_stp) * 4ULL;
    return seg_rva_base + static_cast<uint64_t>(idx) * 4ULL;
}

static std::string FormatHexWords(const ExecImageView& img, uint64_t start_rva, size_t count) {
    std::string out;
    char buf[16];
    for (size_t i = 0; i < count; ++i) {
        uint32_t w = 0;
        if (!img.ReadU32Rva(start_rva + static_cast<uint64_t>(i) * 4ULL, w)) break;
        std::snprintf(buf, sizeof(buf), "%s%08X", i ? " " : "", w);
        out += buf;
    }
    return out;
}

static bool ReadAsciiCString(const byte_mem::Client& cli, uint64_t ptr, std::string& out_s, size_t max_len = 64) {
    out_s.clear();
    ptr = byte_mem::Client::UntagUserPtr(ptr);
    if (!IsValidAnyPtr(ptr)) return false;
    char buf[72]{};
    const size_t nread = std::min<size_t>(max_len, sizeof(buf) - 1);
    if (!cli.ReadRaw(ptr, buf, static_cast<uint32_t>(nread))) return false;
    buf[nread] = '\0';
    size_t len = 0;
    while (len < nread && buf[len] != '\0') {
        const unsigned char c = static_cast<unsigned char>(buf[len]);
        if (c < 0x20U || c > 0x7EU) return false;
        ++len;
    }
    if (len < 1) return false;
    out_s.assign(buf, len);
    return true;
}

static void ProbeSilentAimTargets(const byte_mem::Client& cli,
                                  const ModuleCluster& il2cpp_mod,
                                  const ExecImageView& il2cpp_rx,
                                  uint32_t page_size,
                                  const DiscoveredCopsOffsets& out,
                                  const LiveProbeAnchors& anchors,
                                  DualLog& main_log) {
    DualLog plog;
    std::string probe_path = "/sdcard/Download/cops_fire_probe.txt";
    if (!plog.Open(probe_path)) {
        probe_path = "/data/local/tmp/cops_fire_probe.txt";
        plog.Open(probe_path);
    }

    const uint64_t rx_lo = il2cpp_mod.exec_segs.empty() ? il2cpp_mod.base : il2cpp_mod.exec_segs.front().start;
    const uint64_t rx_hi = il2cpp_mod.exec_segs.empty() ? il2cpp_mod.file_end : il2cpp_mod.exec_segs.back().end;
    const uint64_t game_rva_lo = 0x01400000ULL;
    const uint64_t game_rva_hi = 0x02D00000ULL;

    plog.Printf("========================================================================\n");
    plog.Printf(" BYTE Engineering — Critical Ops Silent Aim / Fire-Ray RO Probe v1.0\n");
    plog.Printf("========================================================================\n");
    plog.Printf("GameVersion : %s | Base=0x%016llx RX=[0x%llx..0x%llx] FileEnd=0x%llx BssEnd=0x%llx\n",
                out.game_version.c_str(),
                static_cast<unsigned long long>(il2cpp_mod.base),
                static_cast<unsigned long long>(rx_lo - il2cpp_mod.base),
                static_cast<unsigned long long>(rx_hi - il2cpp_mod.base),
                static_cast<unsigned long long>(il2cpp_mod.file_end - il2cpp_mod.base),
                static_cast<unsigned long long>(il2cpp_mod.bss_end - il2cpp_mod.base));
    plog.Printf("Anchors     : AddLook=0x%llX CamWriteMat=0x%llX LocalChar=0x%llx CamMgr=0x%llx\n",
                static_cast<unsigned long long>(out.rva_local_add_look.val),
                static_cast<unsigned long long>(out.rva_cam_mgr_write_mat.val),
                static_cast<unsigned long long>(anchors.local_char),
                static_cast<unsigned long long>(anchors.cam_mgr));

    // ------------------------------------------------------------------------
    // SECTION 1: Scan RO + RX segments for unobfuscated Unity 6000 ICall strings
    // ------------------------------------------------------------------------
    static const char* const kIcallNeedles[] = {
        "UnityEngine.PhysicsScene::Internal_Raycast",
        "UnityEngine.PhysicsScene::Internal_SphereCast",
        "UnityEngine.Physics::RaycastAll",
        "UnityEngine.Physics::Internal_Raycast",
        "UnityEngine.Camera::ViewportPointToRay",
        "UnityEngine.Camera::ScreenPointToRay",
        "UnityEngine.Transform::get_forward",
        "UnityEngine.RaycastCommand::"
    };

    struct IcallStrHit {
        uint64_t rva = 0;
        std::string text;
    };
    std::vector<IcallStrHit> icall_strs;
    std::set<uint64_t> seen_str_rva;

    auto scan_buf_for_icalls = [&](const MemoryRegionBuf& rb) {
        const size_t sz = rb.data.size();
        const char* base_c = reinterpret_cast<const char*>(rb.data.data());
        for (const char* needle : kIcallNeedles) {
            const size_t nlen = std::strlen(needle);
            if (sz <= nlen) continue;
            size_t pos = 0;
            while (pos + nlen < sz) {
                const void* f = std::memchr(base_c + pos, needle[0], sz - pos - nlen);
                if (!f) break;
                const size_t cur = static_cast<size_t>(static_cast<const char*>(f) - base_c);
                if (std::memcmp(base_c + cur, needle, nlen) == 0) {
                    // Backtrack to start of C-string (usually cur itself)
                    size_t s0 = cur;
                    while (s0 > 0 && base_c[s0 - 1] >= 0x20 && base_c[s0 - 1] <= 0x7E && (cur - s0) < 32) --s0;
                    size_t s1 = cur + nlen;
                    while (s1 < sz && base_c[s1] >= 0x20 && base_c[s1] <= 0x7E && (s1 - s0) < 110) ++s1;
                    if (s1 < sz && base_c[s1] == '\0') {
                        const uint64_t srva = (rb.start + s0) - il2cpp_mod.base;
                        if (seen_str_rva.insert(srva).second) {
                            icall_strs.push_back(IcallStrHit{ srva, std::string(base_c + s0, s1 - s0) });
                        }
                    }
                    pos = s1 + 1;
                } else {
                    pos = cur + 1;
                }
            }
        }
    };

    for (const auto& seg : il2cpp_mod.ro_segs) {
        if (seg.Size() == 0 || seg.Size() > (128ULL << 20)) continue;
        MemoryRegionBuf rb;
        if (ReadRegionPageSafe(cli, seg.start, seg.Size(), page_size, rb)) {
            scan_buf_for_icalls(rb);
        }
    }
    for (const auto& rb : il2cpp_rx.segs) {
        scan_buf_for_icalls(rb);
    }

    plog.Printf("\n--- [1] Unity ICall Strings Found in libil2cpp.so (%zu) ---\n", icall_strs.size());
    std::unordered_map<uint64_t, std::string> icall_rva_to_str;
    std::set<uint64_t> icall_pages;
    for (const auto& h : icall_strs) {
        plog.Printf("  STR rva=0x%08llX '%s'\n", static_cast<unsigned long long>(h.rva), h.text.c_str());
        icall_rva_to_str[h.rva] = h.text;
        icall_pages.insert(h.rva & ~0xFFFULL);
    }

    // ------------------------------------------------------------------------
    // Single-pass scan over il2cpp_rx:
    //   - Find Level-0 ICall wrappers (ADRP+ADD -> icall_strs)
    //   - Find +0x274/+0x278 (Pitch/Yaw) functions
    //   - Find +0x240 (WeaponRecoilState) + +0x48 functions in game range
    //   - Find +0x1B8 (AimAssistController) functions in game range
    //   - Find AddLookAngles callers
    // ------------------------------------------------------------------------
    struct WrapperInfo {
        uint64_t fn_rva = 0;
        std::string label;
        uint64_t site_rva = 0;
    };
    std::map<uint64_t, WrapperInfo> l0_wrappers;

    struct CodeHit {
        uint64_t fn_rva = 0;
        uint64_t site_rva = 0;
        std::string tag;
    };
    std::vector<CodeHit> pitch_yaw_hits;
    std::vector<CodeHit> recoil_hits;
    std::vector<CodeHit> aactrl_hits;
    std::vector<CodeHit> addlook_callers;
    std::set<uint64_t> seen_py_fn, seen_rec_fn, seen_aa_fn, seen_al_fn;

    for (const auto& seg : il2cpp_rx.segs) {
        if (seg.size < 64) continue;
        const size_t n_insns = static_cast<size_t>(seg.size / 4ULL);
        const uint32_t* code = reinterpret_cast<const uint32_t*>(seg.data.data());
        const uint64_t seg_rva_base = seg.start - il2cpp_rx.mod_base;

        for (size_t idx = 0; idx < n_insns; ++idx) {
            const uint32_t pg = static_cast<uint32_t>((idx * 4ULL) / seg.page_size);
            if (pg >= seg.page_valid.size() || !seg.page_valid[pg]) {
                idx = static_cast<size_t>((static_cast<uint64_t>(pg + 1U) * seg.page_size) / 4ULL) - 1U;
                continue;
            }
            const uint64_t pc_rva = seg_rva_base + static_cast<uint64_t>(idx) * 4ULL;
            const uint32_t w = code[idx];

            // 1A: ADRP+ADD xref to Unity ICall strings
            uint32_t adrp_rd = 0;
            uint64_t adrp_page = 0;
            if (!icall_pages.empty() && IsAdrp(w, adrp_rd, pc_rva, adrp_page) && icall_pages.count(adrp_page)) {
                const size_t lim = std::min<size_t>(n_insns, idx + 10);
                for (size_t k = idx + 1; k < lim; ++k) {
                    uint32_t add_rd = 0, add_rn = 0, add_imm = 0;
                    if (IsAddImm64(code[k], add_rd, add_rn, add_imm) && add_rn == adrp_rd) {
                        const uint64_t full = adrp_page + add_imm;
                        auto it = icall_rva_to_str.find(full);
                        if (it != icall_rva_to_str.end()) {
                            const uint64_t fn = FindFuncStartInSeg(code, idx, seg_rva_base);
                            if (!l0_wrappers.count(fn)) {
                                l0_wrappers[fn] = WrapperInfo{ fn, it->second, pc_rva };
                            }
                            break;
                        }
                    }
                }
            }

            // 2A: Pitch (+0x274) & Yaw (+0x278) paired access
            {
                uint32_t rt = 0, rn = 0, imm = 0;
                const bool is_274 = (IsLdrFpS(w, rt, rn, imm) || IsStrFpS(w, rt, rn, imm) ||
                                     IsLdrImm32(w, rt, rn, imm) || IsStrImm32(w, rt, rn, imm)) && (imm == 0x274U);
                if (is_274) {
                    const size_t lim = std::min<size_t>(n_insns, idx + 36);
                    for (size_t k = idx + 1; k < lim; ++k) {
                        uint32_t rt2 = 0, rn2 = 0, imm2 = 0;
                        if ((IsLdrFpS(code[k], rt2, rn2, imm2) || IsStrFpS(code[k], rt2, rn2, imm2) ||
                             IsLdrImm32(code[k], rt2, rn2, imm2) || IsStrImm32(code[k], rt2, rn2, imm2)) &&
                            imm2 == 0x278U && rn2 == rn) {
                            const uint64_t fn = FindFuncStartInSeg(code, idx, seg_rva_base);
                            if (seen_py_fn.insert(fn).second && pitch_yaw_hits.size() < 28) {
                                const bool is_ld = IsLdrFpS(w, rt, rn, imm) || IsLdrImm32(w, rt, rn, imm);
                                pitch_yaw_hits.push_back(CodeHit{ fn, pc_rva, is_ld ? "LOAD_274_278" : "STORE_274_278" });
                            }
                            break;
                        }
                    }
                }
            }

            // 2B: WeaponRecoilState (+0x240) in game code range
            if (pc_rva >= game_rva_lo && pc_rva <= game_rva_hi) {
                uint32_t rt = 0, rn = 0, imm = 0;
                if (IsLdrImm64(w, rt, rn, imm) && imm == 0x240U && rn != 31) {
                    const size_t lim = std::min<size_t>(n_insns, idx + 18);
                    bool has_recoil_use = false;
                    for (size_t k = idx + 1; k < lim; ++k) {
                        uint32_t rt2 = 0, rn2 = 0, imm2 = 0;
                        if ((IsLdrFpS(code[k], rt2, rn2, imm2) || IsStrFpS(code[k], rt2, rn2, imm2) ||
                             IsLdrImm64(code[k], rt2, rn2, imm2)) && rn2 == rt && (imm2 == 0x48U || imm2 == 0x4CU)) {
                            has_recoil_use = true;
                            break;
                        }
                        if (IsBL(code[k]) && rt == 0) { has_recoil_use = true; break; }
                    }
                    if (has_recoil_use) {
                        const uint64_t fn = FindFuncStartInSeg(code, idx, seg_rva_base);
                        if (seen_rec_fn.insert(fn).second && recoil_hits.size() < 24) {
                            recoil_hits.push_back(CodeHit{ fn, pc_rva, "LDR_240_RECOIL" });
                        }
                    }
                }
                // 2C: AimAssistController (+0x1B8) in game code range
                if (IsLdrImm64(w, rt, rn, imm) && imm == 0x1B8U && rn != 31) {
                    const size_t lim = std::min<size_t>(n_insns, idx + 14);
                    bool has_use = false;
                    for (size_t k = idx + 1; k < lim; ++k) {
                        if (IsBL(code[k]) && rt == 0) { has_use = true; break; }
                        uint32_t rt2 = 0, rn2 = 0, imm2 = 0;
                        if (IsLdrImm64(code[k], rt2, rn2, imm2) && rn2 == rt && imm2 == 0x10U) { has_use = true; break; }
                    }
                    if (has_use) {
                        const uint64_t fn = FindFuncStartInSeg(code, idx, seg_rva_base);
                        if (seen_aa_fn.insert(fn).second && aactrl_hits.size() < 16) {
                            aactrl_hits.push_back(CodeHit{ fn, pc_rva, "LDR_1B8_AACTRL" });
                        }
                    }
                }
            }

            // 2D: Direct callers of AddLookAngles
            if (out.rva_local_add_look.val != 0 && (IsBL(w) || IsB(w))) {
                const uint64_t tgt = DecodeBranch26Target(pc_rva, w);
                if (tgt == out.rva_local_add_look.val) {
                    const uint64_t fn = FindFuncStartInSeg(code, idx, seg_rva_base);
                    if (seen_al_fn.insert(fn).second && addlook_callers.size() < 16) {
                        addlook_callers.push_back(CodeHit{ fn, pc_rva, "CALL_AddLookAngles" });
                    }
                }
            }
        }
    }

    // 3-Hop Caller Graph from Level-0 ICall wrappers (L0 -> L1 -> L2 -> L3)
    struct CallEdge {
        uint64_t caller_fn = 0;
        uint64_t call_site = 0;
        uint64_t callee_fn = 0;
        std::string root_icall;
    };

    auto collect_callers = [&](const std::map<uint64_t, std::string>& targets,
                               std::vector<CallEdge>& out_edges,
                               std::map<uint64_t, std::string>& next_level) {
        if (targets.empty()) return;
        std::set<std::pair<uint64_t, uint64_t>> seen_pair;
        for (const auto& seg : il2cpp_rx.segs) {
            if (seg.size < 64) continue;
            const size_t n_insns = static_cast<size_t>(seg.size / 4ULL);
            const uint32_t* code = reinterpret_cast<const uint32_t*>(seg.data.data());
            const uint64_t seg_rva_base = seg.start - il2cpp_rx.mod_base;
            for (size_t idx = 0; idx < n_insns; ++idx) {
                const uint32_t pg = static_cast<uint32_t>((idx * 4ULL) / seg.page_size);
                if (pg >= seg.page_valid.size() || !seg.page_valid[pg]) {
                    idx = static_cast<size_t>((static_cast<uint64_t>(pg + 1U) * seg.page_size) / 4ULL) - 1U;
                    continue;
                }
                const uint32_t w = code[idx];
                if (!IsBL(w) && !IsB(w)) continue;
                const uint64_t pc_rva = seg_rva_base + static_cast<uint64_t>(idx) * 4ULL;
                const uint64_t tgt = DecodeBranch26Target(pc_rva, w);
                auto it = targets.find(tgt);
                if (it == targets.end()) continue;
                const uint64_t caller_fn = FindFuncStartInSeg(code, idx, seg_rva_base);
                if (caller_fn == tgt) continue;
                if (seen_pair.insert({ caller_fn, tgt }).second) {
                    out_edges.push_back(CallEdge{ caller_fn, pc_rva, tgt, it->second });
                    if (!next_level.count(caller_fn)) next_level[caller_fn] = it->second;
                }
            }
        }
    };

    std::map<uint64_t, std::string> l0_map;
    for (const auto& kv : l0_wrappers) l0_map[kv.first] = kv.second.label;

    std::vector<CallEdge> l1_edges, l2_edges, l3_edges;
    std::map<uint64_t, std::string> l1_map, l2_map, l3_map;
    collect_callers(l0_map, l1_edges, l1_map);
    collect_callers(l1_map, l2_edges, l2_map);
    // Only climb L2 -> L3 from non-game Unity wrappers so we don't blow up inside game code
    std::map<uint64_t, std::string> l2_unity_only;
    for (const auto& kv : l2_map) {
        if (kv.first < game_rva_lo || kv.first > game_rva_hi) l2_unity_only[kv.first] = kv.second;
    }
    collect_callers(l2_unity_only, l3_edges, l3_map);

    // Master set of all interesting game-code Raycast / Aim RVAs for Section 3 cross-tagging
    std::unordered_map<uint64_t, std::string> hot_fn_tags;
    for (const auto& e : l1_edges) hot_fn_tags[e.caller_fn] = "L1:" + e.root_icall;
    for (const auto& e : l2_edges) hot_fn_tags[e.caller_fn] = "L2:" + e.root_icall;
    for (const auto& e : l3_edges) hot_fn_tags[e.caller_fn] = "L3:" + e.root_icall;
    for (const auto& h : pitch_yaw_hits) hot_fn_tags[h.fn_rva] += (hot_fn_tags[h.fn_rva].empty() ? "" : "+") + h.tag;
    for (const auto& h : recoil_hits)    hot_fn_tags[h.fn_rva] += (hot_fn_tags[h.fn_rva].empty() ? "" : "+") + h.tag;
    for (const auto& h : aactrl_hits)    hot_fn_tags[h.fn_rva] += (hot_fn_tags[h.fn_rva].empty() ? "" : "+") + h.tag;

    plog.Printf("\n--- [1B] Level-0 Unity ICall Wrappers (%zu) ---\n", l0_wrappers.size());
    for (const auto& kv : l0_wrappers) {
        size_t cnt = 0;
        for (const auto& e : l1_edges) if (e.callee_fn == kv.first) ++cnt;
        plog.Printf("  L0 fn=0x%08llX callers=%zu '%s'\n    hex: %s\n",
                    static_cast<unsigned long long>(kv.first), cnt, kv.second.label.c_str(),
                    FormatHexWords(il2cpp_rx, kv.first, 18).c_str());
    }

    auto dump_game_edges = [&](const char* lvl_name, const std::vector<CallEdge>& edges) {
        std::vector<const CallEdge*> game_e, unity_e;
        for (const auto& e : edges) {
            if (e.caller_fn >= game_rva_lo && e.caller_fn <= game_rva_hi) game_e.push_back(&e);
            else unity_e.push_back(&e);
        }
        plog.Printf("\n--- [1C-%s] Callers: %zu game-range, %zu engine-range ---\n",
                    lvl_name, game_e.size(), unity_e.size());
        const size_t ulim = std::min<size_t>(unity_e.size(), 18);
        for (size_t i = 0; i < ulim; ++i) {
            const auto* e = unity_e[i];
            plog.Printf("  [%s-ENG] fn=0x%08llX site=0x%08llX -> 0x%08llX (%s)\n",
                        lvl_name, static_cast<unsigned long long>(e->caller_fn),
                        static_cast<unsigned long long>(e->call_site),
                        static_cast<unsigned long long>(e->callee_fn), e->root_icall.c_str());
        }
        const size_t glim = std::min<size_t>(game_e.size(), 28);
        for (size_t i = 0; i < glim; ++i) {
            const auto* e = game_e[i];
            const uint64_t dump_start = (e->call_site >= e->caller_fn + 64ULL) ? (e->call_site - 64ULL) : e->caller_fn;
            plog.Printf("  [%s-GAME] fn=0x%08llX site=0x%08llX -> 0x%08llX (%s)\n    hex@0x%llX: %s\n",
                        lvl_name, static_cast<unsigned long long>(e->caller_fn),
                        static_cast<unsigned long long>(e->call_site),
                        static_cast<unsigned long long>(e->callee_fn), e->root_icall.c_str(),
                        static_cast<unsigned long long>(dump_start),
                        FormatHexWords(il2cpp_rx, dump_start, 24).c_str());
        }
    };
    dump_game_edges("L1", l1_edges);
    dump_game_edges("L2", l2_edges);
    dump_game_edges("L3", l3_edges);

    // ------------------------------------------------------------------------
    // SECTION 2: Pitch/Yaw (+0x274/+0x278), Recoil (+0x240), AACtrl (+0x1B8), AddLookAngles Callers
    // ------------------------------------------------------------------------
    auto dump_code_hits = [&](const char* title, const std::vector<CodeHit>& hits, size_t max_show) {
        plog.Printf("\n--- %s (%zu) ---\n", title, hits.size());
        for (size_t i = 0; i < std::min(hits.size(), max_show); ++i) {
            const auto& h = hits[i];
            const bool is_g = (h.fn_rva >= game_rva_lo && h.fn_rva <= game_rva_hi);
            const uint64_t dump_start = (h.site_rva >= h.fn_rva + 48ULL) ? (h.site_rva - 48ULL) : h.fn_rva;
            plog.Printf("  [%s] fn=0x%08llX site=0x%08llX %s\n    hex@0x%llX: %s\n",
                        is_g ? "GAME" : "OTHER",
                        static_cast<unsigned long long>(h.fn_rva),
                        static_cast<unsigned long long>(h.site_rva),
                        h.tag.c_str(),
                        static_cast<unsigned long long>(dump_start),
                        FormatHexWords(il2cpp_rx, dump_start, 24).c_str());
        }
    };
    dump_code_hits("[2A] Pitch/Yaw (+0x274/+0x278) Accessors", pitch_yaw_hits, 20);
    dump_code_hits("[2B] WeaponRecoilState (+0x240) Users", recoil_hits, 18);
    dump_code_hits("[2C] AimAssistController (+0x1B8) Users", aactrl_hits, 12);
    dump_code_hits("[2D] AddLookAngles Callers", addlook_callers, 12);

    // ------------------------------------------------------------------------
    // SECTION 3: Live LocalPlayerCharacter + Sub-Objects Il2CppClass Reflection
    // ------------------------------------------------------------------------
    plog.Printf("\n--- [3] Live LocalPlayerCharacter & Sub-Object Reflection ---\n");
    if (!IsValidPtr(anchors.local_char)) {
        plog.Printf("  [WARN] LocalPlayerCharacter is NULL (run while spawned & holding a gun in Practice/Match!)\n");
    } else {
        auto read_klass_name = [&](uint64_t cls, std::string& nm, std::string& ns) -> bool {
            nm.clear(); ns.clear();
            cls = byte_mem::Client::UntagUserPtr(cls);
            if (!IsValidPtr(cls)) return false;
            uint64_t np = 0, nsp = 0;
            if (!cli.Read<uint64_t>(cls + 0x10ULL, np)) return false;
            cli.Read<uint64_t>(cls + 0x18ULL, nsp);
            if (!ReadAsciiCString(cli, np, nm, 48)) return false;
            ReadAsciiCString(cli, nsp, ns, 48);
            return true;
        };

        // Auto-detect Il2CppClass::methods array offset + MethodInfo::name offset using LocalPlayerCharacter's class
        uint64_t lc_cls = 0;
        cli.Read<uint64_t>(anchors.local_char, lc_cls);
        lc_cls = byte_mem::Client::UntagUserPtr(lc_cls);
        std::string lc_nm, lc_ns;
        read_klass_name(lc_cls, lc_nm, lc_ns);

        int methods_off = -1;
        int mi_name_off = -1;
        for (int moff = 0x60; moff <= 0xD8 && methods_off < 0; moff += 8) {
            uint64_t marr = 0;
            if (!cli.Read<uint64_t>(lc_cls + static_cast<uint64_t>(moff), marr)) continue;
            marr = byte_mem::Client::UntagUserPtr(marr);
            if (!IsValidPtr(marr)) continue;
            uint64_t mis[6]{};
            if (!cli.ReadRaw(marr, mis, sizeof(mis))) continue;
            int valid_mi = 0;
            for (int k = 0; k < 6; ++k) {
                const uint64_t mi = byte_mem::Client::UntagUserPtr(mis[k]);
                if (!IsValidPtr(mi)) continue;
                uint64_t mptr = 0;
                if (!cli.Read<uint64_t>(mi, mptr)) continue;
                mptr = byte_mem::Client::UntagUserPtr(mptr);
                if (mptr >= rx_lo && mptr < rx_hi) {
                    ++valid_mi;
                    if (mi_name_off < 0) {
                        for (int noff : { 0x18, 0x10, 0x20 }) {
                            uint64_t nptr = 0; std::string mnm;
                            if (cli.Read<uint64_t>(mi + static_cast<uint64_t>(noff), nptr) &&
                                ReadAsciiCString(cli, nptr, mnm, 48)) {
                                mi_name_off = noff;
                                break;
                            }
                        }
                    }
                }
            }
            if (valid_mi >= 3 && mi_name_off >= 0) methods_off = moff;
        }
        plog.Printf("  LocalChar=0x%llx Cls=0x%llx ('%s.%s') | AutoReflect: methods_off=0x%X mi_name_off=0x%X\n",
                    static_cast<unsigned long long>(anchors.local_char),
                    static_cast<unsigned long long>(lc_cls),
                    lc_ns.c_str(), lc_nm.c_str(),
                    methods_off >= 0 ? methods_off : 0,
                    mi_name_off >= 0 ? mi_name_off : 0);

        std::set<uint64_t> dumped_classes;
        auto dump_class_methods = [&](const char* role, uint64_t cls, int max_methods) {
            cls = byte_mem::Client::UntagUserPtr(cls);
            if (methods_off < 0 || !IsValidPtr(cls) || !dumped_classes.insert(cls).second) return;
            std::string nm, ns;
            if (!read_klass_name(cls, nm, ns)) return;
            uint64_t marr = 0;
            if (!cli.Read<uint64_t>(cls + static_cast<uint64_t>(methods_off), marr)) return;
            marr = byte_mem::Client::UntagUserPtr(marr);
            if (!IsValidPtr(marr)) return;
            uint64_t mis[96]{};
            const int cap = std::min(max_methods, 96);
            if (!cli.ReadRaw(marr, mis, static_cast<uint32_t>(cap * 8))) return;
            plog.Printf("  [CLASS %s] '%s.%s' (cls=0x%llx):\n", role, ns.c_str(), nm.c_str(), static_cast<unsigned long long>(cls));
            int shown = 0;
            for (int i = 0; i < cap; ++i) {
                const uint64_t mi = byte_mem::Client::UntagUserPtr(mis[i]);
                if (!IsValidPtr(mi)) break;
                uint64_t mptr = 0, nptr = 0;
                if (!cli.Read<uint64_t>(mi, mptr)) break;
                cli.Read<uint64_t>(mi + static_cast<uint64_t>(mi_name_off), nptr);
                mptr = byte_mem::Client::UntagUserPtr(mptr);
                std::string mnm;
                if (!ReadAsciiCString(cli, nptr, mnm, 48)) break;
                const uint64_t mrva = (mptr >= il2cpp_mod.base && mptr < il2cpp_mod.file_end) ? (mptr - il2cpp_mod.base) : 0ULL;
                auto hit = hot_fn_tags.find(mrva);
                if (hit != hot_fn_tags.end()) {
                    plog.Printf("    *** [%d] '%s' rva=0x%08llX  <<< MATCH: %s >>>\n      hex: %s\n",
                                i, mnm.c_str(), static_cast<unsigned long long>(mrva),
                                hit->second.c_str(), FormatHexWords(il2cpp_rx, mrva, 32).c_str());
                } else if (shown < 40) {
                    plog.Printf("    [%d] '%s' rva=0x%08llX\n", i, mnm.c_str(), static_cast<unsigned long long>(mrva));
                }
                ++shown;
            }
        };

        dump_class_methods("LocalPlayerCharacter", lc_cls, 96);
        if (IsValidPtr(anchors.cam_klass)) dump_class_methods("CameraManager", anchors.cam_klass, 64);

        // Scan LocalPlayerCharacter +0x10..+0x2C0 for managed sub-objects (Weapon, Recoil, AimAssist, etc.)
        plog.Printf("  [LocalChar Pointer Slots +0x10..+0x2C0]:\n");
        uint64_t lc_slots[86]{};
        if (cli.ReadRaw(anchors.local_char + 0x10ULL, lc_slots, sizeof(lc_slots))) {
            int sub_dumped = 0;
            for (int si = 0; si < 86; ++si) {
                const uint64_t off = 0x10ULL + static_cast<uint64_t>(si) * 8ULL;
                const uint64_t obj = byte_mem::Client::UntagUserPtr(lc_slots[si]);
                if (!IsValidPtr(obj)) continue;
                uint64_t ocls = 0;
                if (!cli.Read<uint64_t>(obj, ocls)) continue;
                std::string onm, ons;
                if (!read_klass_name(ocls, onm, ons)) continue;
                plog.Printf("    lc+0x%03llX = 0x%llx -> '%s.%s'\n",
                            static_cast<unsigned long long>(off),
                            static_cast<unsigned long long>(obj),
                            ons.c_str(), onm.c_str());
                // Dump methods of gameplay objects in the LocalPlayer extension range (+0x160..+0x2B0)
                if (off >= 0x160ULL && off <= 0x2B0ULL && sub_dumped < 14 &&
                    onm != "String" && onm != "Transform" && onm != "GameObject") {
                    char rtag[48];
                    std::snprintf(rtag, sizeof(rtag), "lc+0x%llX", static_cast<unsigned long long>(off));
                    dump_class_methods(rtag, ocls, 64);
                    ++sub_dumped;

                    // 1-hop deeper for WeaponManager -> ActiveWeapon / GunController
                    uint64_t sub_slots[24]{};
                    if (cli.ReadRaw(obj + 0x10ULL, sub_slots, sizeof(sub_slots))) {
                        for (int k = 0; k < 24; ++k) {
                            const uint64_t so = byte_mem::Client::UntagUserPtr(sub_slots[k]);
                            if (!IsValidPtr(so)) continue;
                            uint64_t scls = 0; std::string snm, sns;
                            if (cli.Read<uint64_t>(so, scls) && read_klass_name(scls, snm, sns)) {
                                if (snm != "String" && snm != "Transform" && snm != "GameObject" && snm != "Object") {
                                    plog.Printf("      -> +0x%02X = 0x%llx '%s.%s'\n",
                                                0x10 + k * 8, static_cast<unsigned long long>(so),
                                                sns.c_str(), snm.c_str());
                                    if (sub_dumped < 20 && sns == lc_ns) {
                                        char stag[64];
                                        std::snprintf(stag, sizeof(stag), "lc+0x%llX+0x%X",
                                                      static_cast<unsigned long long>(off), 0x10 + k * 8);
                                        dump_class_methods(stag, scls, 48);
                                        ++sub_dumped;
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // ------------------------------------------------------------------------
    // SECTION 4: Executable .text Code Caves & RW .bss Data Caves (COW Ready!)
    // ------------------------------------------------------------------------
    plog.Printf("\n--- [4] libil2cpp.so Executable .text Caves & RW .bss Caves ---\n");
    {
        Elf64_Ehdr ehdr{};
        if ((cli.Read<Elf64_Ehdr>(il2cpp_mod.base, ehdr) || cli.ReadTextPatch(il2cpp_mod.base, &ehdr, sizeof(ehdr))) &&
            std::memcmp(ehdr.e_ident, ELFMAG, SELFMAG) == 0 && ehdr.e_phnum <= 32) {
            std::vector<Elf64_Phdr> phdrs(ehdr.e_phnum);
            if (cli.ReadRaw(il2cpp_mod.base + ehdr.e_phoff, phdrs.data(), static_cast<uint32_t>(phdrs.size() * sizeof(Elf64_Phdr)))) {
                for (size_t i = 0; i < phdrs.size(); ++i) {
                    const auto& ph = phdrs[i];
                    if (ph.p_type != PT_LOAD) continue;
                    plog.Printf("  PT_LOAD[%zu] flags=%c%c%c vaddr=0x%llX filesz=0x%llX memsz=0x%llX end=0x%llX\n",
                                i, (ph.p_flags & PF_R) ? 'R' : '-', (ph.p_flags & PF_W) ? 'W' : '-', (ph.p_flags & PF_X) ? 'X' : '-',
                                static_cast<unsigned long long>(ph.p_vaddr),
                                static_cast<unsigned long long>(ph.p_filesz),
                                static_cast<unsigned long long>(ph.p_memsz),
                                static_cast<unsigned long long>(ph.p_vaddr + ph.p_memsz));
                }
            }
        }

        // Scan RX segments for contiguous 0x00000000 or 0xD503201F (NOP) runs >= 256 bytes (64 insns)
        struct Cave { uint64_t rva; uint32_t bytes; uint32_t pat; };
        std::vector<Cave> text_caves;
        for (const auto& seg : il2cpp_rx.segs) {
            const size_t n_insns = static_cast<size_t>(seg.size / 4ULL);
            const uint32_t* code = reinterpret_cast<const uint32_t*>(seg.data.data());
            const uint64_t seg_rva_base = seg.start - il2cpp_rx.mod_base;
            size_t run_start = 0, run_len = 0;
            uint32_t run_pat = 0;
            for (size_t idx = 0; idx < n_insns; ++idx) {
                const uint32_t pg = static_cast<uint32_t>((idx * 4ULL) / seg.page_size);
                const bool pg_ok = (pg < seg.page_valid.size() && seg.page_valid[pg]);
                const uint32_t w = pg_ok ? code[idx] : 0xFFFFFFFFU;
                const bool is_pad = pg_ok && (w == 0x00000000U || w == 0xD503201FU);
                if (is_pad && (run_len == 0 || w == run_pat)) {
                    if (run_len == 0) { run_start = idx; run_pat = w; }
                    ++run_len;
                } else {
                    if (run_len >= 64) {
                        text_caves.push_back(Cave{ seg_rva_base + static_cast<uint64_t>(run_start) * 4ULL,
                                                   static_cast<uint32_t>(run_len * 4U), run_pat });
                    }
                    run_len = 0;
                }
            }
            if (run_len >= 64) {
                text_caves.push_back(Cave{ seg_rva_base + static_cast<uint64_t>(run_start) * 4ULL,
                                           static_cast<uint32_t>(run_len * 4U), run_pat });
            }
        }
        std::sort(text_caves.begin(), text_caves.end(), [](const Cave& a, const Cave& b) { return a.bytes > b.bytes; });
        plog.Printf("  TEXT_CAVES (>=256B, found %zu):\n", text_caves.size());
        for (size_t i = 0; i < std::min<size_t>(text_caves.size(), 6); ++i) {
            plog.Printf("    [%zu] rva=0x%08llX size=%uB pat=0x%08X\n",
                        i, static_cast<unsigned long long>(text_caves[i].rva),
                        text_caves[i].bytes, text_caves[i].pat);
        }

        // Check tail of writable .bss segment for a clean 256-byte zeroed RW data cave
        for (const auto& ws : il2cpp_mod.writable_segs) {
            if (ws.Size() < 4096) continue;
            const uint64_t tail_pg = (ws.end > 4096ULL) ? (ws.end - 4096ULL) : ws.start;
            uint8_t buf[4096]{};
            if (!cli.ReadRaw(tail_pg, buf, sizeof(buf))) continue;
            size_t zrun = 0;
            for (size_t k = sizeof(buf); k > 0; --k) {
                if (buf[k - 1] == 0U) ++zrun; else break;
            }
            if (zrun >= 256) {
                const uint64_t cave_va = (tail_pg + sizeof(buf) - std::min<size_t>(zrun, 512)) & ~0x3FULL;
                plog.Printf("  DATA_CAVE rva=0x%08llX size=%zuB seg='%s' (within +-4GB=%d)\n",
                            static_cast<unsigned long long>(cave_va - il2cpp_mod.base),
                            zrun, ws.path.c_str(),
                            (cave_va - il2cpp_mod.base) < 0xF0000000ULL ? 1 : 0);
            }
        }
    }

    plog.Printf("\n========================================================================\n");
    plog.Printf(" Silent Aim RO Probe Complete -> %s\n", probe_path.c_str());
    plog.Printf("========================================================================\n");
    main_log.Printf("[PROBE] Silent Aim Fire-Ray Probe saved -> %s (icalls=%zu, L0=%zu, L1=%zu, L2=%zu, L3=%zu, py=%zu, rec=%zu)\n",
                    probe_path.c_str(), icall_strs.size(), l0_wrappers.size(),
                    l1_edges.size(), l2_edges.size(), l3_edges.size(),
                    pitch_yaw_hits.size(), recoil_hits.size());
}

static bool EndsWithCI(const std::string& s, const std::string& suffix) {
    if (s.size() < suffix.size()) return false;
    const size_t off = s.size() - suffix.size();
    for (size_t i = 0; i < suffix.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(s[off + i])) !=
            std::tolower(static_cast<unsigned char>(suffix[i]))) return false;
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    std::string dev_path; // empty -> Layer 3/4 deviceless nf_sockopt handshake first!
    std::string pkg_name = "com.criticalforceentertainment.criticalops";
    std::string game_ver = "unknown";
    std::string ver_code = "0";
    std::string out_hpp, out_cpp, out_ini, out_report;
    bool self_test = false;

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--dev") == 0 && i + 1 < argc) dev_path = argv[++i];
        else if (std::strcmp(argv[i], "--pkg") == 0 && i + 1 < argc) pkg_name = argv[++i];
        else if (std::strcmp(argv[i], "--ver") == 0 && i + 1 < argc) game_ver = argv[++i];
        else if (std::strcmp(argv[i], "--vcode") == 0 && i + 1 < argc) ver_code = argv[++i];
        else if (std::strcmp(argv[i], "--out-hpp") == 0 && i + 1 < argc) out_hpp = argv[++i];
        else if (std::strcmp(argv[i], "--out-cpp") == 0 && i + 1 < argc) out_cpp = argv[++i];
        else if (std::strcmp(argv[i], "--out-ini") == 0 && i + 1 < argc) out_ini = argv[++i];
        else if (std::strcmp(argv[i], "--out-report") == 0 && i + 1 < argc) out_report = argv[++i];
        else if (std::strcmp(argv[i], "--out") == 0 && i + 1 < argc) {
            const std::string p = argv[++i];
            if (EndsWithCI(p, ".cpp") || EndsWithCI(p, ".cc") || EndsWithCI(p, ".cxx")) out_cpp = p;
            else if (EndsWithCI(p, ".ini") || EndsWithCI(p, ".dat")) out_ini = p;
            else out_hpp = p;
        } else if (std::strcmp(argv[i], "--self-test-emit") == 0) {
            self_test = true;
        } else if (std::strcmp(argv[i], "--help") == 0 || std::strcmp(argv[i], "-h") == 0) {
            std::printf("Usage: %s [--dev \"\"|/dev/diag_ipc0] [--pkg com.criticalforceentertainment.criticalops]\n"
                        "          [--ver 1.46.0] [--vcode 1460]\n"
                        "          [--out file.hpp|file.cpp|file.ini] [--out-hpp path] [--out-cpp path]\n"
                        "          [--out-ini path] [--out-report path] [--self-test-emit]\n", argv[0]);
            return 0;
        }
    }

    if (out_hpp.empty() && out_cpp.empty() && out_ini.empty()) out_hpp = "/data/local/tmp/cops_offsets.hpp";

    DiscoveredCopsOffsets out{};
    out.pkg = pkg_name;
    out.game_version = game_ver;
    out.version_code = ver_code;
    out.timestamp = CurrentTimestampUtc();

    if (self_test) {
        if (!out_hpp.empty()) WriteHeaderHpp(out_hpp, out);
        if (!out_cpp.empty()) WriteSourceCpp(out_cpp, out);
        if (!out_ini.empty()) WriteOffsetsIni(out_ini, out);
        std::printf("[SELF-TEST v1.0] Emitted Critical Ops offset outputs cleanly.\n");
        return 0;
    }

    DualLog log;
    log.Open(out_report);
    log.Printf("========================================================================\n");
    log.Printf(" BYTE Engineering — Critical Ops Auto-Offset Updater v1.3 (ARM64 RO + SilentAim Probe)\n");
    log.Printf("========================================================================\n");
    log.Printf("Package: %s | Version: %s (code %s)\n", pkg_name.c_str(), game_ver.c_str(), ver_code.c_str());

    byte_mem::Client cli;
    if (!cli.Open(dev_path) && !cli.Open(BYTE_DEV_PATH)) {
        log.Printf("[ERROR] Cannot open kernel transport (%s). Load byte_mem.ko first.\n",
                   dev_path.empty() ? "deviceless nf_sockopt" : dev_path.c_str());
        return 1;
    }
    byte_info_req info{};
    if (!cli.GetInfo(info)) {
        log.Printf("[ERROR] BYTE_IOC_INFO failed.\n");
        return 1;
    }
    log.Printf("Driver : %s (API=0x%08X, PageSize=%u)\n",
               dev_path.empty() ? "deviceless(nf_sockopt)" : dev_path.c_str(),
               info.api_version, info.page_size);

    const int32_t pid = byte_mem::Client::FindPidByPackage(pkg_name.c_str());
    if (pid <= 0) {
        log.Printf("[ERROR] %s not running. Load into Practice or a Match first!\n", pkg_name.c_str());
        return 1;
    }
    cli.SetTargetPid(pid);
    log.Printf("PID    : %d\n", pid);

    const auto maps = ReadProcMaps(pid);
    ModuleCluster unity_mod{}, il2cpp_mod{};
    if (!ResolveRealModuleCluster(maps, "libunity.so", unity_mod) ||
        !ResolveRealModuleCluster(maps, "libil2cpp.so", il2cpp_mod)) {
        log.Printf("[ERROR] Could not resolve real libunity.so + libil2cpp.so clusters.\n");
        return 1;
    }
    log.Printf("REAL libunity.so  : 0x%016llx - 0x%016llx (%zu RX segs)\n",
               static_cast<unsigned long long>(unity_mod.base),
               static_cast<unsigned long long>(unity_mod.file_end),
               unity_mod.exec_segs.size());
    log.Printf("REAL libil2cpp.so : 0x%016llx - 0x%016llx (%zu RX segs)\n",
               static_cast<unsigned long long>(il2cpp_mod.base),
               static_cast<unsigned long long>(il2cpp_mod.file_end),
               il2cpp_mod.exec_segs.size());

    AttachElfPtLoadBss(cli, maps, info.page_size, unity_mod);
    AttachElfPtLoadBss(cli, maps, info.page_size, il2cpp_mod);

    // 1. Scan libunity.so RX
    ExecImageView unity_rx{};
    unity_rx.mod_base = unity_mod.base;
    for (const auto& seg : unity_mod.exec_segs) {
        MemoryRegionBuf rb;
        if (ReadRegionPageSafe(cli, seg.start, seg.Size(), info.page_size, rb))
            unity_rx.segs.push_back(std::move(rb));
    }
    if (!unity_rx.segs.empty()) ScanLibUnity(unity_rx, out, log);
    unity_rx.segs.clear();

    // 2. Scan libil2cpp.so RX
    ExecImageView il2cpp_rx{};
    il2cpp_rx.mod_base = il2cpp_mod.base;
    for (const auto& seg : il2cpp_mod.exec_segs) {
        MemoryRegionBuf rb;
        if (ReadRegionPageSafe(cli, seg.start, seg.Size(), info.page_size, rb))
            il2cpp_rx.segs.push_back(std::move(rb));
    }
    if (!il2cpp_rx.segs.empty()) ScanLibIl2Cpp(il2cpp_rx, out, log);

    // 3. Live RO verification
    LiveProbeAnchors anchors{};
    VerifyLivePointers(cli, il2cpp_mod.base, unity_mod.base, out, anchors, log);

    // 4. Engine D: 100% RO Silent Aim Fire-Ray + Il2CppClass Reflection + Cave Probe
    if (!il2cpp_rx.segs.empty()) {
        ProbeSilentAimTargets(cli, il2cpp_mod, il2cpp_rx, info.page_size, out, anchors, log);
    }
    il2cpp_rx.segs.clear();

    int v_tot = 0; bool v_core = false;
    const int v_ok = CountVerifiedFields(out, v_tot, v_core);
    log.Printf("[SUMMARY] LiveVerified=%d/%d CoreVerified=%d (Master=%d CamMat=%d PvDict=%d TagMgr=%d)\n",
               v_ok, v_tot, v_core ? 1 : 0,
               out.live_master_verified ? 1 : 0, out.live_cam_matrix_verified ? 1 : 0,
               out.live_pv_dict_verified ? 1 : 0, out.live_tag_mgr_verified ? 1 : 0);

    int emitted = 0;
    if (!out_hpp.empty() && WriteHeaderHpp(out_hpp, out)) { log.Printf("[EMITTED HPP] %s\n", out_hpp.c_str()); emitted++; }
    if (!out_cpp.empty() && WriteSourceCpp(out_cpp, out)) { log.Printf("[EMITTED CPP] %s\n", out_cpp.c_str()); emitted++; }
    if (!out_ini.empty() && WriteOffsetsIni(out_ini, out)) { log.Printf("[EMITTED INI] %s\n", out_ini.c_str()); emitted++; }

    log.Printf("========================================================================\n");
    log.Printf(" Critical Ops Auto-Update v1.0 Complete (%d file(s) generated) — BYTE Engineering\n", emitted);
    log.Printf("========================================================================\n");
    return (emitted > 0) ? 0 : 1;
}
