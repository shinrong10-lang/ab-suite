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
#include <functional>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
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

static bool ReadRegionDiskFirst(const byte_mem::Client& cli, const MapSegment& seg,
                                uint32_t page_size, MemoryRegionBuf& out) {
    out = {};
    out.start = seg.start;
    out.size = seg.Size();
    out.page_size = (page_size >= 4096U) ? page_size : 4096U;
    if (out.size == 0 || out.size > (192ULL << 20)) return false;

    if (!seg.path.empty() && seg.path[0] == '/') {
        const int fd = ::open(seg.path.c_str(), O_RDONLY | O_CLOEXEC);
        if (fd >= 0) {
            out.data.assign(static_cast<size_t>(out.size), 0U);
            size_t got = 0;
            while (got < static_cast<size_t>(out.size)) {
                const ssize_t n = ::pread(fd, out.data.data() + got,
                                          std::min<size_t>(static_cast<size_t>(out.size) - got, 1U << 20),
                                          static_cast<off_t>(seg.file_off + got));
                if (n <= 0) break;
                got += static_cast<size_t>(n);
            }
            ::close(fd);
            if (got == static_cast<size_t>(out.size)) {
                const uint32_t total_pages = static_cast<uint32_t>((out.size + out.page_size - 1U) / out.page_size);
                out.page_valid.assign(total_pages, 1U);
                out.resident = total_pages;
                return true;
            }
        }
    }
    return ReadRegionPageSafe(cli, seg.start, seg.Size(), page_size, out);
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
    uint64_t local_vm = 0;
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
                    anchors.local_vm = byte_mem::Client::UntagUserPtr(lvm);
                    if (cli.Read<uint64_t>(anchors.local_vm + out.local_vm_char_off.val, lchar) && IsValidPtr(lchar)) {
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
[[maybe_unused]] static uint64_t FindFuncStartInSeg(const uint32_t* code, size_t idx, uint64_t seg_rva_base) {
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

[[maybe_unused]] static bool ReadIl2CppStringUtf16(const byte_mem::Client& cli, uint64_t str_ptr, std::string& out_s, int max_chars = 64) {
    out_s.clear();
    str_ptr = byte_mem::Client::UntagUserPtr(str_ptr);
    if (!IsValidPtr(str_ptr)) return false;
    int32_t len = 0;
    if (!cli.Read<int32_t>(str_ptr + 0x10ULL, len) || len < 1 || len > 128) return false;
    const int n = std::min(len, max_chars);
    uint16_t u16[68]{};
    if (!cli.ReadRaw(str_ptr + 0x14ULL, u16, static_cast<uint32_t>(n * 2))) return false;
    std::string s;
    s.reserve(static_cast<size_t>(n));
    int printable = 0;
    for (int i = 0; i < n; ++i) {
        const uint16_t c = u16[i];
        if (c < 0x20U || c > 0x7EU) return false;
        s.push_back(static_cast<char>(c));
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) ++printable;
    }
    if (printable < 1) return false;
    out_s = std::move(s);
    return true;
}

[[maybe_unused]] static bool TryReadUnityNativeObjectName(const byte_mem::Client& cli, uint64_t managed_obj, std::string& out_nm) {
    out_nm.clear();
    uint64_t native_ptr = 0;
    if (!cli.Read<uint64_t>(managed_obj + 0x10ULL, native_ptr)) return false;
    native_ptr = byte_mem::Client::UntagUserPtr(native_ptr);
    if (!IsValidPtr(native_ptr)) return false;
    // Unity 6000 NamedObject::m_Name (core::basic_string) sits near +0x20..+0x98
    uint64_t qwords[16]{};
    if (!cli.ReadRaw(native_ptr + 0x20ULL, qwords, sizeof(qwords))) return false;
    for (int i = 0; i < 16; ++i) {
        const uint64_t p = byte_mem::Client::UntagUserPtr(qwords[i]);
        if (!IsValidAnyPtr(p)) continue;
        std::string cand;
        if (ReadAsciiCString(cli, p, cand, 56) && cand.size() >= 3) {
            bool ok = true;
            int alnum = 0;
            for (char ch : cand) {
                if ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9')) ++alnum;
                else if (ch != '_' && ch != '-' && ch != ' ' && ch != '.' && ch != '(' && ch != ')' && ch != '/') { ok = false; break; }
            }
            if (ok && alnum >= 3) {
                out_nm = std::move(cand);
                return true;
            }
        }
    }
    return false;
}

static void ProbeLobbySkinChangerV10(const byte_mem::Client& cli,
                                     const ModuleCluster& il2cpp_mod,
                                     const ExecImageView& il2cpp_rx,
                                     const std::vector<MapSegment>& all_maps,
                                     uint32_t page_size,
                                     const DiscoveredCopsOffsets& out,
                                     const LiveProbeAnchors& anchors,
                                     const std::string& probe_tag,
                                     const std::vector<uint32_t>& extra_ids,
                                     DualLog& main_log) {
    DualLog plog;
    const std::string suffix = probe_tag.empty() ? "" : ("_" + probe_tag);
    std::string probe_path = "/sdcard/Download/cops_lobby_skin_v10" + suffix + ".txt";
    if (!plog.Open(probe_path)) {
        probe_path = "/data/local/tmp/cops_lobby_skin_v10" + suffix + ".txt";
        plog.Open(probe_path);
    }

    const uint64_t game_rva_lo = 0x01400000ULL;
    const uint64_t game_rva_hi = 0x03200000ULL;

    plog.Printf("========================================================================\n");
    plog.Printf(" BYTE Engineering — Critical Ops Focused Lobby Skin Changer Probe v10.0 (100%% RO)\n");
    plog.Printf("========================================================================\n");
    plog.Printf("GameVersion : %s | Tag='%s' | Base=0x%016llx | BssEnd=0x%016llx\n",
                out.game_version.c_str(), probe_tag.c_str(),
                static_cast<unsigned long long>(il2cpp_mod.base),
                static_cast<unsigned long long>(il2cpp_mod.bss_end));
    plog.Printf("Anchors     : Master=0x%llx LocalVM=0x%llx LocalChar=0x%llx\n",
                static_cast<unsigned long long>(anchors.master_inst),
                static_cast<unsigned long long>(anchors.local_vm),
                static_cast<unsigned long long>(anchors.local_char));

    auto to_lower = [](const std::string& s) {
        std::string r = s;
        for (char& c : r) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return r;
    };

    auto read_klass_name = [&](uint64_t cls, std::string& nm, std::string& ns) -> bool {
        nm.clear(); ns.clear();
        cls = byte_mem::Client::UntagUserPtr(cls);
        if (!IsValidPtr(cls)) return false;
        uint64_t np = 0, nsp = 0;
        if (!cli.Read<uint64_t>(cls + 0x10ULL, np)) return false;
        cli.Read<uint64_t>(cls + 0x18ULL, nsp);
        if (!ReadAsciiCString(cli, np, nm, 64)) return false;
        ReadAsciiCString(cli, nsp, ns, 64);
        return true;
    };

    auto dump_fn_compact = [&](const char* label, uint64_t fn_rva, int max_words) {
        plog.Printf("  [%s @ 0x%08llX]:\n", label, static_cast<unsigned long long>(fn_rva));
        std::vector<uint64_t> bls;
        std::set<uint64_t> seen_bl;
        int i = 0;
        for (; i < max_words; ++i) {
            uint32_t w = 0;
            const uint64_t pc = fn_rva + static_cast<uint64_t>(i) * 4ULL;
            if (!il2cpp_rx.ReadU32Rva(pc, w)) break;
            if ((i % 16) == 0) plog.Printf("    0x%08llX:", static_cast<unsigned long long>(pc));
            plog.Printf(" %08X", w);
            if ((i % 16) == 15) plog.Printf("\n");
            if (IsBL(w) || IsB(w)) {
                const uint64_t tgt = DecodeBranch26Target(pc, w);
                if (tgt >= game_rva_lo && tgt <= game_rva_hi && seen_bl.insert(tgt).second) bls.push_back(tgt);
            }
            if (i > 4 && IsRet(w)) { ++i; break; }
        }
        if ((i % 16) != 0) plog.Printf("\n");
        if (!bls.empty()) {
            plog.Printf("    BL/B targets:");
            for (size_t k = 0; k < std::min<size_t>(bls.size(), 20); ++k)
                plog.Printf(" 0x%08llX", static_cast<unsigned long long>(bls[k]));
            plog.Printf("\n");
        }
    };

    // Build fast lookup of writable heap address ranges (excluding libil2cpp.so itself)
    struct AddrRange { uint64_t s, e; std::string name; };
    std::vector<AddrRange> heap_ranges;
    for (const auto& m : all_maps) {
        if (!m.IsWritable() || m.IsExec()) continue;
        if (m.Size() < 4096) continue;
        if (m.start >= il2cpp_mod.base && m.end <= il2cpp_mod.bss_end) continue;
        const std::string lp = to_lower(m.path);
        if (lp.find("/dev/") == 0 || lp.find("kgsl") != std::string::npos ||
            lp.find("dmabuf") != std::string::npos || lp.find("ashmem") != std::string::npos ||
            lp.find(".dex") != std::string::npos || lp.find(".oat") != std::string::npos ||
            lp.find(".vdex") != std::string::npos || lp.find(".art") != std::string::npos ||
            lp.find(".ttf") != std::string::npos || lp.find(".otf") != std::string::npos ||
            lp.find(".apk") != std::string::npos || lp.find(".so") != std::string::npos) continue;
        heap_ranges.push_back(AddrRange{ m.start, m.end, m.path.empty() ? "[anon]" : m.path });
    }
    auto is_in_heap = [&](uint64_t va) -> bool {
        va = byte_mem::Client::UntagUserPtr(va);
        for (const auto& r : heap_ranges) {
            if (va >= r.s && va < r.e) return true;
        }
        return false;
    };

    // Known confirmed C-OPS Weapon IDs (+ optional user --ids)
    std::vector<uint32_t> known_wpns = { 5966U, 7522U, 5963U, 5942U, 5941U, 5939U, 5937U, 14683U };
    for (uint32_t eid : extra_ids) {
        if (eid != 0U && std::find(known_wpns.begin(), known_wpns.end(), eid) == known_wpns.end())
            known_wpns.push_back(eid);
    }
    auto is_known_wpn = [&](uint32_t v) -> bool {
        for (uint32_t w : known_wpns) if (v == w) return true;
        return false;
    };

    // ========================================================================
    // SECTION [1A]: libil2cpp.so Writable Segments -> Il2CppString* Literal Table
    //   Finds exact .bss/.data slots holding live Il2CppString* for:
    //   item_definitions, GameDataHashingThread, GameData, loadout, skin, equip, inventory, glove, knife
    // ========================================================================
    plog.Printf("\n--- [1A] IL2CPP STRING LITERAL SLOTS (item_definitions / GameDataHashingThread / Loadout / Skin) ---\n");

    struct LitSlotHit {
        uint64_t slot_rva = 0;      // Direct .bss/.data RVA containing Il2CppString*
        uint64_t got_rva  = 0;      // Optional GOT/relro RVA pointing to (il2cpp_base + slot_rva)
        uint64_t str_va   = 0;
        std::string text;
        int priority = 0;
    };
    std::vector<LitSlotHit> lit_hits;
    uint64_t string_klass = 0;

    // Step 1A-i: Locate System.String Il2CppClass* & build writable-segment snapshot of libil2cpp.so
    struct Il2CppWSeg { uint64_t rva_base; MemoryRegionBuf buf; };
    std::vector<Il2CppWSeg> il2cpp_wsegs;
    for (const auto& s : il2cpp_mod.writable_segs) {
        if (s.Size() == 0 || s.Size() > (64ULL << 20)) continue;
        MemoryRegionBuf rb;
        if (ReadRegionPageSafe(cli, s.start, s.Size(), page_size, rb)) {
            il2cpp_wsegs.push_back(Il2CppWSeg{ s.start - il2cpp_mod.base, std::move(rb) });
        }
    }
    // Also read RO/RELRO data segments in [0x03300000..0x03450000] for GOT indirections
    std::vector<Il2CppWSeg> il2cpp_ro_got;
    for (const auto& s : il2cpp_mod.ro_segs) {
        if (s.end < il2cpp_mod.base + 0x03200000ULL) continue;
        if (s.Size() == 0 || s.Size() > (32ULL << 20)) continue;
        MemoryRegionBuf rb;
        if (ReadRegionPageSafe(cli, s.start, s.Size(), page_size, rb)) {
            il2cpp_ro_got.push_back(Il2CppWSeg{ s.start - il2cpp_mod.base, std::move(rb) });
        }
    }

    // Find System.String class from TypeInfo table (0x03350000..0x03400000)
    {
        const uint64_t ti_lo = 0x03350000ULL, ti_hi = 0x03400000ULL;
        MemoryRegionBuf ti_buf;
        if (ReadRegionPageSafe(cli, il2cpp_mod.base + ti_lo, ti_hi - ti_lo, page_size, ti_buf)) {
            const size_t n = static_cast<size_t>((ti_hi - ti_lo) / 8ULL);
            std::set<uint64_t> seen;
            for (size_t i = 0; i < n && string_klass == 0; ++i) {
                uint64_t p1 = 0;
                std::memcpy(&p1, ti_buf.data.data() + i * 8, 8);
                p1 = byte_mem::Client::UntagUserPtr(p1);
                if (!IsValidPtr(p1)) continue;
                uint64_t cls = p1;
                if (p1 >= il2cpp_mod.base && p1 < il2cpp_mod.bss_end) {
                    if (!cli.Read<uint64_t>(p1, cls)) continue;
                    cls = byte_mem::Client::UntagUserPtr(cls);
                }
                if (!IsValidPtr(cls) || !seen.insert(cls).second) continue;
                std::string nm, ns;
                if (read_klass_name(cls, nm, ns) && ns == "System" && nm == "String") {
                    string_klass = cls;
                    break;
                }
            }
        }
        plog.Printf("  System.String Il2CppClass* = 0x%llx | il2cpp_wsegs=%zu ro_got=%zu heap_ranges=%zu\n",
                    static_cast<unsigned long long>(string_klass),
                    il2cpp_wsegs.size(), il2cpp_ro_got.size(), heap_ranges.size());
    }

    // Step 1A-ii: Collect candidate heap pointers in il2cpp writable segments & batch-read 96B each
    {
        struct CandSlot { uint64_t slot_rva; uint64_t ptr_va; };
        std::vector<CandSlot> cands;
        cands.reserve(32768);
        std::unordered_map<uint64_t, bool> seen_ptr;
        for (const auto& ws : il2cpp_wsegs) {
            const size_t nq = static_cast<size_t>(ws.buf.size / 8ULL);
            for (size_t i = 0; i < nq; ++i) {
                const uint32_t pg = static_cast<uint32_t>((i * 8ULL) / ws.buf.page_size);
                if (pg >= ws.buf.page_valid.size() || !ws.buf.page_valid[pg]) continue;
                uint64_t raw = 0;
                std::memcpy(&raw, ws.buf.data.data() + i * 8, 8);
                const uint64_t u = byte_mem::Client::UntagUserPtr(raw);
                if (!IsValidPtr(u) || !is_in_heap(u)) continue;
                if (seen_ptr.size() < 90000 && !seen_ptr.count(u)) {
                    seen_ptr[u] = true;
                    cands.push_back(CandSlot{ ws.rva_base + static_cast<uint64_t>(i) * 8ULL, u });
                }
            }
        }
        plog.Printf("  Scanning %zu unique heap pointers in libil2cpp.so .data/.bss...\n", cands.size());

        auto score_literal = [&](const std::string& raw) -> int {
            const std::string lo = to_lower(raw);
            if (lo.find("item_definitions") != std::string::npos) return 100;
            if (lo.find("gamedatahashing") != std::string::npos)  return 98;
            if (lo.find("gamedatathread") != std::string::npos)   return 95;
            if (lo.find("gamedata") != std::string::npos)         return 90;
            if (lo.find("weapon_skin") != std::string::npos || lo.find("weaponskin") != std::string::npos) return 88;
            if (lo.find("loadout") != std::string::npos)          return 85;
            if (lo.find("inventory") != std::string::npos)        return 82;
            if (lo.find("skin_id") != std::string::npos || lo.find("skinid") != std::string::npos) return 80;
            if (lo.find("equipped") != std::string::npos)         return 76;
            if (lo.find("gloves") != std::string::npos || lo.find("knife") != std::string::npos || lo.find("knives") != std::string::npos) return 72;
            if (lo.find("checksum") != std::string::npos || lo.find("integrity") != std::string::npos) return 70;
            if (lo.find("skin") != std::string::npos && lo.size() <= 48 &&
                lo.find("skinnedmesh") == std::string::npos && lo.find("unityengine") == std::string::npos) return 60;
            return 0;
        };

        std::vector<uint8_t> slab(BYTE_MAX_BATCH_OPS * 112U, 0U);
        std::vector<byte_batch_item> batch;
        batch.reserve(BYTE_MAX_BATCH_OPS);
        for (size_t base_i = 0; base_i < cands.size(); base_i += BYTE_MAX_BATCH_OPS) {
            batch.clear();
            const size_t cnt = std::min<size_t>(BYTE_MAX_BATCH_OPS, cands.size() - base_i);
            for (size_t k = 0; k < cnt; ++k) {
                byte_batch_item it{};
                it.target_addr = cands[base_i + k].ptr_va;
                it.user_buf    = reinterpret_cast<uint64_t>(slab.data() + k * 112U);
                it.size        = 112U;
                batch.push_back(it);
            }
            if (!cli.BatchRead(batch)) continue;
            for (size_t k = 0; k < cnt; ++k) {
                if (batch[k].status != 0) continue;
                const uint8_t* p = slab.data() + k * 112U;
                uint64_t cls = 0;
                std::memcpy(&cls, p, 8);
                cls = byte_mem::Client::UntagUserPtr(cls);
                if (string_klass != 0 && cls != string_klass) continue;
                int32_t slen = 0;
                std::memcpy(&slen, p + 0x10, 4);
                if (slen < 4 || slen > 96) continue;
                const int nch = std::min<int>(slen, 46);
                std::string s;
                s.reserve(static_cast<size_t>(nch));
                bool ok = true;
                for (int ci = 0; ci < nch; ++ci) {
                    uint16_t ch = 0;
                    std::memcpy(&ch, p + 0x14 + ci * 2, 2);
                    if (ch < 0x20U || ch > 0x7EU) { ok = false; break; }
                    s.push_back(static_cast<char>(ch));
                }
                if (!ok) continue;
                const int sc = score_literal(s);
                if (sc <= 0) continue;
                LitSlotHit hit{};
                hit.slot_rva = cands[base_i + k].slot_rva;
                hit.str_va   = cands[base_i + k].ptr_va;
                hit.text     = std::move(s);
                hit.priority = sc;
                lit_hits.push_back(std::move(hit));
            }
        }

        // Sort highest priority first, cap at 80
        std::sort(lit_hits.begin(), lit_hits.end(), [](const LitSlotHit& a, const LitSlotHit& b) {
            if (a.priority != b.priority) return a.priority > b.priority;
            return a.slot_rva < b.slot_rva;
        });
        if (lit_hits.size() > 80) lit_hits.resize(80);

        // Check GOT/RELRO/writable segments for indirect pointers pointing to (il2cpp_base + hit.slot_rva)
        std::unordered_map<uint64_t, size_t> target_va_to_hit;
        for (size_t i = 0; i < lit_hits.size(); ++i) {
            target_va_to_hit[il2cpp_mod.base + lit_hits[i].slot_rva] = i;
        }
        auto scan_got_for_slots = [&](const std::vector<Il2CppWSeg>& segs) {
            for (const auto& seg : segs) {
                const size_t nq = static_cast<size_t>(seg.buf.size / 8ULL);
                for (size_t i = 0; i < nq; ++i) {
                    const uint32_t pg = static_cast<uint32_t>((i * 8ULL) / seg.buf.page_size);
                    if (pg >= seg.buf.page_valid.size() || !seg.buf.page_valid[pg]) continue;
                    uint64_t v = 0;
                    std::memcpy(&v, seg.buf.data.data() + i * 8, 8);
                    v = byte_mem::Client::UntagUserPtr(v);
                    auto it = target_va_to_hit.find(v);
                    if (it != target_va_to_hit.end() && lit_hits[it->second].got_rva == 0) {
                        lit_hits[it->second].got_rva = seg.rva_base + static_cast<uint64_t>(i) * 8ULL;
                    }
                }
            }
        };
        scan_got_for_slots(il2cpp_ro_got);
        scan_got_for_slots(il2cpp_wsegs);

        plog.Printf("  Matched %zu IL2CPP string literal slots:\n", lit_hits.size());
        for (size_t i = 0; i < lit_hits.size(); ++i) {
            const auto& h = lit_hits[i];
            plog.Printf("    [%02zu] p=%d slot=0x%08llX got=0x%08llX str=0x%llx '%s'\n",
                        i, h.priority,
                        static_cast<unsigned long long>(h.slot_rva),
                        static_cast<unsigned long long>(h.got_rva),
                        static_cast<unsigned long long>(h.str_va),
                        h.text.c_str());
        }
    }

    // ========================================================================
    // SECTION [1B]: Single-Pass .text ADRP+LDR Xref Tracer for Matched String Slots
    //   Disassembles functions referencing item_definitions / GameDataHashingThread /
    //   GameData / Loadout / Inventory & resolves their TypeInfo singletons!
    // ========================================================================
    plog.Printf("\n--- [1B] .TEXT XREFS & DISASSEMBLY FOR MATCHED STRING LITERALS ---\n");
    {
        std::unordered_map<uint64_t, size_t> rva_to_lit;
        for (size_t i = 0; i < lit_hits.size(); ++i) {
            rva_to_lit[lit_hits[i].slot_rva] = i;
            if (lit_hits[i].got_rva != 0) rva_to_lit[lit_hits[i].got_rva] = i;
        }
        struct XrefRec { uint64_t fn_rva; uint64_t site_rva; size_t lit_idx; };
        std::vector<XrefRec> xrefs;
        std::set<std::pair<uint64_t, size_t>> seen_xf;

        if (!rva_to_lit.empty()) {
            for (const auto& seg : il2cpp_rx.segs) {
                if (seg.size < 64) continue;
                const size_t n = static_cast<size_t>(seg.size / 4ULL);
                const uint32_t* code = reinterpret_cast<const uint32_t*>(seg.data.data());
                const uint64_t seg_rva = seg.start - il2cpp_rx.mod_base;
                uint64_t adrp_page[32]{};
                size_t   adrp_idx[32]{};

                for (size_t i = 0; i < n; ++i) {
                    const uint32_t w = code[i];
                    const uint64_t pc = seg_rva + static_cast<uint64_t>(i) * 4ULL;
                    uint32_t rd = 0; uint64_t pg = 0;
                    if (IsAdrp(w, rd, pc, pg)) {
                        adrp_page[rd] = pg;
                        adrp_idx[rd]  = i;
                        continue;
                    }
                    uint32_t rt = 0, rn = 0, imm = 0;
                    uint64_t ref_rva = 0;
                    bool is_ref = false;
                    if (IsLdrImm64(w, rt, rn, imm) && adrp_page[rn] != 0 && (i - adrp_idx[rn]) <= 12) {
                        ref_rva = adrp_page[rn] + imm;
                        is_ref = true;
                    } else if (IsAddImm64(w, rt, rn, imm) && adrp_page[rn] != 0 && (i - adrp_idx[rn]) <= 12) {
                        ref_rva = adrp_page[rn] + imm;
                        is_ref = true;
                    }
                    if (!is_ref) continue;
                    auto it = rva_to_lit.find(ref_rva);
                    if (it == rva_to_lit.end()) continue;
                    const uint64_t fn = FindFuncStartInSeg(code, i, seg_rva);
                    if (seen_xf.insert({ fn, it->second }).second && xrefs.size() < 64) {
                        xrefs.push_back(XrefRec{ fn, pc, it->second });
                    }
                }
            }
        }

        std::sort(xrefs.begin(), xrefs.end(), [&](const XrefRec& a, const XrefRec& b) {
            const int pa = lit_hits[a.lit_idx].priority;
            const int pb = lit_hits[b.lit_idx].priority;
            if (pa != pb) return pa > pb;
            return a.fn_rva < b.fn_rva;
        });

        plog.Printf("  Found %zu function xref(s) in libil2cpp.so .text:\n", xrefs.size());
        std::set<uint64_t> dumped_fns;
        int full_dumps = 0;
        for (const auto& xr : xrefs) {
            const auto& lh = lit_hits[xr.lit_idx];
            plog.Printf("  [XREF p=%d] fn=0x%08llX site=0x%08llX str='%s'\n",
                        lh.priority,
                        static_cast<unsigned long long>(xr.fn_rva),
                        static_cast<unsigned long long>(xr.site_rva),
                        lh.text.c_str());

            // Resolve TypeInfo classes referenced inside this function!
            if (dumped_fns.insert(xr.fn_rva).second) {
                std::vector<uint32_t> ins;
                if (il2cpp_rx.ReadInsnsRva(xr.fn_rva, 96, ins)) {
                    uint64_t ap[32]{}; size_t ai[32]{};
                    std::set<uint64_t> seen_ti;
                    for (size_t k = 0; k < ins.size(); ++k) {
                        const uint64_t pc = xr.fn_rva + k * 4ULL;
                        if (k > 4 && IsRet(ins[k])) break;
                        uint32_t rd = 0; uint64_t pg = 0;
                        if (IsAdrp(ins[k], rd, pc, pg)) { ap[rd] = pg; ai[rd] = k; continue; }
                        uint32_t rt = 0, rn = 0, imm = 0;
                        if (IsLdrImm64(ins[k], rt, rn, imm) && ap[rn] != 0 && (k - ai[rn]) <= 10) {
                            const uint64_t slot = ap[rn] + imm;
                            if (slot >= 0x03300000ULL && slot <= 0x03450000ULL && seen_ti.insert(slot).second) {
                                uint64_t sf = 0; std::string cnm;
                                const uint64_t cls = ResolveTypeInfoGotAware(cli, il2cpp_mod.base, slot, out.il2cpp_static_fields_off.val, sf, &cnm);
                                if (cls != 0) {
                                    plog.Printf("    -> TI slot=0x%08llX cls=0x%llx '%s' sf=0x%llx\n",
                                                static_cast<unsigned long long>(slot),
                                                static_cast<unsigned long long>(cls),
                                                cnm.c_str(), static_cast<unsigned long long>(sf));
                                }
                            }
                        }
                    }
                }
                if (lh.priority >= 85 && full_dumps < 10) {
                    char flbl[64];
                    std::snprintf(flbl, sizeof(flbl), "Fn_%08llX_p%d", static_cast<unsigned long long>(xr.fn_rva), lh.priority);
                    dump_fn_compact(flbl, xr.fn_rva, 80);
                    ++full_dumps;
                }
            }
        }
    }

    // ========================================================================
    // SECTION [2]: Deep 2-Hop Live Lobby Singleton Crawler (ALL Initialized Classes)
    //   Checks static_fields (+0x00..+0x78) for live singletons/collections containing
    //   >= 2 known Weapon IDs or Loadout/Skin/GameData strings (1-hop & 2-hop!).
    // ========================================================================
    plog.Printf("\n--- [2] DEEP 2-HOP LIVE LOBBY SINGLETON CRAWLER (Weapon IDs / Skin Tables) ---\n");
    {
        const uint64_t ti_lo = 0x03330000ULL;
        const uint64_t ti_hi = std::min<uint64_t>(0x03420000ULL, il2cpp_mod.bss_end - il2cpp_mod.base);
        MemoryRegionBuf ti_buf;
        int total_cls = 0, live_singletons = 0, matched_collections = 0;
        std::set<uint64_t> seen_cls;
        std::set<uint64_t> seen_col;

        auto inspect_collection = [&](uint64_t slot_rva, const std::string& owner_cls,
                                      const std::string& path_desc, uint64_t obj) {
            if (matched_collections >= 40) return;
            obj = byte_mem::Client::UntagUserPtr(obj);
            if (!IsValidPtr(obj) || !is_in_heap(obj) || !seen_col.insert(obj).second) return;

            uint64_t ocls = 0; std::string onm, ons;
            if (!cli.Read<uint64_t>(obj, ocls) || !read_klass_name(ocls, onm, ons)) return;

            uint64_t arr = 0;
            int32_t cnt = 0, alen = 0;
            bool is_dict = (onm.find("Dictionary`2") != std::string::npos);
            bool is_list = (onm.find("List`1") != std::string::npos);
            bool is_arr  = (onm.find("[]") != std::string::npos);
            if (!is_dict && !is_list && !is_arr) return;

            if (is_dict) {
                cli.Read<uint64_t>(obj + 0x18ULL, arr);
                cli.Read<int32_t>(obj + 0x20ULL, cnt);
            } else if (is_list) {
                cli.Read<uint64_t>(obj + 0x10ULL, arr);
                cli.Read<int32_t>(obj + 0x18ULL, cnt);
            } else {
                arr = obj;
                cli.Read<int32_t>(obj + 0x18ULL, cnt);
            }
            arr = byte_mem::Client::UntagUserPtr(arr);
            if (cnt < 3 || cnt > 20000 || !IsValidPtr(arr)) return;
            if (!cli.Read<int32_t>(arr + 0x18ULL, alen) || alen < 3 || alen > 32768) return;

            const int read_u32 = std::min<int>(alen * 6, 512);
            std::vector<uint32_t> dw(static_cast<size_t>(read_u32), 0U);
            if (!cli.ReadRaw(arr + 0x20ULL, dw.data(), static_cast<uint32_t>(dw.size() * 4))) return;

            std::set<uint32_t> matched_wpns;
            for (uint32_t v : dw) {
                if (is_known_wpn(v)) matched_wpns.insert(v);
            }
            if (matched_wpns.size() >= 2) {
                plog.Printf("  [SINGLETON-COL] slot=0x%08llX owner='%s' path='%s' col=0x%llx '%s' cnt=%d distinctWpn=%zu (",
                            static_cast<unsigned long long>(slot_rva), owner_cls.c_str(), path_desc.c_str(),
                            static_cast<unsigned long long>(obj), onm.c_str(), cnt, matched_wpns.size());
                for (uint32_t w : matched_wpns) plog.Printf("%u ", w);
                plog.Printf(")\n    head_u32:");
                for (int k = 0; k < std::min<int>(static_cast<int>(dw.size()), 24); ++k)
                    plog.Printf(" %u", dw[static_cast<size_t>(k)]);
                plog.Printf("\n");
                ++matched_collections;
            }
        };

        if (ti_hi > ti_lo && ReadRegionPageSafe(cli, il2cpp_mod.base + ti_lo, ti_hi - ti_lo, page_size, ti_buf)) {
            const size_t n_slots = static_cast<size_t>((ti_hi - ti_lo) / 8ULL);
            for (size_t i = 0; i < n_slots && matched_collections < 40; ++i) {
                uint64_t p1 = 0;
                std::memcpy(&p1, ti_buf.data.data() + i * 8, 8);
                p1 = byte_mem::Client::UntagUserPtr(p1);
                if (!IsValidPtr(p1)) continue;
                uint64_t cls = p1;
                if (p1 >= il2cpp_mod.base && p1 < il2cpp_mod.bss_end) {
                    if (!cli.Read<uint64_t>(p1, cls)) continue;
                    cls = byte_mem::Client::UntagUserPtr(cls);
                }
                if (!IsValidPtr(cls) || !seen_cls.insert(cls).second) continue;
                ++total_cls;

                uint64_t sf = 0;
                if (!cli.Read<uint64_t>(cls + out.il2cpp_static_fields_off.val, sf)) continue;
                sf = byte_mem::Client::UntagUserPtr(sf);
                if (!IsValidPtr(sf)) continue;

                std::string nm, ns;
                if (!read_klass_name(cls, nm, ns)) continue;
                if (ns.find("System") == 0 || ns.find("UnityEngine") == 0 || ns.find("TMPro") == 0) continue;

                uint64_t sfq[16]{};
                if (!cli.ReadRaw(sf, sfq, sizeof(sfq))) continue;
                const uint64_t slot_rva = ti_lo + static_cast<uint64_t>(i) * 8ULL;
                const std::string full_cls = ns.empty() ? nm : (ns + "." + nm);

                for (int si = 0; si < 16; ++si) {
                    const uint64_t inst = byte_mem::Client::UntagUserPtr(sfq[si]);
                    if (!IsValidPtr(inst) || !is_in_heap(inst)) continue;

                    char spath[32];
                    std::snprintf(spath, sizeof(spath), "sf+0x%X", si * 8);
                    // Direct static collection?
                    inspect_collection(slot_rva, full_cls, spath, inst);

                    // 1-hop & 2-hop walk on live instances
                    uint64_t icls = 0;
                    if (!cli.Read<uint64_t>(inst, icls) || byte_mem::Client::UntagUserPtr(icls) != cls) continue;
                    ++live_singletons;

                    uint64_t fq[28]{};
                    if (!cli.ReadRaw(inst + 0x10ULL, fq, sizeof(fq))) continue;
                    for (int fi = 0; fi < 28 && matched_collections < 40; ++fi) {
                        const uint64_t sub = byte_mem::Client::UntagUserPtr(fq[fi]);
                        if (!IsValidPtr(sub) || !is_in_heap(sub)) continue;
                        char p1s[48];
                        std::snprintf(p1s, sizeof(p1s), "sf+0x%X->+0x%02X", si * 8, 0x10 + fi * 8);
                        inspect_collection(slot_rva, full_cls, p1s, sub);

                        // 2-hop child object check (skip System/Unity/arrays)
                        uint64_t scls = 0; std::string snm, sns;
                        if (!cli.Read<uint64_t>(sub, scls) || !read_klass_name(scls, snm, sns)) continue;
                        if (sns.find("System") == 0 || sns.find("UnityEngine") == 0 || snm.find("[]") != std::string::npos) continue;
                        uint64_t subq[18]{};
                        if (!cli.ReadRaw(sub + 0x10ULL, subq, sizeof(subq))) continue;
                        for (int gi = 0; gi < 18 && matched_collections < 40; ++gi) {
                            const uint64_t gch = byte_mem::Client::UntagUserPtr(subq[gi]);
                            if (!IsValidPtr(gch) || !is_in_heap(gch)) continue;
                            char p2s[64];
                            std::snprintf(p2s, sizeof(p2s), "sf+0x%X->+0x%02X->+0x%02X", si * 8, 0x10 + fi * 8, 0x10 + gi * 8);
                            inspect_collection(slot_rva, full_cls, p2s, gch);
                        }
                    }
                }
            }
        }
        plog.Printf("  Singleton crawl done: classes=%d live_singletons=%d matched_collections=%d\n",
                    total_cls, live_singletons, matched_collections);
    }

    // ========================================================================
    // SECTION [3]: UNCAPPED FULL RW HEAP SCAN (Zero 260 MB Cap — 16 MB Chunked!)
    //   3A) Clean GameData / item_definitions / JSON loadout/skin blobs (skips Assets/GameData noise)
    //   3B) 4 KB Page Weapon-ID Cluster Scanner (finds ALL Loadout & ItemDefinition tables in RAM!)
    // ========================================================================
    plog.Printf("\n--- [3] UNCAPPED FULL RW HEAP SCAN (NO 260 MB CAP — JSON/GameData + Weapon/Skin ID Clusters) ---\n");
    {
        struct PageClusterHit {
            uint64_t page_va = 0;
            std::string seg_name;
            std::vector<uint32_t> distinct_ids;
            std::vector<std::pair<uint32_t, uint32_t>> id_offsets; // (offset_in_page, weapon_id)
            uint8_t page_copy[4096]{};
        };
        std::vector<PageClusterHit> page_hits;

        static const char* kUtf8Needles[] = {
            "item_definitions", "weapon_skins", "equipped_skins", "\"loadout\"", "\"skins\"", "\"inventory\""
        };
        static const char kGd8[8]   = { 'G','a','m','e','D','a','t','a' };
        static const uint8_t kGd16[16] = { 'G',0,'a',0,'m',0,'e',0,'D',0,'a',0,'t',0,'a',0 };
        static const uint8_t kId16[32] = {
            'i',0,'t',0,'e',0,'m',0,'_',0,'d',0,'e',0,'f',0,'i',0,'n',0,'i',0,'t',0,'i',0,'o',0,'n',0,'s',0
        };

        int text_hits = 0;
        size_t total_segs = 0;
        uint64_t total_bytes_scanned = 0;
        static constexpr uint64_t kChunkSz = 16ULL << 20;

        for (const auto& r : heap_ranges) {
            const uint64_t seg_sz = r.e - r.s;
            if (seg_sz > (512ULL << 20)) continue;
            ++total_segs;

            for (uint64_t off_seg = 0; off_seg < seg_sz; off_seg += kChunkSz) {
                const uint64_t cur_va = r.s + off_seg;
                const uint64_t cur_sz = std::min<uint64_t>(kChunkSz, seg_sz - off_seg);
                MemoryRegionBuf rb;
                if (!ReadRegionPageSafe(cli, cur_va, cur_sz, page_size, rb)) continue;
                total_bytes_scanned += static_cast<uint64_t>(rb.resident) * rb.page_size;

                const uint8_t* base_p = rb.data.data();
                const uint32_t n_pages = static_cast<uint32_t>(rb.page_valid.size());

                for (uint32_t pg = 0; pg < n_pages; ++pg) {
                    if (!rb.page_valid[pg]) continue;
                    const size_t p_off = static_cast<size_t>(pg) * rb.page_size;
                    const size_t p_len = std::min<size_t>(rb.page_size, rb.data.size() - p_off);
                    const uint8_t* pp = base_p + p_off;
                    const uint64_t pg_va = cur_va + p_off;

                    // 3A) Text/JSON scanner (skipping noisy Unity Assets/GameData & HashingThread logs!)
                    if (text_hits < 36) {
                        for (size_t j = 0; j + 16 < p_len && text_hits < 36; ++j) {
                            const uint8_t c = pp[j];
                            if (c != 'G' && c != 'i' && c != 'w' && c != 'e' && c != '"') continue;

                            const char* tag = nullptr;
                            if (c == 'G' && j + 8 <= p_len && std::memcmp(pp + j, kGd8, 8) == 0) {
                                // Reject "Assets/GameData", "/GameData/", "GameDataHashing", "GameDataThread"
                                const bool bad_pre = (j >= 1 && (pp[j - 1] == '/' || pp[j - 1] == '\\'));
                                const bool bad_post = (j + 14 <= p_len && (std::memcmp(pp + j + 8, "Hashin", 6) == 0 ||
                                                                           std::memcmp(pp + j + 8, "Thread", 6) == 0));
                                if (!bad_pre && !bad_post) tag = "GD-UTF8";
                            } else if (c == 'G' && j + 16 <= p_len && std::memcmp(pp + j, kGd16, 16) == 0) {
                                const bool bad_pre = (j >= 2 && (pp[j - 2] == '/' || pp[j - 2] == '\\'));
                                const bool bad_post = (j + 26 <= p_len && ((pp[j + 16] == 'H' && pp[j + 18] == 'a') ||
                                                                           (pp[j + 16] == 'T' && pp[j + 18] == 'h') ||
                                                                           (pp[j + 16] == ' ' && pp[j + 18] == 'p')));
                                if (!bad_pre && !bad_post) tag = "GD-UTF16";
                            } else if (c == 'i' && j + 32 <= p_len && std::memcmp(pp + j, kId16, 32) == 0) {
                                tag = "ITEMDEF-UTF16";
                            } else {
                                for (const char* nd : kUtf8Needles) {
                                    const size_t nl = std::strlen(nd);
                                    if (j + nl <= p_len && std::memcmp(pp + j, nd, nl) == 0) {
                                        tag = "JSON-UTF8";
                                        break;
                                    }
                                }
                            }
                            if (!tag) continue;

                            std::string ctx;
                            const size_t a0 = (j >= 24) ? (j - 24) : 0;
                            const size_t a1 = std::min<size_t>(p_len, j + 160);
                            ctx.reserve(a1 - a0);
                            for (size_t k = a0; k < a1; ++k) {
                                const uint8_t b = pp[k];
                                ctx.push_back((b >= 0x20 && b <= 0x7E) ? static_cast<char>(b) : '.');
                            }
                            plog.Printf("  [HEAP-%s %02d] va=0x%llx (%s) ctx='%s'\n",
                                        tag, text_hits, static_cast<unsigned long long>(pg_va + j),
                                        r.name.c_str(), ctx.c_str());
                            ++text_hits;
                            j += 64;
                        }
                    }

                    // 3B) 4 KB Page Weapon-ID Cluster Scanner
                    if (p_len >= 4096) {
                        uint32_t seen_mask = 0;
                        int distinct_cnt = 0;
                        std::vector<std::pair<uint32_t, uint32_t>> found_pairs;
                        const uint32_t* u32p = reinterpret_cast<const uint32_t*>(pp);
                        for (uint32_t wi = 0; wi < 1024U; ++wi) {
                            const uint32_t v = u32p[wi];
                            if (v < 5900U || v > 20000U) continue;
                            for (size_t ki = 0; ki < known_wpns.size() && ki < 32; ++ki) {
                                if (v == known_wpns[ki]) {
                                    if (!(seen_mask & (1U << ki))) {
                                        seen_mask |= (1U << ki);
                                        ++distinct_cnt;
                                    }
                                    if (found_pairs.size() < 24) found_pairs.push_back({ wi * 4U, v });
                                    break;
                                }
                            }
                        }
                        if (distinct_cnt >= 3 && page_hits.size() < 256) {
                            PageClusterHit pch{};
                            pch.page_va  = pg_va;
                            pch.seg_name = r.name;
                            pch.id_offsets = std::move(found_pairs);
                            for (size_t ki = 0; ki < known_wpns.size() && ki < 32; ++ki) {
                                if (seen_mask & (1U << ki)) pch.distinct_ids.push_back(known_wpns[ki]);
                            }
                            std::memcpy(pch.page_copy, pp, 4096);
                            page_hits.push_back(std::move(pch));
                        }
                    }
                }
            }
        }

        plog.Printf("  Uncapped Heap Scan Complete: segs=%zu resident_scanned=%.1f MB text_hits=%d weapon_cluster_pages=%zu\n",
                    total_segs, static_cast<double>(total_bytes_scanned) / (1024.0 * 1024.0),
                    text_hits, page_hits.size());

        std::sort(page_hits.begin(), page_hits.end(), [](const PageClusterHit& a, const PageClusterHit& b) {
            if (a.distinct_ids.size() != b.distinct_ids.size()) return a.distinct_ids.size() > b.distinct_ids.size();
            return a.id_offsets.size() > b.id_offsets.size();
        });

        const size_t show_n = std::min<size_t>(page_hits.size(), 25U);
        plog.Printf("\n--- [3B] TOP %zu WEAPON/LOADOUT ID CLUSTER PAGES (Equipped Skin ID Discovery) ---\n", show_n);
        for (size_t hi = 0; hi < show_n; ++hi) {
            const auto& h = page_hits[hi];
            plog.Printf("  [CLUSTER %02zu] page=0x%llx (%s) distinct=%zu total=%zu ids=[",
                        hi, static_cast<unsigned long long>(h.page_va), h.seg_name.c_str(),
                        h.distinct_ids.size(), h.id_offsets.size());
            for (size_t k = 0; k < h.distinct_ids.size(); ++k)
                plog.Printf("%s%u", k ? "," : "", h.distinct_ids[k]);
            plog.Printf("]\n");

            // Dump neighboring u32s [-12..+24] around first 5 weapon ID occurrences on this page
            for (size_t pi = 0; pi < std::min<size_t>(h.id_offsets.size(), 5U); ++pi) {
                const uint32_t off = h.id_offsets[pi].first;
                const uint32_t wid = h.id_offsets[pi].second;
                plog.Printf("    @+0x%03X (wpn=%u) u32[-12..+24]:", off, wid);
                for (int d = -3; d <= 6; ++d) {
                    const int boff = static_cast<int>(off) + d * 4;
                    if (boff < 0 || boff + 4 > 4096) continue;
                    uint32_t v = 0;
                    std::memcpy(&v, h.page_copy + boff, 4);
                    plog.Printf(" [%+d]=%u", d * 4, v);
                }
                // Also check if a nearby qword [-32..+40] is a valid Il2CppClass* or Il2CppString*
                for (int qd = -4; qd <= 4; ++qd) {
                    const int boff = (static_cast<int>(off) & ~7) + qd * 8;
                    if (boff < 0 || boff + 8 > 4096) continue;
                    uint64_t qv = 0;
                    std::memcpy(&qv, h.page_copy + boff, 8);
                    qv = byte_mem::Client::UntagUserPtr(qv);
                    if (!IsValidPtr(qv)) continue;
                    std::string s_txt, c_nm, c_ns;
                    if (ReadIl2CppStringUtf16(cli, qv, s_txt, 36)) {
                        plog.Printf(" str[%+d]='%s'", boff - static_cast<int>(off), s_txt.c_str());
                        break;
                    }
                    if (read_klass_name(qv, c_nm, c_ns) && c_nm.size() >= 3) {
                        plog.Printf(" cls[%+d]='%s.%s'", boff - static_cast<int>(off), c_ns.c_str(), c_nm.c_str());
                        break;
                    }
                }
                plog.Printf("\n");
            }
        }
    }

    // ========================================================================
    // SECTION [4]: On-Disk GameData / item_definitions / Cache Inventory (100% RO)
    // ========================================================================
    plog.Printf("\n--- [4] ON-DISK GAMEDATA / CACHE FILE CHECK (100%% RO) ---\n");
    {
        const std::vector<std::string> dirs = {
            "/data/data/" + out.pkg + "/files",
            "/data/data/" + out.pkg + "/cache",
            "/sdcard/Android/data/" + out.pkg + "/files"
        };
        std::function<void(const std::string&, int)> walk_dir = [&](const std::string& dp, int depth) {
            if (depth > 2) return;
            DIR* d = ::opendir(dp.c_str());
            if (!d) return;
            struct dirent* de = nullptr;
            int shown = 0;
            while ((de = ::readdir(d)) != nullptr && shown < 40) {
                if (de->d_name[0] == '.') continue;
                const std::string full = dp + "/" + de->d_name;
                struct stat st{};
                if (::stat(full.c_str(), &st) != 0) continue;
                if (S_ISDIR(st.st_mode)) {
                    plog.Printf("  [DIR ] %s\n", full.c_str());
                    walk_dir(full, depth + 1);
                } else {
                    const std::string lo = to_lower(de->d_name);
                    if (depth == 0 ||
                        lo.find("game") != std::string::npos || lo.find("item") != std::string::npos ||
                        lo.find("skin") != std::string::npos || lo.find("json") != std::string::npos ||
                        lo.find("data") != std::string::npos || lo.find("load") != std::string::npos ||
                        lo.find("bundle") != std::string::npos || st.st_size >= 65536) {
                        plog.Printf("  [FILE] %s (%lld bytes)\n", full.c_str(), static_cast<long long>(st.st_size));
                        ++shown;
                    }
                }
            }
            ::closedir(d);
        };
        for (const auto& d : dirs) walk_dir(d, 0);
    }

    plog.Printf("\n========================================================================\n");
    plog.Printf(" Focused Lobby Skin Changer Probe v10.0 Complete -> %s\n", probe_path.c_str());
    plog.Printf("========================================================================\n");
    main_log.Printf("[PROBE v10.0] Saved -> %s\n", probe_path.c_str());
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
    std::string out_hpp, out_cpp, out_ini, out_report, probe_tag;
    std::vector<uint32_t> extra_ids;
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
        else if (std::strcmp(argv[i], "--tag") == 0 && i + 1 < argc) probe_tag = argv[++i];
        else if (std::strcmp(argv[i], "--ids") == 0 && i + 1 < argc) {
            std::stringstream ss(argv[++i]); std::string tok;
            while (std::getline(ss, tok, ',')) {
                const uint32_t v = static_cast<uint32_t>(std::strtoul(tok.c_str(), nullptr, 0));
                if (v) extra_ids.push_back(v);
            }
        }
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
    log.Printf(" BYTE Engineering — Critical Ops Auto-Offset Updater v2.2 (ARM64 Full-Disk RO + Uncapped Lobby Skin Changer / GameData / Loadout Probe v10.0)\n");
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

    // 2. Scan libil2cpp.so RX (disk pread first -> 100% .text coverage with ZERO cold-page skips!)
    ExecImageView il2cpp_rx{};
    il2cpp_rx.mod_base = il2cpp_mod.base;
    for (const auto& seg : il2cpp_mod.exec_segs) {
        MemoryRegionBuf rb;
        if (ReadRegionDiskFirst(cli, seg, info.page_size, rb))
            il2cpp_rx.segs.push_back(std::move(rb));
    }
    if (!il2cpp_rx.segs.empty()) ScanLibIl2Cpp(il2cpp_rx, out, log);

    // 3. Live RO verification
    LiveProbeAnchors anchors{};
    VerifyLivePointers(cli, il2cpp_mod.base, unity_mod.base, out, anchors, log);

    // 4. Engine D: 100% RO Focused Lobby Skin Changer Probe v10.0 (Uncapped Heap + String Literal Xrefs + 2-Hop Singletons)
    if (!il2cpp_rx.segs.empty()) {
        ProbeLobbySkinChangerV10(cli, il2cpp_mod, il2cpp_rx, maps, info.page_size, out, anchors, probe_tag, extra_ids, log);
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
