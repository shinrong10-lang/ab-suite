// Critical Ops (Unity 6000.3.29f1 IL2CPP ARM64) External Display Host Module (Layer 1 + 2 + 3 + 4)
// Strict All-OFF gameplay defaults on boot; Frame-0 Protected Layer; automatic vanilla restore on OFF/Panic/Exit
// Shares DisplayCompositorHost.java + StudioFonts + StudioUI (EGL + GLES3 + Dear ImGui)

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <android/native_window.h>
#include <android/native_window_jni.h>
#include <jni.h>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <mutex>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "imgui.h"
#include "imgui_impl_opengl3.h"

#include "StudioFonts.h"
#include "byte_mem_client.hpp"
#include "cops_offsets.hpp"

namespace {

static constexpr int kConfigVersion = 401;
static constexpr float kPi = 3.14159265358979323846f;
static constexpr float kRad2Deg = 180.0f / kPi;

/* Layer 4: stack-decoded paths (no plaintext in .rodata or permanent heap globals; distinct from AB .dc_a_* & CODM .dc_c_*). */
static inline std::string kCopsOffsetsIniPath() { return DC_STR("/data/local/tmp/.dc_co_off.dat"); }
static inline std::string PathProbeOut()        { return DC_STR("/data/local/tmp/.dc_co_diag.txt"); }
static inline std::string PathConfigFile()      { return DC_STR("/data/local/tmp/.dc_co_prefs.dat"); }

enum StudioThemeId {
    THEME_FRIEREN_DAWN = 0,
    THEME_FRIEREN_SKY = 1,
    THEME_FRIEREN_NIGHT = 2,
    THEME_CHRONICLE_AMBER = 3,
    THEME_WINTER_SNOW = 4,
    THEME_EMERALD_GLADE = 5,
    THEME_WHITE_SKY = 6,
    THEME_SAKURA = 7,
    THEME_COUNT = 8
};

struct RuntimeCopsOffsets {
    bool ini_loaded = false;
    std::string target_pkg;
    std::string game_ver;

    // Global TypeInfo Slots (libil2cpp.so)
    uint64_t rva_master_singleton_ti = cops::kRvaMasterSingletonTypeInfo;
    uint64_t rva_camera_manager_ti   = cops::kRvaCameraManagerTypeInfo;
    uint64_t il2cpp_static_fields    = cops::kIl2CppStaticFieldsOff;

    // MasterSingleton_OFBD8AD077
    uint64_t master_static_inst      = cops::kMasterStaticInstanceOff;
    uint64_t master_match_reg        = cops::kMasterMatchRegistryOff;
    uint64_t master_cam_mgr          = cops::kMasterCameraManagerOff;
    uint64_t master_char_dict_mgr    = cops::kMasterCharDictMgrOff;

    // CameraManager_O831E6A7D3 & Native UnityEngine.Camera*
    uint64_t cam_mgr_static_mat0     = cops::kCamMgrStaticMat0Off;
    uint64_t cam_mgr_static_mat40    = cops::kCamMgrStaticMat40Off;
    uint64_t cam_mgr_static_mat80    = cops::kCamMgrStaticMat80Off;
    uint64_t cam_mgr_fps_cam         = cops::kCamMgrFpsCamObjOff;
    uint64_t cam_mgr_unity_cam       = cops::kCamMgrUnityCameraOff;
    uint64_t native_cam_w2c          = cops::kNativeCamW2COff;
    uint64_t native_cam_proj         = cops::kNativeCamProjOff;
    uint64_t native_cam_prev_vp      = cops::kNativeCamPrevVpOff;

    // Unity 6000.3.29f1 TransformAccessReadOnly
    uint32_t tr_access_off           = cops::kTransformAccessOff;
    uint32_t tr_matrices_off         = cops::kTransformMatricesOff;
    uint32_t tr_indices_off          = cops::kTransformIndicesOff;
    uint32_t tr_matrix_stride        = cops::kTransformMatrixStride;

    // CharacterDictMgr_OE4C081420
    uint64_t char_mgr_pv_dict        = cops::kCharMgrPlayerViewDictOff;
    uint64_t char_mgr_local_pid      = cops::kCharMgrLocalPlayerIdOff;
    uint64_t char_mgr_local_vm       = cops::kCharMgrLocalViewModelOff;
    uint64_t local_vm_char           = cops::kLocalViewModelCharOff;

    // PlayerView_OC0B84F4F7
    uint64_t pv_base_char            = cops::kPvBaseCharOff;
    uint64_t pv_model_mecanim        = cops::kPvModelMecanimOff;
    uint64_t pv_pos_a                = cops::kPvPosAOff;
    uint64_t pv_pos_b                = cops::kPvPosBOff;
    uint64_t pv_inactive_8d          = cops::kPvInactive8DOff;
    uint64_t pv_inactive_8e          = cops::kPvInactive8EOff;
    uint64_t pv_team_side_91         = cops::kPvTeamSide91Off;
    uint64_t pv_tr0                  = cops::kPvTr0Off;
    uint64_t pv_tr1                  = cops::kPvTr1Off;
    uint64_t pv_tr2                  = cops::kPvTr2Off;
    uint64_t pv_tr3                  = cops::kPvTr3Off;

    // CharacterModelMecanim_O41FDC6743
    uint64_t model_animator          = cops::kModelAnimatorOff;
    uint64_t model_tr_a              = cops::kModelTrAOff;
    uint64_t model_tr_b              = cops::kModelTrBOff;

    // BaseCharacter_OAAFF729A5
    uint64_t char_player_id          = cops::kCharPlayerIdOff;
    uint64_t char_team_slot          = cops::kCharTeamSlotOff;
    uint64_t char_tr_d0              = cops::kCharTrD0Off;
    uint64_t char_tr_d8              = cops::kCharTrD8Off;
    uint64_t char_tr_e0              = cops::kCharTrE0Off;
    uint64_t char_pos_f0             = cops::kCharPosF0Off;
    uint64_t char_active_100         = cops::kCharActive100Off;
    uint64_t char_model_mecanim      = cops::kCharModelMecanimOff;

    // LocalPlayerCharacter_O85402ABE0
    uint64_t local_weapon_recoil     = cops::kLocalWeaponRecoilOff;
    uint64_t recoil_vec2             = cops::kRecoilVec2Off;
    uint64_t local_pitch_deg         = cops::kLocalPitchDegOff;
    uint64_t local_yaw_deg           = cops::kLocalYawDegOff;

};

struct OverlayConfig {
    bool menu_open = false;
    int active_page = 0; // 0=Home, 1=Visuals, 2=Combat, 3=Radar, 4=Settings
    int theme_id = THEME_WHITE_SKY;
    float ui_alpha = 0.96f;
    bool show_touch_dot = false;
    bool streamproof = true;     // Layer 1 Stealth: ON by default
    int pill_mode = 0;           // 0=Full Pill, 1=Stealth Dot, 2=Ghost Zone
    bool hide_toasts = false;
    int touch_rot_override = -1; // -1=Auto, 0..3

    // Pure Read-Only ESP (ALL OFF on boot!)
    bool esp_enabled = false;
    int esp_style = 0;     // 0=Classic, 1=Ghibli
    int player_col_id = 0; // 0=SkyBlue, 1=Crimson, 2=Sakura, 3=Gold, 4=White
    int bot_col_id = 0;    // 0=Emerald, 1=Cyan, 2=Amber, 3=Lavender (used for Ally/FFA tint)
    bool esp_box = false;
    int esp_box_style = 0; // 0=Corner, 1=Full Box
    bool esp_filled_box = false;
    bool esp_skeleton = false;
    int esp_skel_mode = 0; // 0=Smart Live (14-bone Unity rig + occlusion stride), 1=Pure Unity Rig, 2=Static
    float skel_thick = 1.6f;
    bool esp_health = false;
    bool esp_name = false;
    bool esp_distance = false;
    bool esp_skill = false;      // Unused for C-OPS (kept for DrawEspAndRadar compat)
    bool esp_line = false;
    int esp_line_target = 0;     // 0=Top, 1=Center, 2=Bottom
    bool esp_count = false;
    bool esp_alert = false;
    bool esp_threat_warn = false;
    bool esp_ffa_all = false;     // Show all players (Deathmatch / Gun Game / FFA)
    bool esp_invert_team = false; // Flip PlayerView +0x91 enemy/ally polarity if needed
    float threat_dist_m = 25.0f;
    float max_dist = 200.0f;
    bool crosshair_fov = false;
    int crosshair_type = 0;      // 0=Circle, 1=Plus, 2=Cross
    float fov_radius = 85.0f;

    // External Soft Aimlock (Camera-relative Pitch/Yaw on verified LocalPlayerCharacter — OFF on boot!)
    bool aim_lock_enabled = false;
    bool aim_touch_only   = true;   // Only pulls while touching aim/fire side (ignores left movement joystick!)
    bool aim_right_only   = true;   // Ignore left-half movement thumb (x < 42% screen width)
    bool aim_vis_only     = true;   // Gate soft aimlock using native visibility telemetry
    int aim_target_bone   = 0;      // 0=Head, 1=Chest
    float aim_smooth      = 0.44f;  // Blend factor per tick (0.05 .. 0.85)

    // Safe Pitch Recoil Control (zero unverified heap pointer writes — OFF on boot!)
    bool recoil_enabled   = false;
    float recoil_reduce   = 0.60f;  // 0.0 .. 1.0 (fraction of upward pitch kick damped)

    // COW Silent Aim (UserCmd +0x00 Fire-gated trampoline — strictly OFF on boot!)
    bool  sa_enabled     = false;
    bool  sa_vis_only    = true;
    int   sa_gate_mode   = 0;      // 0 = Fire Button (UserCmd +0x00), 1 = Right-Touch gate
    int   sa_target_bone = 0;      // 0 = Head, 1 = Chest
    float sa_fov_radius  = 75.0f;
    float sa_max_deg     = 10.0f;

    // Universal 3D Any-Skin Changer (Zero-.text-Patch Bijective O7C2FB33C1+0x10 Pair Swap — OFF on boot!)
    bool  skin_enabled     = false;
    bool  skin_icon_hook   = false;  // Optional match-only 2D BuyMenu icon COW hook (auto-restores on Leave Game!)

    // Draggable 2D Circular Mini-Radar (OFF on boot!)
    bool radar_enabled = false;
    bool radar_rotate  = true;
    float radar_range  = 90.0f;
    float radar_size   = 185.0f;

    // System Stretch Screen (OFF on boot, auto-resets on OFF/Exit)
    bool stretch_enabled = false;
    int stretch_preset   = 0; // 0=16:10, 1=4:3, 2=iPad
};

struct BoneSeg3D {
    byte_mem::Vec3 a{};
    byte_mem::Vec3 b{};
};

static constexpr int kMaxSkelSegs = 48;

struct EnemySnap {
    uint64_t pawn = 0;
    uint64_t player_view = 0;
    bool is_bot = false; // true = teammate when FFA/ShowAll enabled
    float hp = 100.0f;
    float max_hp = 100.0f;
    int32_t player_id = -1;
    int32_t team_id = -1;
    int32_t account_id = -1;
    int64_t detected_team = -1;
    uint8_t team_flag91 = 0;
    bool has_real_rig = false;
    bool rig_animating = false;
    int rig_bone_cnt = 0;
    int rig_my_idx = -1;
    int rig_sub_cnt = 0;
    float facing_x = 0.0f;
    float facing_z = 1.0f;
    bool has_facing = false;
    float stride_phase = 0.0f;
    float stride_amp = 0.0f;
    std::string nick;
    std::string skill_tag;
    byte_mem::Vec3 head{};
    byte_mem::Vec3 box_top{};
    byte_mem::Vec3 root{};
    byte_mem::Vec3 vel{};
    float eye_h = 1.47f;
    float dist = 0.0f;
    int skel_cnt = 0;
    BoneSeg3D skel[kMaxSkelSegs]{};
};

struct SkinCatalogEntry {
    uint64_t obj_va = 0;
    uint64_t orig_dict_va = 0;
    uint32_t skin_id = 0;
    uint32_t weapon_id = 0;
    uint8_t  tier = 1;       // Official Critical Ops rarity tier 1..7 (from OF63B5BBA5 attr+0x18)
    bool     is_default = false;
    std::string skin_name;
    std::string full_name;
};

struct SkinWeaponGroup {
    uint32_t weapon_id = 0;
    uint32_t default_skin_id = 0;
    uint8_t  category = 6;   // 1=Rifles, 2=SMGs, 3=Pistols, 4=Snipers, 5=Knives, 6=Heavy/Nades
    std::string weapon_name;
    std::vector<SkinCatalogEntry> skins;
};

struct WorldSnapshot {
    int32_t cops_pid = -1;
    std::string pkg_name;
    uint64_t il2cpp_base = 0;
    uint64_t il2cpp_end = 0;
    uint64_t unity_base = 0;
    uint64_t ms_p1 = 0, ms_p2 = 0;
    uint64_t ms_klass = 0;
    uint64_t ms_static_fields = 0;
    char     ms_name[24]{};
    uint64_t cm_p1 = 0, cm_p2 = 0;
    uint64_t cm_klass = 0;
    char     cm_name[24]{};
    uint64_t master_inst = 0;
    uint64_t cam_mgr = 0;
    uint64_t char_dict_mgr = 0;
    uint64_t local_char = 0;
    uint64_t local_char_cls = 0;
    uint64_t enemy_char_cls = 0;
    bool     local_from_lvm = false;
    uint64_t native_cam = 0;
    uint64_t cam_static_fields = 0;
    uint64_t master_dump[10]{};
    bool has_w2c = false;
    byte_mem::Vec3 cam_right{1.0f, 0.0f, 0.0f};
    byte_mem::Vec3 cam_up{0.0f, 1.0f, 0.0f};
    byte_mem::Vec3 cam_fwd3{0.0f, 0.0f, 1.0f};
    float cam_world_yaw = 0.0f;
    float cam_world_pitch_up = 0.0f;
    float local_cur_pitch = 0.0f;
    float local_cur_yaw = 0.0f;
    bool  look_cal_ok = false;
    float look_yaw_sign = 1.0f;
    float look_pitch_sign = -1.0f;
    int vp_source = 0; // 0=none, 1=native_cam(P*V), 2=native_cam(prevVP), 3=static_mat
    uint64_t vp_static_off = 0;
    int32_t local_pid = -1;
    int32_t local_team = -1;
    bool ini_loaded = false;
    std::string ini_ver;
    bool has_vp = false;
    float vp[16]{};
    bool has_cam_pos = false;
    byte_mem::Vec3 cam_pos{};
    float cam_fwd_x = 0.0f;
    float cam_fwd_z = 1.0f;
    bool has_local_pos = false;
    byte_mem::Vec3 local_pos{};
    std::string status = "Idle (All OFF)";
    int raw_dict_cnt = 0;
    int drop_inactive = 0;
    int drop_team = 0;
    int drop_pos = 0;
    int drop_dist = 0;
    bool drv_has_cow = false;
    bool aim_lock_locked = false;
    bool recoil_active = false;
    bool     sa_active = false;
    bool     sa_has_tgt = false;
    uint32_t sa_hits = 0;
    uint32_t sa_injs = 0;
    std::string sa_diag = "VANILLA";
    bool     skin_active = false;
    int      skin_swapped_cnt = 0;
    int      skin_3d_swapped = 0;
    int      skin_total_skins = 0;
    int      skin_tiered_cnt = 0;
    uint32_t skin_cache_flushes = 0;
    uint32_t skin_hits = 0;
    std::string skin_last_seen;
    std::string skin_diag = "VANILLA";
    std::string skin_knife_diag;
    int team_det_src = 0;       // 0=none, 1=Sub0, 2=Sub1, 3=Sub2, 4=CharState, 5=RuntimeDecoded
    int team_det_off = -1;
    int team_det_kind = 0;      // 0=int32, 1=byte, 2=obscured_xor, 3=ptr64
    int64_t team_det_local_val = -1;
    bool team_det_locked = false;
    std::string diag_rt_code;
    std::string diag_sub_local;
    std::string diag_sub_ent0;
    std::string diag_sub_ent1;
    uint64_t aa_ctrl = 0;
    uint64_t aa_target = 0;
    float aa_norm_dist = 1.0f;
    float aa_lost_t = 99.0f;
    bool aa_has_vis_target = false;
    std::string diag_aa_ctrl;
    std::string diag_rig_tree;
    float reader_ms = 0.0f;
    std::chrono::steady_clock::time_point snap_tp{};
    std::vector<EnemySnap> enemies;
};

struct TouchEvent {
    float x = 0.0f;
    float y = 0.0f;
    bool down = false;
};

struct ScrollState {
    bool active = false;
    bool dragging = false;
    bool suppress_clicks = false;
    bool slider_locked = false;
    int last_page = -1;
    ImVec2 start_pos{0.0f, 0.0f};
    ImVec2 last_pos{0.0f, 0.0f};
    float velocity = 0.0f;
};

struct EngineState {
    std::string dev_path;
    std::atomic<bool> running{false};
    std::atomic<bool> exit_requested{false};
    std::atomic<bool> streamproof_flag{true};
    std::atomic<int> touch_rot_override{-1};
    std::atomic<uint64_t> active_w2c_off{cops::kNativeCamW2COff};
    std::atomic<uint64_t> active_proj_off{cops::kNativeCamProjOff};
    std::atomic<uint64_t> active_prev_vp_off{cops::kNativeCamPrevVpOff};
    std::atomic<int> screen_w{1080};
    std::atomic<int> screen_h{2400};
    std::atomic<int> display_rot{0};
    std::atomic<bool> cfg_dirty{false};
    std::atomic<bool> touch_dirty{false};
    std::atomic<bool> dump_probe_req{false};
    std::atomic<bool> reload_ini_req{false};
    std::atomic<bool> skin_scan_req{false};
    std::atomic<bool> skin_restore_req{false};
    std::mutex skin_mtx;
    std::vector<SkinWeaponGroup> skin_catalog;
    std::unordered_map<uint32_t, uint32_t> skin_targets; // weapon_id -> target_skin_id
    std::unordered_map<uint32_t, uint32_t> skin_sources; // optional weapon_id -> custom source_skin_id (default: Default)
    uint64_t skin_targets_ver = 1;
    int ui_selected_wpn_idx = 0;
    int ui_skin_cat_filter = 0;   // 0=All, 1=Rifles, 2=SMGs, 3=Pistols, 4=Snipers, 5=Knives, 6=Heavy, 7=Active
    int ui_skin_tier_filter = 0;  // 0=All, 1=T7, 2=T6, 3=T5, 4=T4-1
    bool ui_pick_source_mode = false;
    std::atomic<bool> stretch_applied{false};
    std::atomic<int> stretch_active_preset{-1};
    std::atomic<pid_t> record_pid{-1};

    // Layer 4 shared fd + one-shot seal state
    std::atomic<int> shared_drv_fd{-1};
    std::atomic<bool> seal_hook_req{false};
    std::atomic<bool> hook_sealed{false};

    std::mutex win_mtx;
    ANativeWindow* active_win = nullptr;
    ANativeWindow* pending_win = nullptr;
    bool has_pending_win = false;

    std::mutex cfg_mtx;
    OverlayConfig cfg{};

    std::mutex snap_mtx;
    WorldSnapshot snap{};

    std::mutex touch_mtx;
    std::vector<TouchEvent> touch_queue;
    bool touch_active = false;
    bool right_touch_active = false;
    float last_touch_x = 0.0f;
    float last_touch_y = 0.0f;
    std::string touch_dev_name = "init";

    std::mutex toast_mtx;
    std::string toast_msg;
    std::chrono::steady_clock::time_point toast_until{};

    std::mutex shot_mtx;
    bool shot_req = false;
    bool shot_ready = false;
    bool shot_include_overlay = true;
    int shot_w = 0;
    int shot_h = 0;
    std::vector<uint8_t> shot_rgba;

    ImFont* body_font = nullptr;
    ImFont* title_font = nullptr;
    float pill_off_x = 0.0f, pill_off_y = 0.0f;
    bool dragging_pill = false;
    float menu_x = -1.0f, menu_y = -1.0f;
    bool dragging_menu = false;
    float drag_off_x = 0.0f, drag_off_y = 0.0f;
    float radar_x = -1.0f, radar_y = -1.0f;
    bool dragging_radar = false;
    float radar_off_x = 0.0f, radar_off_y = 0.0f;
    ScrollState scroll_l{}, scroll_r{};

    std::thread touch_thread;
    std::thread reader_thread;
    std::thread render_thread;
};

static EngineState g_eng;

static void SetToast(const std::string& msg, int duration_ms = 2400) {
    std::lock_guard<std::mutex> lk(g_eng.toast_mtx);
    g_eng.toast_msg = msg;
    g_eng.toast_until = std::chrono::steady_clock::now() + std::chrono::milliseconds(duration_ms);
}

static bool IsPlausibleWorldCoord(const byte_mem::Vec3& v) {
    if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z)) return false;
    if (std::fabs(v.x) > 50000.0f || std::fabs(v.y) > 50000.0f || std::fabs(v.z) > 50000.0f) return false;
    return (std::fabs(v.x) + std::fabs(v.y) + std::fabs(v.z)) > 0.05f;
}

static float Vec3Dist(const byte_mem::Vec3& a, const byte_mem::Vec3& b) {
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

static RuntimeCopsOffsets LoadCopsOffsetsIni(const char* path) {
    RuntimeCopsOffsets o{};
    std::ifstream f(path);
    if (!f.is_open()) return o;
    int loaded = 0;
    std::string line;
    while (std::getline(f, line)) {
        const size_t hash = line.find('#');
        if (hash != std::string::npos) line.resize(hash);
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        auto trim = [](std::string s) {
            while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r')) s.erase(s.begin());
            while (!s.empty() && (s.back()  == ' ' || s.back()  == '\t' || s.back()  == '\r')) s.pop_back();
            return s;
        };
        const std::string k = trim(line.substr(0, eq));
        const std::string v = trim(line.substr(eq + 1));
        if (k.empty() || v.empty()) continue;
        if (k == "TargetPackage" || k == "target_pkg") { o.target_pkg = v; continue; }
        if (k == "GameVersion"   || k == "game_version") { o.game_ver = v; continue; }
        char* endp = nullptr;
        const uint64_t uv = std::strtoull(v.c_str(), &endp, 0);
        if (endp == v.c_str()) continue;

        if      (k == "kRvaMasterSingletonTypeInfo" && uv) { o.rva_master_singleton_ti = uv; ++loaded; }
        else if (k == "kRvaCameraManagerTypeInfo"   && uv) { o.rva_camera_manager_ti = uv; ++loaded; }
        else if (k == "kIl2CppStaticFieldsOff"      && uv) { o.il2cpp_static_fields = uv; ++loaded; }
        else if (k == "kMasterStaticInstanceOff")          { o.master_static_inst = uv; ++loaded; }
        else if (k == "kMasterMatchRegistryOff"     && uv) { o.master_match_reg = uv; ++loaded; }
        else if (k == "kMasterCameraManagerOff"     && uv) { o.master_cam_mgr = uv; ++loaded; }
        else if (k == "kMasterCharDictMgrOff"       && uv) { o.master_char_dict_mgr = uv; ++loaded; }
        else if (k == "kCamMgrStaticMat0Off")              { o.cam_mgr_static_mat0 = uv; ++loaded; }
        else if (k == "kCamMgrStaticMat40Off")             { o.cam_mgr_static_mat40 = uv; ++loaded; }
        else if (k == "kCamMgrStaticMat80Off")             { o.cam_mgr_static_mat80 = uv; ++loaded; }
        else if (k == "kCamMgrFpsCamObjOff"         && uv) { o.cam_mgr_fps_cam = uv; ++loaded; }
        else if (k == "kCamMgrUnityCameraOff"       && uv) { o.cam_mgr_unity_cam = uv; ++loaded; }
        else if (k == "kNativeCamW2COff"            && uv) { o.native_cam_w2c = uv; ++loaded; }
        else if (k == "kNativeCamProjOff"           && uv) { o.native_cam_proj = uv; ++loaded; }
        else if (k == "kNativeCamPrevVpOff"         && uv) { o.native_cam_prev_vp = uv; ++loaded; }
        else if (k == "kTransformAccessOff"         && uv) { o.tr_access_off = static_cast<uint32_t>(uv); ++loaded; }
        else if (k == "kTransformMatricesOff"       && uv) { o.tr_matrices_off = static_cast<uint32_t>(uv); ++loaded; }
        else if (k == "kTransformIndicesOff"        && uv) { o.tr_indices_off = static_cast<uint32_t>(uv); ++loaded; }
        else if (k == "kTransformMatrixStride"      && uv) { o.tr_matrix_stride = static_cast<uint32_t>(uv); ++loaded; }
        else if (k == "kCharMgrPlayerViewDictOff"   && uv) { o.char_mgr_pv_dict = uv; ++loaded; }
        else if (k == "kCharMgrLocalPlayerIdOff"    && uv) { o.char_mgr_local_pid = uv; ++loaded; }
        else if (k == "kCharMgrLocalViewModelOff"   && uv) { o.char_mgr_local_vm = uv; ++loaded; }
        else if (k == "kLocalViewModelCharOff"      && uv) { o.local_vm_char = uv; ++loaded; }
        else if (k == "kPvBaseCharOff"              && uv) { o.pv_base_char = uv; ++loaded; }
        else if (k == "kPvModelMecanimOff"          && uv) { o.pv_model_mecanim = uv; ++loaded; }
        else if (k == "kPvPosAOff"                  && uv) { o.pv_pos_a = uv; ++loaded; }
        else if (k == "kPvPosBOff"                  && uv) { o.pv_pos_b = uv; ++loaded; }
        else if (k == "kPvInactive8DOff"            && uv) { o.pv_inactive_8d = uv; ++loaded; }
        else if (k == "kPvInactive8EOff"            && uv) { o.pv_inactive_8e = uv; ++loaded; }
        else if (k == "kPvTeamSide91Off"            && uv) { o.pv_team_side_91 = uv; ++loaded; }
        else if (k == "kPvTr0Off"                   && uv) { o.pv_tr0 = uv; ++loaded; }
        else if (k == "kPvTr1Off"                   && uv) { o.pv_tr1 = uv; ++loaded; }
        else if (k == "kPvTr2Off"                   && uv) { o.pv_tr2 = uv; ++loaded; }
        else if (k == "kPvTr3Off"                   && uv) { o.pv_tr3 = uv; ++loaded; }
        else if (k == "kModelAnimatorOff"           && uv) { o.model_animator = uv; ++loaded; }
        else if (k == "kModelTrAOff"                && uv) { o.model_tr_a = uv; ++loaded; }
        else if (k == "kModelTrBOff"                && uv) { o.model_tr_b = uv; ++loaded; }
        else if (k == "kCharPlayerIdOff"            && uv) { o.char_player_id = uv; ++loaded; }
        else if (k == "kCharTeamSlotOff"            && uv) { o.char_team_slot = uv; ++loaded; }
        else if (k == "kCharTrD0Off"                && uv) { o.char_tr_d0 = uv; ++loaded; }
        else if (k == "kCharTrD8Off"                && uv) { o.char_tr_d8 = uv; ++loaded; }
        else if (k == "kCharTrE0Off"                && uv) { o.char_tr_e0 = uv; ++loaded; }
        else if (k == "kCharPosF0Off"               && uv) { o.char_pos_f0 = uv; ++loaded; }
        else if (k == "kCharActive100Off"           && uv) { o.char_active_100 = uv; ++loaded; }
        else if (k == "kCharModelMecanimOff"        && uv) { o.char_model_mecanim = uv; ++loaded; }
        else if (k == "kLocalWeaponRecoilOff"       && uv) { o.local_weapon_recoil = uv; ++loaded; }
        else if (k == "kRecoilVec2Off"              && uv) { o.recoil_vec2 = uv; ++loaded; }
        else if (k == "kLocalPitchDegOff"           && uv) { o.local_pitch_deg = uv; ++loaded; }
        else if (k == "kLocalYawDegOff"             && uv) { o.local_yaw_deg = uv; ++loaded; }
        else if (k == "kRvaAaConeRadius" || k == "kRvaAaPullMult" ||
                 k == "kRvaAaFrictionStr" || k == "kRvaAaMaxFriction" ||
                 k == "kRvaAaLockRetention") { /* legacy key ignored */ }
    }
    o.ini_loaded = (loaded >= 4);
    return o;
}

static void SaveConfigToFile(const OverlayConfig& c) {
    const std::string p_cfg = PathConfigFile();
    FILE* f = std::fopen(p_cfg.c_str(), "wb");
    if (!f) { SetToast("Save failed"); return; }
    std::fprintf(f, "cfg_ver=%d\n", kConfigVersion);
    std::fprintf(f, "theme_id=%d\nui_alpha=%.3f\nshow_touch_dot=%d\nprotected_layer=%d\npill_mode=%d\nhide_toasts=%d\ntouch_rot=%d\n",
                 c.theme_id, c.ui_alpha, c.show_touch_dot ? 1 : 0, c.streamproof ? 1 : 0,
                 c.pill_mode, c.hide_toasts ? 1 : 0, c.touch_rot_override);
    std::fprintf(f, "esp_style=%d\nplayer_col_id=%d\nbot_col_id=%d\n", c.esp_style, c.player_col_id, c.bot_col_id);
    std::fprintf(f, "esp_enabled=%d\nesp_box=%d\nesp_box_style=%d\nesp_filled_box=%d\nesp_skeleton=%d\nesp_skel_mode=%d\nskel_thick=%.2f\n",
                 c.esp_enabled ? 1 : 0, c.esp_box ? 1 : 0, c.esp_box_style, c.esp_filled_box ? 1 : 0,
                 c.esp_skeleton ? 1 : 0, c.esp_skel_mode, c.skel_thick);
    std::fprintf(f, "esp_health=%d\nesp_name=%d\nesp_distance=%d\nesp_line=%d\nesp_line_target=%d\n",
                 c.esp_health ? 1 : 0, c.esp_name ? 1 : 0, c.esp_distance ? 1 : 0,
                 c.esp_line ? 1 : 0, c.esp_line_target);
    std::fprintf(f, "esp_count=%d\nesp_alert=%d\nesp_threat_warn=%d\nesp_ffa_all=%d\nesp_invert_team=%d\nthreat_dist_m=%.1f\nmax_dist=%.1f\n",
                 c.esp_count ? 1 : 0, c.esp_alert ? 1 : 0, c.esp_threat_warn ? 1 : 0, c.esp_ffa_all ? 1 : 0, c.esp_invert_team ? 1 : 0,
                 c.threat_dist_m, c.max_dist);
    std::fprintf(f, "crosshair_fov=%d\ncrosshair_type=%d\nfov_radius=%.1f\n",
                 c.crosshair_fov ? 1 : 0, c.crosshair_type, c.fov_radius);
    std::fprintf(f, "aim_touch_only=%d\naim_right_only=%d\naim_vis_only=%d\naim_target_bone=%d\naim_smooth=%.2f\nrecoil_reduce=%.2f\n",
                 c.aim_touch_only ? 1 : 0, c.aim_right_only ? 1 : 0, c.aim_vis_only ? 1 : 0,
                 c.aim_target_bone, c.aim_smooth, c.recoil_reduce);
    std::fprintf(f, "sa_vis_only=%d\nsa_gate_mode=%d\nsa_bone=%d\nsa_fov=%.1f\nsa_max_deg=%.1f\n",
                 c.sa_vis_only ? 1 : 0, c.sa_gate_mode, c.sa_target_bone,
                 c.sa_fov_radius, c.sa_max_deg);
    std::fprintf(f, "radar_enabled=%d\nradar_rotate=%d\nradar_range=%.1f\nradar_size=%.1f\n",
                 c.radar_enabled ? 1 : 0, c.radar_rotate ? 1 : 0, c.radar_range, c.radar_size);
    std::fclose(f);
    SetToast("Config saved");
}

static void LoadConfigFromFile(OverlayConfig& c) {
    const std::string p_cfg = PathConfigFile();
    std::ifstream f(p_cfg);
    if (!f.is_open()) return;
    std::unordered_map<std::string, std::string> kv;
    std::string line;
    while (std::getline(f, line)) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        kv[line.substr(0, eq)] = line.substr(eq + 1);
    }
    auto itv = kv.find("cfg_ver");
    if (itv == kv.end() || std::atoi(itv->second.c_str()) != kConfigVersion) return;
    auto gi = [&](const char* k, int def) { auto i = kv.find(k); return i == kv.end() ? def : std::atoi(i->second.c_str()); };
    auto gf = [&](const char* k, float def) { auto i = kv.find(k); return i == kv.end() ? def : std::strtof(i->second.c_str(), nullptr); };

    c.theme_id = std::clamp(gi("theme_id", c.theme_id), 0, THEME_COUNT - 1);
    c.ui_alpha = std::clamp(gf("ui_alpha", c.ui_alpha), 0.45f, 1.0f);
    c.show_touch_dot = gi("show_touch_dot", 0) != 0;
    c.streamproof = gi("protected_layer", 1) != 0;
    c.pill_mode = std::clamp(gi("pill_mode", 0), 0, 2);
    c.hide_toasts = gi("hide_toasts", 0) != 0;
    c.touch_rot_override = std::clamp(gi("touch_rot", -1), -1, 3);
    c.esp_style = std::clamp(gi("esp_style", 0), 0, 1);
    c.player_col_id = std::clamp(gi("player_col_id", 0), 0, 4);
    c.bot_col_id = std::clamp(gi("bot_col_id", 0), 0, 3);
    c.esp_enabled = gi("esp_enabled", 0) != 0;
    c.esp_box = gi("esp_box", 0) != 0;
    c.esp_box_style = std::clamp(gi("esp_box_style", 0), 0, 1);
    c.esp_filled_box = gi("esp_filled_box", 0) != 0;
    c.esp_skeleton = gi("esp_skeleton", 0) != 0;
    c.esp_skel_mode = std::clamp(gi("esp_skel_mode", 0), 0, 2);
    c.skel_thick = std::clamp(gf("skel_thick", 1.6f), 1.0f, 3.5f);
    c.esp_health = gi("esp_health", 0) != 0;
    c.esp_name = gi("esp_name", 0) != 0;
    c.esp_distance = gi("esp_distance", 0) != 0;
    c.esp_line = gi("esp_line", 0) != 0;
    c.esp_line_target = std::clamp(gi("esp_line_target", 0), 0, 2);
    c.esp_count = gi("esp_count", 0) != 0;
    c.esp_alert = gi("esp_alert", 0) != 0;
    c.esp_threat_warn = gi("esp_threat_warn", 0) != 0;
    c.esp_ffa_all = gi("esp_ffa_all", 0) != 0;
    c.esp_invert_team = gi("esp_invert_team", 0) != 0;
    c.threat_dist_m = std::clamp(gf("threat_dist_m", 25.0f), 8.0f, 80.0f);
    c.max_dist = std::clamp(gf("max_dist", 200.0f), 40.0f, 400.0f);
    c.crosshair_fov = gi("crosshair_fov", 0) != 0;
    c.crosshair_type = std::clamp(gi("crosshair_type", 0), 0, 2);
    c.fov_radius = std::clamp(gf("fov_radius", 85.0f), 35.0f, 320.0f);

    // Strict All-OFF Combat boot (load tuning sliders only, NEVER auto-enable combat writes on boot!)
    c.aim_lock_enabled  = false;
    c.recoil_enabled    = false;
    c.sa_enabled        = false;
    c.skin_enabled      = false;
    c.skin_icon_hook    = false;
    c.aim_touch_only    = gi("aim_touch_only", 1) != 0;
    c.aim_right_only    = gi("aim_right_only", 1) != 0;
    c.aim_vis_only      = gi("aim_vis_only", 1) != 0;
    c.aim_target_bone   = std::clamp(gi("aim_target_bone", 0), 0, 1);
    c.aim_smooth        = std::clamp(gf("aim_smooth", 0.44f), 0.05f, 0.90f);
    c.recoil_reduce     = std::clamp(gf("recoil_reduce", 0.60f), 0.0f, 1.0f);
    c.sa_vis_only       = gi("sa_vis_only", 1) != 0;
    c.sa_gate_mode      = std::clamp(gi("sa_gate_mode", 0), 0, 1);
    c.sa_target_bone    = std::clamp(gi("sa_bone", 0), 0, 1);
    c.sa_fov_radius     = std::clamp(gf("sa_fov", 75.0f), 25.0f, 220.0f);
    c.sa_max_deg        = std::clamp(gf("sa_max_deg", 10.0f), 3.0f, 18.0f);

    c.radar_enabled = gi("radar_enabled", 0) != 0;
    c.radar_rotate  = gi("radar_rotate", 1) != 0;
    c.radar_range   = std::clamp(gf("radar_range", 90.0f), 30.0f, 220.0f);
    c.radar_size    = std::clamp(gf("radar_size", 185.0f), 120.0f, 280.0f);
}

static void ApplyStretchScreenState(bool enable, int preset) {
    if (!enable) {
        if (g_eng.stretch_applied.exchange(false)) {
            g_eng.stretch_active_preset.store(-1);
            std::system(DC_STR("wm size reset >/dev/null 2>&1").c_str());
            SetToast("Screen reset");
        }
        return;
    }
    if (g_eng.stretch_applied.load() && g_eng.stretch_active_preset.load() == preset) return;
    std::string cmd = DC_STR("wm size 1220x1952 >/dev/null 2>&1");
    if (preset == 1) cmd = DC_STR("wm size 1220x1626 >/dev/null 2>&1");
    else if (preset == 2) cmd = DC_STR("wm size 1440x1920 >/dev/null 2>&1");
    std::system(cmd.c_str());
    g_eng.stretch_applied.store(true);
    g_eng.stretch_active_preset.store(preset);
    SetToast("Stretch applied");
}

static void ToggleRootScreenRecord() {
    pid_t cur = g_eng.record_pid.load();
    if (cur > 0) {
        kill(cur, SIGINT);
        int st = 0;
        waitpid(cur, &st, WNOHANG);
        g_eng.record_pid.store(-1);
        SetToast("Recording saved");
        return;
    }
    char out_path[128];
    const std::string rec_fmt = DC_STR("/sdcard/Movies/VID_%ld.mp4");
    std::snprintf(out_path, sizeof(out_path), rec_fmt.c_str(), static_cast<long>(std::time(nullptr)));
    pid_t pid = fork();
    if (pid == 0) {
        execlp("screenrecord", "screenrecord", "--time-limit", "180", out_path, static_cast<char*>(nullptr));
        _exit(127);
    } else if (pid > 0) {
        g_eng.record_pid.store(pid);
        SetToast("Recording started");
    }
}

// =========================================================================
// Touchscreen Evdev Reader Thread
// =========================================================================
static int OpenTouchscreenDevice(int& out_min_x, int& out_max_x, int& out_min_y, int& out_max_y, std::string& out_name) {
    int best_fd = -1;
    int best_score = -1;
    DIR* dir = opendir(DC_STR("/dev/input").c_str());
    if (!dir) return -1;
    struct dirent* de = nullptr;
    const std::string input_prefix = DC_STR("/dev/input/");
    while ((de = readdir(dir)) != nullptr) {
        if (std::strncmp(de->d_name, "event", 5) != 0) continue;
        char path[300];
        std::snprintf(path, sizeof(path), "%s%s", input_prefix.c_str(), de->d_name);
        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        unsigned long ev_bits[(EV_MAX + 31) / 32]{};
        unsigned long abs_bits[(ABS_MAX + 31) / 32]{};
        if (ioctl(fd, EVIOCGBIT(0, sizeof(ev_bits)), ev_bits) < 0 ||
            ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(abs_bits)), abs_bits) < 0) {
            close(fd); continue;
        }
        auto has_bit = [](const unsigned long* bits, int b) {
            return (bits[b / (8 * sizeof(unsigned long))] & (1UL << (b % (8 * sizeof(unsigned long))))) != 0UL;
        };
        if (!has_bit(abs_bits, ABS_MT_POSITION_X) || !has_bit(abs_bits, ABS_MT_POSITION_Y)) {
            close(fd); continue;
        }
        struct input_absinfo ax{}, ay{};
        if (ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &ax) < 0 ||
            ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &ay) < 0 ||
            ax.maximum <= ax.minimum || ay.maximum <= ay.minimum) {
            close(fd); continue;
        }
        char name[128]{};
        ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name);
        int score = 10;
        std::string nm = name;
        for (char& ch : nm) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        if (nm.find("touch") != std::string::npos || nm.find("fts") != std::string::npos || nm.find("goodix") != std::string::npos) score += 20;
        if (has_bit(abs_bits, ABS_MT_TRACKING_ID)) score += 10;
        if (score > best_score) {
            if (best_fd >= 0) close(best_fd);
            best_fd = fd; best_score = score;
            out_min_x = ax.minimum; out_max_x = ax.maximum;
            out_min_y = ay.minimum; out_max_y = ay.maximum;
            out_name = name[0] ? name : de->d_name;
        } else {
            close(fd);
        }
    }
    closedir(dir);
    return best_fd;
}

static void TouchThreadMain() {
    prctl(PR_SET_NAME, "InputReader", 0, 0, 0);
    int min_x = 0, max_x = 1220, min_y = 0, max_y = 2712;
    std::string dev_name = "not found";
    int fd = OpenTouchscreenDevice(min_x, max_x, min_y, max_y, dev_name);
    { std::lock_guard<std::mutex> lk(g_eng.touch_mtx); g_eng.touch_dev_name = dev_name; }
    if (fd < 0) return;

    struct MtSlot { bool down = false; int x = 0; int y = 0; bool has_pos = false; };
    static constexpr int kMaxSlots = 10;
    MtSlot slots[kMaxSlots]{};
    int cur_slot = 0;
    int active_slot = -1;
    bool active_dirty = false;
    bool pending_lift = false;
    int lift_x = 0, lift_y = 0;

    auto map_and_push = [&](int rx, int ry, bool down) {
        const float nx = std::clamp(static_cast<float>(rx - min_x) / static_cast<float>(std::max(1, max_x - min_x)), 0.0f, 1.0f);
        const float ny = std::clamp(static_cast<float>(ry - min_y) / static_cast<float>(std::max(1, max_y - min_y)), 0.0f, 1.0f);
        const float sw = static_cast<float>(g_eng.screen_w.load(std::memory_order_relaxed));
        const float sh = static_cast<float>(g_eng.screen_h.load(std::memory_order_relaxed));
        int rot = g_eng.display_rot.load(std::memory_order_relaxed);
        const int rot_ov = g_eng.touch_rot_override.load(std::memory_order_relaxed);
        if (rot_ov >= 0 && rot_ov <= 3) rot = rot_ov;
        float sx = nx * sw, sy = ny * sh;
        if (rot == 1) { sx = ny * sw; sy = (1.0f - nx) * sh; }
        else if (rot == 2) { sx = (1.0f - nx) * sw; sy = (1.0f - ny) * sh; }
        else if (rot == 3) { sx = (1.0f - ny) * sw; sy = nx * sh; }
        {
            std::lock_guard<std::mutex> lk(g_eng.touch_mtx);
            if (down && !g_eng.touch_queue.empty() && g_eng.touch_queue.back().down &&
                g_eng.touch_queue.size() >= 2 && g_eng.touch_queue[g_eng.touch_queue.size() - 2].down) {
                g_eng.touch_queue.back().x = sx;
                g_eng.touch_queue.back().y = sy;
            } else if (g_eng.touch_queue.size() < 96) {
                g_eng.touch_queue.push_back(TouchEvent{ sx, sy, down });
            }
            g_eng.touch_active = down;
            g_eng.last_touch_x = sx;
            g_eng.last_touch_y = sy;
        }
        g_eng.touch_dirty.store(true, std::memory_order_release);
    };

    while (g_eng.running.load(std::memory_order_relaxed)) {
        struct pollfd pfd{ fd, POLLIN, 0 };
        if (poll(&pfd, 1, 50) <= 0) continue;
        struct input_event evs[64];
        ssize_t n = read(fd, evs, sizeof(evs));
        if (n <= 0) continue;
        const size_t cnt = static_cast<size_t>(n) / sizeof(struct input_event);
        for (size_t i = 0; i < cnt; ++i) {
            const auto& e = evs[i];
            if (e.type == EV_ABS) {
                if (e.code == ABS_MT_SLOT) {
                    cur_slot = std::clamp(static_cast<int>(e.value), 0, kMaxSlots - 1);
                } else if (e.code == ABS_MT_TRACKING_ID) {
                    if (e.value >= 0) {
                        const bool was_down = slots[cur_slot].down;
                        slots[cur_slot].down = true;
                        if (!was_down || active_slot < 0) {
                            active_slot = cur_slot;
                            active_dirty = true;
                        }
                    } else {
                        slots[cur_slot].down = false;
                        if (cur_slot == active_slot) {
                            pending_lift = true;
                            lift_x = slots[cur_slot].x;
                            lift_y = slots[cur_slot].y;
                            active_slot = -1;
                        }
                    }
                } else if (e.code == ABS_MT_POSITION_X) {
                    slots[cur_slot].x = e.value;
                    slots[cur_slot].has_pos = true;
                    if (cur_slot == active_slot) active_dirty = true;
                } else if (e.code == ABS_MT_POSITION_Y) {
                    slots[cur_slot].y = e.value;
                    slots[cur_slot].has_pos = true;
                    if (cur_slot == active_slot) active_dirty = true;
                }
            } else if (e.type == EV_KEY && e.code == BTN_TOUCH) {
                if (e.value == 0) {
                    if (active_slot >= 0) {
                        pending_lift = true;
                        lift_x = slots[active_slot].x;
                        lift_y = slots[active_slot].y;
                        active_slot = -1;
                    }
                    for (int s = 0; s < kMaxSlots; ++s) slots[s].down = false;
                }
            } else if (e.type == EV_SYN && e.code == SYN_REPORT) {
                if (pending_lift) {
                    pending_lift = false;
                    map_and_push(lift_x, lift_y, false);
                }
                if (active_dirty && active_slot >= 0 && slots[active_slot].down && slots[active_slot].has_pos) {
                    active_dirty = false;
                    map_and_push(slots[active_slot].x, slots[active_slot].y, true);
                }
                // Check ALL active multi-touch fingers so right-thumb aim/fire works WHILE left thumb moves joystick!
                const float sw_cur = static_cast<float>(g_eng.screen_w.load(std::memory_order_relaxed));
                int rot_cur = g_eng.display_rot.load(std::memory_order_relaxed);
                const int rot_ov_cur = g_eng.touch_rot_override.load(std::memory_order_relaxed);
                if (rot_ov_cur >= 0 && rot_ov_cur <= 3) rot_cur = rot_ov_cur;
                bool any_down = false, any_right = false;
                for (int s = 0; s < kMaxSlots; ++s) {
                    if (!slots[s].down || !slots[s].has_pos) continue;
                    any_down = true;
                    const float nx = std::clamp(static_cast<float>(slots[s].x - min_x) / static_cast<float>(std::max(1, max_x - min_x)), 0.0f, 1.0f);
                    const float ny = std::clamp(static_cast<float>(slots[s].y - min_y) / static_cast<float>(std::max(1, max_y - min_y)), 0.0f, 1.0f);
                    float sx = nx * sw_cur;
                    if (rot_cur == 1) sx = ny * sw_cur;
                    else if (rot_cur == 2) sx = (1.0f - nx) * sw_cur;
                    else if (rot_cur == 3) sx = (1.0f - ny) * sw_cur;
                    if (sx >= sw_cur * 0.42f) any_right = true;
                }
                {
                    std::lock_guard<std::mutex> lk(g_eng.touch_mtx);
                    g_eng.touch_active = any_down;
                    g_eng.right_touch_active = any_right;
                }
            }
        }
    }
    close(fd);
}


// =========================================================================
// Critical Ops (Unity 6000.3.29f1 IL2CPP ARM64) Engine Helpers
// =========================================================================
static int32_t FindCopsPidAuto(const RuntimeCopsOffsets& o, std::string& out_pkg) {
    if (!o.target_pkg.empty()) {
        int32_t p = byte_mem::Client::FindPidByPackage(o.target_pkg.c_str());
        if (p > 0) { out_pkg = o.target_pkg; return p; }
    }
    const std::string kPkg = DC_STR("com.criticalforceentertainment.criticalops");
    int32_t p = byte_mem::Client::FindPidByPackage(kPkg.c_str());
    if (p > 0) { out_pkg = kPkg; return p; }
    out_pkg.clear();
    return -1;
}

static uint64_t FindRealModuleBase(int32_t pid, const char* mod_name, uint64_t* out_end = nullptr) {
    if (out_end) *out_end = 0;
    char path[64];
    std::snprintf(path, sizeof(path), "/proc/%d/maps", pid);
    std::ifstream f(path);
    if (!f.is_open()) return 0;

    const std::string target(mod_name);
    uint64_t best_base = 0;
    uint64_t best_end  = 0;
    uint64_t best_span = 0;
    uint64_t cur_base = 0, cur_end = 0;
    bool cur_exec = false;

    auto flush = [&]() {
        if (cur_base != 0 && cur_exec && (cur_end - cur_base) > best_span) {
            best_span = cur_end - cur_base;
            best_base = cur_base;
            best_end  = cur_end;
        }
        cur_base = 0; cur_end = 0; cur_exec = false;
    };

    std::string line;
    while (std::getline(f, line)) {
        const size_t pos = line.find(target);
        if (pos == std::string::npos) continue;
        if (pos > 0 && line[pos - 1] != '/') continue;
        const size_t end_pos = pos + target.size();
        if (end_pos < line.size() && line[end_pos] != ' ' && line[end_pos] != '\t' && line[end_pos] != '\r') continue;

        std::istringstream iss(line);
        std::string rng, perms;
        if (!(iss >> rng >> perms)) continue;
        const size_t dash = rng.find('-');
        if (dash == std::string::npos) continue;
        const uint64_t s = std::strtoull(rng.substr(0, dash).c_str(), nullptr, 16);
        const uint64_t e = std::strtoull(rng.substr(dash + 1).c_str(), nullptr, 16);
        if (cur_base != 0 && (s < cur_end || (s - cur_end) > (64ULL << 20))) flush();
        if (cur_base == 0) cur_base = s;
        if (e > cur_end) cur_end = e;
        if (perms.size() >= 3 && perms[2] == 'x') cur_exec = true;
    }
    flush();
    if (out_end) *out_end = best_end;
    return best_base;
}

static inline bool IsLikelyAnyPtr(uint64_t addr) {
    const uint64_t u = byte_mem::Client::UntagUserPtr(addr);
    return u >= 0x10000000ULL && u < 0x0001000000000000ULL;
}

static uint64_t ResolveIl2CppTypeInfo(const byte_mem::Client& cli, uint64_t il2cpp_base, uint64_t il2cpp_end,
                                      uint64_t slot_rva, uint64_t static_fields_off,
                                      uint64_t& out_static_fields,
                                      uint64_t* out_p1 = nullptr, uint64_t* out_p2 = nullptr,
                                      char out_name[24] = nullptr) {
    out_static_fields = 0;
    if (out_p1) *out_p1 = 0;
    if (out_p2) *out_p2 = 0;
    if (out_name) out_name[0] = '\0';
    if (il2cpp_base == 0 || slot_rva == 0) return 0;

    uint64_t p1 = 0;
    if (!cli.Read<uint64_t>(il2cpp_base + slot_rva, p1)) return 0;
    p1 = byte_mem::Client::UntagUserPtr(p1);
    if (out_p1) *out_p1 = p1;
    if (!byte_mem::Client::IsLikelyUserPtr(p1)) return 0;

    const uint64_t mod_hi = (il2cpp_end > il2cpp_base) ? (il2cpp_end + (64ULL << 20)) : (il2cpp_base + (128ULL << 20));
    const bool p1_in_mod = (p1 >= il2cpp_base && p1 < mod_hi);

    auto check_klass = [&](uint64_t cls, bool allow_structural, uint64_t& sf_out, char name_buf[24]) -> bool {
        sf_out = 0;
        name_buf[0] = '\0';
        if (!byte_mem::Client::IsLikelyUserPtr(cls)) return false;
        if (cls >= il2cpp_base && cls < mod_hi) return false;

        uint64_t img_ptr = 0, name_ptr = 0, sf = 0;
        cli.Read<uint64_t>(cls + 0x00ULL, img_ptr);
        cli.Read<uint64_t>(cls + 0x10ULL, name_ptr);
        cli.Read<uint64_t>(cls + static_fields_off, sf);
        img_ptr  = byte_mem::Client::UntagUserPtr(img_ptr);
        name_ptr = byte_mem::Client::UntagUserPtr(name_ptr);
        sf       = byte_mem::Client::UntagUserPtr(sf);
        if (byte_mem::Client::IsLikelyUserPtr(sf)) sf_out = sf;

        if (IsLikelyAnyPtr(name_ptr)) {
            char nb[24]{};
            if (cli.ReadRaw(name_ptr, nb, 23)) {
                nb[23] = '\0';
                if (nb[0] >= 0x21 && nb[0] <= 0x7E && nb[1] >= 0x20 && nb[1] <= 0x7E) {
                    int n = 0;
                    while (n < 23 && nb[n] >= 0x20 && nb[n] <= 0x7E) { name_buf[n] = nb[n]; ++n; }
                    name_buf[n] = '\0';
                    return true;
                }
            }
        }
        if (allow_structural && byte_mem::Client::IsLikelyUserPtr(img_ptr) && sf_out != 0) return true;
        return false;
    };

    uint64_t p2 = 0;
    if (cli.Read<uint64_t>(p1, p2)) {
        p2 = byte_mem::Client::UntagUserPtr(p2);
        if (out_p2) *out_p2 = p2;
        uint64_t sf = 0;
        char nb[24]{};
        if (check_klass(p2, p1_in_mod, sf, nb)) {
            out_static_fields = sf;
            if (out_name) std::memcpy(out_name, nb, 24);
            return p2;
        }
    }
    if (!p1_in_mod) {
        uint64_t sf = 0;
        char nb[24]{};
        if (check_klass(p1, true, sf, nb)) {
            out_static_fields = sf;
            if (out_name) std::memcpy(out_name, nb, 24);
            return p1;
        }
    }
    return 0;
}

// Column-major 4x4 matrix multiply: out = A * B (Unity uses column-major: VP = Proj * View)
static void MulMat4ColMajor(const float A[16], const float B[16], float out[16]) {
    float r[16]{};
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            r[col * 4 + row] =
                A[0 * 4 + row] * B[col * 4 + 0] +
                A[1 * 4 + row] * B[col * 4 + 1] +
                A[2 * 4 + row] * B[col * 4 + 2] +
                A[3 * 4 + row] * B[col * 4 + 3];
        }
    }
    std::memcpy(out, r, sizeof(r));
}

static bool IsPlausibleVPMatrix(const float m[16]) {
    float abs_sum = 0.0f;
    int nz = 0;
    for (int i = 0; i < 16; ++i) {
        if (!std::isfinite(m[i]) || std::fabs(m[i]) > 1.0e7f) return false;
        const float a = std::fabs(m[i]);
        abs_sum += a;
        if (a > 1.0e-5f) ++nz;
    }
    if (nz < 6 || abs_sum < 0.5f) return false;
    const float persp = std::fabs(m[3]) + std::fabs(m[7]) + std::fabs(m[11]);
    return persp > 0.05f;
}

static bool SolveCameraWorldPosFromVP(const float m[16], byte_mem::Vec3& out_cam) {
    const double a00 = m[0], a01 = m[4], a02 = m[8],  b0 = -static_cast<double>(m[12]);
    const double a10 = m[1], a11 = m[5], a12 = m[9],  b1 = -static_cast<double>(m[13]);
    const double a20 = m[3], a21 = m[7], a22 = m[11], b2 = -static_cast<double>(m[15]);
    const double det =
        a00 * (a11 * a22 - a12 * a21) -
        a01 * (a10 * a22 - a12 * a20) +
        a02 * (a10 * a21 - a11 * a20);
    if (!std::isfinite(det) || std::fabs(det) < 1e-4) return false;

    const double det_x = b0 * (a11 * a22 - a12 * a21) - a01 * (b1 * a22 - a12 * b2) + a02 * (b1 * a21 - a11 * b2);
    const double det_y = a00 * (b1 * a22 - a12 * b2) - b0 * (a10 * a22 - a12 * a20) + a02 * (a10 * b2 - b1 * a20);
    const double det_z = a00 * (a11 * b2 - b1 * a21) - a01 * (a10 * b2 - b1 * a20) + b0 * (a10 * a21 - a11 * a20);

    byte_mem::Vec3 cam{
        static_cast<float>(det_x / det),
        static_cast<float>(det_y / det),
        static_cast<float>(det_z / det)
    };
    if (!IsPlausibleWorldCoord(cam)) return false;
    out_cam = cam;
    return true;
}

static bool WorldToScreenVP(const float m[16], const byte_mem::Vec3& p, float sw, float sh,
                            float& out_x, float& out_y, float* out_w = nullptr) {
    const float cx = p.x * m[0] + p.y * m[4] + p.z * m[8]  + m[12];
    const float cy = p.x * m[1] + p.y * m[5] + p.z * m[9]  + m[13];
    const float cw = p.x * m[3] + p.y * m[7] + p.z * m[11] + m[15];
    if (out_w) *out_w = cw;
    if (!std::isfinite(cw) || cw < 0.05f) return false;
    const float inv_w = 1.0f / cw;
    const float ndc_x = cx * inv_w;
    const float ndc_y = cy * inv_w;
    if (!std::isfinite(ndc_x) || !std::isfinite(ndc_y)) return false;
    out_x = (ndc_x + 1.0f) * 0.5f * sw;
    out_y = (1.0f - ndc_y) * 0.5f * sh;
    return true;
}

struct CamBasis3D {
    bool valid = false;
    byte_mem::Vec3 right{1.0f, 0.0f, 0.0f};
    byte_mem::Vec3 up{0.0f, 1.0f, 0.0f};
    byte_mem::Vec3 fwd{0.0f, 0.0f, 1.0f};
    byte_mem::Vec3 pos{};
};

static bool ExtractBasisFromUnityW2C(const float m[16], CamBasis3D& out) {
    out = {};
    const byte_mem::Vec3 r{  m[0],  m[4],  m[8]  };
    const byte_mem::Vec3 u{  m[1],  m[5],  m[9]  };
    const byte_mem::Vec3 f{ -m[2], -m[6], -m[10] };
    const float rl = std::sqrt(r.x*r.x + r.y*r.y + r.z*r.z);
    const float ul = std::sqrt(u.x*u.x + u.y*u.y + u.z*u.z);
    const float fl = std::sqrt(f.x*f.x + f.y*f.y + f.z*f.z);
    if (!std::isfinite(rl) || !std::isfinite(ul) || !std::isfinite(fl)) return false;
    if (rl < 0.85f || rl > 1.15f || ul < 0.85f || ul > 1.15f || fl < 0.85f || fl > 1.15f) return false;
    const float tx = m[12], ty = m[13], tz = m[14];
    if (!std::isfinite(tx) || !std::isfinite(ty) || !std::isfinite(tz)) return false;
    byte_mem::Vec3 p{
        -(r.x * tx + u.x * ty - f.x * tz),
        -(r.y * tx + u.y * ty - f.y * tz),
        -(r.z * tx + u.z * ty - f.z * tz)
    };
    if (!IsPlausibleWorldCoord(p)) return false;
    out.right = byte_mem::Vec3{ r.x / rl, r.y / rl, r.z / rl };
    out.up    = byte_mem::Vec3{ u.x / ul, u.y / ul, u.z / ul };
    out.fwd   = byte_mem::Vec3{ f.x / fl, f.y / fl, f.z / fl };
    out.pos   = p;
    out.valid = true;
    return true;
}

static bool ReadNativeCameraVP(const byte_mem::Client& cli, uint64_t native_cam,
                               uint64_t w2c_off, uint64_t proj_off, uint64_t prev_vp_off,
                               float out_vp[16], int& out_src, CamBasis3D* out_basis = nullptr) {
    if (out_basis) out_basis->valid = false;
    if (!byte_mem::Client::IsLikelyUserPtr(native_cam)) return false;
    float w2c[16]{}, proj[16]{};
    bool got_mats = false;
    if (proj_off == w2c_off + sizeof(w2c)) {
        float packed[32]{};
        if (cli.ReadRaw(native_cam + w2c_off, packed, sizeof(packed))) {
            std::memcpy(w2c,  packed,      sizeof(w2c));
            std::memcpy(proj, packed + 16, sizeof(proj));
            got_mats = true;
        }
    } else {
        got_mats = cli.ReadRaw(native_cam + w2c_off, w2c, sizeof(w2c)) &&
                   cli.ReadRaw(native_cam + proj_off, proj, sizeof(proj));
    }
    if (got_mats) {
        float vp[16]{};
        MulMat4ColMajor(proj, w2c, vp);
        if (IsPlausibleVPMatrix(vp)) {
            std::memcpy(out_vp, vp, sizeof(vp));
            out_src = 1;
            if (out_basis) ExtractBasisFromUnityW2C(w2c, *out_basis);
            return true;
        }
    }
    float pvp[16]{};
    if (prev_vp_off != 0 && cli.ReadRaw(native_cam + prev_vp_off, pvp, sizeof(pvp)) && IsPlausibleVPMatrix(pvp)) {
        std::memcpy(out_vp, pvp, sizeof(pvp));
        out_src = 2;
        return true;
    }
    return false;
}

// Unity 6000.3.29f1 TransformAccessReadOnly external position reconstructor (Stage 9 verified)
static bool ReadUnity6000TransformPos(const byte_mem::Client& cli, uint64_t managed_tr,
                                      const RuntimeCopsOffsets& co, byte_mem::Vec3& out_pos) {
    managed_tr = byte_mem::Client::UntagUserPtr(managed_tr);
    if (!byte_mem::Client::IsLikelyUserPtr(managed_tr)) return false;
    uint64_t native_tr = 0;
    if (!cli.Read<uint64_t>(managed_tr + 0x10ULL, native_tr)) return false;
    native_tr = byte_mem::Client::UntagUserPtr(native_tr);
    if (!byte_mem::Client::IsLikelyUserPtr(native_tr)) return false;

    struct TrAccessPair { uint64_t tr_data; int32_t index; int32_t pad; } tap{};
    if (!cli.ReadRaw(native_tr + co.tr_access_off, &tap, sizeof(tap))) return false;
    const uint64_t tr_data = byte_mem::Client::UntagUserPtr(tap.tr_data);
    const int32_t index = tap.index;
    if (!byte_mem::Client::IsLikelyUserPtr(tr_data) || index < 0 || index > 65535) return false;

    uint64_t p_matrices = 0, p_indices = 0;
    if (co.tr_indices_off == co.tr_matrices_off + 8U) {
        uint64_t pair[2]{};
        if (!cli.ReadRaw(tr_data + co.tr_matrices_off, pair, sizeof(pair))) return false;
        p_matrices = byte_mem::Client::UntagUserPtr(pair[0]);
        p_indices  = byte_mem::Client::UntagUserPtr(pair[1]);
    } else {
        if (!cli.Read<uint64_t>(tr_data + co.tr_matrices_off, p_matrices)) return false;
        if (!cli.Read<uint64_t>(tr_data + co.tr_indices_off, p_indices)) return false;
        p_matrices = byte_mem::Client::UntagUserPtr(p_matrices);
        p_indices  = byte_mem::Client::UntagUserPtr(p_indices);
    }
    if (!byte_mem::Client::IsLikelyUserPtr(p_matrices) || !byte_mem::Client::IsLikelyUserPtr(p_indices)) return false;

    byte_mem::UnityMatrix34 cur_mat{};
    if (!cli.ReadRaw(p_matrices + static_cast<uint64_t>(index) * co.tr_matrix_stride, &cur_mat, sizeof(cur_mat))) return false;
    byte_mem::Vec3 result{ cur_mat.vec0.x, cur_mat.vec0.y, cur_mat.vec0.z };
    int32_t parent_idx = -1;
    if (!cli.Read<int32_t>(p_indices + static_cast<uint64_t>(index) * sizeof(int32_t), parent_idx)) return false;

    int hops = 0;
    while (parent_idx >= 0 && parent_idx < 65536 && hops < 64) {
        byte_mem::UnityMatrix34 pm{};
        if (!cli.ReadRaw(p_matrices + static_cast<uint64_t>(parent_idx) * co.tr_matrix_stride, &pm, sizeof(pm))) return false;
        const float sx = result.x * pm.vec2.x;
        const float sy = result.y * pm.vec2.y;
        const float sz = result.z * pm.vec2.z;
        const float qx = pm.vec1.x, qy = pm.vec1.y, qz = pm.vec1.z, qw = pm.vec1.w;
        const float tx = 2.0f * (qy * sz - qz * sy);
        const float ty = 2.0f * (qz * sx - qx * sz);
        const float tz = 2.0f * (qx * sy - qy * sx);
        result.x = pm.vec0.x + sx + qw * tx + (qy * tz - qz * ty);
        result.y = pm.vec0.y + sy + qw * ty + (qz * tx - qx * tz);
        result.z = pm.vec0.z + sz + qw * tz + (qx * ty - qy * tx);
        int32_t next_idx = -1;
        if (!cli.Read<int32_t>(p_indices + static_cast<uint64_t>(parent_idx) * sizeof(int32_t), next_idx)) return false;
        if (next_idx == parent_idx) break;
        parent_idx = next_idx;
        ++hops;
    }
    if (!IsPlausibleWorldCoord(result)) return false;
    out_pos = result;
    return true;
}

// =========================================================================
// Runtime ARM64 Getter Decoder (100% RO, zero writes):
//   Reads Critical Ops's own GetStateStruct (0x1E3C9F4 -> 0x1df2598) and
//   GetTeamOrId (0x1E3CF14 -> 0x1d9cbbc -> 0x21450d0) directly from libil2cpp.so
//   so CharState HP/Alive and PInfo->Team chain work without guessing!
// =========================================================================
struct CopsRuntimeIl2CppChain {
    bool initialized = false;
    uint64_t mod_base = 0;
    uint64_t state_helper_rva = 0;
    uint32_t state_helper_offs[3]{};
    int state_helper_cnt = 0;
    uint64_t team_pinfo_getter_rva = 0;
    uint64_t team_wrapper_read_rva = 0;
    uint32_t team_pinfo_offs[3]{};
    int team_pinfo_cnt = 0;
    // Live Delegate getter decoded from *(tw + 0x10) -> method_ptr (+0x10)
    bool del_init = false;
    uint64_t del_fn_va = 0;
    uint32_t del_ldr_offs[3]{};
    int del_ldr_cnt = 0;
    uint32_t del_val_off = 0;
    int del_val_size = 0; // 1=ldrb, 4=ldr w, 8=ldr x
    std::string del_diag;
    std::string diag_str;

    static bool DecodeLdrImm64(uint32_t w, uint32_t& rt, uint32_t& rn, uint32_t& imm) {
        if ((w & 0xFFC00000U) != 0xF9400000U) return false;
        rt = w & 0x1FU;
        rn = (w >> 5) & 0x1FU;
        imm = ((w >> 10) & 0xFFFU) * 8U;
        return true;
    }

    static bool DecodeBL(uint32_t w, uint64_t pc_rva, uint64_t& out_target) {
        if ((w & 0xFC000000U) != 0x94000000U && (w & 0xFC000000U) != 0x14000000U) return false;
        int32_t imm26 = static_cast<int32_t>(w & 0x03FFFFFFU);
        if (imm26 & 0x02000000) imm26 |= static_cast<int32_t>(0xFC000000U);
        out_target = static_cast<uint64_t>(static_cast<int64_t>(pc_rva) + static_cast<int64_t>(imm26) * 4LL);
        return true;
    }

    static bool ReadCodeRaw(const byte_mem::Client& cli, uint64_t va, void* out_buf, uint32_t sz) {
        return cli.ReadRaw(va, out_buf, sz) || cli.ReadTextPatch(va, out_buf, sz);
    }

    static int ExtractSimpleLdrChain(const byte_mem::Client& cli, uint64_t base, uint64_t fn_rva,
                                     uint32_t out_offs[3], std::string& hex_out) {
        if (base == 0 || fn_rva == 0) return 0;
        uint32_t ins[40]{};
        if (!ReadCodeRaw(cli, base + fn_rva, ins, sizeof(ins))) return 0;
        char b[24];
        for (int i = 0; i < 24; ++i) {
            std::snprintf(b, sizeof(b), "%s%08X", i ? " " : "", ins[i]);
            hex_out += b;
        }
        int cnt = 0;
        uint32_t cur_reg = 0; // x0 (this*)
        for (int i = 0; i < 36 && cnt < 3; ++i) {
            const uint32_t w = ins[i];
            if (w == 0xD65F03C0U) break; // RET
            // Track MOV Xd, Xm (ORR Xd, XZR, Xm)
            if ((w & 0xFFE0FFE0U) == 0xAA0003E0U) {
                const uint32_t rd = w & 0x1FU, rm = (w >> 16) & 0x1FU;
                if (rm == cur_reg && rd != 31) { cur_reg = rd; continue; }
            }
            // Skip ADRP loads targeting global metadata tables (don't clobber cur_reg)
            uint32_t rt = 0, rn = 0, imm = 0;
            if (DecodeLdrImm64(w, rt, rn, imm) && rn == cur_reg && imm >= 0x10U && imm <= 0x240U) {
                out_offs[cnt++] = imm;
                cur_reg = rt;
            }
        }
        return cnt;
    }

    void EnsureInit(const byte_mem::Client& cli, uint64_t il2cpp_base) {
        if (initialized && mod_base == il2cpp_base) return;
        initialized = true;
        mod_base = il2cpp_base;
        state_helper_rva = 0;
        team_pinfo_getter_rva = 0;
        team_wrapper_read_rva = 0;
        state_helper_cnt = 0;
        team_pinfo_cnt = 0;
        del_init = false;
        del_fn_va = 0;
        del_ldr_cnt = 0;
        del_val_off = 0;
        del_val_size = 0;
        del_diag.clear();
        diag_str.clear();
        if (il2cpp_base == 0) return;

        // 1) Decode GetStateStruct (0x1E3C9F4) -> BL after ldr x0, [x19, #0x68]
        uint32_t gs[28]{};
        if (ReadCodeRaw(cli, il2cpp_base + 0x01E3C9F4ULL, gs, sizeof(gs))) {
            for (int i = 0; i < 24; ++i) {
                uint32_t rt = 0, rn = 0, imm = 0;
                if (DecodeLdrImm64(gs[i], rt, rn, imm) && rt == 0 && rn == 19 && imm == 0x68U) {
                    for (int k = 1; k <= 4 && i + k < 28; ++k) {
                        uint64_t tgt = 0;
                        if (DecodeBL(gs[i + k], 0x01E3C9F4ULL + static_cast<uint64_t>(i + k) * 4ULL, tgt)) {
                            state_helper_rva = tgt;
                            break;
                        }
                    }
                    break;
                }
            }
        }

        // 2) Decode GetTeamOrId (0x1E3CF14) -> BL after ldr x0, [x19, #0x138] + wrapper reader BL
        uint32_t gt[64]{};
        if (ReadCodeRaw(cli, il2cpp_base + 0x01E3CF14ULL, gt, sizeof(gt))) {
            for (int i = 0; i < 56; ++i) {
                uint32_t rt = 0, rn = 0, imm = 0;
                if (DecodeLdrImm64(gt[i], rt, rn, imm) && rt == 0 && rn == 19 && imm == 0x138U) {
                    for (int k = 1; k <= 5 && i + k < 64; ++k) {
                        uint64_t tgt = 0;
                        if (DecodeBL(gt[i + k], 0x01E3CF14ULL + static_cast<uint64_t>(i + k) * 4ULL, tgt)) {
                            team_pinfo_getter_rva = tgt;
                            for (int m = k + 1; m <= k + 12 && i + m < 64; ++m) {
                                uint64_t tgt2 = 0;
                                if (DecodeBL(gt[i + m], 0x01E3CF14ULL + static_cast<uint64_t>(i + m) * 4ULL, tgt2)) {
                                    team_wrapper_read_rva = tgt2;
                                    break;
                                }
                            }
                            break;
                        }
                    }
                    break;
                }
            }
        }

        std::string h_st, h_tp, h_wr;
        if (state_helper_rva)
            state_helper_cnt = ExtractSimpleLdrChain(cli, il2cpp_base, state_helper_rva, state_helper_offs, h_st);
        if (team_pinfo_getter_rva)
            team_pinfo_cnt = ExtractSimpleLdrChain(cli, il2cpp_base, team_pinfo_getter_rva, team_pinfo_offs, h_tp);
        if (team_wrapper_read_rva) {
            uint32_t dummy[3]{};
            ExtractSimpleLdrChain(cli, il2cpp_base, team_wrapper_read_rva, dummy, h_wr);
        }

        char buf[160];
        std::snprintf(buf, sizeof(buf), "stFn=0x%llX(%d) tpFn=0x%llX(%d) wrFn=0x%llX",
                      static_cast<unsigned long long>(state_helper_rva), state_helper_cnt,
                      static_cast<unsigned long long>(team_pinfo_getter_rva), team_pinfo_cnt,
                      static_cast<unsigned long long>(team_wrapper_read_rva));
        diag_str = std::string(buf) + "\n  stHex: " + h_st + "\n  tpHex: " + h_tp + "\n  wrHex: " + h_wr;
    }

    uint64_t FollowChain(const byte_mem::Client& cli, uint64_t start, const uint32_t* offs, int cnt) const {
        if (!byte_mem::Client::IsLikelyUserPtr(start) || cnt <= 0) return 0;
        uint64_t cur = start;
        for (int i = 0; i < cnt; ++i) {
            uint64_t nxt = 0;
            if (!cli.Read<uint64_t>(cur + offs[i], nxt)) return 0;
            nxt = byte_mem::Client::UntagUserPtr(nxt);
            if (!byte_mem::Client::IsLikelyUserPtr(nxt)) return 0;
            cur = nxt;
        }
        return cur;
    }

    uint64_t FollowStateHelper(const byte_mem::Client& cli, uint64_t mref) const {
        const uint64_t res = FollowChain(cli, mref, state_helper_offs, state_helper_cnt);
        return res ? res : mref;
    }

    uint64_t FollowTeamGetter(const byte_mem::Client& cli, uint64_t pinfo) const {
        return FollowChain(cli, pinfo, team_pinfo_offs, team_pinfo_cnt);
    }

    // Extract m_target from TeamWrap (+0x10 -> Delegate -> +0x20) and lazily decode Delegate::method_ptr (+0x10)
    uint64_t ResolveTeamDelegateTarget(const byte_mem::Client& cli, uint64_t tw, uint64_t il2cpp_base, uint64_t il2cpp_end) {
        if (!byte_mem::Client::IsLikelyUserPtr(tw)) return 0;
        uint64_t del_obj = 0;
        if (!cli.Read<uint64_t>(tw + 0x10ULL, del_obj)) return 0;
        del_obj = byte_mem::Client::UntagUserPtr(del_obj);
        if (!byte_mem::Client::IsLikelyUserPtr(del_obj)) return 0;

        uint64_t target = 0;
        if (cli.Read<uint64_t>(del_obj + 0x20ULL, target)) {
            target = byte_mem::Client::UntagUserPtr(target);
            if (!byte_mem::Client::IsLikelyUserPtr(target)) target = 0;
        }

        if (!del_init && il2cpp_base != 0) {
            uint64_t fn_va = 0;
            if (cli.Read<uint64_t>(del_obj + 0x10ULL, fn_va)) {
                fn_va = byte_mem::Client::UntagUserPtr(fn_va);
                const uint64_t hi = (il2cpp_end > il2cpp_base) ? il2cpp_end : (il2cpp_base + (128ULL << 20));
                if (fn_va >= il2cpp_base && fn_va < hi) {
                    del_init = true;
                    del_fn_va = fn_va;
                    uint32_t ins[24]{};
                    if (ReadCodeRaw(cli, fn_va, ins, sizeof(ins))) {
                        std::string hx;
                        char hb[24];
                        for (int i = 0; i < 16; ++i) {
                            std::snprintf(hb, sizeof(hb), "%s%08X", i ? " " : "", ins[i]);
                            hx += hb;
                        }
                        // Decode simple getter chain starting from x0 (m_target)
                        uint32_t cur_reg = 0;
                        for (int i = 0; i < 20; ++i) {
                            const uint32_t w = ins[i];
                            if (w == 0xD65F03C0U) break; // RET
                            if ((w & 0xFFE0FFE0U) == 0xAA0003E0U) { // MOV Xd, Xm
                                const uint32_t rd = w & 0x1FU, rm = (w >> 16) & 0x1FU;
                                if (rm == cur_reg && rd != 31) { cur_reg = rd; continue; }
                            }
                            uint32_t rt = 0, rn = 0, imm = 0;
                            if (DecodeLdrImm64(w, rt, rn, imm) && rn == cur_reg && imm >= 0x10U && imm <= 0x200U) {
                                // Check if next insn is RET -> this load IS the return value (ptr64)
                                if (i + 1 < 20 && ins[i + 1] == 0xD65F03C0U && rt == 0) {
                                    del_val_off = imm; del_val_size = 8;
                                    break;
                                }
                                if (del_ldr_cnt < 3) del_ldr_offs[del_ldr_cnt++] = imm;
                                cur_reg = rt;
                                continue;
                            }
                            // LDRB Wt, [Xn, #imm]
                            if ((w & 0xFFC00000U) == 0x39400000U) {
                                rt = w & 0x1FU; rn = (w >> 5) & 0x1FU; imm = (w >> 10) & 0xFFFU;
                                if (rn == cur_reg && imm >= 0x10U && imm <= 0x200U) {
                                    del_val_off = imm; del_val_size = 1;
                                    break;
                                }
                            }
                            // LDR Wt, [Xn, #imm]
                            if ((w & 0xFFC00000U) == 0xB9400000U) {
                                rt = w & 0x1FU; rn = (w >> 5) & 0x1FU; imm = ((w >> 10) & 0xFFFU) * 4U;
                                if (rn == cur_reg && imm >= 0x10U && imm <= 0x200U) {
                                    del_val_off = imm; del_val_size = 4;
                                    break;
                                }
                            }
                        }
                        char db[160];
                        std::snprintf(db, sizeof(db), "delRva=0x%llX hops=%d valOff=0x%X(sz%d)",
                                      static_cast<unsigned long long>(fn_va - il2cpp_base),
                                      del_ldr_cnt, del_val_off, del_val_size);
                        del_diag = std::string(db) + "\n  delHex: " + hx;
                    }
                }
            }
        }
        return target;
    }

    bool ReadExactTeamFromDelegate(const byte_mem::Client& cli, uint64_t tw_target, int64_t& out_team) const {
        if (!del_init || del_val_size == 0 || !byte_mem::Client::IsLikelyUserPtr(tw_target)) return false;
        uint64_t cur = tw_target;
        for (int i = 0; i < del_ldr_cnt; ++i) {
            uint64_t nxt = 0;
            if (!cli.Read<uint64_t>(cur + del_ldr_offs[i], nxt)) return false;
            nxt = byte_mem::Client::UntagUserPtr(nxt);
            if (!byte_mem::Client::IsLikelyUserPtr(nxt)) return false;
            cur = nxt;
        }
        if (del_val_size == 1) {
            uint8_t b = 0;
            if (!cli.Read<uint8_t>(cur + del_val_off, b) || b > 16) return false;
            out_team = static_cast<int64_t>(b);
            return true;
        }
        if (del_val_size == 4) {
            int32_t v = 0;
            if (!cli.Read<int32_t>(cur + del_val_off, v) || v < 0 || v > 16) return false;
            out_team = static_cast<int64_t>(v);
            return true;
        }
        if (del_val_size == 8) {
            uint64_t p = 0;
            if (!cli.Read<uint64_t>(cur + del_val_off, p)) return false;
            p = byte_mem::Client::UntagUserPtr(p);
            if (!byte_mem::Client::IsLikelyUserPtr(p)) return false;
            out_team = static_cast<int64_t>(p);
            return true;
        }
        return false;
    }
};

static bool ReadIl2CppStringAscii(const byte_mem::Client& cli, uint64_t str_ptr, std::string& out_s) {
    str_ptr = byte_mem::Client::UntagUserPtr(str_ptr);
    if (!byte_mem::Client::IsLikelyUserPtr(str_ptr)) return false;
    int32_t len = 0;
    if (!cli.Read<int32_t>(str_ptr + 0x10ULL, len)) return false;
    if (len < 2 || len > 24) return false;
    uint16_t chars[28]{};
    if (!cli.ReadRaw(str_ptr + 0x14ULL, chars, static_cast<uint32_t>(len * 2))) return false;
    std::string s;
    s.reserve(static_cast<size_t>(len));
    int alnum = 0;
    for (int i = 0; i < len; ++i) {
        const uint16_t c = chars[i];
        if (c < 0x20U || c > 0xFFU) return false;
        const char ch = (c <= 0x7EU) ? static_cast<char>(c) : '?';
        if ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9')) ++alnum;
        s.push_back(ch);
    }
    if (alnum < 2) return false;
    if (s.find('/') != std::string::npos || s.find('.') != std::string::npos || s.find('\\') != std::string::npos) return false;
    out_s = std::move(s);
    return true;
}

static bool IsInternalAssetToken(const std::string& raw) {
    std::string lo;
    lo.reserve(raw.size());
    for (char ch : raw) lo.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    static const char* const kSkip[] = {
        "faction", "deagle", "ak47", "ak-47", "m4", "mp7", "mp5", "p90", "aug", "sg551",
        "uratio", "trg", "xd45", "p250", "gsr", "mr96", "dual", "fp6", "super90", "m1887",
        "sa58", "hk417", "ar15", "scar", "vector", "knife", "karambit", "balisong", "kukri",
        "grenade", "flash", "smoke", "breach", "coalition", "default", "character", "glove",
        "weapon", "loadout", "skin", "model", "mesh", "prefab", "animator", "controller"
    };
    for (const char* tok : kSkip) {
        if (lo.find(tok) != std::string::npos) return true;
    }
    return false;
}

static bool ReadPlayerInfoNameDeep(const byte_mem::Client& cli, uint64_t pinfo,
                                   uint64_t pinfo_a8, uint64_t sub0, uint64_t sub1, uint64_t sub2,
                                   std::string& out_name) {
    const uint64_t objs[5] = { pinfo_a8, pinfo, sub0, sub1, sub2 };
    for (uint64_t obj : objs) {
        if (!byte_mem::Client::IsLikelyUserPtr(obj)) continue;
        std::string cand;
        if (ReadIl2CppStringAscii(cli, obj, cand) && !IsInternalAssetToken(cand)) {
            out_name = std::move(cand);
            return true;
        }
        uint64_t ptrs[18]{};
        if (!cli.ReadRaw(obj + 0x10ULL, ptrs, sizeof(ptrs))) continue;
        for (int i = 0; i < 18; ++i) {
            if (ReadIl2CppStringAscii(cli, ptrs[i], cand) && !IsInternalAssetToken(cand)) {
                out_name = std::move(cand);
                return true;
            }
        }
        // One level deeper on sub-objects (skipping weapon/faction asset strings)
        if (obj != pinfo) {
            for (int i = 0; i < 8; ++i) {
                const uint64_t child = byte_mem::Client::UntagUserPtr(ptrs[i]);
                if (!byte_mem::Client::IsLikelyUserPtr(child)) continue;
                uint64_t cptrs[8]{};
                if (!cli.ReadRaw(child + 0x10ULL, cptrs, sizeof(cptrs))) continue;
                for (int k = 0; k < 8; ++k) {
                    if (ReadIl2CppStringAscii(cli, cptrs[k], cand) && !IsInternalAssetToken(cand)) {
                        out_name = std::move(cand);
                        return true;
                    }
                }
            }
        }
    }
    return false;
}

// Unity 6000 Canonical 5-Chain 14-Bone Rig Reader (v4):
//   Extracts ONLY the 5 anatomical chains from the 81-bone Unity hierarchy:
//     1) Spine -> Chest -> Neck -> Head
//     2) L_Thigh -> L_Knee -> L_Foot   &   3) R_Thigh -> R_Knee -> R_Foot
//     4) L_Shoulder -> L_Elbow -> L_Hand & 5) R_Shoulder -> R_Elbow -> R_Hand
//   Eliminates parallel hitbox/twist/holster/finger clutter (<=16 clean segments, never 27!).
//   Also outputs character-local pose signature + facing direction + non-bind-pose flag so
//   occluded (Animator-culled) enemies can be animated smoothly in 3D until they un-cull!
struct RigPoseSummary {
    bool valid = false;
    bool non_bind_pose = false;
    byte_mem::Vec3 facing{0.0f, 0.0f, 1.0f};
    bool has_facing = false;
    // Character-local relative positions of key extremities (for frame-to-frame motion detection)
    byte_mem::Vec3 rel_pts[5]{}; // 0=head, 1=arm0_end, 2=arm1_end, 3=leg0_end, 4=leg1_end
    int rel_cnt = 0;
};

static bool ReadLiveUnity6000RigSkeleton(const byte_mem::Client& cli,
                                         const uint64_t* cand_trs, int cand_cnt,
                                         const RuntimeCopsOffsets& co,
                                         const byte_mem::Vec3& root_ref,
                                         BoneSeg3D out_segs[kMaxSkelSegs], int& out_seg_cnt,
                                         byte_mem::Vec3& out_live_head, bool& out_has_live_head,
                                         float& out_live_feet_y, bool& out_has_live_feet,
                                         int& out_rig_bones, int& out_my_idx, int& out_sub_cnt,
                                         RigPoseSummary* out_pose = nullptr,
                                         std::string* out_diag = nullptr,
                                         byte_mem::Vec3* out_live_root = nullptr,
                                         uint64_t* out_win_tr = nullptr) {
    out_seg_cnt = 0;
    out_has_live_head = false;
    out_has_live_feet = false;
    out_live_feet_y = root_ref.y;
    out_rig_bones = 0;
    out_my_idx = -1;
    out_sub_cnt = 0;
    if (out_pose) *out_pose = RigPoseSummary{};
    if (out_live_root) *out_live_root = root_ref;
    if (out_win_tr) *out_win_tr = 0;

    static constexpr int kWinLen = 128;
    struct Quat4 { float x, y, z, w; };
    auto q_mul = [](const Quat4& a, const Quat4& b) -> Quat4 {
        return Quat4{
            a.w*b.x + a.x*b.w + a.y*b.z - a.z*b.y,
            a.w*b.y - a.x*b.z + a.y*b.w + a.z*b.x,
            a.w*b.z + a.x*b.y - a.y*b.x + a.z*b.w,
            a.w*b.w - a.x*b.x - a.y*b.y - a.z*b.z
        };
    };
    auto q_rot = [](const Quat4& q, const byte_mem::Vec3& v) -> byte_mem::Vec3 {
        const float tx = 2.0f * (q.y * v.z - q.z * v.y);
        const float ty = 2.0f * (q.z * v.x - q.x * v.z);
        const float tz = 2.0f * (q.x * v.y - q.y * v.x);
        return byte_mem::Vec3{
            v.x + q.w * tx + (q.y * tz - q.z * ty),
            v.y + q.w * ty + (q.z * tx - q.x * tz),
            v.z + q.w * tz + (q.x * ty - q.y * tx)
        };
    };
    auto q_inv_rot = [&](const Quat4& q, const byte_mem::Vec3& v) -> byte_mem::Vec3 {
        return q_rot(Quat4{ -q.x, -q.y, -q.z, q.w }, v);
    };

    uint64_t tried_key[16]{};
    int tried_n = 0;

    BoneSeg3D best_segs[kMaxSkelSegs]{};
    int best_seg_cnt = 0, best_bones = 0, best_quality = -1;
    byte_mem::Vec3 best_head{};
    bool best_has_head = false;
    float best_feet_y = root_ref.y;
    bool best_has_feet = false;
    byte_mem::Vec3 best_root = root_ref;
    uint64_t best_win_tr = 0;
    RigPoseSummary best_pose{};

    for (int ci = 0; ci < cand_cnt; ++ci) {
        uint64_t mtr = byte_mem::Client::UntagUserPtr(cand_trs[ci]);
        if (!byte_mem::Client::IsLikelyUserPtr(mtr)) continue;
        uint64_t ntr = 0;
        if (!cli.Read<uint64_t>(mtr + 0x10ULL, ntr)) continue;
        ntr = byte_mem::Client::UntagUserPtr(ntr);
        if (!byte_mem::Client::IsLikelyUserPtr(ntr)) continue;

        struct TrAccessPair { uint64_t tr_data; int32_t index; int32_t pad; } tap{};
        if (!cli.ReadRaw(ntr + co.tr_access_off, &tap, sizeof(tap))) continue;
        const uint64_t tr_data = byte_mem::Client::UntagUserPtr(tap.tr_data);
        const int32_t raw_idx = tap.index;
        if (!byte_mem::Client::IsLikelyUserPtr(tr_data) || raw_idx < 0 || raw_idx > 65535) continue;

        uint64_t p_matrices = 0, p_indices = 0;
        if (co.tr_indices_off == co.tr_matrices_off + 8U) {
            uint64_t pair[2]{};
            if (!cli.ReadRaw(tr_data + co.tr_matrices_off, pair, sizeof(pair))) continue;
            p_matrices = byte_mem::Client::UntagUserPtr(pair[0]);
            p_indices  = byte_mem::Client::UntagUserPtr(pair[1]);
        } else {
            if (!cli.Read<uint64_t>(tr_data + co.tr_matrices_off, p_matrices)) continue;
            if (!cli.Read<uint64_t>(tr_data + co.tr_indices_off, p_indices)) continue;
            p_matrices = byte_mem::Client::UntagUserPtr(p_matrices);
            p_indices  = byte_mem::Client::UntagUserPtr(p_indices);
        }
        if (!byte_mem::Client::IsLikelyUserPtr(p_matrices) || !byte_mem::Client::IsLikelyUserPtr(p_indices)) continue;

        const int32_t my_idx = raw_idx;
        if (out_my_idx < 0) out_my_idx = my_idx;

        const uint64_t key = tr_data ^ (static_cast<uint64_t>(my_idx) * 2654435761ULL);
        bool dup = false;
        for (int t = 0; t < tried_n; ++t) if (tried_key[t] == key) { dup = true; break; }
        if (dup) continue;
        if (tried_n < 16) tried_key[tried_n++] = key;

        // Single 512-byte read (1 syscall instead of 8!), with safe 64B chunked fallback near page boundaries
        int32_t win_p[kWinLen]{};
        int win_n = 0;
        if (cli.ReadRaw(p_indices + static_cast<uint64_t>(my_idx) * sizeof(int32_t), win_p, sizeof(win_p))) {
            for (int j = 0; j < kWinLen; ++j) {
                if (win_p[j] < -1 || win_p[j] > 65535) break;
                win_n = j + 1;
            }
        } else {
            for (int off = 0; off < kWinLen; off += 16) {
                int32_t chunk[16]{};
                if (!cli.ReadRaw(p_indices + static_cast<uint64_t>(my_idx + off) * sizeof(int32_t), chunk, sizeof(chunk))) break;
                bool stop = false;
                for (int j = 0; j < 16; ++j) {
                    const int32_t pv = chunk[j];
                    if (pv < -1 || pv > 65535) { stop = true; break; }
                    win_p[off + j] = pv;
                    win_n = off + j + 1;
                }
                if (stop) break;
            }
        }
        if (win_n < 8) continue;

        bool in_sub[kWinLen]{};
        int depth[kWinLen]{};
        in_sub[0] = true;
        depth[0] = 0;
        int sub_cnt = 1;
        for (int pass = 0; pass < 16; ++pass) {
            bool changed = false;
            for (int j = 1; j < win_n; ++j) {
                if (in_sub[j]) continue;
                const int32_t p = win_p[j];
                if (p >= my_idx && p < my_idx + win_n && in_sub[p - my_idx]) {
                    in_sub[j] = true;
                    depth[j] = depth[p - my_idx] + 1;
                    ++sub_cnt;
                    changed = true;
                }
            }
            if (!changed) break;
        }
        if (sub_cnt > out_sub_cnt) out_sub_cnt = sub_cnt;
        if (sub_cnt < 10 || sub_cnt >= 120) continue;

        int32_t anc_ids[32]{};
        int anc_cnt = 0;
        int32_t cur_anc = win_p[0];
        while (cur_anc >= 0 && cur_anc <= 65535 && anc_cnt < 32) {
            anc_ids[anc_cnt++] = cur_anc;
            int32_t nxt = -1;
            if (!cli.Read<int32_t>(p_indices + static_cast<uint64_t>(cur_anc) * sizeof(int32_t), nxt)) { anc_cnt = -1; break; }
            if (nxt == cur_anc) break;
            cur_anc = nxt;
        }
        if (anc_cnt < 0) continue;

        byte_mem::Vec3 par_pos{0, 0, 0};
        Quat4          par_rot{0, 0, 0, 1};
        byte_mem::Vec3 par_scl{1, 1, 1};
        bool anc_ok = true;
        for (int k = anc_cnt - 1; k >= 0; --k) {
            byte_mem::UnityMatrix34 am{};
            if (!cli.ReadRaw(p_matrices + static_cast<uint64_t>(anc_ids[k]) * co.tr_matrix_stride, &am, sizeof(am))) {
                anc_ok = false; break;
            }
            const byte_mem::Vec3 lp{ am.vec0.x, am.vec0.y, am.vec0.z };
            const Quat4          lq{ am.vec1.x, am.vec1.y, am.vec1.z, am.vec1.w };
            const byte_mem::Vec3 ls{ am.vec2.x, am.vec2.y, am.vec2.z };
            const float ql = std::sqrt(lq.x*lq.x + lq.y*lq.y + lq.z*lq.z + lq.w*lq.w);
            if (!std::isfinite(ql) || ql < 0.5f || ql > 1.5f) { anc_ok = false; break; }
            const byte_mem::Vec3 sc{ lp.x * par_scl.x, lp.y * par_scl.y, lp.z * par_scl.z };
            const byte_mem::Vec3 ro = q_rot(par_rot, sc);
            par_pos = byte_mem::Vec3{ par_pos.x + ro.x, par_pos.y + ro.y, par_pos.z + ro.z };
            Quat4 wr = q_mul(par_rot, Quat4{ lq.x/ql, lq.y/ql, lq.z/ql, lq.w/ql });
            const float wrl = std::sqrt(wr.x*wr.x + wr.y*wr.y + wr.z*wr.z + wr.w*wr.w);
            par_rot = (wrl > 1e-4f) ? Quat4{ wr.x/wrl, wr.y/wrl, wr.z/wrl, wr.w/wrl } : Quat4{0,0,0,1};
            par_scl = byte_mem::Vec3{ par_scl.x * ls.x, par_scl.y * ls.y, par_scl.z * ls.z };
        }
        if (!anc_ok) continue;

        byte_mem::UnityMatrix34 mats[kWinLen]{};
        if (!cli.ReadRaw(p_matrices + static_cast<uint64_t>(my_idx) * co.tr_matrix_stride,
                         mats, static_cast<uint32_t>(win_n * co.tr_matrix_stride))) continue;

        byte_mem::Vec3 wpos[kWinLen]{};
        Quat4          wrot[kWinLen]{};
        byte_mem::Vec3 wscl[kWinLen]{};
        bool           wvalid[kWinLen]{};

        auto apply_node = [&](int j, const byte_mem::Vec3& bp, const Quat4& br, const byte_mem::Vec3& bs) -> bool {
            const auto& m = mats[static_cast<size_t>(j)];
            const byte_mem::Vec3 lp{ m.vec0.x, m.vec0.y, m.vec0.z };
            const Quat4          lq{ m.vec1.x, m.vec1.y, m.vec1.z, m.vec1.w };
            const byte_mem::Vec3 ls{ m.vec2.x, m.vec2.y, m.vec2.z };
            if (!std::isfinite(lp.x) || !std::isfinite(lp.y) || !std::isfinite(lp.z) ||
                !std::isfinite(ls.x) || !std::isfinite(ls.y) || !std::isfinite(ls.z)) return false;
            const float ql = std::sqrt(lq.x*lq.x + lq.y*lq.y + lq.z*lq.z + lq.w*lq.w);
            if (!std::isfinite(ql) || ql < 0.5f || ql > 1.5f) return false;
            const byte_mem::Vec3 sc{ lp.x * bs.x, lp.y * bs.y, lp.z * bs.z };
            const byte_mem::Vec3 ro = q_rot(br, sc);
            wpos[j] = byte_mem::Vec3{ bp.x + ro.x, bp.y + ro.y, bp.z + ro.z };
            Quat4 wr = q_mul(br, Quat4{ lq.x/ql, lq.y/ql, lq.z/ql, lq.w/ql });
            const float wrl = std::sqrt(wr.x*wr.x + wr.y*wr.y + wr.z*wr.z + wr.w*wr.w);
            wrot[j] = (wrl > 1e-4f) ? Quat4{ wr.x/wrl, wr.y/wrl, wr.z/wrl, wr.w/wrl } : Quat4{0,0,0,1};
            wscl[j] = byte_mem::Vec3{ bs.x * ls.x, bs.y * ls.y, bs.z * ls.z };
            wvalid[j] = IsPlausibleWorldCoord(wpos[j]);
            return wvalid[j];
        };

        if (!apply_node(0, par_pos, par_rot, par_scl)) continue;
        for (int pass = 0; pass < 16; ++pass) {
            bool changed = false;
            for (int j = 1; j < win_n; ++j) {
                if (!in_sub[j] || wvalid[j]) continue;
                const int pj = win_p[j] - my_idx;
                if (pj >= 0 && pj < win_n && wvalid[pj]) {
                    if (apply_node(j, wpos[pj], wrot[pj], wscl[pj])) changed = true;
                }
            }
            if (!changed) break;
        }

        // Anchor body box to rig's own root wpos[0] (node 0 is Hips ~ +0.95m above feet on C-OPS!)
        if (Vec3Dist(wpos[0], root_ref) > 2.6f) continue;
        const byte_mem::Vec3 rig_org = wpos[0];

        // Allow -1.35m below rig_org.y so full legs (Thigh -> Knee -> Foot -> Toe) are ALWAYS included!
        auto in_body_box = [&](const byte_mem::Vec3& p) -> bool {
            const float dy = p.y - rig_org.y;
            if (dy < -1.35f || dy > 2.15f) return false;
            const float dh = std::hypot(p.x - rig_org.x, p.z - rig_org.z);
            return dh <= 1.20f;
        };

        // Pass 1: build per-node adjacency & bottom-up subtree stats inside body box
        bool in_box[kWinLen]{};
        int child_cnt[kWinLen]{};
        int desc_cnt[kWinLen]{};
        float sub_min_y[kWinLen]{};
        float sub_max_y[kWinLen]{};
        bool sub_has_head[kWinLen]{};
        float min_feet_y = 1e9f;
        bool got_feet = false;
        int max_depth = 0;

        for (int j = 0; j < win_n; ++j) {
            if (!wvalid[j] || !in_body_box(wpos[j])) continue;
            in_box[j] = true;
            sub_min_y[j] = wpos[j].y;
            sub_max_y[j] = wpos[j].y;
            if (depth[j] > max_depth) max_depth = depth[j];
            if (j > 0) {
                const int pj = win_p[j] - my_idx;
                if (pj >= 0 && pj < win_n && wvalid[pj]) ++child_cnt[pj];
            }
            const float dh = std::hypot(wpos[j].x - rig_org.x, wpos[j].z - rig_org.z);
            if (dh <= 0.75f && wpos[j].y < min_feet_y) {
                min_feet_y = wpos[j].y;
                got_feet = true;
            }
        }

        const float feet_base_y = got_feet ? min_feet_y : std::min(rig_org.y, root_ref.y);
        for (int d = max_depth; d >= 1; --d) {
            for (int j = 1; j < win_n; ++j) {
                if (!in_box[j] || depth[j] != d) continue;
                const int pj = win_p[j] - my_idx;
                if (pj >= 0 && pj < win_n && in_box[pj]) {
                    desc_cnt[pj] += 1 + desc_cnt[j];
                    if (sub_min_y[j] < sub_min_y[pj]) sub_min_y[pj] = sub_min_y[j];
                    if (sub_max_y[j] > sub_max_y[pj]) sub_max_y[pj] = sub_max_y[j];
                }
            }
        }

        // Find Head: tight centerline first (dh <= 0.28m, desc <= 10), then leaning/sprinting fallback (dh <= 0.55m)
        int head_idx = -1;
        float top_head_y = -1e9f;
        for (int pass_h = 0; pass_h < 3 && head_idx < 0; ++pass_h) {
            const float max_dh = (pass_h == 0) ? 0.28f : ((pass_h == 1) ? 0.42f : 0.60f);
            const int max_desc = (pass_h < 2) ? 10 : 120;
            for (int j = 1; j < win_n; ++j) {
                if (!in_box[j] || depth[j] > 12 || desc_cnt[j] > max_desc) continue;
                const float dy = wpos[j].y - feet_base_y;
                const float dh = std::hypot(wpos[j].x - rig_org.x, wpos[j].z - rig_org.z);
                if (dy >= 0.58f && dy <= 1.95f && dh <= max_dh && wpos[j].y > top_head_y) {
                    top_head_y = wpos[j].y;
                    head_idx = j;
                }
            }
        }
        if (head_idx < 0) continue;

        // Propagate sub_has_head up to root
        sub_has_head[head_idx] = true;
        for (int c = head_idx; c > 0; ) {
            const int pj = win_p[c] - my_idx;
            if (pj < 0 || pj >= win_n || !in_box[pj]) break;
            sub_has_head[pj] = true;
            c = pj;
        }

        // Topological Hips Fork finder:
        //   Find the DEEPEST ancestor of head_idx that has >= 2 distinct non-head child branches reaching near the ground!
        //   Works identically whether Pelvis is at y=0.92m OR legs branch off a y=0.00m RootMotion bone!
        int hips_idx = -1;
        int best_hips_depth = -1;
        for (int j = 0; j < win_n; ++j) {
            if (!in_box[j] || !sub_has_head[j] || desc_cnt[j] < 10) continue;
            int leg_kids = 0;
            for (int k = 1; k < win_n; ++k) {
                if (!in_box[k] || (win_p[k] - my_idx) != j || sub_has_head[k]) continue;
                if (desc_cnt[k] >= 1 && sub_min_y[k] <= feet_base_y + 0.42f) ++leg_kids;
            }
            if (leg_kids >= 2 && depth[j] > best_hips_depth) {
                best_hips_depth = depth[j];
                hips_idx = j;
            }
        }
        // Fallback if legs are nested 1 hop under a Pelvis wrapper: allow deepest node with >=1 ground-reaching child
        if (hips_idx < 0) {
            for (int j = 0; j < win_n; ++j) {
                if (!in_box[j] || !sub_has_head[j] || desc_cnt[j] < 10) continue;
                int leg_kids = 0;
                for (int k = 1; k < win_n; ++k) {
                    if (!in_box[k] || (win_p[k] - my_idx) != j || sub_has_head[k]) continue;
                    if (desc_cnt[k] >= 2 && sub_min_y[k] <= feet_base_y + 0.42f) ++leg_kids;
                }
                if (leg_kids >= 1 && depth[j] > best_hips_depth) {
                    best_hips_depth = depth[j];
                    hips_idx = j;
                }
            }
        }

        if (out_diag && out_diag->empty() && sub_cnt >= 40) {
            char hdr[160];
            std::snprintf(hdr, sizeof(hdr), "idx=%d sub=%d orgY=%.2f fY=%.2f hd=%d(y%.2f) hp=%d(d%d,y%.2f) ",
                          my_idx, sub_cnt, rig_org.y, feet_base_y, head_idx, wpos[head_idx].y,
                          hips_idx, hips_idx >= 0 ? depth[hips_idx] : -1,
                          hips_idx >= 0 ? wpos[hips_idx].y : -9.0f);
            *out_diag = hdr;
            int shown = 0;
            for (int j = 0; j < win_n && shown < 12; ++j) {
                if (!in_box[j] || (desc_cnt[j] < 2 && j != head_idx)) continue;
                char nb[48];
                std::snprintf(nb, sizeof(nb), "[%d:p%d:y%.2f:c%d:d%d]",
                              j, (j == 0 ? -1 : win_p[j] - my_idx), wpos[j].y - feet_base_y,
                              child_cnt[j], desc_cnt[j]);
                *out_diag += nb;
                ++shown;
            }
            if (hips_idx >= 0) {
                *out_diag += " hipsKids=";
                for (int j = 1; j < win_n; ++j) {
                    if (!in_box[j] || (win_p[j] - my_idx) != hips_idx) continue;
                    char kb[48];
                    std::snprintf(kb, sizeof(kb), "[%d:y%.2f:m%.2f:d%d]",
                                  j, wpos[j].y - feet_base_y, sub_min_y[j] - feet_base_y, desc_cnt[j]);
                    *out_diag += kb;
                }
            }
        }
        if (hips_idx < 0) continue;

        // Collect spine child and leg candidates off hips_idx (unwrapping a single LowerBody wrapper if legs share one)
        int spine_child = -1;
        struct LegCand { int idx; float min_y; int desc; };
        LegCand leg_cands[12]{};
        int leg_cand_n = 0;

        for (int j = 1; j < win_n; ++j) {
            if (!in_box[j] || (win_p[j] - my_idx) != hips_idx) continue;
            if (sub_has_head[j]) {
                if (spine_child < 0 || desc_cnt[j] > desc_cnt[spine_child]) spine_child = j;
            } else if (sub_min_y[j] <= feet_base_y + 0.42f && desc_cnt[j] >= 1) {
                if (leg_cand_n < 12) leg_cands[leg_cand_n++] = LegCand{ j, sub_min_y[j], desc_cnt[j] };
            }
        }
        // If only 1 non-head branch reaches the ground, check if THAT node splits into Left & Right legs!
        if (leg_cand_n == 1) {
            const int wrap = leg_cands[0].idx;
            LegCand sub_legs[8]{};
            int sub_leg_n = 0;
            for (int j = 1; j < win_n; ++j) {
                if (!in_box[j] || (win_p[j] - my_idx) != wrap) continue;
                if (sub_min_y[j] <= feet_base_y + 0.42f && desc_cnt[j] >= 1) {
                    if (sub_leg_n < 8) sub_legs[sub_leg_n++] = LegCand{ j, sub_min_y[j], desc_cnt[j] };
                }
            }
            if (sub_leg_n >= 2) {
                leg_cand_n = sub_leg_n;
                for (int k = 0; k < sub_leg_n; ++k) leg_cands[k] = sub_legs[k];
            }
        }
        if (spine_child < 0 || leg_cand_n < 2) continue;

        for (int i = 1; i < leg_cand_n; ++i) {
            const LegCand key = leg_cands[i];
            int j = i - 1;
            while (j >= 0) {
                const bool key_before = (std::fabs(key.min_y - leg_cands[j].min_y) > 0.08f)
                                      ? (key.min_y < leg_cands[j].min_y)
                                      : (key.desc > leg_cands[j].desc);
                if (!key_before) break;
                leg_cands[j + 1] = leg_cands[j];
                --j;
            }
            leg_cands[j + 1] = key;
        }

        // Synthesize visual pelvis anchor: if hips_idx itself sits on the ground (y < feet+0.35m),
        // place pelvis_pos cleanly at the midpoint of the two Thigh roots so legs NEVER dip to the floor!
        byte_mem::Vec3 pelvis_pos = wpos[hips_idx];
        if ((pelvis_pos.y - feet_base_y) < 0.35f) {
            const byte_mem::Vec3& lt = wpos[leg_cands[0].idx];
            const byte_mem::Vec3& rt = wpos[leg_cands[1].idx];
            if ((lt.y - feet_base_y) >= 0.35f && (rt.y - feet_base_y) >= 0.35f) {
                pelvis_pos = byte_mem::Vec3{ (lt.x + rt.x) * 0.5f, (lt.y + rt.y) * 0.5f, (lt.z + rt.z) * 0.5f };
            }
        }

        BoneSeg3D cur_segs[kMaxSkelSegs]{};
        int cur_cnt = 0;
        auto push_seg = [&](const byte_mem::Vec3& a, const byte_mem::Vec3& b) {
            const float d = Vec3Dist(a, b);
            if (cur_cnt < kMaxSkelSegs && d >= 0.045f && d <= 0.65f) {
                cur_segs[cur_cnt++] = BoneSeg3D{ a, b };
            }
        };

        // 1) Walk 2 Leg chains (Pelvis -> Thigh -> Knee -> Foot, max 3 segments per leg!)
        byte_mem::Vec3 leg_ends[2]{};
        byte_mem::Vec3 leg_hips[2]{};
        int leg_built = 0;
        for (int li = 0; li < 2; ++li) {
            byte_mem::Vec3 prev_p = pelvis_pos;
            int cur = leg_cands[li].idx;
            leg_hips[leg_built] = wpos[cur];
            int emitted = 0;
            for (int step = 0; step < 6 && cur >= 0 && emitted < 4; ++step) {
                const float d = Vec3Dist(prev_p, wpos[cur]);
                if (d >= 0.060f && d <= 0.60f) {
                    push_seg(prev_p, wpos[cur]);
                    prev_p = wpos[cur];
                    ++emitted;
                }
                leg_ends[leg_built] = wpos[cur];
                if (wpos[cur].y <= feet_base_y + 0.14f && emitted >= 2) break;

                int best_ch = -1;
                float best_sc = -1e9f;
                for (int j = 1; j < win_n; ++j) {
                    if (!in_box[j] || (win_p[j] - my_idx) != cur) continue;
                    const float cd = Vec3Dist(wpos[cur], wpos[j]);
                    if (cd > 0.60f) continue;
                    const float drop = wpos[cur].y - sub_min_y[j];
                    const float sc = drop * 6.0f + std::min(desc_cnt[j], 6) * 0.45f + ((cd >= 0.12f) ? 1.5f : 0.0f);
                    if (sc > best_sc) { best_sc = sc; best_ch = j; }
                }
                cur = best_ch;
            }
            if (emitted >= 2) ++leg_built;
        }

        // 2) Walk single Spine trunk up to Head, recording Arm branch candidates off Chest/UpperSpine
        struct ArmCand { byte_mem::Vec3 attach_p; int root; int desc; float y; };
        ArmCand arm_cands[16]{};
        int arm_cand_n = 0;

        byte_mem::Vec3 sp_prev_p = pelvis_pos;
        int sp_cur = spine_child;
        for (int step = 0; step < 12 && sp_cur >= 0; ++step) {
            const float d = Vec3Dist(sp_prev_p, wpos[sp_cur]);
            if (d >= 0.065f || sp_cur == head_idx) {
                push_seg(sp_prev_p, wpos[sp_cur]);
                sp_prev_p = wpos[sp_cur];
            }
            if (sp_cur == head_idx) break;

            int next_sp = -1;
            for (int j = 1; j < win_n; ++j) {
                if (!in_box[j] || (win_p[j] - my_idx) != sp_cur) continue;
                if (sub_has_head[j]) {
                    if (next_sp < 0 || desc_cnt[j] > desc_cnt[next_sp]) next_sp = j;
                } else if (desc_cnt[j] >= 3 && (wpos[j].y - feet_base_y) >= (pelvis_pos.y - feet_base_y) + 0.12f) {
                    if (arm_cand_n < 16) arm_cands[arm_cand_n++] = ArmCand{ sp_prev_p, j, desc_cnt[j], wpos[j].y };
                }
            }
            sp_cur = next_sp;
        }

        // 3) Pick TOP 2 Arm chains (highest desc_cnt -> LeftArm & RightArm)
        std::sort(arm_cands, arm_cands + arm_cand_n, [](const ArmCand& a, const ArmCand& b) {
            if (a.desc != b.desc) return a.desc > b.desc;
            return a.y > b.y;
        });

        byte_mem::Vec3 arm_ends[2]{};
        int arm_built = 0;
        for (int ai = 0; ai < std::min(arm_cand_n, 2); ++ai) {
            byte_mem::Vec3 prev_p = arm_cands[ai].attach_p;
            int cur  = arm_cands[ai].root;
            int emitted = 0;
            for (int step = 0; step < 7 && cur >= 0 && emitted < 4; ++step) {
                int best_ch = -1;
                float best_sc = -1e9f;
                for (int j = 1; j < win_n; ++j) {
                    if (!in_box[j] || (win_p[j] - my_idx) != cur) continue;
                    const float cd = Vec3Dist(wpos[cur], wpos[j]);
                    if (cd > 0.48f) continue;
                    const float sc = static_cast<float>(desc_cnt[j]) * 3.0f + ((cd >= 0.10f) ? 2.0f : 0.0f);
                    if (sc > best_sc) { best_sc = sc; best_ch = j; }
                }

                // Skip short Clavicle stub so we emit clean Chest -> Shoulder -> Elbow -> Hand!
                const float d = Vec3Dist(prev_p, wpos[cur]);
                const bool is_clavicle_stub = (step == 0 && best_ch >= 0 && d < 0.16f &&
                                               Vec3Dist(prev_p, wpos[best_ch]) <= 0.34f);
                if (!is_clavicle_stub && d >= 0.065f && d <= 0.48f) {
                    push_seg(prev_p, wpos[cur]);
                    prev_p = wpos[cur];
                    ++emitted;
                }
                arm_ends[arm_built] = wpos[cur];
                if (emitted >= 3 && child_cnt[cur] >= 3) break;
                cur = best_ch;
            }
            if (emitted >= 2) ++arm_built;
        }

        // Strict completeness gate: NEVER accept legless/armless stubs (like 8s)! Must have both legs + both arms (>=10 segs)!
        const int quality = leg_built * 25 + arm_built * 25 + cur_cnt;
        if (leg_built == 2 && arm_built == 2 && cur_cnt >= 10 && quality > best_quality) {
            best_quality = quality;
            best_seg_cnt = cur_cnt;
            best_bones = sub_cnt;
            std::memcpy(best_segs, cur_segs, static_cast<size_t>(cur_cnt) * sizeof(BoneSeg3D));
            best_has_head = true;
            best_head = wpos[head_idx];
            best_has_feet = got_feet;
            if (got_feet) best_feet_y = min_feet_y;
            best_root = byte_mem::Vec3{ pelvis_pos.x, feet_base_y, pelvis_pos.z };
            best_win_tr = mtr;

            RigPoseSummary ps{};
            ps.valid = true;
            const Quat4 root_q = wrot[0];
            const byte_mem::Vec3 fwd_w = q_rot(root_q, byte_mem::Vec3{ 0.0f, 0.0f, 1.0f });
            const float fl = std::hypot(fwd_w.x, fwd_w.z);
            if (fl > 0.25f) {
                ps.facing = byte_mem::Vec3{ fwd_w.x / fl, 0.0f, fwd_w.z / fl };
                ps.has_facing = true;
            } else {
                const float sx = leg_hips[1].x - leg_hips[0].x;
                const float sz = leg_hips[1].z - leg_hips[0].z;
                const float sl = std::hypot(sx, sz);
                if (sl > 0.05f) {
                    ps.facing = byte_mem::Vec3{ -sz / sl, 0.0f, sx / sl };
                    ps.has_facing = true;
                }
            }
            auto add_rel = [&](const byte_mem::Vec3& wp) {
                if (ps.rel_cnt < 5) {
                    const byte_mem::Vec3 diff{ wp.x - pelvis_pos.x, wp.y - pelvis_pos.y, wp.z - pelvis_pos.z };
                    ps.rel_pts[ps.rel_cnt++] = q_inv_rot(root_q, diff);
                }
            };
            add_rel(wpos[head_idx]);
            for (int a = 0; a < arm_built; ++a) add_rel(arm_ends[a]);
            for (int l = 0; l < leg_built; ++l) add_rel(leg_ends[l]);

            // Accurate non-bind-pose check: in culled A-pose, hands hang near waist (<= pelvis+0.18m) & feet stay level/close
            const float cur_eye_h = wpos[head_idx].y - feet_base_y;
            bool arms_raised = false;
            for (int a = 0; a < arm_built; ++a) {
                if (arm_ends[a].y > pelvis_pos.y + 0.22f) arms_raised = true;
            }
            const float foot_dy = std::fabs(leg_ends[0].y - leg_ends[1].y);
            const float foot_dh = std::hypot(leg_ends[0].x - leg_ends[1].x, leg_ends[0].z - leg_ends[1].z);
            const bool legs_striding = (foot_dy > 0.08f || foot_dh > 0.44f);
            ps.non_bind_pose = (cur_eye_h < 1.32f) || arms_raised || legs_striding;
            best_pose = ps;
            // Complete 5-chain humanoid found — break immediately instead of scanning 20+ extra candidates!
            break;
        }
    }

    if (best_seg_cnt >= 10) {
        std::memcpy(out_segs, best_segs, static_cast<size_t>(best_seg_cnt) * sizeof(BoneSeg3D));
        out_seg_cnt = best_seg_cnt;
        out_rig_bones = best_bones;
        out_live_head = best_head;
        out_has_live_head = best_has_head;
        out_live_feet_y = best_feet_y;
        out_has_live_feet = best_has_feet;
        if (out_pose) *out_pose = best_pose;
        if (out_live_root) *out_live_root = best_root;
        if (out_win_tr) *out_win_tr = best_win_tr;
        return true;
    }
    return false;
}

// Read live CharStateStruct pointer + HP (+0x88) & Alive (+0xD1) with cached 1-hop auto-probe!
static bool ReadCopsCharStateHpAlive(const byte_mem::Client& cli, const CopsRuntimeIl2CppChain& rt,
                                     uint64_t base_char, int32_t pid,
                                     float& out_hp, bool& out_alive, uint64_t* out_state_ptr = nullptr) {
    if (out_state_ptr) *out_state_ptr = 0;
    struct DictEntry24 { int32_t hash_code; int32_t next; int32_t key; int32_t pad; uint64_t value; };
    uint64_t mref = 0;
    if (!cli.Read<uint64_t>(base_char + 0x68ULL, mref)) return false;
    mref = byte_mem::Client::UntagUserPtr(mref);
    if (!byte_mem::Client::IsLikelyUserPtr(mref)) return false;

    auto try_holder_dict = [&](uint64_t holder, uint64_t dict_off) -> bool {
        if (!byte_mem::Client::IsLikelyUserPtr(holder)) return false;
        uint64_t sdict = 0, earr = 0;
        if (!cli.Read<uint64_t>(holder + dict_off, sdict)) return false;
        sdict = byte_mem::Client::UntagUserPtr(sdict);
        if (!byte_mem::Client::IsLikelyUserPtr(sdict)) return false;

        int32_t arr_len = 0;
        if (!cli.Read<uint64_t>(sdict + 0x18ULL, earr)) return false;
        earr = byte_mem::Client::UntagUserPtr(earr);
        if (!byte_mem::Client::IsLikelyUserPtr(earr)) return false;
        if (!cli.Read<int32_t>(earr + 0x18ULL, arr_len) || arr_len <= 0 || arr_len > 256) return false;

        const int32_t lim = std::min<int32_t>(arr_len, 64);
        DictEntry24 ents[64]{};
        if (!cli.ReadRaw(earr + 0x20ULL, ents, static_cast<uint32_t>(lim * sizeof(DictEntry24)))) return false;
        for (int32_t i = 0; i < lim; ++i) {
            if (ents[i].hash_code < 0 || ents[i].key != pid) continue;
            const uint64_t st = byte_mem::Client::UntagUserPtr(ents[i].value);
            if (!byte_mem::Client::IsLikelyUserPtr(st)) continue;
            // Verify CharState back-pointer (+0x28 == base_char) or plausible object header
            uint64_t back_bc = 0;
            cli.Read<uint64_t>(st + 0x28ULL, back_bc);
            back_bc = byte_mem::Client::UntagUserPtr(back_bc);
            if (back_bc != base_char && !byte_mem::Client::IsLikelyUserPtr(back_bc)) continue;
            if (out_state_ptr) *out_state_ptr = st;
            // +0x88/+0xD1 are NOT health/alive (confirmed on 1.90.2.f3485); keep 100/true until real HP offset is verified from cs dump
            out_hp = 100.0f;
            out_alive = true;
            return true;
        }
        return false;
    };

    static int cached_child_off = -2; // -2=unprobed, -1=direct mref, >=0x10=child offset
    static int cached_dict_off  = 0x48;

    // 1) Fast path: runtime-decoded 0x1df2598 chain
    const uint64_t decoded = rt.FollowStateHelper(cli, mref);
    if (decoded != mref && try_holder_dict(decoded, 0x48ULL)) return true;

    // 2) Fast path: cached auto-probed (child_off, dict_off)
    if (cached_child_off >= -1) {
        uint64_t h = mref;
        if (cached_child_off >= 0x10) {
            uint64_t ch = 0;
            if (cli.Read<uint64_t>(mref + static_cast<uint64_t>(cached_child_off), ch))
                h = byte_mem::Client::UntagUserPtr(ch);
            else
                h = 0;
        }
        if (try_holder_dict(h, static_cast<uint64_t>(cached_dict_off))) return true;
    }

    // 3) Direct mref scan (+0x48 first, then +0x10..+0x78)
    if (try_holder_dict(mref, 0x48ULL)) { cached_child_off = -1; cached_dict_off = 0x48; return true; }
    for (int doff = 0x10; doff <= 0x78; doff += 8) {
        if (doff == 0x48) continue;
        if (try_holder_dict(mref, static_cast<uint64_t>(doff))) {
            cached_child_off = -1; cached_dict_off = doff;
            return true;
        }
    }

    // 4) 1-hop child scan on mref (+0x10..+0x88) -> dict at +0x48 (or +0x10..+0x68)
    uint64_t mptrs[16]{};
    if (cli.ReadRaw(mref + 0x10ULL, mptrs, sizeof(mptrs))) {
        for (int ci = 0; ci < 16; ++ci) {
            const uint64_t ch = byte_mem::Client::UntagUserPtr(mptrs[ci]);
            if (!byte_mem::Client::IsLikelyUserPtr(ch)) continue;
            if (try_holder_dict(ch, 0x48ULL)) {
                cached_child_off = 0x10 + ci * 8; cached_dict_off = 0x48;
                return true;
            }
            for (int doff = 0x10; doff <= 0x68; doff += 8) {
                if (doff == 0x48) continue;
                if (try_holder_dict(ch, static_cast<uint64_t>(doff))) {
                    cached_child_off = 0x10 + ci * 8; cached_dict_off = doff;
                    return true;
                }
            }
        }
    }
    return false;
}

// Strict Invariant TeamAutoDetector v2:
//   - Scans ONLY PlayerInfo sub-objects (Sub0=+0x10, Sub1=+0x18, Sub2=+0x20) + CharStateStruct (NEVER dynamic BaseChar!)
//   - Supports Plain int32, Plain uint8, ACTk ObscuredInt XOR (key^hidden), AND Shared Team* pointer equality!
//   - Requires 30 consecutive frames (~300ms) with ZERO per-player flips before locking!
//   - Permanently blacklists any field that flips mid-life or drops too many players!
struct TeamAutoDetector {
    static constexpr size_t kMaxBufBytes = 0x150;
    uint64_t match_master = 0;
    int32_t cached_local_pid = -1;
    uint64_t last_local_char = 0;

    // Sources: 1=Sub0, 2=Sub1, 3=Sub2, 6=PlayerInfo, 8=PInfo+0xA8, 9=BaseChar, 10=PlayerView, 11=ModelMecanim
    // (CharState is NEVER scanned — confirmed dynamic gameplay bools!)
    int locked_src = 0;
    int locked_off = -1;
    int locked_kind = 0; // 0=int32, 1=byte, 2=obscured_xor, 3=ptr64
    int64_t locked_local_val = -1;
    bool locked_by_spawn = false;

    int cand_src = 0;
    int cand_off = -1;
    int cand_kind = 0;
    int64_t cand_local_val = -1;
    int confirm_hits = 0;
    std::unordered_map<int32_t, int64_t> cand_pid_vals;
    std::unordered_map<uint32_t, bool> blacklist;

    struct SampleObj {
        int32_t pid = -1;
        uint64_t sub0 = 0;
        uint64_t sub1 = 0;
        uint64_t sub2 = 0;
        uint64_t cstate = 0;
        uint64_t team_wrap = 0;
        uint64_t tw_target = 0;
        uint64_t pinfo = 0;
        uint64_t pinfo_a8 = 0;
        uint64_t base_char = 0;
        uint64_t player_view = 0;
        uint64_t model = 0;
        byte_mem::Vec3 pos{};
        bool has_pos = false;
        float dist_to_local = -1.0f;
    };

    static uint32_t MakeKey(int src, int off, int kind) {
        return (static_cast<uint32_t>(src) << 16) | (static_cast<uint32_t>(kind) << 12) | static_cast<uint32_t>(off & 0xFFF);
    }

    static uint64_t PickObj(const SampleObj& s, int src) {
        if (src == 1)  return s.sub0;
        if (src == 2)  return s.sub1;
        if (src == 3)  return s.sub2;
        if (src == 6)  return s.pinfo;
        if (src == 8)  return s.pinfo_a8;
        if (src == 9)  return s.base_char;
        if (src == 10) return s.player_view;
        if (src == 11) return s.model;
        return 0;
    }

    // Strict per-object byte bounds — never over-read past object size
    static int SafeScanLimit(int src) {
        if (src == 8)  return 0x120; // *(pinfo + 0xA8) — confirmed >= 0x108 bytes by tpFn
        if (src == 6)  return 0x110; // PlayerInfo — confirmed >= 0xB0 bytes
        if (src == 9)  return 0x148; // BaseCharacter — confirmed >= 0x170 bytes
        if (src == 10) return 0xA8;  // PlayerView — confirmed >= 0xD0 bytes
        if (src == 11) return 0x90;  // CharacterModelMecanim
        if (src == 3)  return 0x70;  // Sub2
        if (src == 1 || src == 2) return 0x60;
        return 0x40;
    }

    static bool IsOffsetExcluded(int src, int off) {
        if (src == 6 && off >= 0x30 && off < 0x48) return true; // accountId / per-player token
        if (src == 9) {
            if (off >= 0xD0 && off < 0x108) return true; // transforms / live world pos / active bool
            if (off >= 0xB4 && off < 0xBC)  return true; // player_id (+0xB8)
        }
        if (src == 10) {
            if (off >= 0x68 && off < 0x90)  return true; // live pos A/B & inactive_8d/8e
        }
        return false;
    }

    void Reset() {
        match_master = 0;
        cached_local_pid = -1;
        last_local_char = 0;
        locked_src = 0; locked_off = -1; locked_kind = 0; locked_local_val = -1;
        locked_by_spawn = false;
        cand_src = 0; cand_off = -1; cand_kind = 0; cand_local_val = -1;
        confirm_hits = 0;
        cand_pid_vals.clear();
        blacklist.clear();
    }

    void InvalidateAndBlacklistLocked() {
        if (IsLocked()) blacklist[MakeKey(locked_src, locked_off, locked_kind)] = true;
        locked_src = 0; locked_off = -1; locked_kind = 0; locked_local_val = -1;
        locked_by_spawn = false;
        confirm_hits = 0; cand_src = 0;
        cand_pid_vals.clear();
    }

    static bool ExtractFromBuf(const uint8_t* buf, int lim, int off, int kind, int64_t& out_v) {
        if (kind == 0) {
            if (off + 4 > lim) return false;
            int32_t v = 0; std::memcpy(&v, buf + off, 4);
            if (v < 0 || v > 16) return false;
            out_v = v;
            return true;
        }
        if (kind == 1) {
            if (off + 1 > lim) return false;
            const uint8_t b = buf[off];
            if (b > 16) return false;
            out_v = b;
            return true;
        }
        if (kind == 2) {
            if (off + 8 > lim) return false;
            uint32_t k = 0, h = 0;
            std::memcpy(&k, buf + off, 4);
            std::memcpy(&h, buf + off + 4, 4);
            if (k < 0x1000U) return false;
            const int32_t dec = static_cast<int32_t>(k ^ h);
            if (dec < 0 || dec > 16) return false;
            out_v = dec;
            return true;
        }
        if (kind == 3) {
            if (off + 8 > lim) return false;
            uint64_t p = 0; std::memcpy(&p, buf + off, 8);
            p = byte_mem::Client::UntagUserPtr(p);
            if (!byte_mem::Client::IsLikelyUserPtr(p)) return false;
            out_v = static_cast<int64_t>(p);
            return true;
        }
        return false;
    }

    static bool ReadValLive(const byte_mem::Client& cli, uint64_t obj, int off, int kind, int64_t& out_v) {
        if (!byte_mem::Client::IsLikelyUserPtr(obj) || off < 0x10) return false;
        uint8_t tmp[8]{};
        const uint32_t sz = (kind == 1) ? 1U : ((kind == 0) ? 4U : 8U);
        if (!cli.ReadRaw(obj + static_cast<uint64_t>(off), tmp, sz)) return false;
        if (kind == 0) {
            int32_t v = 0; std::memcpy(&v, tmp, 4);
            if (v < 0 || v > 16) return false;
            out_v = v; return true;
        }
        if (kind == 1) {
            if (tmp[0] > 16) return false;
            out_v = tmp[0]; return true;
        }
        if (kind == 2) {
            uint32_t k = 0, h = 0; std::memcpy(&k, tmp, 4); std::memcpy(&h, tmp + 4, 4);
            if (k < 0x1000U) return false;
            const int32_t dec = static_cast<int32_t>(k ^ h);
            if (dec < 0 || dec > 16) return false;
            out_v = dec; return true;
        }
        if (kind == 3) {
            uint64_t p = 0; std::memcpy(&p, tmp, 8);
            p = byte_mem::Client::UntagUserPtr(p);
            if (!byte_mem::Client::IsLikelyUserPtr(p)) return false;
            out_v = static_cast<int64_t>(p); return true;
        }
        return false;
    }

    bool IsLocked() const { return locked_src > 0 && locked_off >= 0x10 && locked_local_val >= 0; }

    bool ReadEntityTeam(const byte_mem::Client& cli, const CopsRuntimeIl2CppChain&, const SampleObj& s,
                        int64_t& out_team, bool& out_same_team) const {
        if (!IsLocked()) return false;
        const uint64_t obj = PickObj(s, locked_src);
        int64_t v = -1;
        if (!ReadValLive(cli, obj, locked_off, locked_kind, v)) return false;
        out_team = v;
        out_same_team = (v == locked_local_val);
        return true;
    }

    // Detect clean round-start spawn separation: >=2 near allies (<=18m) & >=2 far enemies (>=32m, clustered <=24m)
    static bool DetectSpawnSplit(const std::vector<SampleObj>& others,
                                 std::vector<int>& out_labels) {
        // out_labels[i]: 1 = near ally, -1 = far enemy, 0 = ambiguous
        out_labels.assign(others.size(), 0);
        int near_cnt = 0, far_cnt = 0;
        byte_mem::Vec3 far_sum{0, 0, 0};
        for (size_t i = 0; i < others.size(); ++i) {
            if (!others[i].has_pos || others[i].dist_to_local < 0.0f) continue;
            if (others[i].dist_to_local <= 18.0f) {
                out_labels[i] = 1;
                ++near_cnt;
            } else if (others[i].dist_to_local >= 32.0f) {
                out_labels[i] = -1;
                far_sum.x += others[i].pos.x;
                far_sum.y += others[i].pos.y;
                far_sum.z += others[i].pos.z;
                ++far_cnt;
            }
        }
        if (near_cnt < 2 || far_cnt < 2) return false;
        const byte_mem::Vec3 far_ctr{
            far_sum.x / static_cast<float>(far_cnt),
            far_sum.y / static_cast<float>(far_cnt),
            far_sum.z / static_cast<float>(far_cnt)
        };
        int far_clustered = 0;
        for (size_t i = 0; i < others.size(); ++i) {
            if (out_labels[i] != -1) continue;
            if (Vec3Dist(others[i].pos, far_ctr) <= 22.0f) ++far_clustered;
            else out_labels[i] = 0;
        }
        return far_clustered >= 2;
    }

    void Update(const byte_mem::Client& cli, const CopsRuntimeIl2CppChain&,
                uint64_t master_inst, uint64_t cur_local_char,
                const SampleObj& local_s, const std::vector<SampleObj>& others) {
        if (master_inst != 0 && master_inst != match_master) {
            Reset();
            match_master = master_inst;
        }
        if (local_s.pid > 0) cached_local_pid = local_s.pid;
        if (others.size() < 3) return;

        std::vector<int> spawn_lbl;
        const bool has_spawn = DetectSpawnSplit(others, spawn_lbl);

        if (IsLocked()) {
            const uint64_t lobj = PickObj(local_s, locked_src);
            int64_t lv = -1;
            if (cur_local_char != 0 && ReadValLive(cli, lobj, locked_off, locked_kind, lv)) {
                if (cur_local_char == last_local_char && lv != locked_local_val) {
                    InvalidateAndBlacklistLocked();
                    return;
                }
                locked_local_val = lv;
                last_local_char = cur_local_char;
            }
            // Cross-check locked field against clean spawn split!
            if (has_spawn) {
                int mismatches = 0, checked = 0;
                for (size_t i = 0; i < others.size(); ++i) {
                    if (spawn_lbl[i] == 0) continue;
                    int64_t ov = -1;
                    if (!ReadValLive(cli, PickObj(others[i], locked_src), locked_off, locked_kind, ov)) continue;
                    ++checked;
                    const bool want_same = (spawn_lbl[i] == 1);
                    if ((ov == locked_local_val) != want_same) ++mismatches;
                }
                if (checked >= 4 && mismatches > 0) {
                    InvalidateAndBlacklistLocked();
                    // Fall through immediately to re-lock using the spawn split!
                } else {
                    if (checked >= 4) locked_by_spawn = true;
                    return;
                }
            } else {
                int same_c = 0, diff_c = 0;
                for (const auto& o : others) {
                    int64_t ov = -1;
                    if (ReadValLive(cli, PickObj(o, locked_src), locked_off, locked_kind, ov)) {
                        if (ov == locked_local_val) ++same_c; else ++diff_c;
                    }
                }
                if ((same_c + diff_c) >= 5 && (diff_c == 0 || same_c == 0)) {
                    InvalidateAndBlacklistLocked();
                }
                return;
            }
        }

        // Priority scan of stable player/character metadata (NEVER CharState!)
        static constexpr int kSrcOrder[8] = { 8, 6, 9, 10, 11, 3, 1, 2 };
        int best_src = 0, best_off = -1, best_kind = 0, best_score = -1;
        int64_t best_lv = -1;

        for (int src : kSrcOrder) {
            const uint64_t lobj = PickObj(local_s, src);
            if (!byte_mem::Client::IsLikelyUserPtr(lobj)) continue;
            const int lim = SafeScanLimit(src);

            uint8_t lbuf[kMaxBufBytes]{};
            if (!cli.ReadRaw(lobj, lbuf, static_cast<uint32_t>(lim))) continue;

            struct OtherBuf { int32_t pid; int sp_lbl; std::array<uint8_t, kMaxBufBytes> buf; };
            std::vector<OtherBuf> obufs;
            obufs.reserve(others.size());
            for (size_t i = 0; i < others.size(); ++i) {
                const uint64_t oo = PickObj(others[i], src);
                if (!byte_mem::Client::IsLikelyUserPtr(oo)) continue;
                OtherBuf ob{};
                ob.pid = others[i].pid;
                ob.sp_lbl = has_spawn ? spawn_lbl[i] : 0;
                if (cli.ReadRaw(oo, ob.buf.data(), static_cast<uint32_t>(lim))) obufs.push_back(std::move(ob));
            }
            if (obufs.size() < 3) continue;

            auto eval_cand = [&](int off, int kind) {
                if (IsOffsetExcluded(src, off)) return;
                if (blacklist.count(MakeKey(src, off, kind))) return;
                int64_t lv = -1;
                if (!ExtractFromBuf(lbuf, lim, off, kind, lv)) return;

                int same_cnt = 0, diff_cnt = 0;
                int64_t other_val = -1;
                int sp_ok = 0;
                for (const auto& ob : obufs) {
                    int64_t ov = -1;
                    if (!ExtractFromBuf(ob.buf.data(), lim, off, kind, ov)) return;
                    if (ov == lv) {
                        if (has_spawn && ob.sp_lbl == -1) return; // MUST NOT put a far-spawn enemy on local's team!
                        if (has_spawn && ob.sp_lbl == 1) ++sp_ok;
                        ++same_cnt;
                    } else {
                        if (has_spawn && ob.sp_lbl == 1) return;  // MUST NOT put a near-spawn ally on enemy's team!
                        if (other_val < 0) other_val = ov;
                        else if (ov != other_val) return;         // must partition into EXACTLY 2 teams
                        if (has_spawn && ob.sp_lbl == -1) ++sp_ok;
                        ++diff_cnt;
                    }
                }
                if (same_cnt < 1 || diff_cnt < 2 || other_val < 0) return;
                if (has_spawn && sp_ok < 4) return;
                const int imbalance = std::abs((same_cnt + 1) - diff_cnt);
                if (!has_spawn && imbalance > 3) return;

                int kind_bonus = 10;
                if (kind == 0) kind_bonus = 35;      // int32 team enum (e.g. 0/1 or 1/2)
                else if (kind == 2) kind_bonus = 32; // ObscuredInt XOR
                else if (kind == 3) kind_bonus = 28; // shared Team* / Faction* ptr
                else if (kind == 1) kind_bonus = 22; // byte team enum

                int src_bonus = 30;
                if (src == 8)       src_bonus = 85;  // *(pinfo + 0xA8) MatchPlayerData
                else if (src == 6)  src_bonus = 78;  // PlayerInfo
                else if (src == 9)  src_bonus = 70;  // BaseCharacter
                else if (src == 10) src_bonus = 62;  // PlayerView
                else if (src == 11) src_bonus = 55;  // CharacterModelMecanim
                else if (src == 3)  src_bonus = 40;  // Sub2

                const int spawn_bonus = has_spawn ? (120 + sp_ok * 10) : 0;
                const int score = spawn_bonus + src_bonus + kind_bonus + (60 - imbalance * 12);
                if (score > best_score) {
                    best_score = score;
                    best_src = src;
                    best_off = off;
                    best_kind = kind;
                    best_lv = lv;
                }
            };

            for (int off = 0x10; off + 8 <= lim; off += 8) eval_cand(off, 3);
            for (int off = 0x10; off + 8 <= lim; off += 4) eval_cand(off, 2);
            for (int off = 0x10; off + 4 <= lim; off += 4) eval_cand(off, 0);
            for (int off = 0x10; off < lim; ++off)         eval_cand(off, 1);
        }

        if (best_src > 0) {
            const int need_hits = has_spawn ? 4 : 18;
            if (best_src == cand_src && best_off == cand_off && best_kind == cand_kind && best_lv == cand_local_val) {
                bool any_flip = false;
                for (const auto& o : others) {
                    int64_t ov = -1;
                    if (!ReadValLive(cli, PickObj(o, best_src), best_off, best_kind, ov)) continue;
                    auto it = cand_pid_vals.find(o.pid);
                    if (it != cand_pid_vals.end() && it->second != ov) { any_flip = true; break; }
                    cand_pid_vals[o.pid] = ov;
                }
                if (any_flip) {
                    blacklist[MakeKey(best_src, best_off, best_kind)] = true;
                    confirm_hits = 0;
                    cand_src = 0;
                    cand_pid_vals.clear();
                } else if (++confirm_hits >= need_hits) {
                    locked_src = best_src;
                    locked_off = best_off;
                    locked_kind = best_kind;
                    locked_local_val = best_lv;
                    locked_by_spawn = has_spawn;
                    last_local_char = cur_local_char;
                }
            } else {
                cand_src = best_src;
                cand_off = best_off;
                cand_kind = best_kind;
                cand_local_val = best_lv;
                confirm_hits = 1;
                cand_pid_vals.clear();
                for (const auto& o : others) {
                    int64_t ov = -1;
                    if (ReadValLive(cli, PickObj(o, best_src), best_off, best_kind, ov)) cand_pid_vals[o.pid] = ov;
                }
            }
        }
    }
};

static std::string HexDumpU32(const byte_mem::Client& cli, uint64_t obj, int start_off, int count_u32) {
    if (!byte_mem::Client::IsLikelyUserPtr(obj)) return "null";
    uint32_t vals[24]{};
    const int n = std::min(count_u32, 24);
    if (!cli.ReadRaw(obj + static_cast<uint64_t>(start_off), vals, static_cast<uint32_t>(n * 4))) return "read_err";
    std::string out;
    char buf[32];
    for (int i = 0; i < n; ++i) {
        std::snprintf(buf, sizeof(buf), "%s+%X=%X", i ? " " : "", start_off + i * 4, vals[i]);
        out += buf;
    }
    return out;
}

// Build anatomically calibrated 3D humanoid skeleton from live head_center + box_top + feet root
// Calibrated to Critical Ops Unity 6000 standing eye_h=1.47m -> head_center=1.53m, crown=1.69m
static void BuildHumanoidSkeleton3D(const byte_mem::Vec3& head_ctr, const byte_mem::Vec3& box_top,
                                    const byte_mem::Vec3& root, const byte_mem::Vec3& cam_pos,
                                    BoneSeg3D out_segs[kMaxSkelSegs], int& out_cnt) {
    const float h = std::clamp(box_top.y - root.y, 1.05f, 2.05f);
    float fx = cam_pos.x - root.x;
    float fz = cam_pos.z - root.z;
    const float flen = std::sqrt(fx * fx + fz * fz);
    float rx = 1.0f, rz = 0.0f;
    if (flen > 0.05f) { rx = -fz / flen; rz = fx / flen; }

    const float shW = h * 0.130f;
    const float elW = h * 0.155f;
    const float haW = h * 0.135f;
    const float hpW = h * 0.075f;
    const float knW = h * 0.080f;
    const float ftW = h * 0.085f;

    auto pt = [&](float frac_y, float side) -> byte_mem::Vec3 {
        const float bx = root.x + (head_ctr.x - root.x) * frac_y;
        const float bz = root.z + (head_ctr.z - root.z) * frac_y;
        return byte_mem::Vec3{ bx + rx * side, root.y + h * frac_y, bz + rz * side };
    };

    const byte_mem::Vec3 neck  = pt(0.84f, 0.0f);
    const byte_mem::Vec3 chest = pt(0.69f, 0.0f);
    const byte_mem::Vec3 hips  = pt(0.52f, 0.0f);
    const byte_mem::Vec3 lSh   = pt(0.80f, -shW);
    const byte_mem::Vec3 rSh   = pt(0.80f, +shW);
    const byte_mem::Vec3 lEl   = pt(0.64f, -elW);
    const byte_mem::Vec3 rEl   = pt(0.64f, +elW);
    const byte_mem::Vec3 lHa   = pt(0.54f, -haW);
    const byte_mem::Vec3 rHa   = pt(0.54f, +haW);
    const byte_mem::Vec3 lHp   = pt(0.50f, -hpW);
    const byte_mem::Vec3 rHp   = pt(0.50f, +hpW);
    const byte_mem::Vec3 lKn   = pt(0.27f, -knW);
    const byte_mem::Vec3 rKn   = pt(0.27f, +knW);
    const byte_mem::Vec3 lFt   = pt(0.02f, -ftW);
    const byte_mem::Vec3 rFt   = pt(0.02f, +ftW);

    int n = 0;
    auto seg = [&](const byte_mem::Vec3& a, const byte_mem::Vec3& b) {
        if (n < kMaxSkelSegs) out_segs[n++] = BoneSeg3D{ a, b };
    };
    seg(head_ctr, neck);
    seg(neck, chest);
    seg(chest, hips);
    seg(neck, lSh); seg(lSh, lEl); seg(lEl, lHa);
    seg(neck, rSh); seg(rSh, rEl); seg(rEl, rHa);
    seg(hips, lHp); seg(lHp, lKn); seg(lKn, lFt);
    seg(hips, rHp); seg(rHp, rKn); seg(rKn, rFt);
    out_cnt = n;
}

// 3D Velocity-Driven Articulated Tactical Humanoid (used ONLY when Unity culls an occluded enemy's Animator!)
// Animates natural running/walking leg stride + knee bend + tactical weapon-ready arms using real world yaw & velocity!
static void BuildAnimatedHumanoidSkeleton3D(const byte_mem::Vec3& head_ctr, const byte_mem::Vec3& box_top,
                                            const byte_mem::Vec3& root, const byte_mem::Vec3& vel,
                                            float facing_x, float facing_z, bool has_facing,
                                            float stride_phase, float stride_amp,
                                            const byte_mem::Vec3& cam_pos,
                                            BoneSeg3D out_segs[kMaxSkelSegs], int& out_cnt) {
    const float h = std::clamp(box_top.y - root.y, 0.95f, 2.05f);
    const bool crouched = (h < 1.38f);

    // Determine character forward (fx, fz) & right (rx, rz) on XZ plane
    const float hspd = std::hypot(vel.x, vel.z);
    float fx = 0.0f, fz = 1.0f;
    if (hspd > 0.45f) {
        fx = vel.x / hspd;
        fz = vel.z / hspd;
    } else if (has_facing) {
        fx = facing_x;
        fz = facing_z;
    } else {
        const float cx = cam_pos.x - root.x, cz = cam_pos.z - root.z;
        const float cl = std::hypot(cx, cz);
        if (cl > 0.05f) { fx = cx / cl; fz = cz / cl; }
    }
    // Right vector in left-handed Unity XZ: cross(Up(0,1,0), Fwd(fx,0,fz)) = (fz, 0, -fx)
    const float rx = fz, rz = -fx;

    const float shW = h * 0.135f;
    const float hpW = h * 0.082f;
    const float amp = std::clamp(stride_amp, 0.0f, 1.0f);
    const float s   = std::sin(stride_phase);
    const float c   = std::cos(stride_phase);

    // Subtle vertical run bob on hips/torso
    const float bob = std::fabs(s) * 0.035f * amp;

    auto base_pt = [&](float frac_y, float side, float fwd, float dy_extra = 0.0f) -> byte_mem::Vec3 {
        const float bx = root.x + (head_ctr.x - root.x) * frac_y;
        const float bz = root.z + (head_ctr.z - root.z) * frac_y;
        return byte_mem::Vec3{
            bx + rx * side + fx * fwd,
            root.y + h * frac_y + dy_extra,
            bz + rz * side + fz * fwd
        };
    };

    const byte_mem::Vec3 head_p{ head_ctr.x, head_ctr.y + bob * 0.5f, head_ctr.z };
    const byte_mem::Vec3 neck  = base_pt(0.84f, 0.0f, crouched ? 0.06f : 0.02f, bob * 0.6f);
    const byte_mem::Vec3 chest = base_pt(0.69f, 0.0f, crouched ? 0.04f : 0.01f, bob * 0.8f);
    const byte_mem::Vec3 hips  = base_pt(0.51f, 0.0f, crouched ? -0.04f : 0.0f, bob);

    // Tactical weapon-ready arms (distinct shoulders/elbows readable from front, side, and rear)
    const float arm_sway = s * 0.09f * amp;
    const byte_mem::Vec3 lSh = base_pt(0.80f, -shW * 1.08f, 0.01f, bob * 0.7f);
    const byte_mem::Vec3 rSh = base_pt(0.80f, +shW * 1.08f, 0.01f, bob * 0.7f);
    const byte_mem::Vec3 lEl = base_pt(0.63f, -shW * 1.32f, 0.16f - arm_sway, bob * 0.5f);
    const byte_mem::Vec3 rEl = base_pt(0.63f, +shW * 1.32f, 0.14f + arm_sway, bob * 0.5f);
    const byte_mem::Vec3 lHa = base_pt(0.66f, -shW * 0.45f, 0.34f - arm_sway * 0.5f, bob * 0.4f);
    const byte_mem::Vec3 rHa = base_pt(0.65f, +shW * 0.52f, 0.28f + arm_sway * 0.5f, bob * 0.4f);

    // Articulated 3D legs (opposite phase L vs R, knee leads forward, foot lifts during forward swing)
    const float stride_len = (crouched ? 0.24f : 0.38f) * amp;
    const float knee_fwd_base = crouched ? 0.16f : 0.05f;

    const float l_foot_f =  s * stride_len;
    const float r_foot_f = -s * stride_len;
    const float l_foot_y = std::max(0.0f,  c) * 0.14f * amp;
    const float r_foot_y = std::max(0.0f, -c) * 0.14f * amp;
    const float l_knee_f = knee_fwd_base + (l_foot_f * 0.55f) + std::max(0.0f,  c) * 0.14f * amp;
    const float r_knee_f = knee_fwd_base + (r_foot_f * 0.55f) + std::max(0.0f, -c) * 0.14f * amp;

    const byte_mem::Vec3 lHp = base_pt(0.49f, -hpW, crouched ? -0.04f : 0.0f, bob);
    const byte_mem::Vec3 rHp = base_pt(0.49f, +hpW, crouched ? -0.04f : 0.0f, bob);
    const byte_mem::Vec3 lKn = base_pt(0.26f, -hpW * 1.05f, l_knee_f, l_foot_y * 0.45f);
    const byte_mem::Vec3 rKn = base_pt(0.26f, +hpW * 1.05f, r_knee_f, r_foot_y * 0.45f);
    const byte_mem::Vec3 lFt = base_pt(0.02f, -hpW * 1.05f, l_foot_f, l_foot_y);
    const byte_mem::Vec3 rFt = base_pt(0.02f, +hpW * 1.05f, r_foot_f, r_foot_y);

    int n = 0;
    auto seg = [&](const byte_mem::Vec3& a, const byte_mem::Vec3& b) {
        if (n < kMaxSkelSegs) out_segs[n++] = BoneSeg3D{ a, b };
    };
    seg(head_p, neck);
    seg(neck, chest);
    seg(chest, hips);
    seg(neck, lSh); seg(lSh, lEl); seg(lEl, lHa);
    seg(neck, rSh); seg(rSh, rEl); seg(rEl, rHa);
    seg(hips, lHp); seg(lHp, lKn); seg(lKn, lFt);
    seg(hips, rHp); seg(rHp, rKn); seg(rKn, rFt);
    out_cnt = n;
}

static void DumpCopsLiveProbe(const WorldSnapshot& ws, const WorldSnapshot* last_combat = nullptr) {
    const std::string p = PathProbeOut();
    FILE* f = std::fopen(p.c_str(), "wb");
    if (!f) { SetToast("Diag write failed"); return; }
    std::fprintf(f, "=== Live Diagnostic Probe ===\n");
    std::fprintf(f, "PID          : %d (%s)\n", ws.cops_pid, ws.pkg_name.c_str());
    std::fprintf(f, "ReaderMs     : %.2f ms\n", ws.reader_ms);
    std::fprintf(f, "mod_a        : 0x%016llx\n", static_cast<unsigned long long>(ws.il2cpp_base));
    std::fprintf(f, "mod_b        : 0x%016llx\n", static_cast<unsigned long long>(ws.unity_base));
    std::fprintf(f, "MasterGOT    : p1=0x%016llx p2=0x%016llx name='%s'\n",
                 static_cast<unsigned long long>(ws.ms_p1),
                 static_cast<unsigned long long>(ws.ms_p2), ws.ms_name);
    std::fprintf(f, "MasterCls/SF : cls=0x%016llx sf=0x%016llx inst=0x%016llx\n",
                 static_cast<unsigned long long>(ws.ms_klass),
                 static_cast<unsigned long long>(ws.ms_static_fields),
                 static_cast<unsigned long long>(ws.master_inst));
    std::fprintf(f, "CamMgrGOT    : p1=0x%016llx p2=0x%016llx name='%s'\n",
                 static_cast<unsigned long long>(ws.cm_p1),
                 static_cast<unsigned long long>(ws.cm_p2), ws.cm_name);
    std::fprintf(f, "CameraMgr    : cls=0x%016llx inst=0x%016llx sf=0x%016llx\n",
                 static_cast<unsigned long long>(ws.cm_klass),
                 static_cast<unsigned long long>(ws.cam_mgr),
                 static_cast<unsigned long long>(ws.cam_static_fields));
    std::fprintf(f, "NativeCam    : 0x%016llx (vp_src=%d has_vp=%d w2c=%d camYaw=%.2f camPitchUp=%.2f)\n",
                 static_cast<unsigned long long>(ws.native_cam), ws.vp_source, ws.has_vp ? 1 : 0,
                 ws.has_w2c ? 1 : 0, ws.cam_world_yaw, ws.cam_world_pitch_up);
    std::fprintf(f, "CharDictMgr  : 0x%016llx (LocalChar=0x%016llx lvm=%d lcls=0x%llx ecls=0x%llx pid=%d)\n",
                 static_cast<unsigned long long>(ws.char_dict_mgr),
                 static_cast<unsigned long long>(ws.local_char), ws.local_from_lvm ? 1 : 0,
                 static_cast<unsigned long long>(ws.local_char_cls),
                 static_cast<unsigned long long>(ws.enemy_char_cls), ws.local_pid);
    std::fprintf(f, "LookAngles   : curPitch=%.2f curYaw=%.2f cal=%d ySgn=%.0f pSgn=%.0f\n",
                 ws.local_cur_pitch, ws.local_cur_yaw, ws.look_cal_ok ? 1 : 0,
                 ws.look_yaw_sign, ws.look_pitch_sign);
    std::fprintf(f, "Profile INI  : %s (%s)\n", ws.ini_loaded ? "LOADED" : "DEFAULTS", ws.ini_ver.c_str());
    std::fprintf(f, "SilentAim    : %s (drv=%d tgt=%d hits=%u inj=%u)\n",
                 ws.sa_diag.c_str(), ws.drv_has_cow ? 1 : 0, ws.sa_has_tgt ? 1 : 0, ws.sa_hits, ws.sa_injs);
    std::fprintf(f, "SkinChanger  : %s (active=%d catalog=%d tiers=%d swaps=%d 3dPairs=%d cacheFlush=%u iconHits=%u)\n",
                 ws.skin_diag.c_str(), ws.skin_active ? 1 : 0, ws.skin_total_skins, ws.skin_tiered_cnt,
                 ws.skin_swapped_cnt, ws.skin_3d_swapped, ws.skin_cache_flushes, ws.skin_hits);
    if (!ws.skin_knife_diag.empty()) std::fprintf(f, "KnifeDict    : %s\n", ws.skin_knife_diag.c_str());
    std::fprintf(f, "TeamAuto     : locked=%d src=%d off=0x%X kind=%d localVal=0x%llX\n",
                 ws.team_det_locked ? 1 : 0, ws.team_det_src,
                 ws.team_det_off >= 0 ? ws.team_det_off : 0,
                 ws.team_det_kind, static_cast<unsigned long long>(ws.team_det_local_val));
    if (!ws.diag_rt_code.empty())   std::fprintf(f, "RtDecode     : %s\n", ws.diag_rt_code.c_str());
    if (!ws.diag_sub_local.empty()) std::fprintf(f, "SubLocal     : %s\n", ws.diag_sub_local.c_str());
    if (!ws.diag_sub_ent0.empty())  std::fprintf(f, "SubEnt0      : %s\n", ws.diag_sub_ent0.c_str());
    if (!ws.diag_sub_ent1.empty())  std::fprintf(f, "SubEnt1      : %s\n", ws.diag_sub_ent1.c_str());
    if (!ws.diag_aa_ctrl.empty()) std::fprintf(f, "AACtrl       : %s\n", ws.diag_aa_ctrl.c_str());
    if (!ws.diag_rig_tree.empty()) std::fprintf(f, "RigTree0     : %s\n", ws.diag_rig_tree.c_str());
    std::fprintf(f, "Entities     : %zu (dict_raw=%d drop_inact=%d drop_team=%d drop_pos=%d drop_dist=%d)\n",
                 ws.enemies.size(), ws.raw_dict_cnt, ws.drop_inactive, ws.drop_team, ws.drop_pos, ws.drop_dist);
    for (size_t i = 0; i < ws.enemies.size(); ++i) {
        const auto& e = ws.enemies[i];
        const float spd = std::hypot(e.vel.x, e.vel.z);
        std::fprintf(f, "  [%zu] '%s' id=%d slot=%d acc=%d team=0x%llX t91=%u hp=%.0f rig=%d(%db/%ds/anim%d/idx%d/sub%d) spd=%.1f eyeH=%.2f dist=%.1fm head=(%.2f,%.2f,%.2f)\n",
                     i, e.nick.c_str(), e.player_id, e.team_id, e.account_id,
                     static_cast<unsigned long long>(e.detected_team),
                     static_cast<unsigned>(e.team_flag91), e.hp,
                     e.has_real_rig ? 1 : 0, e.rig_bone_cnt, e.skel_cnt, e.rig_animating ? 1 : 0, e.rig_my_idx, e.rig_sub_cnt,
                     spd, e.eye_h, e.dist, e.head.x, e.head.y, e.head.z);
    }
    if (ws.enemies.empty() && last_combat && !last_combat->enemies.empty()) {
        std::fprintf(f, "\n=== Last Active Combat Snapshot (Pre-Cooldown) ===\n");
        std::fprintf(f, "ReaderMs     : %.2f ms\n", last_combat->reader_ms);
        std::fprintf(f, "LookAngles   : curPitch=%.2f curYaw=%.2f cal=%d ySgn=%.0f pSgn=%.0f\n",
                     last_combat->local_cur_pitch, last_combat->local_cur_yaw,
                     last_combat->look_cal_ok ? 1 : 0, last_combat->look_yaw_sign, last_combat->look_pitch_sign);
        if (!last_combat->diag_aa_ctrl.empty())
            std::fprintf(f, "AACtrl       : %s\n", last_combat->diag_aa_ctrl.c_str());
        if (!last_combat->diag_rig_tree.empty())
            std::fprintf(f, "RigTree0     : %s\n", last_combat->diag_rig_tree.c_str());
        std::fprintf(f, "Entities     : %zu (dict_raw=%d drop_inact=%d drop_team=%d drop_pos=%d drop_dist=%d)\n",
                     last_combat->enemies.size(), last_combat->raw_dict_cnt, last_combat->drop_inactive,
                     last_combat->drop_team, last_combat->drop_pos, last_combat->drop_dist);
        for (size_t i = 0; i < last_combat->enemies.size(); ++i) {
            const auto& e = last_combat->enemies[i];
            const float spd = std::hypot(e.vel.x, e.vel.z);
            std::fprintf(f, "  [%zu] '%s' id=%d slot=%d acc=%d team=0x%llX t91=%u hp=%.0f rig=%d(%db/%ds/anim%d/idx%d/sub%d) spd=%.1f eyeH=%.2f dist=%.1fm head=(%.2f,%.2f,%.2f)\n",
                         i, e.nick.c_str(), e.player_id, e.team_id, e.account_id,
                         static_cast<unsigned long long>(e.detected_team),
                         static_cast<unsigned>(e.team_flag91), e.hp,
                         e.has_real_rig ? 1 : 0, e.rig_bone_cnt, e.skel_cnt, e.rig_animating ? 1 : 0, e.rig_my_idx, e.rig_sub_cnt,
                         spd, e.eye_h, e.dist, e.head.x, e.head.y, e.head.z);
        }
    }
    std::fclose(f);
    SetToast("Saved diag log");
}

// =========================================================================
// External Angle Wrap Utility
// =========================================================================
static float WrapDeg180(float a) {
    while (a >  180.0f) a -= 360.0f;
    while (a < -180.0f) a += 360.0f;
    return a;
}

// =========================================================================
// COW Silent Aim Manager (libil2cpp.so 1.90.2.f3485 — Hardcoded Fire +0x00)
//   Hook : 0x01ECE560 (bl 0x2B878A8 [0x9432E4D2] -> bl 0x031C4B00 [0x944BD968])
//   Cave : 0x031C4B00 (68B / 17-insn leaf trampoline in 560B zeroed R-X cave)
//   Data : 0x03984F00 (24B control block in 1968B zeroed resident .bss cave)
// =========================================================================
#ifdef BYTE_NO_TEXT_PATCH
struct CopsSilentAimState {
    bool patched = false;
    bool has_tgt = false;
    int drv_has_cow = 0;
    uint32_t hits = 0, injs = 0;
    std::string diag = "DISABLED (RO BUILD)";
    void ClearForDeadProcess() { patched = has_tgt = false; hits = injs = 0; diag = "DISABLED (RO BUILD)"; }
    void Restore(const byte_mem::Client&) { ClearForDeadProcess(); }
    void Tick(const byte_mem::Client&, const OverlayConfig&, const WorldSnapshot&, bool, bool, bool) {}
};
#else
struct CopsSilentAimState {
    static constexpr uint64_t kHookRva = 0x01ECE560ULL;
    static constexpr uint64_t kCaveRva = 0x031C4B00ULL;
    static constexpr uint64_t kDataRva = 0x03984F00ULL;
    static constexpr uint32_t kOrigBl  = 0x9432E4D2U; // bl 0x2B878A8 (1-insn ret)
    static constexpr uint32_t kHookBl  = 0x944BD968U; // bl 0x031C4B00

    struct alignas(8) CtrlBlock {
        uint32_t active;  // +0x00: 0=off, 1=Fire byte (UserCmd +0x00), 2=Right-Touch force
        float    pitch;   // +0x04: silent Pitch [-85..+85]
        float    yaw;     // +0x08: silent Yaw
        uint32_t hit_cnt; // +0x0C: incremented by game thread on every CmdPack call
        uint32_t inj_cnt; // +0x10: incremented by game thread on every silent override
        uint32_t pad;     // +0x14
    };
    static_assert(sizeof(CtrlBlock) == 24, "CtrlBlock must be 24 bytes");

    bool     patched     = false;
    bool     has_tgt     = false;
    int      drv_has_cow = -1;
    int32_t  patched_pid = -1;
    uint64_t hook_va     = 0;
    uint64_t cave_va     = 0;
    uint64_t data_va     = 0;
    uint32_t orig_insn   = kOrigBl;
    uint32_t hits        = 0;
    uint32_t injs        = 0;
    uint32_t last_sent_active = 0xFFFFFFFFU;
    bool     has_no_local_ts  = false;
    std::chrono::steady_clock::time_point no_local_since{};
    std::string diag     = "VANILLA";

    static void BuildTrampoline(uint32_t out[17]) {
        // Verified AArch64 leaf stub @ 0x031C4B00 -> CtrlBlock @ 0x03984F00
        // Hardcodes confirmed Fire button byte at [x21, #0x00]; only clobbers caller-saved x8/x9/x10.
        static constexpr uint32_t kCode[17] = {
            0x90003E08U, // [ 0] adrp x8, 0x03984000
            0x913C0108U, // [ 1] add  x8, x8, #0xF00       ; x8 = &CtrlBlock
            0xB9400D09U, // [ 2] ldr  w9, [x8, #0xC]       ; hit_cnt++
            0x11000529U, // [ 3] add  w9, w9, #1
            0xB9000D09U, // [ 4] str  w9, [x8, #0xC]
            0xB9400109U, // [ 5] ldr  w9, [x8, #0x0]       ; w9 = active
            0x34000149U, // [ 6] cbz  w9, 0x031C4B40       ; active==0 -> ret
            0x7100093FU, // [ 7] cmp  w9, #2               ; active==2 -> skip fire check
            0x54000060U, // [ 8] b.eq 0x031C4B2C           ; -> inject
            0x394002AAU, // [ 9] ldrb w10, [x21, #0x0]     ; confirmed Fire byte @ UserCmd+0x00
            0x340000CAU, // [10] cbz  w10, 0x031C4B40      ; not firing -> ret
            0xBD400500U, // [11] ldr  s0, [x8, #0x4]       ; inject: s0 = silent_pitch
            0xBD400901U, // [12] ldr  s1, [x8, #0x8]       ;         s1 = silent_yaw
            0xB9401109U, // [13] ldr  w9, [x8, #0x10]      ; inj_cnt++
            0x11000529U, // [14] add  w9, w9, #1
            0xB9001109U, // [15] str  w9, [x8, #0x10]
            0xD65F03C0U, // [16] ret
        };
        std::memcpy(out, kCode, sizeof(kCode));
    }

    void ClearForDeadProcess() {
        patched = has_tgt = false;
        patched_pid = -1;
        hook_va = cave_va = data_va = 0;
        hits = injs = 0;
        last_sent_active = 0xFFFFFFFFU;
        has_no_local_ts = false;
        diag = "VANILLA";
    }

    void Restore(const byte_mem::Client& cli) {
        if (!patched) return;
        if (cli.IsOpen() && cli.TargetPid() == patched_pid) {
            // 1) Immediately disarm active flag, then restore vanilla BL at 0x01ECE560 first
            const uint32_t zero = 0;
            if (data_va) cli.WriteRaw(data_va, &zero, sizeof(zero));
            if (hook_va) cli.WriteTextPatch(hook_va, &orig_insn, sizeof(orig_insn));
            // 2) Wait 1ms so any in-flight trampoline execution on the game thread returns cleanly
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            // 3) Wipe trampoline cave (68B) and full 32B .bss control block back to 100% vanilla zeros
            if (cave_va) { uint32_t zeros[17]{}; cli.WriteTextPatch(cave_va, zeros, sizeof(zeros)); }
            if (data_va) { uint64_t zbuf[4]{};   cli.WriteRaw(data_va, zbuf, sizeof(zbuf)); }
        }
        ClearForDeadProcess();
    }

    bool Install(const byte_mem::Client& cli, int32_t pid, uint64_t base) {
        if (drv_has_cow < 0 && cli.IsOpen()) drv_has_cow = cli.HasTextPatch() ? 1 : 0;
        if (patched && patched_pid == pid) return true;
        if (!cli.IsOpen() || drv_has_cow != 1 || pid <= 0 || base == 0) {
            diag = (drv_has_cow == 0) ? "DRV UPDATE" : "DRV/PID WAIT";
            return false;
        }
        const uint64_t hva = base + kHookRva, cva = base + kCaveRva, dva = base + kDataRva;
        uint32_t cur = 0;
        if (!cli.ReadTextPatch(hva, &cur, sizeof(cur))) { diag = "READ FAIL"; return false; }
        if (cur != kOrigBl && cur != kHookBl) { diag = "SIG MISMATCH"; return false; }
        uint64_t zbuf[4]{};
        if (!cli.WriteRaw(dva, zbuf, sizeof(zbuf))) { diag = "BSS WRITE FAIL"; return false; }
        uint32_t tramp[17]{}, verify[17]{};
        BuildTrampoline(tramp);
        if (!cli.WriteTextPatch(cva, tramp, sizeof(tramp)) ||
            !cli.ReadTextPatch(cva, verify, sizeof(verify)) || std::memcmp(tramp, verify, sizeof(tramp)) != 0) {
            diag = "CAVE PATCH FAIL"; return false;
        }
        const uint32_t hook = kHookBl;
        uint32_t verify_hook = 0;
        if (!cli.WriteTextPatch(hva, &hook, sizeof(hook)) ||
            !cli.ReadTextPatch(hva, &verify_hook, sizeof(verify_hook)) || verify_hook != hook) {
            diag = "HOOK PATCH FAIL"; return false;
        }
        patched = true; patched_pid = pid; hook_va = hva; cave_va = cva; data_va = dva;
        orig_insn = kOrigBl; last_sent_active = 0; diag = "ARMED";
        return true;
    }

    void Tick(const byte_mem::Client& cli, const OverlayConfig& cfg, const WorldSnapshot& ws,
              bool right_touch, bool cal_ready, bool read_telemetry) {
        if (drv_has_cow < 0 && cli.IsOpen()) drv_has_cow = cli.HasTextPatch() ? 1 : 0;
        if (patched && ws.cops_pid != patched_pid) ClearForDeadProcess();
        if (!cfg.sa_enabled) {
            if (patched) Restore(cli);
            else diag = (drv_has_cow == 0) ? "DRV UPDATE" : "VANILLA";
            has_no_local_ts = false;
            has_tgt = false;
            return;
        }

        // Match-End / Lobby Auto-Restore Guard:
        //   Never leave COW .text or dirty .bss patched across end-of-match scene teardown / lobby return!
        const bool match_alive   = (ws.master_inst != 0 && ws.char_dict_mgr != 0 && ws.has_vp);
        const bool local_spawned = match_alive && (ws.local_char != 0 && ws.local_from_lvm);

        if (!match_alive) {
            if (patched) Restore(cli);
            has_no_local_ts = false;
            has_tgt = false;
            diag = "STANDBY (LOBBY)";
            return;
        }

        if (!local_spawned) {
            has_tgt = false;
            const auto now = std::chrono::steady_clock::now();
            if (!has_no_local_ts) {
                no_local_since = now;
                has_no_local_ts = true;
            }
            if (patched) {
                // Disarm active=0 immediately on frame 1 so 0 injections occur during death/scoreboard
                if (last_sent_active != 0U && data_va) {
                    const uint32_t zero = 0U;
                    if (cli.WriteRaw(data_va, &zero, sizeof(zero))) last_sent_active = 0U;
                }
                const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - no_local_since).count();
                const int64_t unpatch_ms = ws.enemies.empty() ? 400 : 1500;
                if (elapsed_ms >= unpatch_ms) {
                    Restore(cli);
                    diag = "STANDBY (WAIT SPAWN)";
                } else {
                    diag = "DISARMED (SPAWN WAIT)";
                }
            } else {
                diag = "STANDBY (WAIT SPAWN)";
            }
            return;
        }

        has_no_local_ts = false;
        if (!Install(cli, ws.cops_pid, ws.il2cpp_base)) { has_tgt = false; return; }

        // Only read back hit/inj counters when menu or diag dump wants them (0 wasted read syscalls in combat!)
        if (read_telemetry) {
            uint32_t cnts[2]{};
            if (cli.ReadRaw(data_va + 0x0CULL, cnts, sizeof(cnts))) {
                hits = cnts[0];
                injs = cnts[1];
            }
        }

        struct CtrlInput { uint32_t active; float pitch; float yaw; } input{};
        input.active = 0U;
        input.pitch  = ws.local_cur_pitch;
        input.yaw    = ws.local_cur_yaw;
        has_tgt = false;

        const bool gate_ok = (cfg.sa_gate_mode == 0) || right_touch;
        const bool vis_ok  = !cfg.sa_vis_only || ws.aa_has_vis_target;
        if (cal_ready && gate_ok && vis_ok && ws.has_vp && ws.has_w2c && !ws.enemies.empty() && IsPlausibleWorldCoord(ws.cam_pos)) {
            const float sw = static_cast<float>(g_eng.screen_w.load(std::memory_order_relaxed));
            const float sh = static_cast<float>(g_eng.screen_h.load(std::memory_order_relaxed));
            if (sw > 10.0f && sh > 10.0f) {
                const float scale = std::clamp(std::min(sw, sh) / 720.0f, 0.85f, 1.55f);
                const float cx = sw * 0.5f, cy = sh * 0.5f;
                const float radius = std::clamp(cfg.sa_fov_radius * scale, 20.0f, std::max(sw, sh) * 0.35f);
                const float radius2 = radius * radius;
                const EnemySnap* best = nullptr;
                byte_mem::Vec3 point{};
                float best_score = FLT_MAX;
                for (const auto& enemy : ws.enemies) {
                    if (enemy.is_bot && !cfg.esp_ffa_all) continue;
                    byte_mem::Vec3 candidate = enemy.head;
                    if (cfg.sa_target_bone == 1) {
                        candidate = byte_mem::Vec3{
                            (enemy.head.x + enemy.root.x) * 0.5f,
                            enemy.root.y + enemy.eye_h * 0.72f,
                            (enemy.head.z + enemy.root.z) * 0.5f };
                    }
                    float sx = 0.0f, sy = 0.0f;
                    if (!WorldToScreenVP(ws.vp, candidate, sw, sh, sx, sy)) continue;
                    const float dxs = sx - cx, dys = sy - cy, d2 = dxs * dxs + dys * dys;
                    if (d2 >= radius2) continue;
                    float score = std::sqrt(d2);
                    if (ws.aa_target && (enemy.pawn == ws.aa_target || enemy.player_view == ws.aa_target)) score *= 0.25f;
                    if (score < best_score) { best_score = score; best = &enemy; point = candidate; }
                }
                if (best) {
                    const float dx = point.x - ws.cam_pos.x, dy = point.y - ws.cam_pos.y, dz = point.z - ws.cam_pos.z;
                    const float horizontal = std::hypot(dx, dz);
                    if (horizontal > 0.2f) {
                        const float err_yaw = WrapDeg180(std::atan2(dx, dz) * kRad2Deg - ws.cam_world_yaw);
                        const float err_pitch = std::atan2(dy, horizontal) * kRad2Deg - ws.cam_world_pitch_up;
                        const float angle = std::hypot(err_yaw, err_pitch);
                        if (std::isfinite(angle) && angle <= std::clamp(cfg.sa_max_deg, 3.0f, 18.0f)) {
                            input.pitch  = std::clamp(ws.local_cur_pitch - err_pitch, -85.0f, 85.0f);
                            input.yaw    = ws.local_cur_yaw + err_yaw;
                            input.active = (cfg.sa_gate_mode == 0) ? 1U : 2U;
                            has_tgt = true;
                        }
                    }
                }
            }
        }

        // Skip redundant idle writes when already disarmed (0 syscalls when no target in FOV!)
        if (input.active != 0U || last_sent_active != 0U) {
            if (cli.WriteRaw(data_va, &input, sizeof(input))) {
                last_sent_active = input.active;
            }
        }
        if (read_telemetry) {
            char status[80];
            std::snprintf(status, sizeof(status), "%s | hits=%u inj=%u", has_tgt ? "LOCK" : "ARMED", hits, injs);
            diag = status;
        }
    }
};
#endif /* BYTE_NO_TEXT_PATCH */

// =========================================================================
// Universal Lobby + In-Match Any-Skin Changer (libil2cpp.so 1.90.2.f3485)
//   Catalog : ServiceLocator O71DECF4F1.O52C07CC9B (slot 0x033680E8) ->
//             sf+0x00 -> inst -> +0x10 Dict -> O7C2FB33C1[] store (46 weapons, 3446 skins)
//   Hook    : 0x01A0E844 (ApplySkinIfChanged: str x30,[sp,#-0x40]! -> b 0x031C4B80)
//   Cave    : 0x031C4B80 (108B / 27-insn leaf trampoline in verified zeroed R-X cave)
//   Data    : 0x03984F20 (208B RemapBlock on same resident .bss page as Silent Aim)
//   Works in BOTH Lobby Inventory/Loadout Preview AND In-Match 1st-Person ViewModel!
//   Strict All-OFF on boot; 100% vanilla restore on OFF / Panic / Exit.
// =========================================================================
static bool ReadAsciiCStringSafe(const byte_mem::Client& cli, uint64_t ptr, std::string& out_s, size_t max_len = 56) {
    out_s.clear();
    ptr = byte_mem::Client::UntagUserPtr(ptr);
    if (!byte_mem::Client::IsLikelyUserPtr(ptr)) return false;
    char buf[64]{};
    const size_t nr = std::min<size_t>(max_len, sizeof(buf) - 1);
    if (!cli.ReadRaw(ptr, buf, static_cast<uint32_t>(nr))) return false;
    buf[nr] = '\0';
    size_t len = 0;
    while (len < nr && buf[len] != '\0') {
        const unsigned char c = static_cast<unsigned char>(buf[len]);
        if (c < 0x20U || c > 0x7EU) return false;
        ++len;
    }
    if (len < 1) return false;
    out_s.assign(buf, len);
    return true;
}

static bool ReadIl2CppUtf16Safe(const byte_mem::Client& cli, uint64_t str_ptr, std::string& out_s, int max_chars = 48) {
    out_s.clear();
    str_ptr = byte_mem::Client::UntagUserPtr(str_ptr);
    if (!byte_mem::Client::IsLikelyUserPtr(str_ptr)) return false;
    int32_t len = 0;
    if (!cli.Read<int32_t>(str_ptr + 0x10ULL, len) || len < 1 || len > 128) return false;
    const int n = std::min(len, max_chars);
    uint16_t u16[56]{};
    if (!cli.ReadRaw(str_ptr + 0x14ULL, u16, static_cast<uint32_t>(n * 2))) return false;
    std::string s;
    s.reserve(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        if (u16[i] < 0x20U || u16[i] > 0x7EU) return false;
        s.push_back(static_cast<char>(u16[i]));
    }
    out_s = std::move(s);
    return !out_s.empty();
}

static bool ReadClassNameSafe(const byte_mem::Client& cli, uint64_t cls, std::string& nm) {
    nm.clear();
    cls = byte_mem::Client::UntagUserPtr(cls);
    if (!byte_mem::Client::IsLikelyUserPtr(cls)) return false;
    uint64_t np = 0;
    if (!cli.Read<uint64_t>(cls + 0x10ULL, np)) return false;
    return ReadAsciiCStringSafe(cli, np, nm, 56);
}

static uint8_t ClassifyWeaponCategory(uint32_t wid, const std::string& name) {
    if (wid == 103U || name == "Knives" || name == "Kabar") return 5U; // Knives
    // Rifles
    if (wid == 4U || wid == 13707U || wid == 19U || wid == 9U || wid == 6U || wid == 7U || wid == 14680U || wid == 10U)
        return 1U;
    // SMGs
    if (wid == 15U || wid == 106U || wid == 6712U || wid == 20U || wid == 4009U)
        return 2U;
    // Pistols
    if (wid == 7519U || wid == 105U || wid == 8U || wid == 14U || wid == 21U || wid == 16U)
        return 3U;
    // Snipers / DMRs
    if (wid == 5U || wid == 7073U || wid == 3078U || wid == 11U || wid == 6525U)
        return 4U;
    // Shotguns & Nades
    return 6U;
}

static std::string FriendlyWeaponName(uint32_t wid, const std::string& raw) {
    if (wid == 103U || raw == "Kabar") return "Knives";
    if (raw == "IncendiaryGrenade")    return "Incendiary";
    if (raw == "SmokeGrenade")         return "Smoke";
    if (raw == "Super90")              return "Super 90";
    if (raw == "SCARH")                return "SCAR-H";
    if (raw == "URatio")               return "URatio";
    return raw;
}

struct CopsSkinChangerState {
    static constexpr uint64_t kSvcLocSlotRva = 0x033680E8ULL; // O71DECF4F1.O52C07CC9B
    static constexpr uint64_t kHookRva       = 0x01A0E844ULL; // ApplySkinIfChanged (optional match-only 2D BuyMenu icons)
    static constexpr uint64_t kCaveRva       = 0x031C4B80ULL; // 100B leaf trampoline (after SA 0x031C4B00..B44)
    static constexpr uint64_t kDataRva       = 0x03984F20ULL; // 208B RemapBlock (0x03984F20..0x03984FEF)
    static constexpr uint32_t kOrigInsn      = 0xF81C0FFEU;   // str x30, [sp, #-0x40]!
    static constexpr uint32_t kHookBranch    = 0x145ED8CFU;   // b 0x031C4B80
    static constexpr uint32_t kMaxRemaps     = 24U;

    struct RemapPair {
        uint32_t from_id;
        uint32_t to_id;
    };
    struct alignas(8) RemapBlock {
        uint32_t  enabled;
        uint32_t  count;
        uint32_t  hit_cnt;
        uint32_t  last_seen_skin_id;
        RemapPair entries[kMaxRemaps];
    };
    static_assert(sizeof(RemapBlock) == 208, "RemapBlock must be 208 bytes");

    struct ActivePairSwap {
        uint32_t weapon_id = 0;
        uint32_t src_sid   = 0;
        uint32_t tgt_sid   = 0;
        uint64_t src_obj   = 0;
        uint64_t tgt_obj   = 0;
        uint64_t src_dict  = 0;
        uint64_t tgt_dict  = 0;
    };

    bool     patched          = false;
    int      drv_has_cow      = -1;
    int32_t  patched_pid      = -1;
    int32_t  catalog_pid      = -1;
    uint64_t hook_va          = 0;
    uint64_t cave_va          = 0;
    uint64_t data_va          = 0;
    uint32_t orig_insn        = kOrigInsn;
    uint32_t hits             = 0;
    uint32_t last_seen_id     = 0;
    uint32_t cache_flushes    = 0;
    uint32_t cache_salt_seq   = 1U;
    std::string last_seen_name;
    int      total_skins      = 0;
    int      tiered_cnt       = 0;
    int      active_swaps     = 0;
    int      swapped_3d_cnt   = 0;
    uint64_t synced_ver       = 0;
    uint32_t poll_tick        = 0;
    uint64_t dict_klass_va    = 0;
    uint64_t cached_il2cpp    = 0;
    uint64_t cached_il2cpp_e  = 0;
    bool     was_in_match     = false;
    bool     knife_guard_on   = false;
    std::chrono::steady_clock::time_point knife_guard_until{};
    std::string diag          = "OFF";
    std::string knife_diag;

    std::vector<SkinWeaponGroup> catalog;
    std::unordered_map<uint32_t, uint32_t>       skin_to_wid;
    std::unordered_map<uint32_t, std::string>    skin_to_name;
    std::unordered_map<uint32_t, uint64_t>       skin_to_obj;
    std::unordered_map<uint32_t, uint64_t>       skin_to_dict;
    std::unordered_map<uint32_t, uint32_t>       default_by_wid;
    std::unordered_map<uint32_t, ActivePairSwap> active_pairs;

    static void BuildTrampoline(uint32_t out[25]) {
        static constexpr uint32_t kCode[25] = {
            0x90003E09U, 0x913C8129U, 0xB940012AU, 0x3400028AU, 0xB940092AU,
            0x1100054AU, 0xB900092AU, 0xB9000D24U, 0xD360FC8BU, 0xF100117FU,
            0x540001A1U, 0xB940052AU, 0x3400016AU, 0x9100412BU, 0xB940016CU,
            0x6B04019FU, 0x540000A0U, 0x9100216BU, 0x7100054AU, 0x54FFFF61U,
            0x14000003U, 0xB940056DU, 0xB3407DA4U, 0xF81C0FFEU, 0x17A1271AU,
        };
        std::memcpy(out, kCode, sizeof(kCode));
    }

    void ClearForDeadProcess() {
        patched = false;
        patched_pid = -1;
        catalog_pid = -1;
        hook_va = cave_va = data_va = 0;
        hits = 0;
        last_seen_id = 0;
        cache_flushes = 0;
        last_seen_name.clear();
        total_skins = 0;
        tiered_cnt = 0;
        active_swaps = 0;
        swapped_3d_cnt = 0;
        synced_ver = 0;
        dict_klass_va = 0;
        cached_il2cpp = cached_il2cpp_e = 0;
        was_in_match = false;
        knife_guard_on = false;
        knife_diag.clear();
        catalog.clear();
        skin_to_wid.clear();
        skin_to_name.clear();
        skin_to_obj.clear();
        skin_to_dict.clear();
        default_by_wid.clear();
        active_pairs.clear();
        {
            std::lock_guard<std::mutex> lk(g_eng.skin_mtx);
            g_eng.skin_catalog.clear();
        }
        diag = "OFF";
    }

    bool VerifyDictAlive(const byte_mem::Client& cli, uint64_t dptr) const {
        if (!byte_mem::Client::IsLikelyUserPtr(dptr)) return false;
        if (dict_klass_va == 0) return true;
        uint64_t cls = 0;
        return cli.Read<uint64_t>(dptr, cls) && byte_mem::Client::UntagUserPtr(cls) == dict_klass_va;
    }

    // Collect live ServiceLocator stores (order changes dynamically across Lobby/Match!)
    bool GetServiceLocatorStores(const byte_mem::Client& cli, const RuntimeCopsOffsets& co,
                                 uint64_t il2cpp_base, uint64_t il2cpp_end,
                                 std::vector<uint64_t>& out_stores) const {
        out_stores.clear();
        if (il2cpp_base == 0) return false;
        uint64_t sf = 0;
        const uint64_t cls = ResolveIl2CppTypeInfo(cli, il2cpp_base, il2cpp_end, kSvcLocSlotRva, co.il2cpp_static_fields, sf);
        if (cls == 0 || !byte_mem::Client::IsLikelyUserPtr(sf)) return false;
        uint64_t inst = 0, dict = 0, earr = 0;
        int32_t alen = 0;
        if (!cli.Read<uint64_t>(sf, inst) || !byte_mem::Client::IsLikelyUserPtr(inst)) return false;
        inst = byte_mem::Client::UntagUserPtr(inst);
        if (!cli.Read<uint64_t>(inst + 0x10ULL, dict) || !byte_mem::Client::IsLikelyUserPtr(dict)) return false;
        dict = byte_mem::Client::UntagUserPtr(dict);
        if (!cli.Read<uint64_t>(dict + 0x18ULL, earr) || !byte_mem::Client::IsLikelyUserPtr(earr)) return false;
        earr = byte_mem::Client::UntagUserPtr(earr);
        if (!cli.Read<int32_t>(earr + 0x18ULL, alen) || alen <= 0 || alen > 128) return false;

        struct RefEntry24 { int32_t hash; int32_t next; uint64_t key; uint64_t val; };
        std::vector<RefEntry24> ents(static_cast<size_t>(alen));
        if (!cli.ReadRaw(earr + 0x20ULL, ents.data(), static_cast<uint32_t>(ents.size() * sizeof(RefEntry24)))) return false;
        for (int i = 0; i < alen; ++i) {
            if (ents[i].hash < 0 || !byte_mem::Client::IsLikelyUserPtr(ents[i].val)) continue;
            out_stores.push_back(byte_mem::Client::UntagUserPtr(ents[i].val));
        }
        return !out_stores.empty();
    }

    static bool IdentifyStoreInnerClass(const byte_mem::Client& cli, uint64_t store,
                                        uint64_t& out_garr, int32_t& out_glen, std::string& out_cls) {
        out_garr = 0; out_glen = 0; out_cls.clear();
        uint64_t garr = 0; int32_t glen = 0;
        if (!cli.Read<uint64_t>(store + 0x10ULL, garr) || !byte_mem::Client::IsLikelyUserPtr(garr)) return false;
        garr = byte_mem::Client::UntagUserPtr(garr);
        if (!cli.Read<int32_t>(garr + 0x18ULL, glen) || glen <= 0 || glen > 256) return false;
        const int probe_n = std::min(glen, 16);
        std::vector<uint64_t> gp(static_cast<size_t>(probe_n), 0ULL);
        if (!cli.ReadRaw(garr + 0x20ULL, gp.data(), static_cast<uint32_t>(probe_n * 8))) return false;
        for (uint64_t p : gp) {
            p = byte_mem::Client::UntagUserPtr(p);
            if (!byte_mem::Client::IsLikelyUserPtr(p)) continue;
            uint64_t iarr = 0, icls = 0;
            if (cli.Read<uint64_t>(p + 0x10ULL, iarr) && byte_mem::Client::IsLikelyUserPtr(iarr) &&
                cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(iarr), icls) &&
                ReadClassNameSafe(cli, icls, out_cls) && !out_cls.empty()) {
                out_garr = garr;
                out_glen = glen;
                return true;
            }
            // Fallback: inspect first non-null element (up to 16 slots) inside iarr if array class name was empty
            if (byte_mem::Client::IsLikelyUserPtr(iarr)) {
                const uint64_t uiarr = byte_mem::Client::UntagUserPtr(iarr);
                int32_t ilen = 0;
                if (cli.Read<int32_t>(uiarr + 0x18ULL, ilen) && ilen > 0) {
                    const int en = std::min(ilen, 16);
                    uint64_t elems[16]{};
                    if (cli.ReadRaw(uiarr + 0x20ULL, elems, static_cast<uint32_t>(en * 8))) {
                        for (int ei = 0; ei < en; ++ei) {
                            const uint64_t el = byte_mem::Client::UntagUserPtr(elems[ei]);
                            if (!byte_mem::Client::IsLikelyUserPtr(el)) continue;
                            if (cli.Read<uint64_t>(el, icls) && ReadClassNameSafe(cli, icls, out_cls) && !out_cls.empty()) {
                                out_garr = garr;
                                out_glen = glen;
                                return true;
                            }
                        }
                    }
                }
            }
        }
        return false;
    }

    // GC-Safe Mid-Match Cache Invalidation:
    //   Salts ONLY the matching {key, hash} pair in Critical Ops's 3 runtime skin caches
    //   (O458A5FA81 LoadedAssetCache, O2FF58DB9E BakedMatCache, O4C09527FE Built3DModelCache)
    //   so the next buy/respawn misses cache and re-reads our swapped O7C2FB33C1+0x10!
    //   Keeps values[], buckets[], prev, and next 100% untouched (ZERO GC orphans / ZERO teardown crash!).
    void InvalidateSkinCaches(const byte_mem::Client& cli, const RuntimeCopsOffsets& co,
                              uint32_t wid, uint32_t src_sid) {
        if (!cli.IsOpen() || src_sid == 0 || cached_il2cpp == 0) return;
        std::vector<uint64_t> stores;
        if (!GetServiceLocatorStores(cli, co, cached_il2cpp, cached_il2cpp_e, stores)) return;

        struct HashEnt16 { uint32_t key; uint32_t hash; int32_t prev; int32_t next; };
        auto salt_hash_arr = [&](uint64_t harr, uint32_t target_key) {
            harr = byte_mem::Client::UntagUserPtr(harr);
            if (!byte_mem::Client::IsLikelyUserPtr(harr)) return;
            int32_t hlen = 0;
            if (!cli.Read<int32_t>(harr + 0x18ULL, hlen) || hlen <= 0 || hlen > 1024) return;
            std::vector<HashEnt16> ents(static_cast<size_t>(hlen));
            if (!cli.ReadRaw(harr + 0x20ULL, ents.data(), static_cast<uint32_t>(hlen * sizeof(HashEnt16)))) return;
            for (int k = 0; k < hlen; ++k) {
                if (ents[k].key == target_key && ents[k].hash == target_key) {
                    const uint32_t tomb = 0x7FFE0000U | ((++cache_salt_seq) & 0x7FFFU);
                    const uint32_t pair[2] = { tomb, tomb };
                    if (cli.WriteRaw(harr + 0x20ULL + static_cast<uint64_t>(k) * sizeof(HashEnt16), pair, sizeof(pair))) {
                        ++cache_flushes;
                    }
                }
            }
        };

        for (uint64_t store : stores) {
            uint64_t garr = 0; int32_t glen = 0; std::string cls_nm;
            if (!IdentifyStoreInnerClass(cli, store, garr, glen, cls_nm)) continue;
            const bool is_loaded_cache = (cls_nm.find("O458A5FA81") != std::string::npos);
            const bool is_mat_cache    = (cls_nm.find("O2FF58DB9E") != std::string::npos);
            const bool is_model_cache  = (cls_nm.find("O4C09527FE") != std::string::npos);
            if (!is_loaded_cache && !is_mat_cache && !is_model_cache) continue;

            // For flat skinId-keyed caches, also check outer OF69A18AC4[] (never touch weaponId keys!)
            if ((is_mat_cache || is_model_cache) && src_sid != wid) {
                uint64_t oent = 0;
                if (cli.Read<uint64_t>(store + 0x18ULL, oent)) salt_hash_arr(oent, src_sid);
            }

            std::vector<uint64_t> gp(static_cast<size_t>(glen), 0ULL);
            if (!cli.ReadRaw(garr + 0x20ULL, gp.data(), static_cast<uint32_t>(glen * 8))) continue;
            for (int g = 0; g < glen; ++g) {
                const uint64_t grp = byte_mem::Client::UntagUserPtr(gp[static_cast<size_t>(g)]);
                if (!byte_mem::Client::IsLikelyUserPtr(grp)) continue;
                int32_t gcnt = 0; uint32_t outer_k = 0;
                cli.Read<int32_t>(grp + 0x28ULL, gcnt);
                if (gcnt <= 0) continue;
                if (is_loaded_cache) {
                    cli.Read<uint32_t>(grp + 0x34ULL, outer_k);
                    if (outer_k != wid) continue;
                }
                uint64_t ient = 0;
                if (cli.Read<uint64_t>(grp + 0x18ULL, ient)) salt_hash_arr(ient, src_sid);
            }
        }
    }

    void UndoPairSwap(const byte_mem::Client& cli, const RuntimeCopsOffsets& co, const ActivePairSwap& sw, bool flush_cache) {
        if (!cli.IsOpen() || catalog_pid <= 0 || cli.TargetPid() != catalog_pid) return;
        if (byte_mem::Client::IsLikelyUserPtr(sw.src_obj) && VerifyDictAlive(cli, sw.src_dict)) {
            cli.WriteRaw(sw.src_obj + 0x10ULL, &sw.src_dict, sizeof(sw.src_dict));
        }
        if (byte_mem::Client::IsLikelyUserPtr(sw.tgt_obj) && VerifyDictAlive(cli, sw.tgt_dict)) {
            cli.WriteRaw(sw.tgt_obj + 0x10ULL, &sw.tgt_dict, sizeof(sw.tgt_dict));
        }
        if (flush_cache) InvalidateSkinCaches(cli, co, sw.weapon_id, sw.src_sid);
    }

    void Restore3DDicts(const byte_mem::Client& cli, const RuntimeCopsOffsets& co, bool flush_cache) {
        if (active_pairs.empty()) { swapped_3d_cnt = 0; return; }
        for (const auto& kv : active_pairs) UndoPairSwap(cli, co, kv.second, flush_cache);
        active_pairs.clear();
        swapped_3d_cnt = 0;
    }

    void RestoreIconHook(const byte_mem::Client& cli) {
#ifdef BYTE_NO_TEXT_PATCH
        (void)cli;
        patched = false;
#else
        if (!patched) return;
        if (cli.IsOpen() && cli.TargetPid() == patched_pid) {
            const uint32_t zero = 0;
            if (data_va) cli.WriteRaw(data_va, &zero, sizeof(zero));
            if (hook_va) cli.WriteTextPatch(hook_va, &orig_insn, sizeof(orig_insn));
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            if (cave_va) { uint32_t zc[25]{}; cli.WriteTextPatch(cave_va, zc, sizeof(zc)); }
            if (data_va) { RemapBlock zb{}; cli.WriteRaw(data_va, &zb, sizeof(zb)); }
        }
        patched = false;
        patched_pid = -1;
        hook_va = cave_va = data_va = 0;
        hits = 0;
#endif
    }

    void Restore(const byte_mem::Client& cli, const RuntimeCopsOffsets& co, bool flush_cache = false) {
        RestoreIconHook(cli);
        Restore3DDicts(cli, co, flush_cache);
        active_swaps = 0;
        synced_ver = 0;
        diag = "OFF";
    }

    // Batch-load official Critical Ops Rarity Tiers (T1..T7) from OF63B5BBA5[] store (type==3 WeaponSkin)
    // Confirmed layout: OF63B5BBA5 +0x10=Dict, +0x18=skinId, +0x1C=type(3) -> Dict.ent[0].val(O0D476236F) +0x18=tier(1..7)
    static void LoadWeaponTiers(const byte_mem::Client& cli, uint64_t item_garr, int32_t item_glen,
                                std::unordered_map<uint32_t, uint8_t>& out_tiers) {
        out_tiers.clear();
        if (!byte_mem::Client::IsLikelyUserPtr(item_garr) || item_glen <= 0 || item_glen > 256) return;
        std::vector<uint64_t> gp(static_cast<size_t>(item_glen), 0ULL);
        if (!cli.ReadRaw(item_garr + 0x20ULL, gp.data(), static_cast<uint32_t>(item_glen * 8))) return;

        struct ItemDictPair { uint32_t sid; uint64_t dict_va; };
        std::vector<ItemDictPair> items;
        items.reserve(3600);

        std::vector<uint8_t> slab(BYTE_MAX_BATCH_OPS * 72U, 0U);
        std::vector<byte_batch_item> batch;
        batch.reserve(BYTE_MAX_BATCH_OPS);

        for (int g = 0; g < item_glen; ++g) {
            const uint64_t grp = byte_mem::Client::UntagUserPtr(gp[static_cast<size_t>(g)]);
            if (!byte_mem::Client::IsLikelyUserPtr(grp)) continue;
            uint32_t cat = 0;
            cli.Read<uint32_t>(grp + 0x34ULL, cat);
            if (cat != 3U) continue; // WeaponSkin group only!

            uint64_t sarr = 0; int32_t slen = 0;
            cli.Read<uint64_t>(grp + 0x10ULL, sarr);
            sarr = byte_mem::Client::UntagUserPtr(sarr);
            if (!byte_mem::Client::IsLikelyUserPtr(sarr) ||
                !cli.Read<int32_t>(sarr + 0x18ULL, slen) || slen <= 0 || slen > 8192) continue;

            std::vector<uint64_t> ptrs(static_cast<size_t>(slen), 0ULL);
            if (!cli.ReadRaw(sarr + 0x20ULL, ptrs.data(), static_cast<uint32_t>(slen * 8))) continue;
            std::vector<uint64_t> valid;
            valid.reserve(static_cast<size_t>(slen));
            for (uint64_t ip : ptrs) {
                ip = byte_mem::Client::UntagUserPtr(ip);
                if (byte_mem::Client::IsLikelyUserPtr(ip)) valid.push_back(ip);
            }

            // Pass 1: Read +0x10..+0x20 (dict_va, sid, itype)
            for (size_t b0 = 0; b0 < valid.size(); b0 += BYTE_MAX_BATCH_OPS) {
                batch.clear();
                const size_t cnt = std::min<size_t>(BYTE_MAX_BATCH_OPS, valid.size() - b0);
                for (size_t k = 0; k < cnt; ++k) {
                    byte_batch_item it{};
                    it.target_addr = valid[b0 + k] + 0x10ULL;
                    it.user_buf    = reinterpret_cast<uint64_t>(slab.data() + k * 16U);
                    it.size        = 16U;
                    batch.push_back(it);
                }
                if (!cli.BatchRead(batch)) continue;
                for (size_t k = 0; k < cnt; ++k) {
                    if (batch[k].status != 0) continue;
                    const uint8_t* p = slab.data() + k * 16U;
                    uint64_t dp = 0; uint32_t sid = 0, itype = 0;
                    std::memcpy(&dp, p, 8);
                    std::memcpy(&sid, p + 8, 4);
                    std::memcpy(&itype, p + 12, 4);
                    dp = byte_mem::Client::UntagUserPtr(dp);
                    if (itype == 3U && sid != 0 && byte_mem::Client::IsLikelyUserPtr(dp)) {
                        items.push_back(ItemDictPair{ sid, dp });
                    }
                }
            }
        }
        if (items.empty()) return;

        // Pass 2: dict + 0x18 -> entries_arr*
        std::vector<uint64_t> darrs(items.size(), 0ULL);
        for (size_t b0 = 0; b0 < items.size(); b0 += BYTE_MAX_BATCH_OPS) {
            batch.clear();
            const size_t cnt = std::min<size_t>(BYTE_MAX_BATCH_OPS, items.size() - b0);
            for (size_t k = 0; k < cnt; ++k) {
                byte_batch_item it{};
                it.target_addr = items[b0 + k].dict_va + 0x18ULL;
                it.user_buf    = reinterpret_cast<uint64_t>(&darrs[b0 + k]);
                it.size        = 8U;
                batch.push_back(it);
            }
            cli.BatchRead(batch);
            for (size_t k = 0; k < cnt; ++k) {
                if (batch[k].status != 0) darrs[b0 + k] = 0;
                else darrs[b0 + k] = byte_mem::Client::UntagUserPtr(darrs[b0 + k]);
            }
        }

        // Pass 3: entries_arr + 0x20 -> first 2 Ent24 (48 bytes) -> attr*
        struct Ent24 { int32_t hash; int32_t next; uint64_t key; uint64_t val; };
        std::vector<uint64_t> attrs(items.size(), 0ULL);
        for (size_t b0 = 0; b0 < items.size(); b0 += BYTE_MAX_BATCH_OPS) {
            batch.clear();
            std::vector<size_t> map_idx;
            map_idx.reserve(BYTE_MAX_BATCH_OPS);
            const size_t cnt = std::min<size_t>(BYTE_MAX_BATCH_OPS, items.size() - b0);
            for (size_t k = 0; k < cnt; ++k) {
                if (!byte_mem::Client::IsLikelyUserPtr(darrs[b0 + k])) continue;
                byte_batch_item it{};
                it.target_addr = darrs[b0 + k] + 0x20ULL;
                it.user_buf    = reinterpret_cast<uint64_t>(slab.data() + map_idx.size() * 48U);
                it.size        = 48U;
                batch.push_back(it);
                map_idx.push_back(b0 + k);
            }
            if (batch.empty() || !cli.BatchRead(batch)) continue;
            for (size_t m = 0; m < map_idx.size(); ++m) {
                if (batch[m].status != 0) continue;
                Ent24 e[2]{};
                std::memcpy(e, slab.data() + m * 48U, sizeof(e));
                for (int j = 0; j < 2; ++j) {
                    const uint64_t v = byte_mem::Client::UntagUserPtr(e[j].val);
                    if (e[j].hash >= 0 && byte_mem::Client::IsLikelyUserPtr(v)) {
                        attrs[map_idx[m]] = v;
                        break;
                    }
                }
            }
        }

        // Pass 4: attr + 0x18 -> uint32_t tier (1..7)
        std::vector<uint32_t> tiers(items.size(), 0U);
        for (size_t b0 = 0; b0 < items.size(); b0 += BYTE_MAX_BATCH_OPS) {
            batch.clear();
            std::vector<size_t> map_idx;
            map_idx.reserve(BYTE_MAX_BATCH_OPS);
            const size_t cnt = std::min<size_t>(BYTE_MAX_BATCH_OPS, items.size() - b0);
            for (size_t k = 0; k < cnt; ++k) {
                if (!byte_mem::Client::IsLikelyUserPtr(attrs[b0 + k])) continue;
                byte_batch_item it{};
                it.target_addr = attrs[b0 + k] + 0x18ULL;
                it.user_buf    = reinterpret_cast<uint64_t>(&tiers[b0 + k]);
                it.size        = 4U;
                batch.push_back(it);
                map_idx.push_back(b0 + k);
            }
            if (batch.empty() || !cli.BatchRead(batch)) continue;
            for (size_t m = 0; m < map_idx.size(); ++m) {
                if (batch[m].status != 0) continue;
                const uint32_t t = tiers[map_idx[m]];
                if (t >= 1U && t <= 7U) {
                    out_tiers[items[map_idx[m]].sid] = static_cast<uint8_t>(t);
                }
            }
        }
    }

    bool LoadCatalog(const byte_mem::Client& cli, const RuntimeCopsOffsets& co, int32_t pid, uint64_t il2cpp_base, uint64_t il2cpp_end) {
        if (pid <= 0 || il2cpp_base == 0) return false;
        cached_il2cpp   = il2cpp_base;
        cached_il2cpp_e = il2cpp_end;
        if (!active_pairs.empty() && catalog_pid == pid) Restore3DDicts(cli, co, false);

        std::vector<uint64_t> stores;
        if (!GetServiceLocatorStores(cli, co, il2cpp_base, il2cpp_end, stores)) {
            diag = "Loading...";
            return false;
        }

        uint64_t skin_grp_arr = 0, item_grp_arr = 0;
        int32_t  skin_grp_len = 0, item_grp_len = 0;
        for (uint64_t store : stores) {
            uint64_t garr = 0; int32_t glen = 0; std::string cls_nm;
            if (!IdentifyStoreInnerClass(cli, store, garr, glen, cls_nm)) continue;
            if (skin_grp_arr == 0 && cls_nm.find("O7C2FB33C1") != std::string::npos) {
                skin_grp_arr = garr; skin_grp_len = glen;
            } else if (item_grp_arr == 0 && cls_nm.find("OF63B5BBA5") != std::string::npos) {
                item_grp_arr = garr; item_grp_len = glen;
            }
        }
        if (skin_grp_arr == 0) {
            diag = "Catalog not ready";
            return false;
        }

        // Load official Rarity Tiers (T1..T7) from OF63B5BBA5[]
        std::unordered_map<uint32_t, uint8_t> tier_map;
        if (item_grp_arr != 0) LoadWeaponTiers(cli, item_grp_arr, item_grp_len, tier_map);

        std::vector<uint64_t> grp_ptrs(static_cast<size_t>(skin_grp_len), 0ULL);
        if (!cli.ReadRaw(skin_grp_arr + 0x20ULL, grp_ptrs.data(), static_cast<uint32_t>(skin_grp_len * 8))) return false;

        std::vector<SkinWeaponGroup> new_cat;
        std::unordered_map<uint32_t, uint32_t>    new_s2w;
        std::unordered_map<uint32_t, std::string> new_s2n;
        std::unordered_map<uint32_t, uint64_t>    new_s2o;
        std::unordered_map<uint32_t, uint64_t>    new_s2d;
        std::unordered_map<uint32_t, uint32_t>    new_def;
        uint64_t found_dict_cls = 0;
        int tot_sk = 0;
        int tot_tiered = 0;

        std::vector<uint8_t> slab(BYTE_MAX_BATCH_OPS * 40U, 0U);
        std::vector<byte_batch_item> batch;
        batch.reserve(BYTE_MAX_BATCH_OPS);

        for (int g = 0; g < skin_grp_len; ++g) {
            const uint64_t gp = byte_mem::Client::UntagUserPtr(grp_ptrs[static_cast<size_t>(g)]);
            if (!byte_mem::Client::IsLikelyUserPtr(gp)) continue;
            uint64_t sarr = 0; int32_t slen = 0; uint32_t wid = 0;
            cli.Read<uint64_t>(gp + 0x10ULL, sarr);
            cli.Read<uint32_t>(gp + 0x34ULL, wid);
            sarr = byte_mem::Client::UntagUserPtr(sarr);
            if (!byte_mem::Client::IsLikelyUserPtr(sarr) ||
                !cli.Read<int32_t>(sarr + 0x18ULL, slen) || slen <= 0 || slen > 1024) continue;

            std::vector<uint64_t> raw_ptrs(static_cast<size_t>(slen), 0ULL);
            if (!cli.ReadRaw(sarr + 0x20ULL, raw_ptrs.data(), static_cast<uint32_t>(slen * 8))) continue;
            std::vector<uint64_t> valid_ptrs;
            valid_ptrs.reserve(static_cast<size_t>(slen));
            for (uint64_t ip : raw_ptrs) {
                ip = byte_mem::Client::UntagUserPtr(ip);
                if (byte_mem::Client::IsLikelyUserPtr(ip)) valid_ptrs.push_back(ip);
            }
            if (valid_ptrs.empty()) continue;

            SkinWeaponGroup grp{};
            grp.weapon_id = wid;
            grp.skins.reserve(valid_ptrs.size());
            std::string raw_wpn_nm;

            for (size_t b0 = 0; b0 < valid_ptrs.size(); b0 += BYTE_MAX_BATCH_OPS) {
                batch.clear();
                const size_t cnt = std::min<size_t>(BYTE_MAX_BATCH_OPS, valid_ptrs.size() - b0);
                for (size_t k = 0; k < cnt; ++k) {
                    byte_batch_item it{};
                    it.target_addr = valid_ptrs[b0 + k];
                    it.user_buf    = reinterpret_cast<uint64_t>(slab.data() + k * 40U);
                    it.size        = 40U;
                    batch.push_back(it);
                }
                if (!cli.BatchRead(batch)) continue;
                for (size_t k = 0; k < cnt; ++k) {
                    if (batch[k].status != 0) continue;
                    const uint8_t* p = slab.data() + k * 40U;
                    uint64_t dptr = 0, nm_ptr = 0;
                    uint32_t sid = 0;
                    std::memcpy(&dptr,   p + 0x10, 8);
                    std::memcpy(&sid,    p + 0x18, 4);
                    std::memcpy(&nm_ptr, p + 0x20, 8);
                    dptr = byte_mem::Client::UntagUserPtr(dptr);
                    if (sid == 0 || !byte_mem::Client::IsLikelyUserPtr(dptr)) continue;
                    if (found_dict_cls == 0) {
                        uint64_t dc = 0;
                        if (cli.Read<uint64_t>(dptr, dc)) found_dict_cls = byte_mem::Client::UntagUserPtr(dc);
                    }
                    std::string full_nm;
                    if (!ReadIl2CppUtf16Safe(cli, nm_ptr, full_nm, 48)) continue;

                    std::string wpn_pfx = full_nm;
                    std::string sk_short = full_nm;
                    const size_t dash = full_nm.find('-');
                    if (dash != std::string::npos && dash > 0 && dash + 1 < full_nm.size()) {
                        wpn_pfx  = full_nm.substr(0, dash);
                        sk_short = full_nm.substr(dash + 1);
                    }
                    if (raw_wpn_nm.empty()) raw_wpn_nm = wpn_pfx;

                    const bool has_def_str = (full_nm.find("Default") != std::string::npos);

                    uint8_t tier = 1U;
                    auto it_t = tier_map.find(sid);
                    if (it_t != tier_map.end()) {
                        tier = it_t->second;
                        ++tot_tiered;
                    } else if (wid == 103U && sid != 8039U && full_nm != "Knife-Default") {
                        tier = 6U;
                    }

                    // Starter default check: for Knives (wid=103), ONLY Knife-Default (sid=8039, T1) is the free starter knife!
                    // Premium knife defaults (Kabar-Default=731, Kukri-Default, Remix-Default, etc.) are T6 models!
                    const bool is_starter_def = (wid == 103U)
                        ? (sid == 8039U || full_nm == "Knife-Default" || (has_def_str && tier == 1U))
                        : (has_def_str && tier == 1U);

                    if (wid == 103U && sid == 8039U) {
                        grp.default_skin_id = sid;
                    } else if (is_starter_def && (wid != 103U || grp.default_skin_id != 8039U)) {
                        grp.default_skin_id = sid;
                    } else if (grp.default_skin_id == 0 && has_def_str) {
                        grp.default_skin_id = sid;
                    }

                    // For Knives (wid=103), keep the knife model prefix (e.g. "Karambit - Fade", "Balisong - ...")!
                    if (wid == 103U && dash != std::string::npos && dash > 0 && dash + 1 < full_nm.size()) {
                        sk_short = wpn_pfx + " - " + sk_short;
                    }

                    SkinCatalogEntry ent{};
                    ent.obj_va       = valid_ptrs[b0 + k];
                    ent.orig_dict_va = dptr;
                    ent.skin_id      = sid;
                    ent.weapon_id    = wid;
                    ent.tier         = tier;
                    ent.is_default   = is_starter_def;
                    ent.skin_name    = sk_short;
                    ent.full_name    = full_nm;
                    grp.skins.push_back(std::move(ent));
                    new_s2w[sid] = wid;
                    new_s2n[sid] = sk_short;
                    new_s2o[sid] = valid_ptrs[b0 + k];
                    new_s2d[sid] = dptr;
                }
            }
            if (grp.skins.size() < 2) continue;
            if (raw_wpn_nm.empty()) raw_wpn_nm = "Weapon " + std::to_string(wid);
            grp.weapon_name = FriendlyWeaponName(wid, raw_wpn_nm);
            grp.category    = ClassifyWeaponCategory(wid, grp.weapon_name);

            // Sort BEST-FIRST: highest Rarity Tier (T7 -> T1) at top, Default at bottom!
            std::sort(grp.skins.begin(), grp.skins.end(), [](const SkinCatalogEntry& a, const SkinCatalogEntry& b) {
                if (a.is_default != b.is_default) return !a.is_default;
                if (a.tier != b.tier) return a.tier > b.tier;
                return a.skin_name < b.skin_name;
            });
            if (grp.default_skin_id != 0) new_def[wid] = grp.default_skin_id;
            tot_sk += static_cast<int>(grp.skins.size());
            new_cat.push_back(std::move(grp));
        }

        std::sort(new_cat.begin(), new_cat.end(), [](const SkinWeaponGroup& a, const SkinWeaponGroup& b) {
            return a.weapon_name < b.weapon_name;
        });

        if (new_cat.empty()) {
            diag = "Catalog empty";
            return false;
        }
        catalog        = std::move(new_cat);
        skin_to_wid    = std::move(new_s2w);
        skin_to_name   = std::move(new_s2n);
        skin_to_obj    = std::move(new_s2o);
        skin_to_dict   = std::move(new_s2d);
        default_by_wid = std::move(new_def);
        dict_klass_va  = found_dict_cls;
        total_skins    = tot_sk;
        tiered_cnt     = tot_tiered;
        catalog_pid    = pid;
        synced_ver     = 0;
        {
            std::lock_guard<std::mutex> lk(g_eng.skin_mtx);
            g_eng.skin_catalog = catalog;
            if (g_eng.ui_selected_wpn_idx >= static_cast<int>(catalog.size())) g_eng.ui_selected_wpn_idx = 0;
        }
        return true;
    }

    static std::string InspectSkinObjDict(const byte_mem::Client& cli, uint32_t sid, uint64_t obj_va, uint64_t orig_dict) {
        if (!byte_mem::Client::IsLikelyUserPtr(obj_va)) return "null";
        uint64_t cur_d = 0, p28 = 0;
        cli.Read<uint64_t>(obj_va + 0x10ULL, cur_d);
        cli.Read<uint64_t>(obj_va + 0x28ULL, p28);
        cur_d = byte_mem::Client::UntagUserPtr(cur_d);
        p28   = byte_mem::Client::UntagUserPtr(p28);
        const uint64_t dptr = byte_mem::Client::IsLikelyUserPtr(orig_dict) ? orig_dict : cur_d;
        int32_t dcnt = -1, dlen = 0; uint64_t darr = 0;
        if (byte_mem::Client::IsLikelyUserPtr(dptr)) {
            cli.Read<uint64_t>(dptr + 0x18ULL, darr);
            cli.Read<int32_t>(dptr + 0x20ULL, dcnt);
            darr = byte_mem::Client::UntagUserPtr(darr);
            if (byte_mem::Client::IsLikelyUserPtr(darr)) cli.Read<int32_t>(darr + 0x18ULL, dlen);
        }
        char hdr[96];
        std::snprintf(hdr, sizeof(hdr), "sid=%u(cnt=%d,sw=%d,p28=%d)[", sid, dcnt,
                      (cur_d != orig_dict) ? 1 : 0, byte_mem::Client::IsLikelyUserPtr(p28) ? 1 : 0);
        std::string out = hdr;
        if (byte_mem::Client::IsLikelyUserPtr(darr) && dlen > 0 && dlen <= 32) {
            struct Ent24 { int32_t hash; int32_t next; uint64_t key; uint64_t val; };
            std::vector<Ent24> ents(static_cast<size_t>(dlen));
            if (cli.ReadRaw(darr + 0x20ULL, ents.data(), static_cast<uint32_t>(dlen * sizeof(Ent24)))) {
                bool first = true;
                for (int i = 0; i < dlen; ++i) {
                    if (ents[i].hash < 0 || !byte_mem::Client::IsLikelyUserPtr(ents[i].val)) continue;
                    const uint64_t v = byte_mem::Client::UntagUserPtr(ents[i].val);
                    uint64_t s18 = 0, s20 = 0; std::string t18, t20;
                    cli.Read<uint64_t>(v + 0x18ULL, s18);
                    cli.Read<uint64_t>(v + 0x20ULL, s20);
                    ReadIl2CppUtf16Safe(cli, s18, t18, 36);
                    ReadIl2CppUtf16Safe(cli, s20, t20, 24);
                    if (!first) out += ", ";
                    first = false;
                    out += t20 + ":" + t18;
                }
            }
        }
        out += "]";
        return out;
    }

    // GC-Safe Bijective Pair-Swap + Live Mid-Match Cache Invalidation + Match-Exit Knife Teardown Guard!
    void Sync3DPairs(const byte_mem::Client& cli, const RuntimeCopsOffsets& co,
                     const std::unordered_map<uint32_t, uint32_t>& targets,
                     const std::unordered_map<uint32_t, uint32_t>& sources,
                     bool hold_knife_vanilla) {
        if (!cli.IsOpen() || catalog.empty()) return;

        // 1) Undo any active weapon swap that was removed, changed, or temporarily held vanilla for Match->Lobby teardown
        for (auto it = active_pairs.begin(); it != active_pairs.end(); ) {
            const uint32_t wid = it->first;
            const bool guard_this = (hold_knife_vanilla && wid == 103U);
            auto it_t = targets.find(wid);
            const uint32_t want_tgt = guard_this ? 0U : ((it_t != targets.end()) ? it_t->second : 0U);
            uint32_t want_src = default_by_wid.count(wid) ? default_by_wid[wid] : 0U;
            auto it_s = sources.find(wid);
            if (it_s != sources.end() && it_s->second != 0U) want_src = it_s->second;

            if (want_tgt == 0U || want_src == 0U || want_src == want_tgt ||
                it->second.src_sid != want_src || it->second.tgt_sid != want_tgt) {
                UndoPairSwap(cli, co, it->second, !guard_this);
                it = active_pairs.erase(it);
            } else {
                ++it;
            }
        }

        // 2) Apply new bijective pair swaps + salt runtime caches
        for (const auto& kv : targets) {
            const uint32_t wid     = kv.first;
            const uint32_t tgt_sid = kv.second;
            if (hold_knife_vanilla && wid == 103U) continue;
            if (tgt_sid == 0U || active_pairs.count(wid)) continue;

            uint32_t src_sid = default_by_wid.count(wid) ? default_by_wid[wid] : 0U;
            auto it_s = sources.find(wid);
            if (it_s != sources.end() && it_s->second != 0U) src_sid = it_s->second;
            if (src_sid == 0U || src_sid == tgt_sid) continue;

            auto it_so = skin_to_obj.find(src_sid),  it_to = skin_to_obj.find(tgt_sid);
            auto it_sd = skin_to_dict.find(src_sid), it_td = skin_to_dict.find(tgt_sid);
            if (it_so == skin_to_obj.end() || it_to == skin_to_obj.end() ||
                it_sd == skin_to_dict.end() || it_td == skin_to_dict.end()) continue;

            const uint64_t src_obj = it_so->second, tgt_obj = it_to->second;
            const uint64_t src_d   = it_sd->second, tgt_d   = it_td->second;
            if (src_obj == tgt_obj || src_d == tgt_d) continue;
            if (!VerifyDictAlive(cli, src_d) || !VerifyDictAlive(cli, tgt_d)) continue;

            if (cli.WriteRaw(src_obj + 0x10ULL, &tgt_d, sizeof(tgt_d)) &&
                cli.WriteRaw(tgt_obj + 0x10ULL, &src_d, sizeof(src_d))) {
                ActivePairSwap sw{};
                sw.weapon_id = wid;
                sw.src_sid   = src_sid;
                sw.tgt_sid   = tgt_sid;
                sw.src_obj   = src_obj;
                sw.tgt_obj   = tgt_obj;
                sw.src_dict  = src_d;
                sw.tgt_dict  = tgt_d;
                active_pairs[wid] = sw;
                InvalidateSkinCaches(cli, co, wid, src_sid);
            }
        }
        swapped_3d_cnt = static_cast<int>(active_pairs.size());
    }

    bool InstallIconHook(const byte_mem::Client& cli, int32_t pid, uint64_t base) {
#ifdef BYTE_NO_TEXT_PATCH
        (void)cli; (void)pid; (void)base;
        return false;
#else
        if (drv_has_cow < 0 && cli.IsOpen()) drv_has_cow = cli.HasTextPatch() ? 1 : 0;
        if (patched && patched_pid == pid) return true;
        if (!cli.IsOpen() || drv_has_cow != 1 || pid <= 0 || base == 0) return false;
        const uint64_t hva = base + kHookRva, cva = base + kCaveRva, dva = base + kDataRva;
        uint32_t cur = 0;
        if (!cli.ReadTextPatch(hva, &cur, sizeof(cur))) return false;
        if (cur != kOrigInsn && cur != kHookBranch) return false;

        RemapBlock zb{};
        if (!cli.WriteRaw(dva, &zb, sizeof(zb))) return false;

        uint32_t tramp[25]{}, verify[25]{};
        BuildTrampoline(tramp);
        if (!cli.WriteTextPatch(cva, tramp, sizeof(tramp)) ||
            !cli.ReadTextPatch(cva, verify, sizeof(verify)) || std::memcmp(tramp, verify, sizeof(tramp)) != 0)
            return false;

        const uint32_t hook = kHookBranch;
        uint32_t verify_hook = 0;
        if (!cli.WriteTextPatch(hva, &hook, sizeof(hook)) ||
            !cli.ReadTextPatch(hva, &verify_hook, sizeof(verify_hook)) || verify_hook != hook)
            return false;

        patched = true; patched_pid = pid; hook_va = hva; cave_va = cva; data_va = dva;
        orig_insn = kOrigInsn;
        return true;
#endif
    }

    void SyncIconRemapTable(const byte_mem::Client& cli,
                            const std::unordered_map<uint32_t, uint32_t>& targets,
                            const std::unordered_map<uint32_t, uint32_t>& sources) {
        if (!patched || !data_va) return;
        RemapBlock blk{};
        blk.enabled = 1U;
        uint32_t cnt = 0;
        for (const auto& kv : targets) {
            const uint32_t wid = kv.first, to_id = kv.second;
            if (to_id == 0U || cnt >= kMaxRemaps) continue;
            uint32_t from_id = default_by_wid.count(wid) ? default_by_wid[wid] : 0U;
            auto it_s = sources.find(wid);
            if (it_s != sources.end() && it_s->second != 0U) from_id = it_s->second;
            if (from_id == 0U || from_id == to_id) continue;
            blk.entries[cnt++] = RemapPair{ from_id, to_id };
        }
        blk.count = cnt;
        cli.WriteRaw(data_va + 0x10ULL, blk.entries, sizeof(blk.entries));
        const uint32_t hdr[2] = { blk.enabled, blk.count };
        cli.WriteRaw(data_va, hdr, sizeof(hdr));
    }

    void Tick(const byte_mem::Client& cli, const RuntimeCopsOffsets& co, const OverlayConfig& cfg,
              const WorldSnapshot& ws, bool scan_req, bool restore_req, bool dump_req) {
        if (patched && ws.cops_pid != patched_pid) ClearForDeadProcess();
        if (catalog_pid > 0 && ws.cops_pid != catalog_pid) ClearForDeadProcess();

        const bool match_alive = (ws.master_inst != 0 && ws.char_dict_mgr != 0 && ws.has_vp);
        const auto now_tp = std::chrono::steady_clock::now();
        bool guard_changed = false;
        if (match_alive) {
            was_in_match = true;
            if (knife_guard_on) { knife_guard_on = false; guard_changed = true; }
        } else if (was_in_match) {
            // Match just ended / EXIT tapped -> immediately restore wid=103 (Knives) to vanilla while Match unloads & Lobby loads!
            was_in_match = false;
            if (active_pairs.count(103U)) {
                knife_guard_on    = true;
                knife_guard_until = now_tp + std::chrono::milliseconds(7000);
                guard_changed     = true;
            }
        } else if (knife_guard_on && now_tp >= knife_guard_until) {
            knife_guard_on = false;
            guard_changed  = true;
        }

        if (restore_req) {
            {
                std::lock_guard<std::mutex> lk(g_eng.skin_mtx);
                g_eng.skin_targets.clear();
                g_eng.skin_sources.clear();
                ++g_eng.skin_targets_ver;
            }
            Restore3DDicts(cli, co, true);
            active_swaps = 0;
            synced_ver = 0;
            SetToast("All skins reset");
        }

        if (ws.cops_pid <= 0 || ws.il2cpp_base == 0) {
            if (patched || !active_pairs.empty()) Restore(cli, co, false);
            diag = "Waiting for game";
            return;
        }
        cached_il2cpp   = ws.il2cpp_base;
        cached_il2cpp_e = ws.il2cpp_end;

        const bool want_cat = scan_req || (catalog.empty() && (cfg.skin_enabled || (cfg.menu_open && cfg.active_page == 4)));
        if (want_cat) {
            if (LoadCatalog(cli, co, ws.cops_pid, ws.il2cpp_base, ws.il2cpp_end) && scan_req) {
                SetToast("Loaded " + std::to_string(total_skins) + " skins");
            }
        }

        if (!cfg.skin_enabled) {
            if (patched || !active_pairs.empty()) Restore(cli, co, true);
            else diag = "OFF";
            return;
        }

        bool icon_state_changed = false;
        if (cfg.skin_icon_hook && match_alive) {
            if (!patched && InstallIconHook(cli, ws.cops_pid, ws.il2cpp_base)) icon_state_changed = true;
        } else if (patched) {
            RestoreIconHook(cli);
        }

        if (patched && data_va && (++poll_tick % 12U) == 0U) {
            uint32_t tel[2]{};
            if (cli.ReadRaw(data_va + 0x08ULL, tel, sizeof(tel))) {
                hits = tel[0];
                if (tel[1] != 0 && tel[1] != last_seen_id) {
                    last_seen_id = tel[1];
                    auto it_n = skin_to_name.find(last_seen_id);
                    last_seen_name = (it_n != skin_to_name.end()) ? it_n->second : ("ID:" + std::to_string(last_seen_id));
                }
            }
        }

        uint64_t cur_ver = 0;
        std::unordered_map<uint32_t, uint32_t> targets_copy, sources_copy;
        {
            std::lock_guard<std::mutex> lk(g_eng.skin_mtx);
            cur_ver = g_eng.skin_targets_ver;
            if (cur_ver != synced_ver || icon_state_changed || guard_changed || dump_req) {
                targets_copy = g_eng.skin_targets;
                sources_copy = g_eng.skin_sources;
            }
        }
        if (cur_ver != synced_ver || icon_state_changed || guard_changed) {
            Sync3DPairs(cli, co, targets_copy, sources_copy, knife_guard_on);
            if (patched) SyncIconRemapTable(cli, targets_copy, sources_copy);
            active_swaps = static_cast<int>(targets_copy.size());
            synced_ver   = cur_ver;
        }

        if (dump_req && !catalog.empty()) {
            uint32_t ksrc = default_by_wid.count(103U) ? default_by_wid[103U] : 0U;
            auto its = sources_copy.find(103U);
            if (its != sources_copy.end() && its->second != 0U) ksrc = its->second;
            uint32_t ktgt = targets_copy.count(103U) ? targets_copy[103U] : 0U;
            std::string kd;
            if (ksrc != 0U && skin_to_obj.count(ksrc)) {
                kd += "SRC:" + InspectSkinObjDict(cli, ksrc, skin_to_obj[ksrc], skin_to_dict[ksrc]);
            }
            if (ktgt != 0U && skin_to_obj.count(ktgt)) {
                if (!kd.empty()) kd += " | ";
                kd += "TGT:" + InspectSkinObjDict(cli, ktgt, skin_to_obj[ktgt], skin_to_dict[ktgt]);
            }
            knife_diag = kd;
        }

        char db[64];
        if (knife_guard_on) std::snprintf(db, sizeof(db), "%d Active (Guard)", swapped_3d_cnt);
        else                std::snprintf(db, sizeof(db), "%d Active", swapped_3d_cnt);
        diag = db;
    }
};


// Instant Frame-1 Look-Angle Validator + Flick-Away Yield Guard
struct LookAngleCalibrator {
    uint64_t tracked_local = 0;
    std::chrono::steady_clock::time_point settle_until{};
    std::chrono::steady_clock::time_point user_yield_until{};
    float yaw_sign = 1.0f;
    float pitch_sign = -1.0f;
    float last_written_yaw = 0.0f;
    float last_written_pitch = 0.0f;
    bool has_last_written = false;
    bool verified_live = false;
    bool wrote_last_tick = false;

    void Reset() {
        tracked_local = 0;
        has_last_written = false;
        verified_live = false;
        wrote_last_tick = false;
    }

    bool UpdateAndValidate(const byte_mem::Client& cli, const RuntimeCopsOffsets& co, WorldSnapshot& ws) {
        const auto now = std::chrono::steady_clock::now();
        if (!ws.has_w2c || !byte_mem::Client::IsLikelyUserPtr(ws.local_char) || !ws.local_from_lvm) {
            Reset();
            return false;
        }
        if (ws.local_char != tracked_local) {
            tracked_local = ws.local_char;
            settle_until = now + std::chrono::milliseconds(140);
            has_last_written = false;
            verified_live = false;
            wrote_last_tick = false;
        }

        float cur_pitch = 0.0f, cur_yaw = 0.0f;
        if (co.local_yaw_deg == co.local_pitch_deg + 4ULL) {
            float py[2]{};
            if (!cli.ReadRaw(ws.local_char + co.local_pitch_deg, py, sizeof(py))) return false;
            cur_pitch = py[0]; cur_yaw = py[1];
        } else {
            if (!cli.Read<float>(ws.local_char + co.local_pitch_deg, cur_pitch) ||
                !cli.Read<float>(ws.local_char + co.local_yaw_deg,   cur_yaw)) {
                return false;
            }
        }
        if (!std::isfinite(cur_pitch) || !std::isfinite(cur_yaw) ||
            std::fabs(cur_pitch) > 86.0f || std::fabs(cur_yaw) > 720.0f) {
            return false;
        }
        ws.local_cur_pitch = cur_pitch;
        ws.local_cur_yaw   = cur_yaw;

        if (wrote_last_tick && has_last_written) {
            const float user_dy = std::fabs(WrapDeg180(cur_yaw - last_written_yaw));
            const float user_dp = std::fabs(cur_pitch - last_written_pitch);
            if (user_dy > 3.5f || user_dp > 2.8f) {
                user_yield_until = now + std::chrono::milliseconds(140);
            }
        }
        wrote_last_tick = false;

        const float yaw_diff   = std::fabs(WrapDeg180(cur_yaw - ws.cam_world_yaw));
        const float pitch_diff = std::fabs(cur_pitch + ws.cam_world_pitch_up);
        verified_live = (yaw_diff < 30.0f && pitch_diff < 30.0f);

        ws.look_cal_ok     = verified_live;
        ws.look_yaw_sign   = 1.0f;
        ws.look_pitch_sign = -1.0f;
        return (now >= settle_until) && verified_live;
    }
};

static bool TickCopsSoftAimlock(const byte_mem::Client& cli, const RuntimeCopsOffsets& co,
                                const OverlayConfig& cfg, const WorldSnapshot& ws,
                                LookAngleCalibrator& cal, bool any_touch, bool right_touch, bool cal_ready) {
    static uint64_t last_target_pawn = 0;
    static std::chrono::steady_clock::time_point dwell_until{};
    const auto now_tp = std::chrono::steady_clock::now();
    if (!cfg.aim_lock_enabled || !cal_ready || !ws.has_vp || !ws.has_w2c || ws.enemies.empty()) {
        last_target_pawn = 0;
        return false;
    }
    if (now_tp < cal.user_yield_until) return false;
    const bool allowed_touch = cfg.aim_right_only ? right_touch : any_touch;
    if (cfg.aim_touch_only && !allowed_touch) { last_target_pawn = 0; return false; }
    if (cfg.aim_vis_only && !ws.aa_has_vis_target) {
        last_target_pawn = 0;
        return false;
    }
    if (!byte_mem::Client::IsLikelyUserPtr(ws.local_char)) { last_target_pawn = 0; return false; }

    const byte_mem::Vec3 eye = ws.cam_pos;
    if (!IsPlausibleWorldCoord(eye)) return false;

    const float sw = static_cast<float>(g_eng.screen_w.load(std::memory_order_relaxed));
    const float sh = static_cast<float>(g_eng.screen_h.load(std::memory_order_relaxed));
    if (sw <= 10.0f || sh <= 10.0f) return false;
    const float S = std::clamp(std::min(sw, sh) / 720.0f, 0.85f, 1.55f);
    const float cx = sw * 0.5f, cy = sh * 0.5f;
    const float max_r = std::clamp(cfg.fov_radius * S, 24.0f, std::max(sw, sh) * 0.42f);
    const float max_r2 = max_r * max_r;

    const EnemySnap* best = nullptr;
    byte_mem::Vec3 best_pt{};
    float best_score = FLT_MAX;

    for (const auto& e : ws.enemies) {
        if (e.is_bot && !cfg.esp_ffa_all) continue;
        byte_mem::Vec3 aim_pt = e.head;
        if (cfg.aim_target_bone == 1) {
            aim_pt = byte_mem::Vec3{ (e.head.x + e.root.x) * 0.5f, e.root.y + e.eye_h * 0.72f, (e.head.z + e.root.z) * 0.5f };
        }
        float sx = 0, sy = 0;
        if (!WorldToScreenVP(ws.vp, aim_pt, sw, sh, sx, sy)) continue;
        const float dx = sx - cx, dy = sy - cy;
        const float d2 = dx * dx + dy * dy;
        if (d2 >= max_r2) continue;
        float score = std::sqrt(d2) * (1.0f + 0.018f * std::clamp(e.dist, 0.0f, 100.0f));
        if (ws.aa_target != 0 && (e.pawn == ws.aa_target || e.player_view == ws.aa_target)) {
            score *= 0.25f;
        }
        if (score < best_score) { best_score = score; best = &e; best_pt = aim_pt; }
    }
    if (!best) { last_target_pawn = 0; return false; }

    if (best->pawn != last_target_pawn) {
        last_target_pawn = best->pawn;
        dwell_until = now_tp + std::chrono::milliseconds(15);
        return false;
    }
    if (now_tp < dwell_until) return false;

    const float spd2 = best->vel.x * best->vel.x + best->vel.y * best->vel.y + best->vel.z * best->vel.z;
    if (spd2 > 0.25f && spd2 < 144.0f) {
        best_pt.x += best->vel.x * 0.032f;
        best_pt.y += best->vel.y * 0.032f;
        best_pt.z += best->vel.z * 0.032f;
    }

    const float dx = best_pt.x - eye.x;
    const float dy = best_pt.y - eye.y;
    const float dz = best_pt.z - eye.z;
    const float horiz = std::sqrt(dx * dx + dz * dz);
    if (!std::isfinite(horiz) || horiz < 0.2f) return false;

    const float tgt_world_yaw      = std::atan2(dx, dz) * kRad2Deg;
    const float tgt_world_pitch_up = std::atan2(dy, horiz) * kRad2Deg;
    const float err_yaw_deg        = WrapDeg180(tgt_world_yaw - ws.cam_world_yaw);
    const float err_pitch_up_deg   = tgt_world_pitch_up - ws.cam_world_pitch_up;
    const float ang_deg            = std::sqrt(err_yaw_deg * err_yaw_deg + err_pitch_up_deg * err_pitch_up_deg);
    if (!std::isfinite(ang_deg) || ang_deg < 0.08f || ang_deg > 28.0f) return false;

    const float inner_boost = (ang_deg < 5.0f) ? (1.0f + (5.0f - ang_deg) * 0.06f) : 1.0f;
    static std::mt19937 jrng(static_cast<uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count()));
    static std::uniform_real_distribution<float> jdist(0.96f, 1.04f);
    const float gain = std::clamp(cfg.aim_smooth * inner_boost * jdist(jrng), 0.04f, 0.90f);

    const float step_yaw   = std::clamp( err_yaw_deg      * gain, -10.0f, 10.0f);
    const float step_pitch = std::clamp(-err_pitch_up_deg * gain,  -8.0f,  8.0f);
    const float next_pitch = std::clamp(ws.local_cur_pitch + step_pitch, -85.0f, 85.0f);
    const float next_yaw   = ws.local_cur_yaw + step_yaw;

    const bool w1 = cli.WriteRaw(ws.local_char + co.local_pitch_deg, &next_pitch, sizeof(next_pitch));
    const bool w2 = cli.WriteRaw(ws.local_char + co.local_yaw_deg,   &next_yaw,   sizeof(next_yaw));
    if (w1 || w2) {
        cal.wrote_last_tick    = true;
        cal.last_written_pitch = next_pitch;
        cal.last_written_yaw   = next_yaw;
        cal.has_last_written   = true;
    }
    return w1 && w2;
}

static bool TickCopsSafeRecoilControl(const byte_mem::Client& cli, const RuntimeCopsOffsets& co,
                                      const OverlayConfig& cfg, const WorldSnapshot& ws,
                                      LookAngleCalibrator& cal, bool right_touch, bool cal_ready) {
    static float prev_cam_p = 0.0f;
    static float prev_cur_p = 0.0f;
    static bool has_prev = false;
    if (!cfg.recoil_enabled || cfg.recoil_reduce <= 0.01f || !cal_ready || !ws.has_w2c || !right_touch) {
        has_prev = false;
        return false;
    }
    if (!has_prev) {
        prev_cam_p = ws.cam_world_pitch_up;
        prev_cur_p = ws.local_cur_pitch;
        has_prev = true;
        return false;
    }
    const float d_cam_p = ws.cam_world_pitch_up - prev_cam_p;
    const float d_cur_p = ws.local_cur_pitch    - prev_cur_p;
    prev_cam_p = ws.cam_world_pitch_up;
    prev_cur_p = ws.local_cur_pitch;

    const float pure_recoil_up = d_cam_p + d_cur_p;
    if (pure_recoil_up <= 0.22f || pure_recoil_up >= 4.5f) return false;

    const float pull_down_deg = std::clamp(pure_recoil_up * cfg.recoil_reduce, 0.0f, 2.5f);
    const float next_pitch = std::clamp(ws.local_cur_pitch + pull_down_deg, -85.0f, 85.0f);
    prev_cur_p = next_pitch;
    const bool ok = cli.WriteRaw(ws.local_char + co.local_pitch_deg, &next_pitch, sizeof(next_pitch));
    if (ok) {
        cal.wrote_last_tick    = true;
        cal.last_written_pitch = next_pitch;
        cal.last_written_yaw   = ws.local_cur_yaw;
        cal.has_last_written   = true;
    }
    return ok;
}

// =========================================================================
// Background Kernel Memory Reader Thread (~100Hz active, zero-poll All-OFF)
// =========================================================================
struct CopsDictEntry {
    int32_t hash_code;
    int32_t next;
    int32_t key;
    int32_t pad;
    uint64_t value;
};
static_assert(sizeof(CopsDictEntry) == 24, "Unexpected CopsDictEntry size");

static void ReaderThreadMain() {
    prctl(PR_SET_NAME, "Binder:2", 0, 0, 0);
    byte_mem::Client cli;
    if (!cli.Open(g_eng.dev_path)) {
        const std::string fb = DC_STR("/dev/diag_ipc0");
        if (!cli.Open(fb)) return;
    }

    // Layer 4: publish dup'd fd once for RenderThread's cam_cli to AdoptFd
    if (cli.IsOpen()) {
        const int shared = cli.DupFd();
        if (shared >= 0) {
            const int prev = g_eng.shared_drv_fd.exchange(shared, std::memory_order_acq_rel);
            if (prev >= 0) ::close(prev);
        }
    }
    if (cli.IsOpen() && cli.IsSealed()) {
        g_eng.hook_sealed.store(true, std::memory_order_release);
    }

    RuntimeCopsOffsets co = LoadCopsOffsetsIni(kCopsOffsetsIniPath().c_str());
    g_eng.active_w2c_off.store(co.native_cam_w2c, std::memory_order_relaxed);
    g_eng.active_proj_off.store(co.native_cam_proj, std::memory_order_relaxed);
    g_eng.active_prev_vp_off.store(co.native_cam_prev_vp, std::memory_order_relaxed);
    if (co.ini_loaded) SetToast("C-OPS profile loaded");

    int32_t cached_pid = -1;
    std::string cached_pkg;
    uint64_t cached_il2cpp = 0;
    uint64_t cached_il2cpp_end = 0;
    uint64_t cached_unity = 0;
    int pid_tick = 0;
    bool was_idle = false;
    auto last_telem_tp = std::chrono::steady_clock::now();

    struct VelTrack {
        byte_mem::Vec3 pos{};
        byte_mem::Vec3 vel{};
        float stride_phase = 0.0f;
        float stride_amp = 0.0f;
        byte_mem::Vec3 last_rel[5]{};
        int last_rel_cnt = 0;
        int32_t cached_pid = -1;
        std::string cached_nick;
        uint64_t cached_model = 0;
        uint64_t cached_rig_tr = 0;
        std::chrono::steady_clock::time_point last_rig_anim_tp{};
        std::chrono::steady_clock::time_point tp{};
        uint32_t last_seen = 0;
    };
    std::unordered_map<uint64_t, VelTrack> vel_map;
    uint32_t frame_seq = 0;
    CopsSilentAimState sa_state{};
    CopsSkinChangerState skin_state{};
    // Per-PID cached IL2CPP TypeInfo (static_fields & Il2CppClass* never relocate for a live PID!)
    uint64_t ti_cache_base = 0;
    uint64_t cached_cm_klass = 0, cached_cm_sf = 0, cached_cm_p1 = 0, cached_cm_p2 = 0;
    char     cached_cm_name[24]{};
    uint64_t cached_ms_klass = 0, cached_ms_sf = 0, cached_ms_p1 = 0, cached_ms_p2 = 0;
    char     cached_ms_name[24]{};
    LookAngleCalibrator look_cal{};
    TeamAutoDetector team_det{};
    CopsRuntimeIl2CppChain rt_chain{};
    int32_t cached_local_team = -1;
    uint64_t cached_team_master = 0;
    uint64_t cached_enemy_cls = 0;
    WorldSnapshot last_combat_ws{};
    std::string last_combat_rig_tree;

    while (g_eng.running.load(std::memory_order_relaxed)) {
        const auto loop_start = std::chrono::steady_clock::now();
        ++frame_seq;
        OverlayConfig cfg{};
        { std::lock_guard<std::mutex> lk(g_eng.cfg_mtx); cfg = g_eng.cfg; }
        g_eng.streamproof_flag.store(cfg.streamproof, std::memory_order_relaxed);
        g_eng.touch_rot_override.store(cfg.touch_rot_override, std::memory_order_relaxed);

        if (g_eng.seal_hook_req.exchange(false, std::memory_order_acq_rel)) {
            if (cli.IsOpen() && cli.SealHandshake()) {
                g_eng.hook_sealed.store(true, std::memory_order_release);
                SetToast("Kernel hook sealed", 2400);
            } else {
                SetToast("Seal failed (no active fd?)", 2400);
            }
        }

        if (g_eng.reload_ini_req.exchange(false, std::memory_order_acq_rel)) {
            co = LoadCopsOffsetsIni(kCopsOffsetsIniPath().c_str());
            ti_cache_base = 0;
            cached_cm_klass = cached_cm_sf = cached_ms_klass = cached_ms_sf = 0;
            g_eng.active_w2c_off.store(co.native_cam_w2c, std::memory_order_relaxed);
            g_eng.active_proj_off.store(co.native_cam_proj, std::memory_order_relaxed);
            g_eng.active_prev_vp_off.store(co.native_cam_prev_vp, std::memory_order_relaxed);
            SetToast(co.ini_loaded ? "Reloaded C-OPS profile" : "Reloaded (built-in defaults)");
        }

        const bool dump_req         = g_eng.dump_probe_req.exchange(false, std::memory_order_acq_rel);
        const bool skin_scan_req    = g_eng.skin_scan_req.exchange(false, std::memory_order_acq_rel);
        const bool skin_restore_req = g_eng.skin_restore_req.exchange(false, std::memory_order_acq_rel);
        const bool want_skin = skin_scan_req || skin_restore_req || cfg.skin_enabled || skin_state.patched || !skin_state.active_pairs.empty() ||
                               (cfg.menu_open && cfg.active_page == 4);
        const bool want_read = cfg.esp_enabled || cfg.radar_enabled || cfg.esp_threat_warn ||
                               cfg.aim_lock_enabled || cfg.recoil_enabled || cfg.sa_enabled || sa_state.patched ||
                               want_skin || dump_req;
        const bool want_telem = cfg.menu_open && (cfg.active_page == 0 || cfg.active_page == 2 || cfg.active_page == 4);

        if (!want_read && !want_telem) {
            if (!was_idle) {
                was_idle = true;
                WorldSnapshot empty{};
                empty.cops_pid = cached_pid;
                empty.pkg_name = cached_pkg;
                empty.il2cpp_base = cached_il2cpp;
                empty.unity_base = cached_unity;
                empty.ini_loaded = co.ini_loaded;
                empty.ini_ver = co.game_ver;
                empty.status = "Idle (All OFF)";
                { std::lock_guard<std::mutex> lk(g_eng.snap_mtx); g_eng.snap = std::move(empty); }
            }
            for (int sl = 0; sl < 10 && g_eng.running.load(std::memory_order_relaxed); ++sl) {
                if (g_eng.cfg_dirty.exchange(false, std::memory_order_acq_rel) ||
                    g_eng.dump_probe_req.load(std::memory_order_relaxed) ||
                    g_eng.reload_ini_req.load(std::memory_order_relaxed) ||
                    g_eng.skin_scan_req.load(std::memory_order_relaxed) ||
                    g_eng.skin_restore_req.load(std::memory_order_relaxed) ||
                    g_eng.seal_hook_req.load(std::memory_order_relaxed)) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(15));
            }
            continue;
        }
        was_idle = false;

        if (!want_read && want_telem) {
            if (std::chrono::duration_cast<std::chrono::milliseconds>(loop_start - last_telem_tp).count() < 500) {
                std::this_thread::sleep_for(std::chrono::milliseconds(25));
                continue;
            }
            last_telem_tp = loop_start;
        }

        if (cached_pid <= 0 || cached_il2cpp == 0 || cached_unity == 0 || (++pid_tick % 120) == 0) {
            std::string found_pkg;
            const int32_t np = FindCopsPidAuto(co, found_pkg);
            if (np != cached_pid) {
                sa_state.ClearForDeadProcess();
                skin_state.ClearForDeadProcess();
                ti_cache_base = 0;
                cached_cm_klass = cached_cm_sf = cached_ms_klass = cached_ms_sf = 0;
                look_cal.Reset();
                team_det.Reset();
                rt_chain.initialized = false;
                cached_local_team = -1;
                cached_team_master = 0;
                cached_enemy_cls = 0;
                last_combat_ws = WorldSnapshot{};
                last_combat_rig_tree.clear();
                cached_pid = np;
                cached_pkg = found_pkg;
                cached_il2cpp = 0;
                cached_il2cpp_end = 0;
                cached_unity = 0;
                vel_map.clear();
            }
            if (cached_pid > 0) {
                cli.SetTargetPid(cached_pid);
                if (cached_il2cpp == 0) cached_il2cpp = FindRealModuleBase(cached_pid, DC_STR("libil2cpp.so").c_str(), &cached_il2cpp_end);
                if (cached_unity  == 0) cached_unity  = FindRealModuleBase(cached_pid, DC_STR("libunity.so").c_str());
            }
        }

        WorldSnapshot ws{};
        ws.cops_pid = cached_pid;
        ws.pkg_name = cached_pkg;
        ws.il2cpp_base = cached_il2cpp;
        ws.il2cpp_end = cached_il2cpp_end;
        ws.unity_base = cached_unity;
        ws.ini_loaded = co.ini_loaded;
        ws.ini_ver = co.game_ver;
        ws.snap_tp = loop_start;

        if (cached_pid <= 0 || cached_il2cpp == 0) {
            ws.status = (cached_pid <= 0) ? "Waiting for target..." : "Resolving modules...";
            { std::lock_guard<std::mutex> lk(g_eng.snap_mtx); g_eng.snap = std::move(ws); }
            std::this_thread::sleep_for(std::chrono::milliseconds(120));
            continue;
        }

        rt_chain.EnsureInit(cli, cached_il2cpp);

        // 1. Resolve CameraManager & MasterSingleton TypeInfo (cached per PID — saves ~14 syscalls/tick!)
        if (ti_cache_base != cached_il2cpp || cached_cm_sf == 0 || cached_ms_sf == 0 || dump_req) {
            ti_cache_base = cached_il2cpp;
            cached_cm_klass = ResolveIl2CppTypeInfo(
                cli, cached_il2cpp, cached_il2cpp_end, co.rva_camera_manager_ti, co.il2cpp_static_fields,
                cached_cm_sf, &cached_cm_p1, &cached_cm_p2, cached_cm_name);
            cached_ms_klass = ResolveIl2CppTypeInfo(
                cli, cached_il2cpp, cached_il2cpp_end, co.rva_master_singleton_ti, co.il2cpp_static_fields,
                cached_ms_sf, &cached_ms_p1, &cached_ms_p2, cached_ms_name);
        }
        const uint64_t cm_klass = cached_cm_klass;
        const uint64_t cm_sf    = cached_cm_sf;
        const uint64_t ms_klass = cached_ms_klass;
        const uint64_t ms_sf    = cached_ms_sf;
        ws.cm_klass = cm_klass; ws.cam_static_fields = cm_sf;
        ws.cm_p1 = cached_cm_p1; ws.cm_p2 = cached_cm_p2; std::memcpy(ws.cm_name, cached_cm_name, 24);
        ws.ms_klass = ms_klass; ws.ms_static_fields = ms_sf;
        ws.ms_p1 = cached_ms_p1; ws.ms_p2 = cached_ms_p2; std::memcpy(ws.ms_name, cached_ms_name, 24);

        if (ms_sf != 0) {
            uint64_t master = 0;
            if (cli.Read<uint64_t>(ms_sf + co.master_static_inst, master)) {
                master = byte_mem::Client::UntagUserPtr(master);
                if (byte_mem::Client::IsLikelyUserPtr(master)) ws.master_inst = master;
            }
            if (ws.master_inst == 0 && ms_klass != 0) {
                for (uint64_t soff = 0x00ULL; soff <= 0x30ULL; soff += 8ULL) {
                    uint64_t cand = 0, ccls = 0;
                    if (cli.Read<uint64_t>(ms_sf + soff, cand)) {
                        cand = byte_mem::Client::UntagUserPtr(cand);
                        if (byte_mem::Client::IsLikelyUserPtr(cand) &&
                            cli.Read<uint64_t>(cand, ccls) &&
                            byte_mem::Client::UntagUserPtr(ccls) == ms_klass) {
                            ws.master_inst = cand;
                            break;
                        }
                    }
                }
            }
        }

        if (ws.master_inst != 0) {
            uint64_t cm = 0, cm_c = 0;
            if (cli.Read<uint64_t>(ws.master_inst + co.master_cam_mgr, cm)) {
                cm = byte_mem::Client::UntagUserPtr(cm);
                if (byte_mem::Client::IsLikelyUserPtr(cm)) {
                    if (cm_klass == 0 || (cli.Read<uint64_t>(cm, cm_c) && byte_mem::Client::UntagUserPtr(cm_c) == cm_klass))
                        ws.cam_mgr = cm;
                }
            }
            if (ws.cam_mgr == 0 && cm_klass != 0) {
                for (uint64_t off = 0x28ULL; off <= 0x68ULL; off += 8ULL) {
                    uint64_t cand = 0, ccls = 0;
                    if (cli.Read<uint64_t>(ws.master_inst + off, cand)) {
                        cand = byte_mem::Client::UntagUserPtr(cand);
                        if (byte_mem::Client::IsLikelyUserPtr(cand) &&
                            cli.Read<uint64_t>(cand, ccls) &&
                            byte_mem::Client::UntagUserPtr(ccls) == cm_klass) {
                            ws.cam_mgr = cand;
                            break;
                        }
                    }
                }
            }

            auto has_pv_dict = [&](uint64_t obj) -> bool {
                uint64_t d = 0, earr = 0; int32_t dcnt = 0, alen = 0;
                if (!cli.Read<uint64_t>(obj + co.char_mgr_pv_dict, d)) return false;
                d = byte_mem::Client::UntagUserPtr(d);
                if (!byte_mem::Client::IsLikelyUserPtr(d)) return false;
                if (!cli.Read<uint64_t>(d + 0x18ULL, earr) || !cli.Read<int32_t>(d + 0x20ULL, dcnt)) return false;
                earr = byte_mem::Client::UntagUserPtr(earr);
                if (!byte_mem::Client::IsLikelyUserPtr(earr) || dcnt < 0 || dcnt > 128) return false;
                if (!cli.Read<int32_t>(earr + 0x18ULL, alen) || alen < 0 || alen > 256) return false;
                return alen >= dcnt;
            };

            uint64_t cdm = 0;
            if (cli.Read<uint64_t>(ws.master_inst + co.master_char_dict_mgr, cdm)) {
                cdm = byte_mem::Client::UntagUserPtr(cdm);
                if (byte_mem::Client::IsLikelyUserPtr(cdm)) ws.char_dict_mgr = cdm;
            }
            if (ws.char_dict_mgr == 0 || !has_pv_dict(ws.char_dict_mgr)) {
                for (uint64_t off = 0x28ULL; off <= 0x68ULL; off += 8ULL) {
                    if (off == co.master_cam_mgr) continue;
                    uint64_t cand = 0;
                    if (cli.Read<uint64_t>(ws.master_inst + off, cand)) {
                        cand = byte_mem::Client::UntagUserPtr(cand);
                        if (byte_mem::Client::IsLikelyUserPtr(cand) && cand != ws.cam_mgr && has_pv_dict(cand)) {
                            ws.char_dict_mgr = cand;
                            break;
                        }
                    }
                }
            }
        }

        // 3. Native UnityEngine.Camera* -> Live VP + Exact Camera Basis (W2C)

        if (ws.cam_mgr != 0) {
            uint64_t managed_cam = 0, native_cam = 0;
            if (cli.Read<uint64_t>(ws.cam_mgr + co.cam_mgr_unity_cam, managed_cam)) {
                managed_cam = byte_mem::Client::UntagUserPtr(managed_cam);
                if (byte_mem::Client::IsLikelyUserPtr(managed_cam) &&
                    cli.Read<uint64_t>(managed_cam + 0x10ULL, native_cam)) {
                    native_cam = byte_mem::Client::UntagUserPtr(native_cam);
                    if (byte_mem::Client::IsLikelyUserPtr(native_cam)) ws.native_cam = native_cam;
                }
            }
            // Fallback: FPSCamera (+0x118) -> UnityEngine.Camera* (+0x48) -> m_CachedPtr (+0x10)
            if (ws.native_cam == 0) {
                uint64_t fps_cam = 0, fc_cam = 0, ncam = 0;
                if (cli.Read<uint64_t>(ws.cam_mgr + co.cam_mgr_fps_cam, fps_cam)) {
                    fps_cam = byte_mem::Client::UntagUserPtr(fps_cam);
                    if (byte_mem::Client::IsLikelyUserPtr(fps_cam) &&
                        cli.Read<uint64_t>(fps_cam + 0x48ULL, fc_cam)) {
                        fc_cam = byte_mem::Client::UntagUserPtr(fc_cam);
                        if (byte_mem::Client::IsLikelyUserPtr(fc_cam) &&
                            cli.Read<uint64_t>(fc_cam + 0x10ULL, ncam)) {
                            ncam = byte_mem::Client::UntagUserPtr(ncam);
                            if (byte_mem::Client::IsLikelyUserPtr(ncam)) ws.native_cam = ncam;
                        }
                    }
                }
            }
        }

        CamBasis3D cam_basis{};
        if (ws.native_cam != 0) {
            if (ReadNativeCameraVP(cli, ws.native_cam, co.native_cam_w2c, co.native_cam_proj,
                                   co.native_cam_prev_vp, ws.vp, ws.vp_source, &cam_basis)) {
                ws.has_vp = true;
            }
        }
        if (!ws.has_vp && ws.cam_static_fields != 0) {
            const uint64_t cand_offs[3] = { co.cam_mgr_static_mat80, co.cam_mgr_static_mat40, co.cam_mgr_static_mat0 };
            for (uint64_t off : cand_offs) {
                float sm[16]{};
                if (cli.ReadRaw(ws.cam_static_fields + off, sm, sizeof(sm)) && IsPlausibleVPMatrix(sm)) {
                    std::memcpy(ws.vp, sm, sizeof(sm));
                    ws.has_vp = true;
                    ws.vp_source = 3;
                    ws.vp_static_off = off;
                    break;
                }
            }
        }

        if (cam_basis.valid) {
            ws.has_w2c = true;
            ws.cam_right = cam_basis.right;
            ws.cam_up    = cam_basis.up;
            ws.cam_fwd3  = cam_basis.fwd;
            ws.cam_pos   = cam_basis.pos;
            ws.has_cam_pos = true;
            ws.cam_world_yaw      = std::atan2(cam_basis.fwd.x, cam_basis.fwd.z) * kRad2Deg;
            ws.cam_world_pitch_up = std::asin(std::clamp(cam_basis.fwd.y, -1.0f, 1.0f)) * kRad2Deg;
            const float fl = std::hypot(cam_basis.fwd.x, cam_basis.fwd.z);
            if (fl > 1e-4f) { ws.cam_fwd_x = cam_basis.fwd.x / fl; ws.cam_fwd_z = cam_basis.fwd.z / fl; }
        } else if (ws.has_vp) {
            if (SolveCameraWorldPosFromVP(ws.vp, ws.cam_pos)) ws.has_cam_pos = true;
            const float fx = ws.vp[3], fz = ws.vp[11];
            const float fl = std::sqrt(fx * fx + fz * fz);
            if (fl > 1e-4f) { ws.cam_fwd_x = fx / fl; ws.cam_fwd_z = fz / fl; }
        }

        // 4. LocalPlayerCharacter + PlayerView Dictionary Walk
        if (ws.char_dict_mgr != 0) {
            cli.Read<int32_t>(ws.char_dict_mgr + co.char_mgr_local_pid, ws.local_pid);

            uint64_t lvm = 0, lchar = 0;
            if (cli.Read<uint64_t>(ws.char_dict_mgr + co.char_mgr_local_vm, lvm)) {
                lvm = byte_mem::Client::UntagUserPtr(lvm);
                if (byte_mem::Client::IsLikelyUserPtr(lvm) &&
                    cli.Read<uint64_t>(lvm + co.local_vm_char, lchar)) {
                    lchar = byte_mem::Client::UntagUserPtr(lchar);
                    if (byte_mem::Client::IsLikelyUserPtr(lchar)) {
                        ws.local_char = lchar;
                        ws.local_from_lvm = true;
                    }
                }
            }

            uint64_t pv_dict = 0;
            if (cli.Read<uint64_t>(ws.char_dict_mgr + co.char_mgr_pv_dict, pv_dict)) {
                pv_dict = byte_mem::Client::UntagUserPtr(pv_dict);
                if (byte_mem::Client::IsLikelyUserPtr(pv_dict)) {
                    uint64_t entries_arr = 0;
                    int32_t dict_cnt = 0, arr_len = 0;
                    if (cli.Read<uint64_t>(pv_dict + 0x18ULL, entries_arr) &&
                        cli.Read<int32_t>(pv_dict + 0x20ULL, dict_cnt)) {
                        entries_arr = byte_mem::Client::UntagUserPtr(entries_arr);
                        if (byte_mem::Client::IsLikelyUserPtr(entries_arr) && dict_cnt > 0 &&
                            cli.Read<int32_t>(entries_arr + 0x18ULL, arr_len) && arr_len > 0) {
                            const int32_t lim = std::min<int32_t>(arr_len, 64);
                            ws.raw_dict_cnt = lim;
                            CopsDictEntry entries[64]{};
                            if (cli.ReadRaw(entries_arr + 0x20ULL, entries,
                                            static_cast<uint32_t>(static_cast<size_t>(lim) * sizeof(CopsDictEntry)))) {

                                // First pass: resolve local_char & local_team if needed
                                if (ws.local_char == 0) {
                                    for (int32_t ei = 0; ei < lim; ++ei) {
                                        const auto& de = entries[ei];
                                        if (de.hash_code < 0 || !byte_mem::Client::IsLikelyUserPtr(de.value)) continue;
                                        if (de.key == ws.local_pid) {
                                            uint64_t bc = 0;
                                            if (cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(de.value) + co.pv_base_char, bc)) {
                                                bc = byte_mem::Client::UntagUserPtr(bc);
                                                if (byte_mem::Client::IsLikelyUserPtr(bc)) ws.local_char = bc;
                                            }
                                            break;
                                        }
                                    }
                                }
                                if (ws.local_char != 0) {
                                    uint64_t lcls = 0;
                                    if (cli.Read<uint64_t>(ws.local_char, lcls))
                                        ws.local_char_cls = byte_mem::Client::UntagUserPtr(lcls);
                                    int32_t l_fac = -1;
                                    if (cli.Read<int32_t>(ws.local_char + 0xC8ULL, l_fac) && l_fac > 0) ws.local_team = l_fac;
                                    else cli.Read<int32_t>(ws.local_char + co.char_team_slot, ws.local_team);
                                    byte_mem::Vec3 lp{};
                                    uint64_t ltr = 0;
                                    if (cli.Read<uint64_t>(ws.local_char + co.char_tr_d0, ltr) &&
                                        ReadUnity6000TransformPos(cli, ltr, co, lp)) {
                                        ws.local_pos = lp;
                                        ws.has_local_pos = true;
                                    } else if (cli.ReadRaw(ws.local_char + co.char_pos_f0, &lp, sizeof(lp)) && IsPlausibleWorldCoord(lp)) {
                                        ws.local_pos = lp;
                                        ws.has_local_pos = true;
                                    }
                                }
                                if (!ws.has_local_pos && ws.has_cam_pos) {
                                    ws.local_pos = byte_mem::Vec3{ ws.cam_pos.x, ws.cam_pos.y - 1.55f, ws.cam_pos.z };
                                    ws.has_local_pos = true;
                                }

                                // Update Tier-0 Team lock BEFORE scanning entries so teammates are skipped in 1 read!
                                if (ws.master_inst != 0 && ws.master_inst != cached_team_master) {
                                    cached_team_master = ws.master_inst;
                                    cached_local_team = -1;
                                    last_combat_ws = WorldSnapshot{};
                                    last_combat_rig_tree.clear();
                                }
                                if (cached_enemy_cls != 0) ws.enemy_char_cls = cached_enemy_cls;
                                const bool is_true_local_pre = ws.local_from_lvm &&
                                    (cached_enemy_cls == 0 || ws.local_char_cls != cached_enemy_cls);
                                if (ws.local_team > 0 && (is_true_local_pre || cached_local_team <= 0)) {
                                    cached_local_team = ws.local_team;
                                }
                                const bool fast_team_ready = (cached_local_team > 0);
                                const bool need_full_scan = (!fast_team_ready || dump_req);

                                // Pre-pass: gather active characters (skips teammates, pinfo, & quick_pos in steady-state!)
                                auto read_pinfo_subs = [&](uint64_t bc_ptr, uint64_t& pinfo, uint64_t& pa8, uint64_t& s0, uint64_t& s1, uint64_t& s2, int32_t& acc) {
                                    pinfo = pa8 = s0 = s1 = s2 = 0; acc = -1;
                                    if (!cli.Read<uint64_t>(bc_ptr + 0x138ULL, pinfo)) return;
                                    pinfo = byte_mem::Client::UntagUserPtr(pinfo);
                                    if (!byte_mem::Client::IsLikelyUserPtr(pinfo)) { pinfo = 0; return; }
                                    uint64_t subs[3]{};
                                    if (cli.ReadRaw(pinfo + 0x10ULL, subs, sizeof(subs))) {
                                        for (int k = 0; k < 3; ++k) subs[k] = byte_mem::Client::UntagUserPtr(subs[k]);
                                        if (byte_mem::Client::IsLikelyUserPtr(subs[0])) s0 = subs[0];
                                        if (byte_mem::Client::IsLikelyUserPtr(subs[1])) s1 = subs[1];
                                        if (byte_mem::Client::IsLikelyUserPtr(subs[2])) s2 = subs[2];
                                    }
                                    uint64_t a8 = 0;
                                    if (cli.Read<uint64_t>(pinfo + 0xA8ULL, a8)) {
                                        a8 = byte_mem::Client::UntagUserPtr(a8);
                                        if (byte_mem::Client::IsLikelyUserPtr(a8)) pa8 = a8;
                                    }
                                    cli.Read<int32_t>(pinfo + 0x30ULL, acc);
                                };

                                auto read_quick_pos = [&](uint64_t pv_ptr, uint64_t bc_ptr, byte_mem::Vec3& out_p) -> bool {
                                    uint64_t tr = 0;
                                    if (cli.Read<uint64_t>(bc_ptr + co.char_tr_d0, tr) && ReadUnity6000TransformPos(cli, tr, co, out_p)) return true;
                                    if (cli.Read<uint64_t>(pv_ptr + co.pv_tr0, tr)     && ReadUnity6000TransformPos(cli, tr, co, out_p)) return true;
                                    if (cli.ReadRaw(bc_ptr + co.char_pos_f0, &out_p, sizeof(out_p)) && IsPlausibleWorldCoord(out_p)) return true;
                                    if (cli.ReadRaw(pv_ptr + co.pv_pos_a, &out_p, sizeof(out_p))    && IsPlausibleWorldCoord(out_p)) return true;
                                    return false;
                                };

                                struct ActiveCharRaw {
                                    uint64_t pv = 0, bc = 0, model = 0, pinfo = 0;
                                    TeamAutoDetector::SampleObj samp{};
                                    int32_t  team_slot = -1, account_id = -1;
                                    uint8_t  team91 = 0;
                                    float    hp = 100.0f;
                                };
                                std::vector<ActiveCharRaw> raw_chars;
                                raw_chars.reserve(static_cast<size_t>(lim));
                                std::vector<TeamAutoDetector::SampleObj> det_others;
                                if (need_full_scan) det_others.reserve(static_cast<size_t>(lim));

                                const int32_t eff_local_pid = (ws.local_pid > 0) ? ws.local_pid : team_det.cached_local_pid;
                                TeamAutoDetector::SampleObj local_samp{};
                                local_samp.pid = eff_local_pid;
                                uint64_t local_pinfo = 0;
                                int32_t local_acc = -1;
                                if (need_full_scan) {
                                    uint64_t local_pv = 0, local_model = 0;
                                    for (int32_t ei = 0; ei < lim; ++ei) {
                                        const auto& de = entries[ei];
                                        if (de.hash_code < 0) continue;
                                        const uint64_t pv = byte_mem::Client::UntagUserPtr(de.value);
                                        if (!byte_mem::Client::IsLikelyUserPtr(pv)) continue;
                                        uint64_t bc = 0;
                                        cli.Read<uint64_t>(pv + co.pv_base_char, bc);
                                        bc = byte_mem::Client::UntagUserPtr(bc);
                                        if ((eff_local_pid > 0 && de.key == eff_local_pid) || (ws.local_char != 0 && bc == ws.local_char)) {
                                            local_pv = pv;
                                            cli.Read<uint64_t>(pv + co.pv_model_mecanim, local_model);
                                            local_model = byte_mem::Client::UntagUserPtr(local_model);
                                            break;
                                        }
                                    }
                                    if (ws.local_char != 0) {
                                        read_pinfo_subs(ws.local_char, local_pinfo, local_samp.pinfo_a8, local_samp.sub0, local_samp.sub1, local_samp.sub2, local_acc);
                                        local_samp.pinfo = local_pinfo;
                                        local_samp.base_char = ws.local_char;
                                        local_samp.player_view = local_pv;
                                        if (!byte_mem::Client::IsLikelyUserPtr(local_model)) {
                                            cli.Read<uint64_t>(ws.local_char + co.char_model_mecanim, local_model);
                                            local_model = byte_mem::Client::UntagUserPtr(local_model);
                                        }
                                        local_samp.model = byte_mem::Client::IsLikelyUserPtr(local_model) ? local_model : 0;
                                        local_samp.pos = ws.has_local_pos ? ws.local_pos : ws.cam_pos;
                                        local_samp.has_pos = ws.has_local_pos || ws.has_cam_pos;
                                        if (dump_req) {
                                            local_samp.team_wrap = rt_chain.FollowTeamGetter(cli, local_pinfo);
                                            local_samp.tw_target = rt_chain.ResolveTeamDelegateTarget(cli, local_samp.team_wrap, cached_il2cpp, cached_il2cpp_end);
                                            float lhp = 100.0f; bool lalive = true;
                                            ReadCopsCharStateHpAlive(cli, rt_chain, ws.local_char, eff_local_pid, lhp, lalive, &local_samp.cstate);
                                        }
                                    }
                                }

                                const bool pv_flags_packed = (co.pv_inactive_8e == co.pv_inactive_8d + 1ULL &&
                                                              co.pv_team_side_91 >= co.pv_inactive_8d &&
                                                              (co.pv_team_side_91 - co.pv_inactive_8d) < 8ULL);
                                const bool pv_ptrs_packed  = (co.pv_model_mecanim == co.pv_base_char + 8ULL);
                                const bool bc_ids_packed   = (co.char_player_id == 0xB8ULL && co.char_team_slot == 0xBCULL);

                                for (int32_t ei = 0; ei < lim; ++ei) {
                                    const auto& de = entries[ei];
                                    if (de.hash_code < 0) continue;
                                    const uint64_t pv = byte_mem::Client::UntagUserPtr(de.value);
                                    if (!byte_mem::Client::IsLikelyUserPtr(pv)) continue;
                                    if (eff_local_pid > 0 && de.key == eff_local_pid) continue;

                                    uint8_t in8d = 0, in8e = 0, team91 = 0;
                                    if (pv_flags_packed) {
                                        uint8_t fb[8]{};
                                        if (cli.ReadRaw(pv + co.pv_inactive_8d, fb, sizeof(fb))) {
                                            in8d = fb[0];
                                            in8e = fb[1];
                                            team91 = fb[co.pv_team_side_91 - co.pv_inactive_8d];
                                        }
                                    } else {
                                        cli.Read<uint8_t>(pv + co.pv_inactive_8d, in8d);
                                        cli.Read<uint8_t>(pv + co.pv_inactive_8e, in8e);
                                        cli.Read<uint8_t>(pv + co.pv_team_side_91, team91);
                                    }
                                    if (in8d != 0 || in8e != 0 || team91 > 1) { ++ws.drop_inactive; continue; }

                                    uint64_t bc = 0, model = 0;
                                    if (pv_ptrs_packed) {
                                        uint64_t pair[2]{};
                                        if (cli.ReadRaw(pv + co.pv_base_char, pair, sizeof(pair))) {
                                            bc    = byte_mem::Client::UntagUserPtr(pair[0]);
                                            model = byte_mem::Client::UntagUserPtr(pair[1]);
                                        }
                                    } else {
                                        cli.Read<uint64_t>(pv + co.pv_base_char, bc);
                                        cli.Read<uint64_t>(pv + co.pv_model_mecanim, model);
                                        bc = byte_mem::Client::UntagUserPtr(bc);
                                        model = byte_mem::Client::UntagUserPtr(model);
                                    }
                                    if (!byte_mem::Client::IsLikelyUserPtr(bc)) { ++ws.drop_inactive; continue; }
                                    if (ws.local_char != 0 && bc == ws.local_char) continue;

                                    if (cached_enemy_cls == 0) {
                                        uint64_t ecls = 0;
                                        if (cli.Read<uint64_t>(bc, ecls)) {
                                            cached_enemy_cls = byte_mem::Client::UntagUserPtr(ecls);
                                            ws.enemy_char_cls = cached_enemy_cls;
                                        }
                                    }

                                    int32_t pid = de.key, team = -1;
                                    if (bc_ids_packed) {
                                        int32_t ib[5]{}; // +B8 pid, +BC slot, +C0, +C4, +C8 faction
                                        if (cli.ReadRaw(bc + 0xB8ULL, ib, sizeof(ib))) {
                                            pid = ib[0];
                                            team = (ib[4] > 0) ? ib[4] : ib[1];
                                        }
                                    } else {
                                        int32_t fac = -1;
                                        cli.Read<int32_t>(bc + co.char_player_id, pid);
                                        if (cli.Read<int32_t>(bc + 0xC8ULL, fac) && fac > 0) team = fac;
                                        else cli.Read<int32_t>(bc + co.char_team_slot, team);
                                    }
                                    if (pid <= 0 || pid > 100000000) { ++ws.drop_inactive; continue; }
                                    if (eff_local_pid > 0 && pid == eff_local_pid) continue;

                                    // Fast-path teammate rejection: 0 wasted pinfo/transform/rig syscalls!
                                    if (fast_team_ready && !dump_req && team > 0) {
                                        bool same_t = (team == cached_local_team);
                                        if (cfg.esp_invert_team) same_t = !same_t;
                                        if (same_t && !cfg.esp_ffa_all) { ++ws.drop_team; continue; }
                                    }

                                    float char_hp = 100.0f;
                                    uint64_t cstate = 0;
                                    if (dump_req) {
                                        bool char_alive = true;
                                        ReadCopsCharStateHpAlive(cli, rt_chain, bc, pid, char_hp, char_alive, &cstate);
                                        (void)char_alive;
                                    }

                                    ActiveCharRaw acr{};
                                    acr.pv = pv; acr.bc = bc; acr.model = model;
                                    acr.samp.pid = pid; acr.samp.cstate = cstate;
                                    acr.team_slot = team; acr.team91 = team91; acr.hp = char_hp;

                                    // Only read PlayerInfo sub-objects if nickname isn't cached yet or full scan/diag needed!
                                    auto it_vt = vel_map.find(bc);
                                    const bool has_nick_cache = (it_vt != vel_map.end() &&
                                                                 it_vt->second.cached_pid == pid &&
                                                                 !it_vt->second.cached_nick.empty());
                                    if (need_full_scan || !has_nick_cache) {
                                        read_pinfo_subs(bc, acr.pinfo, acr.samp.pinfo_a8, acr.samp.sub0, acr.samp.sub1, acr.samp.sub2, acr.account_id);
                                    }
                                    acr.samp.pinfo = acr.pinfo;
                                    acr.samp.base_char = bc;
                                    acr.samp.player_view = pv;
                                    acr.samp.model = byte_mem::Client::IsLikelyUserPtr(model) ? model : 0;
                                    if (need_full_scan) {
                                        if (read_quick_pos(pv, bc, acr.samp.pos)) {
                                            acr.samp.has_pos = true;
                                            if (local_samp.has_pos) acr.samp.dist_to_local = Vec3Dist(local_samp.pos, acr.samp.pos);
                                        }
                                        if (dump_req) {
                                            acr.samp.team_wrap = rt_chain.FollowTeamGetter(cli, acr.pinfo);
                                            acr.samp.tw_target = rt_chain.ResolveTeamDelegateTarget(cli, acr.samp.team_wrap, cached_il2cpp, cached_il2cpp_end);
                                        }
                                        det_others.push_back(acr.samp);
                                    }
                                    raw_chars.push_back(acr);
                                }

                                // Tier-0 Deterministic Team ID (+0xC8 skin-invariant) with TeamAutoDetector fallback
                                const bool is_true_local = ws.local_from_lvm &&
                                    (ws.enemy_char_cls == 0 || ws.local_char_cls != ws.enemy_char_cls);
                                if (ws.local_team > 0 && (is_true_local || cached_local_team <= 0)) {
                                    cached_local_team = ws.local_team;
                                }

                                bool use_direct_slot_team = (cached_local_team > 0);
                                if (use_direct_slot_team) {
                                    ws.team_det_locked    = true;
                                    ws.team_det_src       = 9;
                                    ws.team_det_off       = 0xC8;
                                    ws.team_det_kind      = 0;
                                    ws.team_det_local_val = static_cast<int64_t>(cached_local_team);
                                } else {
                                    team_det.Update(cli, rt_chain, ws.master_inst, ws.local_char, local_samp, det_others);
                                    ws.team_det_locked    = team_det.IsLocked();
                                    ws.team_det_src       = team_det.locked_src;
                                    ws.team_det_off       = team_det.locked_off;
                                    ws.team_det_kind      = team_det.locked_kind;
                                    ws.team_det_local_val = team_det.locked_local_val;
                                }

                                if (dump_req) {
                                    ws.diag_rt_code = rt_chain.diag_str;
                                    if (!rt_chain.del_diag.empty()) ws.diag_rt_code += "\n  " + rt_chain.del_diag;
                                    auto dump_subs = [&](const TeamAutoDetector::SampleObj& s) {
                                        char hdr[64];
                                        std::snprintf(hdr, sizeof(hdr), "pid=%d d=%.1fm ", s.pid, s.dist_to_local);
                                        return std::string(hdr) +
                                               "pa8_10=[" + HexDumpU32(cli, s.pinfo_a8, 0x10, 20) +
                                               "] pa8_60=[" + HexDumpU32(cli, s.pinfo_a8, 0x60, 20) +
                                               "] pa8_B0=[" + HexDumpU32(cli, s.pinfo_a8, 0xB0, 20) +
                                               "] pi80=[" + HexDumpU32(cli, s.pinfo, 0x80, 16) +
                                               "] bcA0=[" + HexDumpU32(cli, s.base_char, 0xA0, 16) +
                                               "] pv80=[" + HexDumpU32(cli, s.player_view, 0x80, 12) + "]";
                                    };
                                    ws.diag_sub_local = dump_subs(local_samp);
                                    int near_i = -1, far_i = -1;
                                    float min_d = 1e9f, max_d = -1.0f;
                                    for (int ri = 0; ri < static_cast<int>(raw_chars.size()); ++ri) {
                                        const float d = raw_chars[ri].samp.dist_to_local;
                                        if (d >= 0.0f && d < min_d) { min_d = d; near_i = ri; }
                                        if (d >= 0.0f && d > max_d) { max_d = d; far_i = ri; }
                                    }
                                    if (near_i >= 0) ws.diag_sub_ent0 = dump_subs(raw_chars[near_i].samp);
                                    if (far_i >= 0 && far_i != near_i) ws.diag_sub_ent1 = dump_subs(raw_chars[far_i].samp);
                                    else if (raw_chars.size() >= 2) ws.diag_sub_ent1 = dump_subs(raw_chars[1].samp);
                                }

                                // Second pass: fast enemy snapshot builder (cached nick + cached Hips rig + 2-tr pos!)
                                const bool bc_trs_packed = (co.char_tr_d8 == co.char_tr_d0 + 8ULL);
                                ws.enemies.reserve(raw_chars.size());
                                for (const auto& rc : raw_chars) {
                                    const uint64_t pv = rc.pv, bc = rc.bc, model = rc.model;

                                    int64_t det_team = -1;
                                    bool same_team = false;
                                    if (use_direct_slot_team && rc.team_slot > 0) {
                                        det_team = static_cast<int64_t>(rc.team_slot);
                                        same_team = (rc.team_slot == cached_local_team);
                                        if (cfg.esp_invert_team) same_team = !same_team;
                                        if (same_team && !cfg.esp_ffa_all) { ++ws.drop_team; continue; }
                                    } else if (!use_direct_slot_team && team_det.ReadEntityTeam(cli, rt_chain, rc.samp, det_team, same_team)) {
                                        if (cfg.esp_invert_team) same_team = !same_team;
                                        if (same_team && !cfg.esp_ffa_all) { ++ws.drop_team; continue; }
                                    }

                                    // Fast base position: read ONLY char_tr_d0 (feet) + char_tr_d8 (eye), fallback only if <2 pts
                                    byte_mem::Vec3 pts[4]{};
                                    int pts_n = 0;
                                    uint64_t tr_d0 = 0, tr_d8 = 0;
                                    if (bc_trs_packed) {
                                        uint64_t pair[2]{};
                                        if (cli.ReadRaw(bc + co.char_tr_d0, pair, sizeof(pair))) {
                                            tr_d0 = byte_mem::Client::UntagUserPtr(pair[0]);
                                            tr_d8 = byte_mem::Client::UntagUserPtr(pair[1]);
                                        }
                                    } else {
                                        cli.Read<uint64_t>(bc + co.char_tr_d0, tr_d0);
                                        cli.Read<uint64_t>(bc + co.char_tr_d8, tr_d8);
                                        tr_d0 = byte_mem::Client::UntagUserPtr(tr_d0);
                                        tr_d8 = byte_mem::Client::UntagUserPtr(tr_d8);
                                    }
                                    auto try_pos_tr = [&](uint64_t tr) {
                                        byte_mem::Vec3 p{};
                                        if (pts_n < 4 && ReadUnity6000TransformPos(cli, tr, co, p)) pts[pts_n++] = p;
                                    };
                                    try_pos_tr(tr_d0);
                                    if (tr_d8 != tr_d0) try_pos_tr(tr_d8);
                                    if (pts_n < 2) {
                                        uint64_t fb_tr = 0;
                                        if (cli.Read<uint64_t>(pv + co.pv_tr0, fb_tr)) try_pos_tr(fb_tr);
                                        if (pts_n < 2 && byte_mem::Client::IsLikelyUserPtr(model) &&
                                            cli.Read<uint64_t>(model + co.model_tr_a, fb_tr)) try_pos_tr(fb_tr);
                                        if (pts_n < 2 && cli.Read<uint64_t>(bc + co.char_tr_e0, fb_tr)) try_pos_tr(fb_tr);
                                    }
                                    if (pts_n == 0) {
                                        byte_mem::Vec3 vp{};
                                        if (cli.ReadRaw(bc + co.char_pos_f0, &vp, sizeof(vp)) && IsPlausibleWorldCoord(vp))
                                            pts[pts_n++] = vp;
                                        else if (cli.ReadRaw(pv + co.pv_pos_a, &vp, sizeof(vp)) && IsPlausibleWorldCoord(vp))
                                            pts[pts_n++] = vp;
                                        else if (cli.ReadRaw(pv + co.pv_pos_b, &vp, sizeof(vp)) && IsPlausibleWorldCoord(vp))
                                            pts[pts_n++] = vp;
                                    }
                                    if (pts_n == 0) { ++ws.drop_pos; continue; }

                                    byte_mem::Vec3 root_p = pts[0], eye_p = pts[0];
                                    for (int k = 1; k < pts_n; ++k) {
                                        if (Vec3Dist(pts[k], pts[0]) > 3.5f) continue;
                                        if (pts[k].y < root_p.y) root_p = pts[k];
                                        if (pts[k].y > eye_p.y)  eye_p  = pts[k];
                                    }
                                    float eye_h = eye_p.y - root_p.y;
                                    if (eye_h < 0.70f || eye_h > 1.95f) eye_h = 1.47f;
                                    const float crown_extra = (eye_h >= 1.25f) ? 0.22f : 0.18f;
                                    byte_mem::Vec3 head_p{ eye_p.x, root_p.y + eye_h + 0.06f, eye_p.z };
                                    byte_mem::Vec3 top_p { eye_p.x, root_p.y + eye_h + crown_extra, eye_p.z };

                                    const byte_mem::Vec3 ref_eye = ws.has_cam_pos ? ws.cam_pos : ws.local_pos;
                                    const bool has_ref = IsPlausibleWorldCoord(ref_eye);
                                    const float dist_m = has_ref ? Vec3Dist(ref_eye, head_p) : 10.0f;
                                    if (has_ref && (dist_m > cfg.max_dist || dist_m < 0.4f)) { ++ws.drop_dist; continue; }

                                    // Per-entity VelTrack + Nickname + Rig Transform cache
                                    auto& vt = vel_map[bc];
                                    if (vt.cached_pid != rc.samp.pid) {
                                        vt.cached_pid = rc.samp.pid;
                                        vt.cached_nick.clear();
                                    }
                                    if (vt.cached_model != model) {
                                        vt.cached_model = model;
                                        vt.cached_rig_tr = 0;
                                    }

                                    EnemySnap e{};
                                    e.pawn = bc;
                                    e.player_view = pv;
                                    e.is_bot = same_team;
                                    e.player_id = rc.samp.pid;
                                    e.team_id = rc.team_slot;
                                    e.account_id = rc.account_id;
                                    e.detected_team = det_team;
                                    e.team_flag91 = rc.team91;
                                    e.hp = rc.hp;
                                    e.max_hp = 100.0f;
                                    e.head = head_p;
                                    e.box_top = top_p;
                                    e.root = root_p;
                                    e.eye_h = eye_h;
                                    e.dist = dist_m;

                                    if (vt.cached_nick.empty()) {
                                        std::string real_name;
                                        if (ReadPlayerInfoNameDeep(cli, rc.pinfo, rc.samp.pinfo_a8, rc.samp.sub0, rc.samp.sub1, rc.samp.sub2, real_name)) {
                                            vt.cached_nick = std::move(real_name);
                                        }
                                    }
                                    if (!vt.cached_nick.empty()) {
                                        e.nick = same_team ? ("[ALLY] " + vt.cached_nick) : vt.cached_nick;
                                    } else {
                                        char nbuf[32];
                                        std::snprintf(nbuf, sizeof(nbuf), same_team ? "ALLY #%d" : "OP #%d", rc.samp.pid);
                                        e.nick = nbuf;
                                    }

                                    // EMA velocity + smooth locomotion stride phase (computed from root_p for transition stability)
                                    float step_dt = 0.008f;
                                    if (vt.last_seen != 0 && vt.tp.time_since_epoch().count() > 0) {
                                        const float dt = std::chrono::duration<float>(loop_start - vt.tp).count();
                                        if (dt > 0.002f && dt < 0.25f) {
                                            step_dt = dt;
                                            const byte_mem::Vec3 inst{
                                                (root_p.x - vt.pos.x) / dt,
                                                (root_p.y - vt.pos.y) / dt,
                                                (root_p.z - vt.pos.z) / dt
                                            };
                                            const float spd2 = inst.x * inst.x + inst.y * inst.y + inst.z * inst.z;
                                            if (spd2 < 225.0f) {
                                                vt.vel.x = vt.vel.x * 0.55f + inst.x * 0.45f;
                                                vt.vel.y = vt.vel.y * 0.55f + inst.y * 0.45f;
                                                vt.vel.z = vt.vel.z * 0.55f + inst.z * 0.45f;
                                            }
                                        }
                                    }
                                    vt.pos = root_p;
                                    vt.tp = loop_start;
                                    vt.last_seen = frame_seq;
                                    e.vel = vt.vel;

                                    const float hspd = std::hypot(vt.vel.x, vt.vel.z);
                                    const float target_amp = (hspd > 0.35f) ? std::clamp((hspd - 0.35f) / 3.2f, 0.15f, 1.0f) : 0.0f;
                                    vt.stride_amp += (target_amp - vt.stride_amp) * std::clamp(step_dt * 10.0f, 0.05f, 0.50f);
                                    if (hspd > 0.35f) {
                                        vt.stride_phase += std::clamp(hspd, 0.4f, 7.5f) * step_dt * 2.75f;
                                        if (vt.stride_phase > 628.318f) vt.stride_phase -= 628.318f;
                                    }
                                    e.stride_phase = vt.stride_phase;
                                    e.stride_amp   = vt.stride_amp;

                                    // Unity 6000 Canonical 5-Chain 14-bone live rig read (cached Hips Transform* fast-path!)
                                    if ((cfg.esp_skeleton || cfg.aim_lock_enabled || cfg.sa_enabled || dump_req) && dist_m <= 140.0f) {
                                        byte_mem::Vec3 live_head{}, live_root = root_p;
                                        bool has_lh = false, has_lf = false;
                                        float live_feet_y = root_p.y;
                                        int rig_bones = 0, my_idx = -1, sub_cnt = 0;
                                        RigPoseSummary pose{};
                                        uint64_t win_tr = 0;
                                        const bool want_rdiag = ((dump_req || last_combat_rig_tree.empty()) && ws.diag_rig_tree.empty());
                                        std::string* rdiag = want_rdiag ? &ws.diag_rig_tree : nullptr;

                                        bool rig_ok = false;
                                        // 1) Fast path: cached winning Hips Transform* (1 candidate -> ~4 syscalls total!)
                                        if (vt.cached_rig_tr != 0) {
                                            rig_ok = ReadLiveUnity6000RigSkeleton(cli, &vt.cached_rig_tr, 1, co, root_p,
                                                                                  e.skel, e.skel_cnt, live_head, has_lh,
                                                                                  live_feet_y, has_lf,
                                                                                  rig_bones, my_idx, sub_cnt, &pose, rdiag,
                                                                                  &live_root, &win_tr);
                                        }
                                        // 2) Slow path: full candidate discovery ONLY on first frame or cache invalidation
                                        if (!rig_ok) {
                                            vt.cached_rig_tr = 0;
                                            uint64_t rig_trs[24]{};
                                            int rig_tr_cnt = 0;
                                            auto push_rig_tr = [&](uint64_t tr) {
                                                tr = byte_mem::Client::UntagUserPtr(tr);
                                                if (!byte_mem::Client::IsLikelyUserPtr(tr) || rig_tr_cnt >= 24) return;
                                                for (int k = 0; k < rig_tr_cnt; ++k) if (rig_trs[k] == tr) return;
                                                rig_trs[rig_tr_cnt++] = tr;
                                            };
                                            if (byte_mem::Client::IsLikelyUserPtr(model)) {
                                                uint64_t mptrs[28]{};
                                                if (cli.ReadRaw(model + 0x20ULL, mptrs, sizeof(mptrs))) {
                                                    for (int mi = 0; mi < 28 && rig_tr_cnt < 20; ++mi) push_rig_tr(mptrs[mi]);
                                                }
                                            }
                                            uint64_t pv_trs[4]{};
                                            if (cli.ReadRaw(pv + co.pv_tr0, pv_trs, sizeof(pv_trs))) {
                                                for (int pi = 0; pi < 4; ++pi) push_rig_tr(pv_trs[pi]);
                                            }
                                            push_rig_tr(tr_d0);
                                            push_rig_tr(tr_d8);

                                            if (rig_tr_cnt > 0) {
                                                rig_ok = ReadLiveUnity6000RigSkeleton(cli, rig_trs, rig_tr_cnt, co, root_p,
                                                                                      e.skel, e.skel_cnt, live_head, has_lh,
                                                                                      live_feet_y, has_lf,
                                                                                      rig_bones, my_idx, sub_cnt, &pose, rdiag,
                                                                                      &live_root, &win_tr);
                                                if (rig_ok && win_tr != 0) vt.cached_rig_tr = win_tr;
                                            }
                                        }

                                        if (rig_ok) {
                                            e.has_real_rig = true;
                                            e.rig_bone_cnt = rig_bones;
                                            if (pose.has_facing) {
                                                e.facing_x = pose.facing.x;
                                                e.facing_z = pose.facing.z;
                                                e.has_facing = true;
                                            }
                                            bool rig_moved = false;
                                            if (pose.rel_cnt >= 3 && vt.last_rel_cnt == pose.rel_cnt) {
                                                float max_delta = 0.0f;
                                                for (int ri = 0; ri < pose.rel_cnt; ++ri) {
                                                    const float dd = Vec3Dist(pose.rel_pts[ri], vt.last_rel[ri]);
                                                    if (dd > max_delta) max_delta = dd;
                                                }
                                                if (max_delta > 0.015f) rig_moved = true;
                                            }
                                            for (int ri = 0; ri < pose.rel_cnt; ++ri) vt.last_rel[ri] = pose.rel_pts[ri];
                                            vt.last_rel_cnt = pose.rel_cnt;

                                            const bool far_culled_rest = (dist_m > 55.0f && !rig_moved && has_lh && (live_head.y - live_feet_y) >= 1.50f);
                                            if (rig_moved || (pose.non_bind_pose && !far_culled_rest)) {
                                                vt.last_rig_anim_tp = loop_start;
                                                e.rig_animating = true;
                                            } else if (vt.last_rig_anim_tp.time_since_epoch().count() > 0 &&
                                                       std::chrono::duration<float>(loop_start - vt.last_rig_anim_tp).count() < 0.65f) {
                                                e.rig_animating = true;
                                            } else {
                                                e.rig_animating = false;
                                            }

                                            // Zero-tear atomic lock: align BOTH head and root to the exact same mats[] read when animating!
                                            if (e.rig_animating) {
                                                if (has_lf && std::fabs(live_feet_y - root_p.y) <= 0.65f) {
                                                    e.root = live_root;
                                                }
                                                if (has_lh) {
                                                    e.head = live_head;
                                                    e.box_top = byte_mem::Vec3{ live_head.x, live_head.y + 0.15f, live_head.z };
                                                    e.eye_h = std::clamp(live_head.y - e.root.y, 0.70f, 1.85f);
                                                }
                                            } else if (has_lf && std::fabs(live_feet_y - root_p.y) <= 0.45f) {
                                                e.root.y = live_feet_y;
                                            }
                                        }
                                        e.rig_my_idx = my_idx;
                                        e.rig_sub_cnt = sub_cnt;
                                    }

                                    /* Skeleton built at 120Hz render time against live_cam_pos for zero skew/lag */
                                    ws.enemies.push_back(std::move(e));
                                }
                            }
                        }
                    }
                }
            }
        }

        if (ws.master_inst == 0 && !vel_map.empty()) vel_map.clear();

        // Prune stale vel_map entries periodically
        if ((frame_seq % 120) == 0 && vel_map.size() > 64) {
            for (auto it = vel_map.begin(); it != vel_map.end(); ) {
                if ((frame_seq - it->second.last_seen) > 120) it = vel_map.erase(it);
                else ++it;
            }
        }

        // 4b. Read native AimAssistController directly at Stage-9 verified LocalPlayerCharacter + 0x1B8
        //     (NEVER scans +0x168 CharacterModelMecanim*, and rejects subnormal pointer-high-half floats!)
        if (byte_mem::Client::IsLikelyUserPtr(ws.local_char)) {
            auto is_clean_float_bits = [](uint32_t bits) -> bool {
                if (bits == 0U || bits == 0x80000000U) return true; // exact +/-0.0f
                const uint32_t exp = (bits >> 23) & 0xFFU;
                return exp != 0U && exp != 0xFFU; // reject subnormals (e.g. 0x0000006D ptr high-half!) & NaN/Inf
            };

            uint64_t aac = 0;
            if (cli.Read<uint64_t>(ws.local_char + 0x1B8ULL, aac)) {
                aac = byte_mem::Client::UntagUserPtr(aac);
            }
            if (byte_mem::Client::IsLikelyUserPtr(aac)) {
                ws.aa_ctrl = aac;
                uint64_t tgt = 0;
                uint32_t nd_bits = 0, lt_bits = 0;
                uint8_t aac_blk[40]{};
                if (cli.ReadRaw(aac + 0x10ULL, aac_blk, sizeof(aac_blk))) {
                    std::memcpy(&tgt,     aac_blk + 0x00, 8);
                    std::memcpy(&nd_bits, aac_blk + 0x20, 4);
                    std::memcpy(&lt_bits, aac_blk + 0x24, 4);
                }
                tgt = byte_mem::Client::UntagUserPtr(tgt);
                float norm_d = 1.0f, lost_t = 99.0f;
                if (is_clean_float_bits(nd_bits)) std::memcpy(&norm_d, &nd_bits, 4);
                if (is_clean_float_bits(lt_bits)) std::memcpy(&lost_t, &lt_bits, 4);
                ws.aa_target = tgt;
                ws.aa_norm_dist = std::isfinite(norm_d) ? norm_d : 1.0f;
                ws.aa_lost_t = std::isfinite(lost_t) ? lost_t : 99.0f;
                ws.aa_has_vis_target =
                    byte_mem::Client::IsLikelyUserPtr(tgt) &&
                    ws.aa_lost_t >= 0.0f && ws.aa_lost_t <= 0.08f &&
                    ws.aa_norm_dist >= 0.0f && ws.aa_norm_dist < 0.995f;
                if (dump_req) {
                    char ab[512];
                    std::snprintf(ab, sizeof(ab), "off=0x1B8 ctrl=0x%llX tgt=0x%llX norm=%.3f lost=%.3f vis=%d raw=[%s]",
                                  static_cast<unsigned long long>(aac),
                                  static_cast<unsigned long long>(tgt),
                                  ws.aa_norm_dist, ws.aa_lost_t, ws.aa_has_vis_target ? 1 : 0,
                                  HexDumpU32(cli, aac, 0x10, 12).c_str());
                    ws.diag_aa_ctrl = ab;
                }
            } else if (dump_req) {
                char ab[512];
                std::snprintf(ab, sizeof(ab), "NULL (lc+0x1B8=0x%llX) lc190=[%s]",
                              static_cast<unsigned long long>(aac),
                              HexDumpU32(cli, ws.local_char, 0x190, 16).c_str());
                ws.diag_aa_ctrl = ab;
            }
        }

        // 5. Passive Look-Angle Calibration + Crash-Proof Soft Aimlock & Safe Pitch Recoil
        const bool cal_ready = look_cal.UpdateAndValidate(cli, co, ws);
        bool is_touching = false, is_right_touch = false;
        {
            std::lock_guard<std::mutex> lk(g_eng.touch_mtx);
            is_touching = g_eng.touch_active;
            is_right_touch = g_eng.right_touch_active;
        }
        const bool want_sa_telem = dump_req || (cfg.menu_open && cfg.active_page == 2);
        sa_state.Tick(cli, cfg, ws, is_right_touch, cal_ready, want_sa_telem);
        ws.drv_has_cow = (sa_state.drv_has_cow == 1);
        ws.sa_active   = sa_state.patched;
        ws.sa_has_tgt  = sa_state.has_tgt;
        ws.sa_hits     = sa_state.hits;
        ws.sa_injs     = sa_state.injs;
        ws.sa_diag     = sa_state.diag;

        skin_state.Tick(cli, co, cfg, ws, skin_scan_req, skin_restore_req, dump_req);
        ws.skin_active      = (cfg.skin_enabled && (skin_state.swapped_3d_cnt > 0 || skin_state.patched));
        ws.skin_diag        = skin_state.diag;
        ws.skin_knife_diag  = skin_state.knife_diag;
        ws.skin_swapped_cnt = skin_state.active_swaps;
        ws.skin_3d_swapped  = skin_state.swapped_3d_cnt;
        ws.skin_total_skins   = skin_state.total_skins;
        ws.skin_tiered_cnt    = skin_state.tiered_cnt;
        ws.skin_cache_flushes = skin_state.cache_flushes;
        ws.skin_hits          = skin_state.hits;
        ws.skin_last_seen     = skin_state.last_seen_name;

        if (cfg.aim_lock_enabled && !cfg.sa_enabled) {
            ws.aim_lock_locked = TickCopsSoftAimlock(cli, co, cfg, ws, look_cal, is_touching, is_right_touch, cal_ready);
        }
        if (cfg.recoil_enabled && !ws.aim_lock_locked) {
            ws.recoil_active = TickCopsSafeRecoilControl(cli, co, cfg, ws, look_cal,
                                                         cfg.aim_right_only ? is_right_touch : is_touching, cal_ready);
        }

        ws.status = ws.has_vp ? (ws.enemies.empty() ? "In-Game (0 targets)" : "Active (Live VP)")
                              : (ws.master_inst ? "Lobby / Menu" : "Waiting for Match...");

        const auto pub_tp = std::chrono::steady_clock::now();
        ws.snap_tp = pub_tp;
        ws.reader_ms = std::chrono::duration<float, std::milli>(pub_tp - loop_start).count();

        if (!ws.enemies.empty()) {
            if (!ws.diag_rig_tree.empty()) last_combat_rig_tree = ws.diag_rig_tree;
            last_combat_ws = ws;
            if (last_combat_ws.diag_rig_tree.empty() && !last_combat_rig_tree.empty()) {
                last_combat_ws.diag_rig_tree = last_combat_rig_tree;
            }
        }

        if (dump_req) {
            const WorldSnapshot* fb_ws = (ws.enemies.empty() && !last_combat_ws.enemies.empty()) ? &last_combat_ws : nullptr;
            DumpCopsLiveProbe(ws, fb_ws);
        }

        { std::lock_guard<std::mutex> lk(g_eng.snap_mtx); g_eng.snap = std::move(ws); }

        const int64_t target_us = (cfg.aim_lock_enabled || cfg.recoil_enabled || cfg.sa_enabled) ? 5000 : 6000;
        const auto elapsed_us = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - loop_start).count();
        if (elapsed_us < target_us) {
            std::this_thread::sleep_for(std::chrono::microseconds(target_us - elapsed_us));
        }
    }

    // Automatic vanilla restoration on exit!
    sa_state.Restore(cli);
    skin_state.Restore(cli, co, false);
}

// =========================================================================
// StudioUI Styling & Drawing Helpers
// =========================================================================
static ImU32 WithAlphaU32(ImU32 c, float a_mult) {
    const uint32_t a = static_cast<uint32_t>(std::clamp(static_cast<float>((c >> 24) & 0xFFU) * a_mult, 0.0f, 255.0f));
    return (c & 0x00FFFFFFU) | (a << 24);
}

static ImU32 ThemeAccentCol(int theme_id) {
    switch (std::clamp(theme_id, 0, THEME_COUNT - 1)) {
        case THEME_FRIEREN_DAWN:    return IM_COL32(184, 148, 255, 255);
        case THEME_FRIEREN_SKY:     return IM_COL32(62, 158, 255, 255);
        case THEME_FRIEREN_NIGHT:   return IM_COL32(229, 9, 20, 255);
        case THEME_CHRONICLE_AMBER: return IM_COL32(242, 164, 56, 255);
        case THEME_WINTER_SNOW:     return IM_COL32(72, 204, 238, 255);
        case THEME_EMERALD_GLADE:   return IM_COL32(64, 214, 146, 255);
        case THEME_WHITE_SKY:       return IM_COL32(59, 130, 246, 255);
        case THEME_SAKURA:          return IM_COL32(244, 102, 164, 255);
        default:                    return IM_COL32(59, 130, 246, 255);
    }
}

static bool IsDarkTheme(int theme_id) { return theme_id != THEME_WHITE_SKY; }

static void DrawUiText(ImDrawList* dl, const ImVec2& pos, float sz, ImU32 col, const char* txt, bool bold = false) {
    ImFont* f = bold ? g_eng.title_font : g_eng.body_font;
    if (!f) f = ImGui::GetFont();
    dl->AddText(f, sz, pos, col, txt);
}

static void DrawOutlinedText(ImDrawList* dl, const ImVec2& pos, float sz, ImU32 col, const char* txt, bool bold = false) {
    const ImU32 sh = IM_COL32(0, 0, 0, 220);
    DrawUiText(dl, ImVec2(pos.x + 1.0f, pos.y + 1.0f), sz, sh, txt, bold);
    DrawUiText(dl, pos, sz, col, txt, bold);
}

static inline ImVec2 CalcTextSz(const char* txt, float sz, bool bold = false) {
    ImFont* f = bold ? g_eng.title_font : g_eng.body_font;
    if (!f) f = ImGui::GetFont();
    return f->CalcTextSizeA(sz, FLT_MAX, 0.0f, txt);
}

static inline void DrawStudioRect(ImDrawList* d, ImVec2 p0, ImVec2 p1, float r,
                                  ImU32 fill, ImU32 border, float border_th,
                                  bool dark, float ui_alpha, bool shadow = false) {
    if (shadow) {
        const ImU32 sh = WithAlphaU32(dark ? IM_COL32(0, 0, 0, 255) : IM_COL32(20, 24, 38, 255),
                                      (dark ? 0.36f : 0.16f) * ui_alpha);
        d->AddRectFilled(ImVec2(p0.x, p0.y + 3.0f), ImVec2(p1.x, p1.y + 5.0f), sh, r + 1.0f);
    }
    if ((fill >> 24) > 0) d->AddRectFilled(p0, p1, fill, r);
    if ((border >> 24) > 0 && border_th > 0.05f) d->AddRect(p0, p1, border, r, 0, border_th);
}

static inline bool IsScrollSafeTap(const ScrollState& st) {
    return !st.dragging && !st.suppress_clicks &&
           ImGui::IsItemHovered() && ImGui::IsMouseReleased(0);
}

static void UpdateSmoothTouchScroll(ScrollState& st, ImVec2 pane_pos, ImVec2 pane_size, float S, int active_page) {
    ImGuiIO& io = ImGui::GetIO();
    if (st.last_page != active_page) {
        st.last_page = active_page;
        st.active = st.dragging = st.suppress_clicks = st.slider_locked = false;
        st.velocity = 0.0f;
        ImGui::SetScrollY(0.0f);
    }
    st.suppress_clicks = false;
    const float maxScroll = ImGui::GetScrollMaxY();
    const bool inside = io.MousePos.x >= pane_pos.x && io.MousePos.x <= pane_pos.x + pane_size.x &&
                        io.MousePos.y >= pane_pos.y && io.MousePos.y <= pane_pos.y + pane_size.y;
    if (ImGui::IsMouseClicked(0)) {
        st.slider_locked = false;
        if (inside && maxScroll > 1.0f) {
            st.active = true; st.dragging = false;
            st.start_pos = st.last_pos = io.MousePos;
            st.velocity = 0.0f;
        } else {
            st.active = st.dragging = false;
        }
    }
    if (st.active) {
        if (st.slider_locked) {
            st.active = st.dragging = false;
            st.velocity = 0.0f;
        } else if (ImGui::IsMouseDown(0)) {
            const float dyT = std::fabs(io.MousePos.y - st.start_pos.y);
            const float dxT = std::fabs(io.MousePos.x - st.start_pos.x);
            if (!st.dragging && dyT > 12.0f * S && dyT >= dxT * 0.80f) st.dragging = true;
            if (st.dragging) {
                const float dy = st.last_pos.y - io.MousePos.y;
                if (std::fabs(dy) > 0.01f) {
                    ImGui::SetScrollY(std::clamp(ImGui::GetScrollY() + dy, 0.0f, maxScroll));
                    st.velocity = st.velocity * 0.35f + (dy / std::max(io.DeltaTime, 1.0f / 240.0f)) * 0.65f;
                }
            }
            st.last_pos = io.MousePos;
        } else {
            if (st.dragging) st.suppress_clicks = true;
            st.active = st.dragging = false;
        }
    } else if (!ImGui::IsMouseDown(0) && std::fabs(st.velocity) > 8.0f && maxScroll > 1.0f) {
        const float dt = std::clamp(io.DeltaTime, 1.0f / 240.0f, 0.05f);
        const float nextY = ImGui::GetScrollY() + st.velocity * dt;
        if (nextY <= 0.0f || nextY >= maxScroll) {
            ImGui::SetScrollY(std::clamp(nextY, 0.0f, maxScroll));
            st.velocity = 0.0f;
        } else {
            ImGui::SetScrollY(nextY);
            st.velocity *= std::exp(-7.5f * dt);
        }
    } else if (!ImGui::IsMouseDown(0)) {
        st.velocity = 0.0f;
        st.slider_locked = false;
    }
}

static bool DrawToggleRow(ImDrawList* dl, const char* id, const char* label, bool& val,
                          float w, float h, float S, ImU32 accent, ImU32 ink, ImU32 trackBg,
                          bool dark, float op, const ScrollState& sc) {
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + w, p0.y + h);
    ImGui::InvisibleButton(id, ImVec2(w, h));
    const bool tap = IsScrollSafeTap(sc);
    if (tap) { val = !val; g_eng.cfg_dirty.store(true, std::memory_order_release); }
    if (ImGui::IsItemHovered() && ImGui::IsMouseDown(0) && !sc.dragging) {
        dl->AddRectFilled(p0, p1, WithAlphaU32(accent, 0.11f * op), 10.0f * S);
    }
    const float cy = p0.y + h * 0.5f;
    const float fsz = 14.2f * S;
    const ImVec2 tsz = CalcTextSz(label, fsz, true);
    DrawUiText(dl, ImVec2(p0.x + 6.0f * S, cy - tsz.y * 0.5f), fsz, ink, label, true);
    const float pw = 46.0f * S, ph = 26.0f * S;
    const ImVec2 sp0(p1.x - pw - 6.0f * S, cy - ph * 0.5f);
    const ImVec2 sp1(sp0.x + pw, sp0.y + ph);
    dl->AddRectFilled(sp0, sp1, val ? WithAlphaU32(accent, op) : trackBg, ph * 0.5f);
    const float r = ph * 0.39f;
    const float kx = val ? (sp1.x - ph * 0.5f) : (sp0.x + ph * 0.5f);
    dl->AddCircleFilled(ImVec2(kx, cy + 1.0f), r, IM_COL32(0, 0, 0, 42), 18);
    dl->AddCircleFilled(ImVec2(kx, cy), r, IM_COL32(255, 255, 255, 255), 18);
    const ImU32 divC = WithAlphaU32(dark ? IM_COL32(255, 255, 255, 255) : IM_COL32(24, 34, 58, 255), (dark ? 0.08f : 0.07f) * op);
    dl->AddLine(ImVec2(p0.x + 4.0f * S, p1.y), ImVec2(p1.x - 4.0f * S, p1.y), divC, 1.0f);
    return tap;
}

static void DrawSliderRow(ImDrawList* dl, const char* id, const char* label, float& val, float vmin, float vmax,
                          const char* fmt, float w, float S, ImU32 accent, ImU32 ink, ImU32 muted,
                          ImU32 trackBg, float op, ScrollState& sc) {
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float h = 48.0f * S;
    ImGui::InvisibleButton(id, ImVec2(w, h));
    if (ImGui::IsItemActive() && !sc.dragging) {
        const ImVec2 mp = ImGui::GetIO().MousePos;
        const float dx = std::fabs(mp.x - sc.start_pos.x);
        const float dy = std::fabs(mp.y - sc.start_pos.y);
        if (dx > 5.0f * S && dx >= dy) sc.slider_locked = true;
        if (sc.slider_locked || (dx < 6.0f * S && dy < 10.0f * S)) {
            const float tL = p0.x + 8.0f * S, tR = p0.x + w - 8.0f * S;
            const float t = std::clamp((mp.x - tL) / std::max(1.0f, tR - tL), 0.0f, 1.0f);
            val = vmin + t * (vmax - vmin);
            g_eng.cfg_dirty.store(true, std::memory_order_release);
        }
    }
    DrawUiText(dl, ImVec2(p0.x + 6.0f * S, p0.y + 4.0f * S), 13.0f * S, ink, label, true);
    char vb[32]; std::snprintf(vb, sizeof(vb), fmt, val);
    const ImVec2 vsz = CalcTextSz(vb, 12.8f * S, true);
    DrawUiText(dl, ImVec2(p0.x + w - vsz.x - 6.0f * S, p0.y + 4.0f * S), 12.8f * S, WithAlphaU32(accent, op), vb, true);
    const float ty = p0.y + 32.0f * S;
    const float tL = p0.x + 8.0f * S, tR = p0.x + w - 8.0f * S;
    const float t = std::clamp((val - vmin) / std::max(0.001f, vmax - vmin), 0.0f, 1.0f);
    dl->AddRectFilled(ImVec2(tL, ty - 3.5f * S), ImVec2(tR, ty + 3.5f * S), trackBg, 3.5f * S);
    dl->AddRectFilled(ImVec2(tL, ty - 3.5f * S), ImVec2(tL + (tR - tL) * t, ty + 3.5f * S), WithAlphaU32(accent, op), 3.5f * S);
    dl->AddCircleFilled(ImVec2(tL + (tR - tL) * t, ty), 8.5f * S, WithAlphaU32(accent, op), 18);
    dl->AddCircleFilled(ImVec2(tL + (tR - tL) * t, ty), 4.0f * S, IM_COL32(255, 255, 255, 255), 14);
    (void)muted;
}

static bool DrawPillBtn(ImDrawList* dl, const char* id, const char* label, float w, float h, float S,
                        ImU32 bg, ImU32 fg, ImU32 border, const ScrollState* sc = nullptr) {
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + w, p0.y + h);
    ImGui::InvisibleButton(id, ImVec2(w, h));
    const bool tap = sc ? IsScrollSafeTap(*sc) : (ImGui::IsItemHovered() && ImGui::IsMouseReleased(0));
    const bool pressed = ImGui::IsItemHovered() && ImGui::IsMouseDown(0) && (!sc || !sc->dragging);
    dl->AddRectFilled(p0, p1, pressed ? WithAlphaU32(bg, 0.80f) : bg, h * 0.34f);
    if (border) dl->AddRect(p0, p1, border, h * 0.34f, 0, 1.1f);
    const ImVec2 tsz = CalcTextSz(label, 13.2f * S, true);
    DrawUiText(dl, ImVec2(p0.x + (w - tsz.x) * 0.5f, p0.y + (h - tsz.y) * 0.5f), 13.2f * S, fg, label, true);
    return tap;
}

static ImU32 SkinTierColor(uint8_t tier) {
    switch (tier) {
        case 7:  return IM_COL32(255, 196, 48, 255);  // T7 Gold / Legendary
        case 6:  return IM_COL32(244, 78, 92, 255);   // T6 Crimson / Special
        case 5:  return IM_COL32(226, 88, 232, 255);  // T5 Magenta / Epic
        case 4:  return IM_COL32(150, 110, 255, 255); // T4 Purple / Rare
        case 3:  return IM_COL32(64, 174, 255, 255);  // T3 Sky Blue
        case 2:  return IM_COL32(68, 214, 138, 255);  // T2 Green
        default: return IM_COL32(158, 168, 186, 255); // T1 Gray
    }
}

static bool DrawSkinItemRow(ImDrawList* dl, const char* id, uint8_t tier, const char* name,
                            const char* right_tag, bool selected, float w, float h, float S,
                            ImU32 accent, ImU32 trackBg, ImU32 ink, ImU32 border, float op,
                            const ScrollState& sc) {
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + w, p0.y + h);
    ImGui::InvisibleButton(id, ImVec2(w, h));
    const bool tap = IsScrollSafeTap(sc);
    const bool pressed = ImGui::IsItemHovered() && ImGui::IsMouseDown(0) && !sc.dragging;
    const ImU32 bg = selected ? WithAlphaU32(accent, op) : trackBg;
    dl->AddRectFilled(p0, p1, pressed ? WithAlphaU32(bg, 0.80f) : bg, 9.0f * S);
    if (!selected && border) dl->AddRect(p0, p1, border, 9.0f * S, 0, 1.0f);

    const float cy = p0.y + h * 0.5f;
    const ImU32 tcol = SkinTierColor(tier);
    char tbuf[8];
    std::snprintf(tbuf, sizeof(tbuf), "T%u", static_cast<unsigned>(tier));
    const float bw = 30.0f * S, bh = 20.0f * S;
    const ImVec2 bp0(p0.x + 8.0f * S, cy - bh * 0.5f);
    const ImVec2 bp1(bp0.x + bw, bp0.y + bh);
    dl->AddRectFilled(bp0, bp1, selected ? IM_COL32(0, 0, 0, 72) : WithAlphaU32(tcol, 0.22f), 6.0f * S);
    dl->AddRect(bp0, bp1, WithAlphaU32(tcol, selected ? 0.95f : 0.85f), 6.0f * S, 0, 1.0f);
    const ImVec2 tsz = CalcTextSz(tbuf, 11.2f * S, true);
    DrawUiText(dl, ImVec2(bp0.x + (bw - tsz.x) * 0.5f, cy - tsz.y * 0.5f), 11.2f * S,
               selected ? IM_COL32(255, 255, 255, 255) : tcol, tbuf, true);

    float right_lim = p1.x - 10.0f * S;
    if (right_tag && right_tag[0]) {
        const ImVec2 rsz = CalcTextSz(right_tag, 11.2f * S, true);
        right_lim -= (rsz.x + 8.0f * S);
        DrawUiText(dl, ImVec2(p1.x - rsz.x - 10.0f * S, cy - rsz.y * 0.5f), 11.2f * S,
                   selected ? IM_COL32(255, 255, 255, 235) : IM_COL32(58, 218, 128, 255), right_tag, true);
    }

    const float tx = bp1.x + 8.0f * S;
    const float nfsz = 12.8f * S;
    const ImVec2 nsz = CalcTextSz(name, nfsz, true);
    dl->PushClipRect(ImVec2(tx, p0.y), ImVec2(std::max(tx + 4.0f, right_lim), p1.y), true);
    DrawUiText(dl, ImVec2(tx, cy - nsz.y * 0.5f), nfsz, selected ? IM_COL32(255, 255, 255, 255) : ink, name, true);
    dl->PopClipRect();
    return tap;
}

// =========================================================================
// jni.zip DrawESP.h Visuals Port — Classic & Ghibli ESP + 4D Arrows + Mini-Radar
// =========================================================================
struct ClipPt4 { float x, y, w; };

static inline ClipPt4 TransformToClip4(const float m[16], const byte_mem::Vec3& p) {
    return ClipPt4{
        m[0] * p.x + m[4] * p.y + m[8]  * p.z + m[12],
        m[1] * p.x + m[5] * p.y + m[9]  * p.z + m[13],
        m[3] * p.x + m[7] * p.y + m[11] * p.z + m[15]
    };
}

static inline ImU32 EspSetAlpha(ImU32 col, int alpha) {
    return (col & 0x00FFFFFFu) | (static_cast<ImU32>(std::clamp(alpha, 0, 255)) << 24);
}

static inline ImU32 EspTintLight(ImU32 col, float blendToWhite, int alpha = 255) {
    const int r = static_cast<int>(col & 0xFFu);
    const int g = static_cast<int>((col >> 8) & 0xFFu);
    const int b = static_cast<int>((col >> 16) & 0xFFu);
    const float t = std::clamp(blendToWhite, 0.0f, 1.0f);
    const int nr = std::clamp(static_cast<int>(std::lround(r + (255 - r) * t)), 0, 255);
    const int ng = std::clamp(static_cast<int>(std::lround(g + (255 - g) * t)), 0, 255);
    const int nb = std::clamp(static_cast<int>(std::lround(b + (255 - b) * t)), 0, 255);
    return IM_COL32(nr, ng, nb, std::clamp(alpha, 0, 255));
}

static inline ImU32 EspTintDark(ImU32 col, float factor, int alpha = 255) {
    const int r = static_cast<int>(col & 0xFFu);
    const int g = static_cast<int>((col >> 8) & 0xFFu);
    const int b = static_cast<int>((col >> 16) & 0xFFu);
    const float f = std::clamp(factor, 0.0f, 1.0f);
    return IM_COL32(static_cast<int>(r * f), static_cast<int>(g * f), static_cast<int>(b * f), std::clamp(alpha, 0, 255));
}

static inline ImU32 PlayerPresetColor(int id) {
    switch (std::clamp(id, 0, 4)) {
        case 0: return IM_COL32(76, 166, 255, 255);
        case 1: return IM_COL32(255, 76, 86, 255);
        case 2: return IM_COL32(246, 118, 178, 255);
        case 3: return IM_COL32(252, 198, 66, 255);
        default:return IM_COL32(246, 250, 255, 255);
    }
}

static inline ImU32 BotPresetColor(int id) {
    switch (std::clamp(id, 0, 3)) {
        case 0: return IM_COL32(66, 224, 138, 255);
        case 1: return IM_COL32(78, 214, 255, 255);
        case 2: return IM_COL32(248, 176, 62, 255);
        default:return IM_COL32(186, 152, 255, 255);
    }
}

static void DrawEspEllipseFilled(ImDrawList* draw, ImVec2 center, float rx, float ry, ImU32 col, int segs = 18) {
    if (!draw || rx <= 0.2f || ry <= 0.2f) return;
    if (segs > 32) segs = 32;
    ImVec2 pts[32];
    const float step = 6.28318530718f / static_cast<float>(segs);
    for (int i = 0; i < segs; ++i) {
        const float a = step * static_cast<float>(i);
        pts[i] = ImVec2(center.x + std::cos(a) * rx, center.y + std::sin(a) * ry);
    }
    draw->AddConvexPolyFilled(pts, segs, col);
}

static void DrawGhibliVerticalKana(ImDrawList* draw, float cx, float topY, float botY, ImU32 col) {
    const float availH = std::max(14.0f, botY - topY);
    const float step = availH / 7.0f;
    const float r = std::clamp(step * 0.34f, 1.4f, 2.8f);
    const float th = std::clamp(r * 0.52f, 0.9f, 1.35f);
    for (int i = 0; i < 7; ++i) {
        const float cy = topY + step * (static_cast<float>(i) + 0.5f);
        switch (i) {
            case 0:
                draw->AddLine(ImVec2(cx - r * 0.35f, cy - r), ImVec2(cx - r * 0.15f, cy + r * 0.15f), col, th);
                draw->AddLine(ImVec2(cx + r * 0.70f, cy - r * 0.35f), ImVec2(cx - r * 0.45f, cy + r * 0.35f), col, th);
                draw->AddLine(ImVec2(cx - r * 0.45f, cy + r * 0.35f), ImVec2(cx + r * 0.75f, cy + r * 0.85f), col, th);
                break;
            case 1:
                draw->AddLine(ImVec2(cx - r * 0.80f, cy - r * 0.55f), ImVec2(cx + r * 0.15f, cy - r * 0.55f), col, th);
                draw->AddLine(ImVec2(cx - r * 0.35f, cy - r), ImVec2(cx - r * 0.60f, cy + r * 0.65f), col, th);
                draw->AddLine(ImVec2(cx + r * 0.35f, cy - r * 0.70f), ImVec2(cx + r * 0.80f, cy - r * 0.25f), col, th);
                draw->AddCircle(ImVec2(cx + r * 0.25f, cy + r * 0.48f), r * 0.42f, col, 10, th);
                break;
            case 2:
                draw->AddLine(ImVec2(cx - r * 0.48f, cy - r * 0.80f), ImVec2(cx - r * 0.48f, cy + r * 0.25f), col, th);
                draw->AddLine(ImVec2(cx + r * 0.45f, cy - r * 0.90f), ImVec2(cx + r * 0.45f, cy + r * 0.45f), col, th);
                draw->AddLine(ImVec2(cx + r * 0.45f, cy + r * 0.45f), ImVec2(cx - r * 0.15f, cy + r * 0.95f), col, th);
                break;
            case 3:
                draw->AddCircle(ImVec2(cx, cy + r * 0.05f), r * 0.75f, col, 12, th);
                draw->AddLine(ImVec2(cx + r * 0.10f, cy - r * 0.70f), ImVec2(cx - r * 0.45f, cy + r * 0.55f), col, th);
                break;
            case 4:
            case 5:
                draw->AddLine(ImVec2(cx - r * 0.25f, cy - r), ImVec2(cx - r * 0.25f, cy + r), col, th);
                draw->AddLine(ImVec2(cx - r * 0.20f, cy - r * 0.10f), ImVec2(cx + r * 0.75f, cy + r * 0.35f), col, th);
                break;
            default:
                draw->AddRect(ImVec2(cx - r * 0.68f, cy - r * 0.62f),
                              ImVec2(cx + r * 0.68f, cy + r * 0.62f), col, 0.5f, 0, th);
                break;
        }
    }
}

static void DrawGhibliNoFaceMask(ImDrawList* draw, ImVec2 center, float rx, float ry, ImU32 maskCol, ImU32 inkCol) {
    DrawEspEllipseFilled(draw, ImVec2(center.x, center.y + ry * 0.22f), rx * 1.42f, ry * 1.18f, inkCol, 16);
    DrawEspEllipseFilled(draw, center, rx, ry, maskCol, 20);
    const float markDX = rx * 0.42f;
    const float topY0 = center.y - ry * 0.64f, topY1 = center.y - ry * 0.28f;
    for (int side = -1; side <= 1; side += 2) {
        const float mx = center.x + static_cast<float>(side) * markDX;
        draw->AddTriangleFilled(ImVec2(mx, topY0), ImVec2(mx - rx * 0.14f, topY1), ImVec2(mx + rx * 0.14f, topY1), inkCol);
    }
    const float eyeY = center.y - ry * 0.08f;
    DrawEspEllipseFilled(draw, ImVec2(center.x - markDX, eyeY), rx * 0.24f, ry * 0.095f, inkCol, 12);
    DrawEspEllipseFilled(draw, ImVec2(center.x + markDX, eyeY), rx * 0.24f, ry * 0.095f, inkCol, 12);
    const float botY0 = center.y + ry * 0.12f, botY1 = center.y + ry * 0.64f;
    for (int side = -1; side <= 1; side += 2) {
        const float mx = center.x + static_cast<float>(side) * markDX;
        draw->AddTriangleFilled(ImVec2(mx - rx * 0.15f, botY0), ImVec2(mx + rx * 0.15f, botY0), ImVec2(mx, botY1), inkCol);
    }
    DrawEspEllipseFilled(draw, ImVec2(center.x, center.y + ry * 0.66f), rx * 0.26f, ry * 0.09f, inkCol, 12);
}

static void DrawGhibliNameplate(ImDrawList* draw, float anchorCenterX, float headTopY,
                                const char* nameTxt, const char* distTxt, bool showDist,
                                bool showHealth, int curHp, ImU32 espCol, float uiScale) {
    const float namePx = 17.5f * uiScale;
    const float distPx = 14.5f * uiScale;
    const ImVec2 nameSz = CalcTextSz(nameTxt, namePx, true);
    const ImVec2 distSz = showDist ? CalcTextSz(distTxt, distPx, false) : ImVec2(0.0f, 0.0f);

    const float scrollW = 14.5f * uiScale;
    const float padL    = 10.0f * uiScale;
    const float gapND   = showDist ? (6.0f * uiScale) : 0.0f;
    const float maskW   = 25.0f * uiScale;
    const float hpExtra = showHealth ? (7.0f * uiScale) : 0.0f;

    const float textRowW = nameSz.x + distSz.x + gapND;
    const float textRowH = std::max(nameSz.y, distSz.y);

    const float mainW  = std::max(84.0f * uiScale, padL + textRowW + 8.0f * uiScale + maskW);
    const float mainH  = std::max(27.0f * uiScale, textRowH + 8.0f * uiScale + hpExtra);
    const float totalW = scrollW + mainW;
    const float dropH  = 5.5f * uiScale;

    const float boxX  = anchorCenterX - totalW * 0.5f;
    const float boxY  = headTopY - mainH - dropH - 5.0f * uiScale;
    const float mainX = boxX + scrollW;
    const float mainR = mainX + mainW;
    const float mainB = boxY + mainH;

    const ImU32 inkBg    = IM_COL32(10, 10, 14, 224);
    const ImU32 solidInk = IM_COL32(10, 10, 14, 255);
    const float borderTh = 1.45f;

    draw->AddRectFilled(ImVec2(mainX, boxY), ImVec2(mainR, mainB), inkBg, 5.5f * uiScale, ImDrawFlags_RoundCornersAll);
    draw->AddRectFilled(ImVec2(mainR - maskW - 6.0f * uiScale, mainB - 5.0f * uiScale),
                        ImVec2(mainR, mainB + 2.5f * uiScale), inkBg, 4.5f * uiScale, ImDrawFlags_RoundCornersBottomRight);
    draw->AddRect(ImVec2(mainX, boxY), ImVec2(mainR, mainB), espCol, 5.5f * uiScale, ImDrawFlags_RoundCornersAll, borderTh);

    const float scrB = mainB + dropH;
    draw->AddRectFilled(ImVec2(boxX, boxY), ImVec2(mainX, scrB), inkBg, 3.8f * uiScale, ImDrawFlags_RoundCornersAll);
    draw->AddRect(ImVec2(boxX, boxY), ImVec2(mainX, scrB), espCol, 3.8f * uiScale, ImDrawFlags_RoundCornersAll, borderTh);
    DrawGhibliVerticalKana(draw, boxX + scrollW * 0.5f, boxY + 2.5f * uiScale, scrB - 2.5f * uiScale, espCol);

    {
        const float clBaseY = scrB - 0.8f * uiScale;
        const float clX0 = mainX - 1.0f * uiScale;
        const float clX1 = std::min(mainX + 34.0f * uiScale, mainR - maskW - 8.0f * uiScale);
        if (clX1 > clX0 + 10.0f * uiScale) {
            const float cxMid = clX0 + (clX1 - clX0) * 0.48f;
            draw->AddLine(ImVec2(clX0, clBaseY), ImVec2(clX1 + 4.0f * uiScale, clBaseY), espCol, 1.35f);
            DrawEspEllipseFilled(draw, ImVec2(cxMid - 5.5f * uiScale, clBaseY - 2.0f * uiScale), 5.2f * uiScale, 2.5f * uiScale, espCol, 12);
            DrawEspEllipseFilled(draw, ImVec2(cxMid,                   clBaseY - 3.6f * uiScale), 5.6f * uiScale, 3.8f * uiScale, espCol, 14);
            DrawEspEllipseFilled(draw, ImVec2(cxMid + 5.8f * uiScale, clBaseY - 1.8f * uiScale), 4.8f * uiScale, 2.3f * uiScale, espCol, 12);
            draw->AddRectFilled(ImVec2(cxMid - 9.5f * uiScale, clBaseY - 1.6f * uiScale),
                                ImVec2(cxMid + 9.5f * uiScale, clBaseY + 0.4f * uiScale), espCol, 0.8f);
        }
    }

    {
        const float maskAreaH = mainH - (showHealth ? 3.5f * uiScale : 0.0f);
        const float ry = std::clamp(maskAreaH * 0.34f, 6.8f * uiScale, 10.5f * uiScale);
        const float rx = ry * 0.62f;
        DrawGhibliNoFaceMask(draw, ImVec2(mainR - maskW * 0.52f, boxY + maskAreaH * 0.48f), rx, ry, espCol, solidInk);
    }

    {
        const float crX = mainR - maskW - 1.0f * uiScale;
        const float crY = mainB + 1.2f * uiScale;
        draw->AddTriangleFilled(ImVec2(crX - 18.0f * uiScale, crY - 0.6f * uiScale),
                                ImVec2(crX - 3.0f * uiScale,  crY - 2.8f * uiScale),
                                ImVec2(crX - 2.0f * uiScale,  crY + 1.0f * uiScale), espCol);
        draw->AddTriangleFilled(ImVec2(crX + 19.0f * uiScale, crY + 2.4f * uiScale),
                                ImVec2(crX + 4.0f * uiScale,  crY + 0.2f * uiScale),
                                ImVec2(crX + 3.0f * uiScale,  crY + 3.8f * uiScale), espCol);
        DrawEspEllipseFilled(draw, ImVec2(crX - 4.5f * uiScale, crY - 2.4f * uiScale), 6.2f * uiScale, 4.2f * uiScale, espCol, 14);
        DrawEspEllipseFilled(draw, ImVec2(crX + 3.2f * uiScale, crY - 0.6f * uiScale), 5.6f * uiScale, 3.6f * uiScale, espCol, 14);
        DrawEspEllipseFilled(draw, ImVec2(crX + 1.0f * uiScale, crY + 2.6f * uiScale), 6.8f * uiScale, 2.8f * uiScale, espCol, 14);
        const ImVec2 swirl1[5] = {
            ImVec2(crX - 7.0f * uiScale, crY - 2.6f * uiScale), ImVec2(crX - 4.8f * uiScale, crY - 4.2f * uiScale),
            ImVec2(crX - 2.6f * uiScale, crY - 2.8f * uiScale), ImVec2(crX - 3.6f * uiScale, crY - 1.2f * uiScale),
            ImVec2(crX - 5.2f * uiScale, crY - 1.8f * uiScale)
        };
        const ImVec2 swirl2[4] = {
            ImVec2(crX + 1.6f * uiScale, crY - 1.2f * uiScale), ImVec2(crX + 4.4f * uiScale, crY - 1.4f * uiScale),
            ImVec2(crX + 5.2f * uiScale, crY + 0.6f * uiScale), ImVec2(crX + 2.8f * uiScale, crY + 1.2f * uiScale)
        };
        draw->AddPolyline(swirl1, 5, solidInk, 0, 1.15f);
        draw->AddPolyline(swirl2, 4, solidInk, 0, 1.10f);
    }

    const float textZoneL = mainX + padL;
    const float textZoneR = mainR - maskW - 4.0f * uiScale;
    const float textZoneW = std::max(12.0f, textZoneR - textZoneL);
    const float textStartX = textZoneL + std::max(0.0f, (textZoneW - textRowW) * 0.5f);
    const float contentH = mainH - hpExtra;
    const float nameY = boxY + (contentH - nameSz.y) * 0.5f;
    DrawOutlinedText(draw, ImVec2(textStartX, nameY), namePx, espCol, nameTxt, true);
    if (showDist) {
        const float distX = textStartX + nameSz.x + gapND;
        const float distY = boxY + (contentH - distSz.y) * 0.5f;
        DrawOutlinedText(draw, ImVec2(distX, distY), distPx, IM_COL32(238, 240, 246, 248), distTxt, false);
    }

    if (showHealth) {
        const float barL = mainX + 8.0f * uiScale;
        const float barR = mainR - maskW - 6.0f * uiScale;
        const float barW = std::max(16.0f, barR - barL);
        const float barY = mainB - 5.5f * uiScale;
        const float hpFrac = std::clamp(static_cast<float>(curHp) / 100.0f, 0.0f, 1.0f);
        const ImU32 hCol = IM_COL32(std::min(510 * (100 - curHp) / 100, 255),
                                    std::min(510 * curHp / 100, 255), 40, 255);
        draw->AddRectFilled(ImVec2(barL, barY), ImVec2(barL + barW, barY + 3.2f * uiScale), IM_COL32(34, 34, 42, 235), 1.6f);
        draw->AddRectFilled(ImVec2(barL, barY), ImVec2(barL + barW * hpFrac, barY + 3.2f * uiScale), hCol, 1.6f);
    }
}

static void DrawEspPetal(ImDrawList* draw, ImVec2 center, float len, float angleRad, ImU32 fillCol, ImU32 inkCol) {
    const float ca = std::cos(angleRad), sa = std::sin(angleRad);
    const float px = -sa, py = ca;
    const float w = len * 0.42f;
    ImVec2 pts[4] = {
        ImVec2(center.x - ca * len * 0.65f, center.y - sa * len * 0.65f),
        ImVec2(center.x + px * w,           center.y + py * w),
        ImVec2(center.x + ca * len * 0.72f, center.y + sa * len * 0.72f),
        ImVec2(center.x - px * w,           center.y - py * w)
    };
    draw->AddConvexPolyFilled(pts, 4, fillCol);
    draw->AddLine(pts[0], ImVec2(center.x - ca * len * 0.98f, center.y - sa * len * 0.98f), inkCol, 1.0f);
}

static void DrawGhibliKitsuneMask(ImDrawList* draw, ImVec2 c, float r, ImU32 espCol) {
    const ImU32 inkCol   = IM_COL32(12, 10, 16, 255);
    const ImU32 faceCol  = EspTintLight(espCol, 0.48f, 255);
    const ImU32 earInCol = EspTintDark(espCol, 0.78f, 245);
    for (int side = -1; side <= 1; side += 2) {
        const float s = static_cast<float>(side);
        ImVec2 earOut[3] = {
            ImVec2(c.x + s * r * 0.24f, c.y - r * 0.68f),
            ImVec2(c.x + s * r * 0.86f, c.y - r * 1.48f),
            ImVec2(c.x + s * r * 0.90f, c.y - r * 0.34f)
        };
        draw->AddTriangleFilled(earOut[0], earOut[1], earOut[2], faceCol);
        draw->AddPolyline(earOut, 3, inkCol, ImDrawFlags_Closed, 1.4f);
        ImVec2 earIn[3] = {
            ImVec2(c.x + s * r * 0.40f, c.y - r * 0.66f),
            ImVec2(c.x + s * r * 0.78f, c.y - r * 1.24f),
            ImVec2(c.x + s * r * 0.78f, c.y - r * 0.46f)
        };
        draw->AddTriangleFilled(earIn[0], earIn[1], earIn[2], earInCol);
    }
    ImVec2 maskPoly[8] = {
        ImVec2(c.x,             c.y - r * 0.74f), ImVec2(c.x + r * 0.86f, c.y - r * 0.40f),
        ImVec2(c.x + r * 0.94f, c.y + r * 0.14f), ImVec2(c.x + r * 0.44f, c.y + r * 0.74f),
        ImVec2(c.x,             c.y + r * 0.98f), ImVec2(c.x - r * 0.44f, c.y + r * 0.74f),
        ImVec2(c.x - r * 0.94f, c.y + r * 0.14f), ImVec2(c.x - r * 0.86f, c.y - r * 0.40f)
    };
    draw->AddConvexPolyFilled(maskPoly, 8, faceCol);
    draw->AddPolyline(maskPoly, 8, inkCol, ImDrawFlags_Closed, 1.5f);
    ImVec2 crest[4] = {
        ImVec2(c.x, c.y - r * 0.56f), ImVec2(c.x + r * 0.15f, c.y - r * 0.24f),
        ImVec2(c.x, c.y + r * 0.04f), ImVec2(c.x - r * 0.15f, c.y - r * 0.24f)
    };
    draw->AddConvexPolyFilled(crest, 4, espCol);
    const float eyeTh = std::clamp(r * 0.14f, 1.1f, 2.2f);
    for (int side = -1; side <= 1; side += 2) {
        const float s = static_cast<float>(side);
        ImVec2 eye[3] = {
            ImVec2(c.x + s * r * 0.24f, c.y + r * 0.14f),
            ImVec2(c.x + s * r * 0.54f, c.y - r * 0.02f),
            ImVec2(c.x + s * r * 0.78f, c.y - r * 0.20f)
        };
        draw->AddPolyline(eye, 3, inkCol, 0, eyeTh);
        draw->AddLine(ImVec2(c.x + s * r * 0.30f, c.y - r * 0.14f), ImVec2(c.x + s * r * 0.68f, c.y - r * 0.34f), espCol, std::max(1.0f, eyeTh * 0.65f));
        draw->AddLine(ImVec2(c.x + s * r * 0.44f, c.y + r * 0.38f), ImVec2(c.x + s * r * 0.76f, c.y + r * 0.24f), espCol, std::max(0.9f, eyeTh * 0.60f));
        draw->AddLine(ImVec2(c.x + s * r * 0.40f, c.y + r * 0.54f), ImVec2(c.x + s * r * 0.68f, c.y + r * 0.42f), espCol, std::max(0.85f, eyeTh * 0.55f));
    }
    draw->AddCircleFilled(ImVec2(c.x, c.y + r * 0.64f), std::max(1.1f, r * 0.10f), inkCol, 10);
}

static float DrawGhibliKitsuneBox(ImDrawList* draw, float x, float y, float bW, float bH,
                                  ImU32 col, float boxThick, float animTime) {
    const float midX = x + bW * 0.5f, right = x + bW, bot = y + bH;
    const ImU32 inkCol = IM_COL32(10, 10, 14, 245);
    const float maskR = std::clamp(bW * 0.23f, 6.2f, 18.5f);

    if (bW >= 22.0f && bH >= 32.0f) {
        const ImU32 mist   = EspSetAlpha(EspTintLight(col, 0.35f, 255), 108);
        const ImU32 mistHi = EspSetAlpha(EspTintLight(col, 0.60f, 255), 165);
        const float sw = std::clamp(bW * 0.20f, 5.0f, 16.0f);

        DrawEspEllipseFilled(draw, ImVec2(x - sw * 0.35f, y + sw * 0.15f), sw * 0.85f, sw * 0.42f, mist, 12);
        DrawEspEllipseFilled(draw, ImVec2(x + sw * 0.15f, y - sw * 0.38f), sw * 0.95f, sw * 0.36f, mist, 12);
        const ImVec2 wispTL[4] = { ImVec2(x - sw * 0.80f, y + sw * 0.45f), ImVec2(x - sw * 0.55f, y - sw * 0.25f),
                                   ImVec2(x + sw * 0.25f, y - sw * 0.55f), ImVec2(x + sw * 1.15f, y - sw * 0.32f) };
        draw->AddPolyline(wispTL, 4, mistHi, 0, 1.35f);

        DrawEspEllipseFilled(draw, ImVec2(right + sw * 0.38f, y + sw * 0.22f), sw * 0.82f, sw * 0.36f, mist, 12);
        const ImVec2 wispTR[4] = { ImVec2(right - sw * 0.65f, y - sw * 0.15f), ImVec2(right + sw * 0.35f, y - sw * 0.05f),
                                   ImVec2(right + sw * 0.95f, y + sw * 0.30f), ImVec2(right + sw * 0.18f, y + sw * 0.72f) };
        draw->AddPolyline(wispTR, 4, mistHi, 0, 1.30f);

        DrawEspEllipseFilled(draw, ImVec2(x - sw * 0.42f, bot - sw * 0.12f), sw * 0.92f, sw * 0.34f, mist, 12);
        const ImVec2 wispBL[4] = { ImVec2(x + sw * 0.55f, bot + sw * 0.38f), ImVec2(x - sw * 0.55f, bot + sw * 0.22f),
                                   ImVec2(x - sw * 0.95f, bot - sw * 0.18f), ImVec2(x - sw * 0.18f, bot - sw * 0.48f) };
        draw->AddPolyline(wispBL, 4, mistHi, 0, 1.30f);

        DrawEspEllipseFilled(draw, ImVec2(right + sw * 0.52f, bot - bH * 0.20f), sw * 0.90f, sw * 0.46f, mist, 14);
        DrawEspEllipseFilled(draw, ImVec2(right + sw * 0.28f, bot - bH * 0.08f), sw * 0.78f, sw * 0.36f, mist, 12);
        const ImVec2 wispBR[5] = { ImVec2(right - sw * 0.70f, bot - sw * 0.25f), ImVec2(right + sw * 0.40f, bot - bH * 0.08f),
                                   ImVec2(right + sw * 1.15f, bot - bH * 0.20f), ImVec2(right + sw * 0.85f, bot - bH * 0.34f),
                                   ImVec2(right + sw * 0.08f, bot - bH * 0.38f) };
        draw->AddPolyline(wispBR, 5, mistHi, 0, 1.40f);

        const float leafLen = std::clamp(bW * 0.14f, 4.0f, 10.5f);
        const ImU32 leafCol = EspSetAlpha(col, 225);
        const float bob1 = std::sin(animTime * 1.9f + x * 0.03f) * 2.0f;
        const float bob2 = std::cos(animTime * 1.6f + y * 0.03f) * 2.0f;
        DrawEspPetal(draw, ImVec2(x - sw * 0.82f,     y + bH * 0.33f + bob1), leafLen, -0.55f, leafCol, inkCol);
        DrawEspPetal(draw, ImVec2(x - sw * 0.48f,     y + bH * 0.68f - bob2), leafLen,  0.65f, leafCol, inkCol);
        DrawEspPetal(draw, ImVec2(right + sw * 0.88f, y + bH * 0.27f + bob2), leafLen, -0.45f, leafCol, inkCol);
    }

    const float maskGap = maskR * 0.65f;
    auto edge = [&](ImVec2 a, ImVec2 b) {
        draw->AddLine(a, b, inkCol, boxThick + 1.5f);
        draw->AddLine(a, b, col, boxThick);
    };
    if (midX - maskGap > x + 2.0f) {
        edge(ImVec2(x, y), ImVec2(midX - maskGap, y));
        edge(ImVec2(midX + maskGap, y), ImVec2(right, y));
    } else {
        edge(ImVec2(x, y), ImVec2(right, y));
    }
    edge(ImVec2(x, y), ImVec2(x, bot));
    edge(ImVec2(right, y), ImVec2(right, bot));
    edge(ImVec2(x, bot), ImVec2(right, bot));

    DrawGhibliKitsuneMask(draw, ImVec2(midX, y - maskR * 0.12f), maskR, col);

    const float starV = std::clamp(bW * 0.15f, 4.5f, 10.5f);
    const float starH = starV * 0.62f, inner = starV * 0.22f;
    const ImVec2 sc(midX, bot);
    ImVec2 vPoly[4] = { ImVec2(sc.x, sc.y - starV), ImVec2(sc.x + inner, sc.y), ImVec2(sc.x, sc.y + starV), ImVec2(sc.x - inner, sc.y) };
    ImVec2 hPoly[4] = { ImVec2(sc.x - starH, sc.y), ImVec2(sc.x, sc.y - inner), ImVec2(sc.x + starH, sc.y), ImVec2(sc.x, sc.y + inner) };
    const ImU32 starCol = EspTintLight(col, 0.35f, 255);
    draw->AddConvexPolyFilled(vPoly, 4, starCol);
    draw->AddConvexPolyFilled(hPoly, 4, starCol);
    draw->AddPolyline(vPoly, 4, inkCol, ImDrawFlags_Closed, 1.0f);
    draw->AddPolyline(hPoly, 4, inkCol, ImDrawFlags_Closed, 1.0f);
    return maskR * 1.55f;
}

struct OffscreenArrowCand {
    float dx = 0.0f, dy = 0.0f, distM = 9999.0f;
    ImU32 col = 0;
};

static void DrawOffscreenEnemyArrow(ImDrawList* draw, float sW, float sH, float uiScale,
                                    float dirX, float dirY, float distM, ImU32 baseCol) {
    const float len = std::sqrt(dirX * dirX + dirY * dirY);
    if (!std::isfinite(len) || len < 1e-4f) return;
    const float ux = dirX / len, uy = dirY / len;
    const float px = -uy, py = ux;
    const float minDim = std::min(sW, sH);
    const float rx = std::min(minDim * 0.34f, sW * 0.40f);
    const float ry = std::min(minDim * 0.31f, sH * 0.38f);
    const float cx = sW * 0.5f + ux * rx;
    const float cy = sH * 0.5f + uy * ry;
    const float distT = std::clamp((distM - 30.0f) / 130.0f, 0.0f, 1.0f);
    const float alpha = 0.96f - 0.24f * distT;
    const ImU32 fillCol = WithAlphaU32(baseCol, alpha);
    const ImU32 edgeCol = IM_COL32(8, 10, 14, static_cast<int>(235.0f * alpha));

    const float tipLen = 15.0f * uiScale, wingBck = 7.8f * uiScale, wingW = 8.2f * uiScale, notchBk = 2.8f * uiScale;
    const ImVec2 tip(cx + ux * tipLen, cy + uy * tipLen);
    const ImVec2 left(cx - ux * wingBck + px * wingW, cy - uy * wingBck + py * wingW);
    const ImVec2 right(cx - ux * wingBck - px * wingW, cy - uy * wingBck - py * wingW);
    const ImVec2 notch(cx - ux * notchBk, cy - uy * notchBk);
    ImVec2 dart[4] = { tip, left, notch, right };
    draw->AddTriangleFilled(tip, left, notch, fillCol);
    draw->AddTriangleFilled(tip, notch, right, fillCol);
    draw->AddPolyline(dart, 4, edgeCol, ImDrawFlags_Closed, 1.6f * uiScale);

    if (distM <= 120.0f) {
        char dBuf[12];
        std::snprintf(dBuf, sizeof(dBuf), "%.0fm", distM);
        const float fontPx = 13.5f * uiScale;
        const ImVec2 ts = CalcTextSz(dBuf, fontPx, true);
        const float offsetBack = wingBck + 13.0f * uiScale;
        DrawOutlinedText(draw, ImVec2(cx - ux * offsetBack - ts.x * 0.5f, cy - uy * offsetBack - ts.y * 0.5f),
                         fontPx, IM_COL32(250, 252, 255, static_cast<int>(248.0f * alpha)), dBuf, true);
    }
}

static void DrawEspAndRadar(const WorldSnapshot& ws, const float live_vp[16], bool has_live_vp,
                            const byte_mem::Vec3& live_cam_pos,
                            const OverlayConfig& cfg, float sw, float sh, float S, float animTime) {
    ImDrawList* bg = ImGui::GetBackgroundDrawList();
    const ImU32 accent = ThemeAccentCol(cfg.theme_id);
    const float uiScale = std::clamp(sh / 1080.0f, 0.90f, 1.35f);
    const ImU32 playerCol = PlayerPresetColor(cfg.player_col_id);
    const ImU32 botCol    = BotPresetColor(cfg.bot_col_id);
    const bool useGhibli  = (cfg.esp_style == 1);

    if (cfg.crosshair_fov || cfg.aim_lock_enabled) {
        ImDrawList* xdl = cfg.menu_open ? ImGui::GetForegroundDrawList() : bg;
        const ImVec2 c(sw * 0.5f, sh * 0.5f);
        if (cfg.crosshair_type == 0) {
            const float rad = std::clamp(cfg.fov_radius * S, 10.0f, std::max(sw, sh));
            xdl->AddCircle(c, rad, IM_COL32(0, 0, 0, 100), 64, 2.6f);
            xdl->AddCircle(c, rad, IM_COL32(232, 248, 255, 185), 64, 1.5f);
        } else if (cfg.crosshair_type == 1) {
            const float arm = 10.0f * S;
            xdl->AddLine(ImVec2(c.x - arm, c.y), ImVec2(c.x + arm, c.y), accent, 1.8f);
            xdl->AddLine(ImVec2(c.x, c.y - arm), ImVec2(c.x, c.y + arm), accent, 1.8f);
        } else {
            const float arm = 8.0f * S;
            xdl->AddLine(ImVec2(c.x - arm, c.y - arm), ImVec2(c.x + arm, c.y + arm), accent, 1.8f);
            xdl->AddLine(ImVec2(c.x + arm, c.y - arm), ImVec2(c.x - arm, c.y + arm), accent, 1.8f);
        }
    }
    if (cfg.sa_enabled) {
        ImDrawList* xdl = cfg.menu_open ? ImGui::GetForegroundDrawList() : bg;
        const float sa_rad = std::clamp(cfg.sa_fov_radius * S, 16.0f, std::max(sw, sh) * 0.35f);
        xdl->AddCircle(ImVec2(sw * 0.5f, sh * 0.5f), sa_rad,
                       ws.sa_has_tgt ? IM_COL32(255, 200, 64, 220) : IM_COL32(255, 160, 48, 130), 64, 1.5f);
    }

    int real_players = 0, bot_cnt = 0;
    float closest_m = 9999.0f;
    OffscreenArrowCand offscreen[32];
    int off_cnt = 0;

    if (cfg.esp_enabled && has_live_vp) {
        const float boxThick = 1.45f * uiScale;
        for (const auto& e : ws.enemies) {
            if (e.is_bot) ++bot_cnt; else ++real_players;
            if (e.dist > 0.1f && e.dist < closest_m) closest_m = e.dist;

            const ImU32 baseCol = e.is_bot ? botCol : playerCol;
            const ClipPt4 headClip = TransformToClip4(live_vp, e.head);
            float hx = 0, hy = 0, rx = 0, ry = 0;
            const bool h_vis = (headClip.w > 0.05f && std::isfinite(headClip.w));
            if (h_vis) {
                const float invW = 1.0f / headClip.w;
                hx = (headClip.x * invW + 1.0f) * 0.5f * sw;
                hy = (1.0f - headClip.y * invW) * 0.5f * sh;
            }
            const bool r_vis = WorldToScreenVP(live_vp, e.root, sw, sh, rx, ry);
            const bool in_front = h_vis && r_vis;
            const bool on_screen = in_front && hx >= 12.0f && hx <= sw - 12.0f && hy >= 12.0f && hy <= sh - 12.0f;

            if (cfg.esp_alert && !on_screen && e.dist <= 150.0f && off_cnt < 32) {
                float dx = 0.0f, dy = 0.0f;
                if (std::isfinite(headClip.x) && std::isfinite(headClip.y) && std::isfinite(headClip.w)) {
                    if (headClip.w <= 0.05f) {
                        dx = headClip.x;
                        dy = std::max(0.25f, -headClip.w);
                    } else {
                        const float invW = 1.0f / headClip.w;
                        dx = (headClip.x * invW) * (sw * 0.5f);
                        dy = -(headClip.y * invW) * (sh * 0.5f);
                    }
                }
                if (dx * dx + dy * dy > 1e-6f) {
                    offscreen[off_cnt++] = OffscreenArrowCand{ dx, dy, e.dist, baseCol };
                }
            }
            if (!in_front) continue;
            if (hx < -sw * 0.6f || hx > sw * 1.6f || hy < -sh * 0.6f || hy > sh * 1.6f) continue;

            float tx_top = hx, ty_top = hy;
            const bool top_ok = WorldToScreenVP(live_vp, e.box_top, sw, sh, tx_top, ty_top);
            const float topY = top_ok ? std::min(ty_top, hy) : hy;
            const float botY = std::max(ry, topY + 8.0f * uiScale);
            const float lineFade = std::clamp(1.0f - (e.dist - 140.0f) / 280.0f, 0.72f, 1.0f);
            const float bH = std::clamp(botY - topY, 12.0f * uiScale, sh * 0.78f);
            const float bW = std::max(6.0f, bH * 0.50f);
            const float midX = (tx_top + rx) * 0.5f;
            const float x0 = midX - bW * 0.5f;
            const float y0 = topY;

            if (cfg.esp_line) {
                const float sy = (cfg.esp_line_target == 0) ? (76.0f * uiScale) : (cfg.esp_line_target == 1 ? sh * 0.5f : sh);
                bg->AddLine(ImVec2(sw * 0.5f, sy), ImVec2(hx, hy), WithAlphaU32(baseCol, 0.58f * lineFade), 1.25f * uiScale);
            }

            if (cfg.esp_skeleton) {
                BoneSeg3D fallback_segs[kMaxSkelSegs]{};
                const BoneSeg3D* segs_ptr = e.skel;
                int skel_cnt = e.skel_cnt;
                if (cfg.esp_skel_mode == 2) {
                    BuildHumanoidSkeleton3D(e.head, e.box_top, e.root, live_cam_pos, fallback_segs, skel_cnt);
                    segs_ptr = fallback_segs;
                } else if (cfg.esp_skel_mode == 0 && (!e.has_real_rig || skel_cnt < 10 || !e.rig_animating)) {
                    BuildAnimatedHumanoidSkeleton3D(e.head, e.box_top, e.root, e.vel,
                                                    e.facing_x, e.facing_z, e.has_facing,
                                                    e.stride_phase, e.stride_amp,
                                                    live_cam_pos, fallback_segs, skel_cnt);
                    segs_ptr = fallback_segs;
                } else if (!e.has_real_rig || skel_cnt < 4) {
                    BuildAnimatedHumanoidSkeleton3D(e.head, e.box_top, e.root, e.vel,
                                                    e.facing_x, e.facing_z, e.has_facing,
                                                    e.stride_phase, e.stride_amp,
                                                    live_cam_pos, fallback_segs, skel_cnt);
                    segs_ptr = fallback_segs;
                }
                const float sThick = std::clamp(cfg.skel_thick * uiScale, 1.1f, 3.4f);
                const float headR  = std::clamp(bH * 0.080f, 2.5f, 7.2f * uiScale);
                const ImU32 sCol   = WithAlphaU32(baseCol, 0.94f * lineFade);
                bg->AddCircle(ImVec2(hx, hy), headR, sCol, 14, sThick);
                for (int si = 0; si < skel_cnt; ++si) {
                    float ax = 0, ay = 0, bx = 0, by = 0;
                    if (WorldToScreenVP(live_vp, segs_ptr[si].a, sw, sh, ax, ay) &&
                        WorldToScreenVP(live_vp, segs_ptr[si].b, sw, sh, bx, by)) {
                        bg->AddLine(ImVec2(ax, ay), ImVec2(bx, by), sCol, sThick);
                    }
                }
            }

            float nameplateLift = 0.0f;
            if (cfg.esp_filled_box) {
                bg->AddRectFilled(ImVec2(x0, y0), ImVec2(x0 + bW, y0 + bH), WithAlphaU32(baseCol, 0.14f * lineFade), 2.0f);
            }
            if (cfg.esp_box) {
                const ImU32 edgeCol = WithAlphaU32(baseCol, 0.96f * lineFade);
                if (useGhibli) {
                    nameplateLift = DrawGhibliKitsuneBox(bg, x0, y0, bW, bH, edgeCol, boxThick, animTime);
                } else if (cfg.esp_box_style == 1) {
                    const ImU32 shCol = IM_COL32(0, 0, 0, static_cast<int>(185.0f * lineFade));
                    bg->AddRect(ImVec2(x0, y0), ImVec2(x0 + bW, y0 + bH), shCol, 0.0f, 0, boxThick + 1.3f);
                    bg->AddRect(ImVec2(x0, y0), ImVec2(x0 + bW, y0 + bH), edgeCol, 0.0f, 0, boxThick);
                } else {
                    const float lW = std::max(4.0f, bW * 0.24f);
                    const float lH = std::max(4.0f, bH * 0.19f);
                    const ImU32 shCol = IM_COL32(0, 0, 0, static_cast<int>(185.0f * lineFade));
                    const ImVec2 corners[8][2] = {
                        {ImVec2(x0, y0),           ImVec2(x0 + lW, y0)},
                        {ImVec2(x0, y0),           ImVec2(x0, y0 + lH)},
                        {ImVec2(x0 + bW, y0),      ImVec2(x0 + bW - lW, y0)},
                        {ImVec2(x0 + bW, y0),      ImVec2(x0 + bW, y0 + lH)},
                        {ImVec2(x0, y0 + bH),      ImVec2(x0 + lW, y0 + bH)},
                        {ImVec2(x0, y0 + bH),      ImVec2(x0, y0 + bH - lH)},
                        {ImVec2(x0 + bW, y0 + bH), ImVec2(x0 + bW - lW, y0 + bH)},
                        {ImVec2(x0 + bW, y0 + bH), ImVec2(x0 + bW, y0 + bH - lH)}
                    };
                    for (int ci = 0; ci < 8; ++ci) {
                        bg->AddLine(corners[ci][0], corners[ci][1], shCol, boxThick + 1.2f);
                        bg->AddLine(corners[ci][0], corners[ci][1], edgeCol, boxThick);
                    }
                }
            }

            const bool showSkill = cfg.esp_skill && !e.skill_tag.empty();
            if (cfg.esp_name || cfg.esp_distance || cfg.esp_health || showSkill) {
                const int curHp = std::clamp(static_cast<int>(std::lround(e.hp / std::max(1.0f, e.max_hp) * 100.0f)), 0, 100);
                char dTxt[20];
                std::snprintf(dTxt, sizeof(dTxt), "%dm", static_cast<int>(std::lround(e.dist)));
                std::string nameStr = e.nick;
                if (showSkill) nameStr += " [" + e.skill_tag + "]";
                const float anchorY = y0 - nameplateLift;

                if (useGhibli && (cfg.esp_name || showSkill)) {
                    DrawGhibliNameplate(bg, hx, anchorY, nameStr.c_str(), dTxt, cfg.esp_distance,
                                        cfg.esp_health, curHp, baseCol, uiScale);
                } else {
                    const bool hasText = cfg.esp_name || cfg.esp_distance || showSkill;
                    if (!hasText && cfg.esp_health) {
                        const float barW = std::clamp(bW, 36.0f * uiScale, 60.0f * uiScale);
                        const float barH = 4.2f * uiScale;
                        const float bx = hx - barW * 0.5f, by = anchorY - barH - 5.0f * uiScale;
                        const float hpW = barW * static_cast<float>(curHp) / 100.0f;
                        const ImU32 hCol = IM_COL32(std::min(510 * (100 - curHp) / 100, 255),
                                                    std::min(510 * curHp / 100, 255), 55, 255);
                        bg->AddRectFilled(ImVec2(bx - 1.0f, by - 1.0f), ImVec2(bx + barW + 1.0f, by + barH + 1.0f), IM_COL32(8, 10, 14, 225), 2.5f);
                        if (hpW > 0.5f) bg->AddRectFilled(ImVec2(bx, by), ImVec2(bx + hpW, by + barH), hCol, 2.0f);
                    } else if (hasText) {
                        const float namePx = 15.5f * uiScale, distPx = 14.0f * uiScale;
                        const float padX = 7.0f * uiScale, padY = 3.2f * uiScale, gapX = 6.0f * uiScale;
                        const float dotSpace = 10.5f * uiScale;
                        const bool showN = cfg.esp_name || showSkill;
                        const ImVec2 nameSz = showN ? CalcTextSz(nameStr.c_str(), namePx, true) : ImVec2(0.0f, 0.0f);
                        const ImVec2 distSz = cfg.esp_distance ? CalcTextSz(dTxt, distPx, false) : ImVec2(0.0f, 0.0f);
                        const float rowW = dotSpace + nameSz.x + distSz.x + ((showN && cfg.esp_distance) ? gapX : 0.0f);
                        const float rowH = std::max(nameSz.y, distSz.y);
                        const float hpExtra = cfg.esp_health ? (6.8f * uiScale) : 0.0f;
                        const float pillW = std::max(54.0f * uiScale, rowW + padX * 2.0f);
                        const float pillH = rowH + padY * 2.0f + hpExtra;
                        const float bx = hx - pillW * 0.5f, by = anchorY - pillH - 6.0f * uiScale;

                        bg->AddRectFilled(ImVec2(bx, by), ImVec2(bx + pillW, by + pillH), IM_COL32(10, 12, 18, 222), 5.0f * uiScale);
                        bg->AddRect(ImVec2(bx, by), ImVec2(bx + pillW, by + pillH), WithAlphaU32(baseCol, 0.85f), 5.0f * uiScale, 0, 1.15f);

                        float curX = bx + padX;
                        const float midY = by + padY + rowH * 0.5f;
                        const float dotR = 3.2f * uiScale;
                        if (e.is_bot) bg->AddCircle(ImVec2(curX + dotR, midY), dotR, baseCol, 12, 1.4f * uiScale);
                        else          bg->AddCircleFilled(ImVec2(curX + dotR, midY), dotR, baseCol, 12);
                        curX += dotSpace;

                        if (showN) {
                            DrawUiText(bg, ImVec2(curX, by + padY), namePx, IM_COL32(252, 254, 255, 255), nameStr.c_str(), true);
                            curX += nameSz.x + gapX;
                        }
                        if (cfg.esp_distance) {
                            DrawUiText(bg, ImVec2(curX, by + padY + (rowH - distSz.y) * 0.5f), distPx, baseCol, dTxt, false);
                        }
                        if (cfg.esp_health) {
                            const float barW = pillW - padX * 2.0f, barH = 3.5f * uiScale;
                            const float barY = by + pillH - barH - 2.5f * uiScale;
                            const float hpW = barW * static_cast<float>(curHp) / 100.0f;
                            const ImU32 hCol = IM_COL32(std::min(510 * (100 - curHp) / 100, 255),
                                                        std::min(510 * curHp / 100, 255), 55, 255);
                            bg->AddRectFilled(ImVec2(bx + padX, barY), ImVec2(bx + padX + barW, barY + barH), IM_COL32(255, 255, 255, 42), 2.0f);
                            if (hpW > 0.5f) bg->AddRectFilled(ImVec2(bx + padX, barY), ImVec2(bx + padX + hpW, barY + barH), hCol, 2.0f);
                        }
                    }
                }
            }
        }

        if (cfg.esp_alert && off_cnt > 0) {
            constexpr int kMaxArrows = 6;
            if (off_cnt > kMaxArrows) {
                std::partial_sort(offscreen, offscreen + kMaxArrows, offscreen + off_cnt,
                    [](const OffscreenArrowCand& a, const OffscreenArrowCand& b) { return a.distM < b.distM; });
                off_cnt = kMaxArrows;
            }
            for (int ai = 0; ai < off_cnt; ++ai) {
                DrawOffscreenEnemyArrow(bg, sw, sh, uiScale, offscreen[ai].dx, offscreen[ai].dy, offscreen[ai].distM, offscreen[ai].col);
            }
        }

        if (cfg.esp_count) {
            char pT[16], bT[16];
            std::snprintf(pT, sizeof(pT), "%d", real_players);
            std::snprintf(bT, sizeof(bT), "%d", bot_cnt);
            const float numPx = 20.0f * uiScale, lblPx = 13.0f * uiScale;
            const ImVec2 pSz = CalcTextSz(pT, numPx, true), bSz = CalcTextSz(bT, numPx, true);
            const ImVec2 plSz = CalcTextSz("PLY", lblPx, false), btSz = CalcTextSz("BOT", lblPx, false);
            const float pillH = 34.0f * uiScale, padX = 14.0f * uiScale;
            const float dotR = 4.4f * uiScale, dotAdv = 13.0f * uiScale, lblGap = 6.0f * uiScale, midGap = 20.0f * uiScale;
            const float pillW = padX * 2.0f + dotAdv + plSz.x + lblGap + pSz.x + midGap + dotAdv + btSz.x + lblGap + bSz.x;
            const float px = (sw - pillW) * 0.5f;
            const float py = 74.0f * S;
            const float r = pillH * 0.5f;

            bg->AddRectFilled(ImVec2(px, py), ImVec2(px + pillW, py + pillH), IM_COL32(12, 14, 20, 226), r);
            bg->AddRect(ImVec2(px, py), ImVec2(px + pillW, py + pillH), IM_COL32(255, 255, 255, 72), r, 0, 1.25f);
            float cx = px + padX;
            const float cy = py + pillH * 0.5f;
            bg->AddCircleFilled(ImVec2(cx + dotR, cy), dotR, IM_COL32(244, 72, 84, 255), 14);
            cx += dotAdv;
            DrawUiText(bg, ImVec2(cx, cy - plSz.y * 0.5f), lblPx, IM_COL32(196, 204, 218, 240), "PLY", false);
            cx += plSz.x + lblGap;
            DrawUiText(bg, ImVec2(cx, cy - pSz.y * 0.5f), numPx, IM_COL32(255, 255, 255, 255), pT, true);
            cx += pSz.x + midGap * 0.5f;
            bg->AddLine(ImVec2(cx, py + 7.0f * uiScale), ImVec2(cx, py + pillH - 7.0f * uiScale), IM_COL32(255, 255, 255, 58), 1.2f);
            cx += midGap * 0.5f;
            bg->AddCircleFilled(ImVec2(cx + dotR, cy), dotR, botCol, 14);
            cx += dotAdv;
            DrawUiText(bg, ImVec2(cx, cy - btSz.y * 0.5f), lblPx, IM_COL32(196, 204, 218, 240), "BOT", false);
            cx += btSz.x + lblGap;
            DrawUiText(bg, ImVec2(cx, cy - bSz.y * 0.5f), numPx, IM_COL32(255, 255, 255, 255), bT, true);
        }

        if (cfg.esp_threat_warn && closest_m <= cfg.threat_dist_m) {
            char tb[48];
            std::snprintf(tb, sizeof(tb), "THREAT NEARBY: %.0fm", closest_m);
            const float wPx = 15.5f * uiScale;
            const ImVec2 tsz = CalcTextSz(tb, wPx, true);
            const float pX = 14.0f * uiScale, pY = 5.0f * uiScale;
            const float pw = tsz.x + pX * 2.0f, ph = tsz.y + pY * 2.0f;
            const float bx = (sw - pw) * 0.5f, by = cfg.esp_count ? (116.0f * S) : (76.0f * S);
            const float pulse = 0.78f + 0.22f * std::sin(animTime * 6.5f);
            bg->AddRectFilled(ImVec2(bx, by), ImVec2(bx + pw, by + ph), IM_COL32(132, 16, 24, static_cast<int>(232.0f * pulse)), ph * 0.5f);
            bg->AddRect(ImVec2(bx, by), ImVec2(bx + pw, by + ph), IM_COL32(255, 86, 98, 250), ph * 0.5f, 0, 1.4f);
            DrawUiText(bg, ImVec2(bx + pX, by + pY), wPx, IM_COL32(255, 245, 246, 255), tb, true);
        }
    }

    if (cfg.radar_enabled && ws.has_local_pos) {
        const float rsz = cfg.radar_size * S;
        if (g_eng.radar_x < 0.0f) { g_eng.radar_x = sw - rsz - 24.0f * S; g_eng.radar_y = 90.0f * S; }
        g_eng.radar_x = std::clamp(g_eng.radar_x, 8.0f * S, std::max(8.0f * S, sw - rsz - 8.0f * S));
        g_eng.radar_y = std::clamp(g_eng.radar_y, 8.0f * S, std::max(8.0f * S, sh - rsz - 8.0f * S));
        const ImVec2 ctr(g_eng.radar_x + rsz * 0.5f, g_eng.radar_y + rsz * 0.5f);
        const float rad = rsz * 0.5f;

        bg->AddCircleFilled(ctr, rad, IM_COL32(12, 16, 24, 195), 48);
        bg->AddCircle(ctr, rad, WithAlphaU32(accent, 0.85f), 48, 1.8f * S);
        bg->AddCircle(ctr, rad * 0.5f, IM_COL32(255, 255, 255, 40), 36, 1.0f);
        bg->AddLine(ImVec2(ctr.x - rad, ctr.y), ImVec2(ctr.x + rad, ctr.y), IM_COL32(255, 255, 255, 32), 1.0f);
        bg->AddLine(ImVec2(ctr.x, ctr.y - rad), ImVec2(ctr.x, ctr.y + rad), IM_COL32(255, 255, 255, 32), 1.0f);
        bg->AddCircleFilled(ctr, 3.8f * S, IM_COL32(72, 232, 148, 255), 14);

        for (const auto& e : ws.enemies) {
            const float dx = e.root.x - ws.local_pos.x;
            const float dz = e.root.z - ws.local_pos.z;
            float rx = dx, ry = -dz;
            if (cfg.radar_rotate) {
                const float fwd = dx * ws.cam_fwd_x + dz * ws.cam_fwd_z;
                const float right = dx * (-ws.cam_fwd_z) + dz * ws.cam_fwd_x;
                rx = right;
                ry = -fwd;
            }
            const float scale = (rad - 8.0f * S) / std::max(20.0f, cfg.radar_range);
            float px = rx * scale, py = ry * scale;
            const float len = std::sqrt(px * px + py * py);
            if (len > rad - 6.0f * S) { px *= (rad - 6.0f * S) / len; py *= (rad - 6.0f * S) / len; }
            const ImU32 dc = e.is_bot ? botCol : playerCol;
            bg->AddCircleFilled(ImVec2(ctr.x + px, ctr.y + py), 4.0f * S, dc, 14);
        }
    }
}


// =========================================================================
// StudioUI Dynamic Island + 5-Tab Glass Menu (Critical Ops v1.0)
// =========================================================================
static void DrawDynamicIslandAndMenu(OverlayConfig& cfg, const WorldSnapshot& ws, float sw, float sh, float S) {
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    const bool dark = IsDarkTheme(cfg.theme_id);
    const ImU32 accent = ThemeAccentCol(cfg.theme_id);
    const float op = std::clamp(cfg.ui_alpha, 0.55f, 1.0f);

    if (cfg.radar_enabled && ws.has_local_pos && g_eng.radar_x >= 0.0f) {
        const float rsz = cfg.radar_size * S;
        ImGui::SetNextWindowPos(ImVec2(g_eng.radar_x, g_eng.radar_y), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(rsz, rsz), ImGuiCond_Always);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        if (ImGui::Begin("##dc_r_drag", nullptr,
                         ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
            ImGui::InvisibleButton("##dc_r_hit", ImVec2(rsz, rsz));
            if (ImGui::IsItemActivated()) {
                g_eng.dragging_radar = true;
                g_eng.radar_off_x = ImGui::GetIO().MousePos.x - g_eng.radar_x;
                g_eng.radar_off_y = ImGui::GetIO().MousePos.y - g_eng.radar_y;
            }
            if (g_eng.dragging_radar) {
                if (ImGui::IsMouseDown(0)) {
                    g_eng.radar_x = ImGui::GetIO().MousePos.x - g_eng.radar_off_x;
                    g_eng.radar_y = ImGui::GetIO().MousePos.y - g_eng.radar_off_y;
                } else {
                    g_eng.dragging_radar = false;
                }
            }
        }
        ImGui::End();
        ImGui::PopStyleVar(2);
    }

    {
        const bool collapsed_stealth = (!cfg.menu_open && cfg.pill_mode == 1);
        const bool collapsed_ghost   = (!cfg.menu_open && cfg.pill_mode == 2);
        const float pillW = 246.0f * S, pillH = 46.0f * S, halo = 12.0f * S;
        const ImVec2 winSz = collapsed_stealth ? ImVec2(120.0f * S, 56.0f * S)
                           : collapsed_ghost   ? ImVec2(180.0f * S, 58.0f * S)
                                               : ImVec2(pillW + halo * 2.0f, pillH + halo * 2.0f);
        const float baseX = (sw - winSz.x) * 0.5f;
        const float baseY = (collapsed_stealth || collapsed_ghost) ? (6.0f * S) : (14.0f * S);
        const ImVec2 winPos(std::clamp(baseX + g_eng.pill_off_x, 2.0f, std::max(2.0f, sw - winSz.x - 2.0f)),
                            std::clamp(baseY + g_eng.pill_off_y, 2.0f, std::max(2.0f, sh - winSz.y - 2.0f)));

        ImGui::SetNextWindowPos(winPos, ImGuiCond_Always);
        ImGui::SetNextWindowSize(winSz, ImGuiCond_Always);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        if (ImGui::Begin("##dc_bar", nullptr,
                         ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
            ImGui::SetCursorScreenPos(winPos);
            ImGui::InvisibleButton("##dc_bar_btn", winSz);
            if (ImGui::IsItemActivated()) g_eng.dragging_pill = false;
            if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0, 12.0f * S)) {
                g_eng.dragging_pill = true;
                g_eng.pill_off_x += ImGui::GetIO().MouseDelta.x;
                g_eng.pill_off_y += ImGui::GetIO().MouseDelta.y;
            }
            if (ImGui::IsItemHovered() && ImGui::IsMouseReleased(0) && !g_eng.dragging_pill) {
                cfg.menu_open = !cfg.menu_open;
                g_eng.cfg_dirty.store(true, std::memory_order_release);
            }

            ImDrawList* d = ImGui::GetWindowDrawList();
            const ImU32 dotCol = (g_eng.record_pid.load() > 0)
                ? WithAlphaU32(IM_COL32(255, 68, 84, 255), op)
                : (ws.cops_pid > 0 ? WithAlphaU32(IM_COL32(74, 222, 128, 255), op)
                                   : WithAlphaU32(IM_COL32(246, 178, 56, 255), op));

            if (collapsed_ghost) {
                /* 0 pixels drawn when menu is closed */
            } else if (collapsed_stealth) {
                const ImVec2 ctr(winPos.x + winSz.x * 0.5f, winPos.y + 18.0f * S);
                d->AddCircleFilled(ctr, 6.2f * S, IM_COL32(16, 18, 26, 56), 16);
                d->AddCircleFilled(ctr, 3.6f * S, WithAlphaU32(dotCol, 0.28f), 14);
            } else {
                const ImVec2 p(winPos.x + halo, winPos.y + halo);
                const ImVec2 q(p.x + pillW, p.y + pillH);
                const ImU32 fill = WithAlphaU32(IM_COL32(16, 18, 26, 255), 0.95f * op);
                const ImU32 brd  = WithAlphaU32(cfg.menu_open ? accent : IM_COL32(255, 255, 255, 255),
                                                (cfg.menu_open ? 0.80f : 0.18f) * op);
                const ImU32 inkP = WithAlphaU32(IM_COL32(246, 248, 254, 255), 0.98f * op);
                DrawStudioRect(d, p, q, pillH * 0.5f, fill, brd, 1.35f, true, op, true);

                const char* lbl = cfg.menu_open ? "Tap to Close Menu" : "Tap to Open Menu";
                const float lpx = 15.0f * S;
                const ImVec2 tsz = CalcTextSz(lbl, lpx, true);
                const float dotR = 4.6f * S;
                const float totalW = dotR * 2.0f + 10.0f * S + tsz.x;
                const float sx = p.x + (pillW - totalW) * 0.5f;
                const float cy = p.y + pillH * 0.5f;
                d->AddCircleFilled(ImVec2(sx + dotR, cy), dotR, dotCol, 16);
                DrawUiText(d, ImVec2(sx + dotR * 2.0f + 10.0f * S, cy - tsz.y * 0.5f), lpx, inkP, lbl, true);
            }
        }
        ImGui::End();
        ImGui::PopStyleVar(2);
    }

    {
        std::string tm;
        {
            std::lock_guard<std::mutex> lk(g_eng.toast_mtx);
            if (!g_eng.toast_msg.empty() && std::chrono::steady_clock::now() < g_eng.toast_until) tm = g_eng.toast_msg;
        }
        if (!tm.empty() && !cfg.hide_toasts) {
            ImFont* f = g_eng.body_font ? g_eng.body_font : ImGui::GetFont();
            const ImVec2 tsz = f->CalcTextSizeA(13.0f * S, FLT_MAX, 0.0f, tm.c_str());
            const float tx = (sw - tsz.x) * 0.5f, ty = sh - 68.0f * S;
            fg->AddRectFilled(ImVec2(tx - 16.0f * S, ty - 7.0f * S), ImVec2(tx + tsz.x + 16.0f * S, ty + tsz.y + 7.0f * S),
                              IM_COL32(16, 20, 30, 230), 14.0f * S);
            DrawUiText(fg, ImVec2(tx, ty), 13.0f * S, IM_COL32(250, 252, 255, 255), tm.c_str(), false);
        }
    }

    if (!cfg.menu_open) return;

    const float mw = std::min(sw - 22.0f * S, 660.0f * S);
    const float mh = std::min(sh - 96.0f * S, 456.0f * S);
    if (g_eng.menu_x < 0.0f) { g_eng.menu_x = (sw - mw) * 0.5f; g_eng.menu_y = std::max(72.0f * S, (sh - mh) * 0.5f); }
    g_eng.menu_x = std::clamp(g_eng.menu_x, 8.0f * S, std::max(8.0f * S, sw - mw - 8.0f * S));
    g_eng.menu_y = std::clamp(g_eng.menu_y, 68.0f * S, std::max(68.0f * S, sh - mh - 8.0f * S));

    const ImVec2 pos(g_eng.menu_x, g_eng.menu_y);
    const ImU32 cardBg  = WithAlphaU32(dark ? IM_COL32(18, 22, 32, 246) : IM_COL32(248, 250, 255, 246), op);
    const ImU32 panelBg = WithAlphaU32(dark ? IM_COL32(26, 30, 44, 242) : IM_COL32(238, 242, 250, 242), op);
    const ImU32 trackBg = WithAlphaU32(dark ? IM_COL32(46, 52, 70, 255) : IM_COL32(214, 220, 234, 255), op);
    const ImU32 border  = WithAlphaU32(dark ? IM_COL32(72, 82, 108, 175) : IM_COL32(198, 206, 224, 210), op);
    const ImU32 ink     = dark ? IM_COL32(244, 246, 255, 255) : IM_COL32(18, 24, 36, 255);
    const ImU32 muted   = dark ? IM_COL32(162, 172, 198, 255) : IM_COL32(96, 106, 128, 255);

    ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(mw, mh), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

    if (ImGui::Begin("##dc_win", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        DrawStudioRect(dl, pos, ImVec2(pos.x + mw, pos.y + mh), 18.0f * S, cardBg, border, 1.25f, dark, op, true);

        const float topH = 54.0f * S;
        ImGui::SetCursorScreenPos(pos);
        ImGui::InvisibleButton("##dc_drag", ImVec2(148.0f * S, topH));
        if (ImGui::IsItemActivated()) {
            g_eng.dragging_menu = true;
            g_eng.drag_off_x = ImGui::GetIO().MousePos.x - g_eng.menu_x;
            g_eng.drag_off_y = ImGui::GetIO().MousePos.y - g_eng.menu_y;
        }
        if (g_eng.dragging_menu) {
            if (ImGui::IsMouseDown(0)) {
                g_eng.menu_x = ImGui::GetIO().MousePos.x - g_eng.drag_off_x;
                g_eng.menu_y = ImGui::GetIO().MousePos.y - g_eng.drag_off_y;
            } else {
                g_eng.dragging_menu = false;
            }
        }
        DrawUiText(dl, ImVec2(pos.x + 18.0f * S, pos.y + 17.0f * S), 16.0f * S, ink, "STUDIO · 3.7", true);

        static const char* kTabs[6] = { "Home", "Visuals", "Combat", "Radar", "Skins", "Settings" };
        const float tabGap = 4.0f * S;
        const float tabW = std::clamp((mw - 156.0f * S - 5.0f * tabGap) / 6.0f, 52.0f * S, 68.0f * S);
        const float tabH = 34.0f * S;
        float tx = pos.x + mw - (6.0f * tabW + 5.0f * tabGap) - 12.0f * S;
        for (int i = 0; i < 6; ++i) {
            const bool sel = (cfg.active_page == i);
            ImGui::SetCursorScreenPos(ImVec2(tx, pos.y + 10.0f * S));
            char tid[24]; std::snprintf(tid, sizeof(tid), "##ctab_%d", i);
            if (DrawPillBtn(dl, tid, kTabs[i], tabW, tabH, S,
                            sel ? WithAlphaU32(accent, op) : panelBg,
                            sel ? IM_COL32(255, 255, 255, 255) : ink, sel ? 0 : border, nullptr)) {
                cfg.active_page = i;
            }
            tx += tabW + tabGap;
        }

        const float pad = 14.0f * S;
        const float bodyY = pos.y + topH + 4.0f * S;
        const float bodyH = mh - topH - 18.0f * S;
        const float colW = (mw - pad * 3.0f) * 0.5f;

        const ImVec2 lp0(pos.x + pad, bodyY);
        const ImVec2 rp0(pos.x + pad * 2.0f + colW, bodyY);
        dl->AddRectFilled(lp0, ImVec2(lp0.x + colW, bodyY + bodyH), panelBg, 14.0f * S);
        dl->AddRectFilled(rp0, ImVec2(rp0.x + colW, bodyY + bodyH), panelBg, 14.0f * S);

        const ImVec2 lPanePos(lp0.x + 10.0f * S, bodyY + 10.0f * S);
        const ImVec2 lPaneSz(colW - 20.0f * S, bodyH - 20.0f * S);
        ImGui::SetCursorScreenPos(lPanePos);
        if (ImGui::BeginChild("##dc_left", lPaneSz, false, ImGuiWindowFlags_NoScrollbar)) {
            UpdateSmoothTouchScroll(g_eng.scroll_l, lPanePos, lPaneSz, S, cfg.active_page);
            ImDrawList* ld = ImGui::GetWindowDrawList();
            const float lw = lPaneSz.x - 4.0f * S;
            const float rh = 46.0f * S;
            if (cfg.active_page == 0) {
                char buf[128];
                DrawUiText(ld, ImGui::GetCursorScreenPos(), 14.5f * S, ink, "Live Engine Telemetry", true);
                ImGui::Dummy(ImVec2(1, 24.0f * S));
                std::snprintf(buf, sizeof(buf), "Status: %s", ws.status.c_str());
                DrawUiText(ld, ImGui::GetCursorScreenPos(), 13.0f * S, muted, buf); ImGui::Dummy(ImVec2(1, 19.0f * S));
                std::snprintf(buf, sizeof(buf), "PID: %d | Team: %s (s%d+0x%X k%d)", ws.cops_pid, ws.team_det_locked ? "LOCKED" : "SCAN", ws.team_det_src, ws.team_det_off >= 0 ? ws.team_det_off : 0, ws.team_det_kind);
                DrawUiText(ld, ImGui::GetCursorScreenPos(), 13.0f * S, muted, buf); ImGui::Dummy(ImVec2(1, 19.0f * S));
                std::snprintf(buf, sizeof(buf), "Profile: %s (%s)", ws.ini_loaded ? "LOADED" : "BUILT-IN",
                              ws.ini_ver.empty() ? "Stage9" : ws.ini_ver.c_str());
                DrawUiText(ld, ImGui::GetCursorScreenPos(), 13.0f * S, ws.ini_loaded ? IM_COL32(48, 200, 118, 255) : muted, buf);
                ImGui::Dummy(ImVec2(1, 19.0f * S));
                std::snprintf(buf, sizeof(buf), "VP:src%d | Tick:%.1fms | Enemies:%zu (t=%d)",
                              ws.vp_source, ws.reader_ms, ws.enemies.size(), ws.drop_team);
                DrawUiText(ld, ImGui::GetCursorScreenPos(), 12.6f * S, muted, buf); ImGui::Dummy(ImVec2(1, 26.0f * S));

                if (DrawPillBtn(ld, "##p_combat", "Quick Preset: Combat ESP", lw, 44.0f * S, S,
                                WithAlphaU32(accent, op), IM_COL32(255, 255, 255, 255), 0, &g_eng.scroll_l)) {
                    cfg.esp_enabled = true; cfg.esp_box = true; cfg.esp_skeleton = true;
                    cfg.esp_health = true; cfg.esp_name = true; cfg.esp_distance = true;
                    cfg.esp_count = true; cfg.esp_alert = true;
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                    SetToast("Preset: Combat ESP ON");
                }
                ImGui::Dummy(ImVec2(1, 10.0f * S));
                if (DrawPillBtn(ld, "##p_alloff", "Panic: All OFF (Restore Vanilla)", lw, 44.0f * S, S,
                                trackBg, ink, border, &g_eng.scroll_l)) {
                    cfg.esp_enabled = false; cfg.radar_enabled = false; cfg.esp_threat_warn = false;
                    cfg.crosshair_fov = false;
                    cfg.aim_lock_enabled = false; cfg.recoil_enabled = false; cfg.sa_enabled = false;
                    cfg.skin_enabled = false; cfg.skin_icon_hook = false;
                    g_eng.skin_restore_req.store(true, std::memory_order_release);
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                    SetToast("All OFF + Vanilla Restored");
                }
            } else if (cfg.active_page == 1) {
                DrawToggleRow(ld, "##v_en",   "Master ESP",       cfg.esp_enabled,    lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                DrawToggleRow(ld, "##v_box",  "2D Box",           cfg.esp_box,        lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                DrawToggleRow(ld, "##v_fill", "Filled Box",       cfg.esp_filled_box, lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                DrawToggleRow(ld, "##v_skel", "3D Skeleton",      cfg.esp_skeleton,   lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                DrawToggleRow(ld, "##v_hp",   "Health Bar",       cfg.esp_health,     lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                DrawToggleRow(ld, "##v_nm",   "Operator Tag",     cfg.esp_name,       lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                DrawToggleRow(ld, "##v_dist", "Distance",         cfg.esp_distance,   lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                DrawToggleRow(ld, "##v_ffa",  "FFA / Show All",   cfg.esp_ffa_all,     lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                DrawToggleRow(ld, "##v_inv",  "Invert Team Flag", cfg.esp_invert_team, lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
            } else if (cfg.active_page == 2) {
                DrawUiText(ld, ImGui::GetCursorScreenPos(), 14.2f * S, ink, "COW Silent Aim (Fire +0x00)", true);
                ImGui::Dummy(ImVec2(1, 20.0f * S));
                DrawUiText(ld, ImGui::GetCursorScreenPos(), 12.0f * S,
                           ws.sa_active ? IM_COL32(58, 218, 128, 255) : muted, ws.sa_diag.c_str(), true);
                ImGui::Dummy(ImVec2(1, 18.0f * S));
                DrawToggleRow(ld, "##sa_en",  "Enable Silent Aim",     cfg.sa_enabled,  lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                DrawToggleRow(ld, "##sa_vis", "Visible Only (LOS)",    cfg.sa_vis_only, lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                ImGui::Dummy(ImVec2(1, 6.0f * S));
                if (DrawPillBtn(ld, "##sa_gt", cfg.sa_gate_mode == 0 ? "Gate: Fire Button" : "Gate: Right Touch",
                                lw, 38.0f * S, S, trackBg, ink, border, &g_eng.scroll_l)) {
                    cfg.sa_gate_mode = (cfg.sa_gate_mode == 0) ? 1 : 0;
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                }
                ImGui::Dummy(ImVec2(1, 6.0f * S));
                if (DrawPillBtn(ld, "##sa_bn", cfg.sa_target_bone == 0 ? "Target Bone: Head" : "Target Bone: Chest",
                                lw, 38.0f * S, S, trackBg, ink, border, &g_eng.scroll_l)) {
                    cfg.sa_target_bone = (cfg.sa_target_bone == 0) ? 1 : 0;
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                }
                ImGui::Dummy(ImVec2(1, 6.0f * S));
                DrawSliderRow(ld, "##sa_fv", "SA FOV Radius", cfg.sa_fov_radius, 25.0f, 220.0f, "%.0fpx",  lw, S, accent, ink, muted, trackBg, op, g_eng.scroll_l);
                DrawSliderRow(ld, "##sa_dg", "SA Max Angle",  cfg.sa_max_deg,     3.0f,  18.0f, "%.1fdeg", lw, S, accent, ink, muted, trackBg, op, g_eng.scroll_l);
                ImGui::Dummy(ImVec2(1, 6.0f * S));
                const float pw2 = (lw - 8.0f * S) * 0.5f;
                const ImVec2 ap0 = ImGui::GetCursorScreenPos();
                if (DrawPillBtn(ld, "##sa_p1", "Tight Legit", pw2, 36.0f * S, S, trackBg, ink, border, &g_eng.scroll_l)) {
                    cfg.sa_vis_only = true; cfg.sa_gate_mode = 0; cfg.sa_target_bone = 0;
                    cfg.sa_fov_radius = 65.0f; cfg.sa_max_deg = 8.0f;
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                    SetToast("SA Preset: Tight Legit");
                }
                ImGui::SetCursorScreenPos(ImVec2(ap0.x + pw2 + 8.0f * S, ap0.y));
                if (DrawPillBtn(ld, "##sa_p2", "Snappy Wide", pw2, 36.0f * S, S, WithAlphaU32(accent, op), IM_COL32(255,255,255,255), 0, &g_eng.scroll_l)) {
                    cfg.sa_vis_only = true; cfg.sa_gate_mode = 0; cfg.sa_target_bone = 0;
                    cfg.sa_fov_radius = 120.0f; cfg.sa_max_deg = 14.0f;
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                    SetToast("SA Preset: Snappy Wide");
                }
                ImGui::SetCursorScreenPos(ImVec2(ap0.x, ap0.y + 42.0f * S));

            } else if (cfg.active_page == 3) {
                DrawToggleRow(ld, "##r_en",   "2D Circular Radar", cfg.radar_enabled, lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                DrawToggleRow(ld, "##r_rot",  "Rotate With View",  cfg.radar_rotate,  lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                ImGui::Dummy(ImVec2(1, 6.0f * S));
                DrawSliderRow(ld, "##r_rng",  "Radar Range",       cfg.radar_range, 30.0f, 220.0f, "%.0fm",  lw, S, accent, ink, muted, trackBg, op, g_eng.scroll_l);
                DrawSliderRow(ld, "##r_sz",   "Radar Size",        cfg.radar_size, 120.0f, 280.0f, "%.0fpx", lw, S, accent, ink, muted, trackBg, op, g_eng.scroll_l);
            } else if (cfg.active_page == 4) {
                const ImVec2 sh0 = ImGui::GetCursorScreenPos();
                DrawUiText(ld, sh0, 14.5f * S, ink, "Skin Changer", true);
                const ImVec2 stsz = CalcTextSz(ws.skin_diag.c_str(), 12.2f * S, true);
                DrawUiText(ld, ImVec2(sh0.x + lw - stsz.x - 4.0f * S, sh0.y + 2.0f * S), 12.2f * S,
                           ws.skin_active ? IM_COL32(58, 218, 128, 255) : muted, ws.skin_diag.c_str(), true);
                ImGui::Dummy(ImVec2(1, 22.0f * S));

                DrawToggleRow(ld, "##sk_en", "Enable Skins", cfg.skin_enabled, lw, 42.0f * S, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                ImGui::Dummy(ImVec2(1, 6.0f * S));

                const float bw2 = (lw - 6.0f * S) * 0.5f;
                const ImVec2 sb0 = ImGui::GetCursorScreenPos();
                if (DrawPillBtn(ld, "##sk_scn", "Reload", bw2, 34.0f * S, S, trackBg, ink, border, &g_eng.scroll_l)) {
                    g_eng.skin_scan_req.store(true, std::memory_order_release);
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                }
                ImGui::SetCursorScreenPos(ImVec2(sb0.x + bw2 + 6.0f * S, sb0.y));
                if (DrawPillBtn(ld, "##sk_rst", "Reset All", bw2, 34.0f * S, S,
                                ws.skin_swapped_cnt > 0 ? IM_COL32(214, 54, 70, 255) : trackBg,
                                ws.skin_swapped_cnt > 0 ? IM_COL32(255, 255, 255, 255) : muted,
                                ws.skin_swapped_cnt > 0 ? 0 : border, &g_eng.scroll_l)) {
                    g_eng.skin_restore_req.store(true, std::memory_order_release);
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                }
                ImGui::SetCursorScreenPos(ImVec2(sb0.x, sb0.y + 42.0f * S));

                std::vector<SkinWeaponGroup> cat_copy;
                std::unordered_map<uint32_t, uint32_t> tgt_copy;
                int sel_wi = 0, cat_f = 0;
                {
                    std::lock_guard<std::mutex> lk(g_eng.skin_mtx);
                    cat_copy = g_eng.skin_catalog;
                    tgt_copy = g_eng.skin_targets;
                    sel_wi   = g_eng.ui_selected_wpn_idx;
                    cat_f    = g_eng.ui_skin_cat_filter;
                }

                // Neat 2x4 Category Filter Bar
                static const char* kCats[8] = { "All", "Rifles", "SMGs", "Pistols", "Snipers", "Knives", "Heavy", "Active" };
                const float cw4 = (lw - 12.0f * S) * 0.25f;
                const float ch4 = 29.0f * S;
                for (int r = 0; r < 2; ++r) {
                    const ImVec2 r0 = ImGui::GetCursorScreenPos();
                    for (int c = 0; c < 4; ++c) {
                        const int ci = r * 4 + c;
                        const bool csel = (cat_f == ci);
                        ImGui::SetCursorScreenPos(ImVec2(r0.x + c * (cw4 + 4.0f * S), r0.y));
                        char cid[24]; std::snprintf(cid, sizeof(cid), "##sk_cf_%d", ci);
                        if (DrawPillBtn(ld, cid, kCats[ci], cw4, ch4, S * 0.88f,
                                        csel ? WithAlphaU32(accent, op) : trackBg,
                                        csel ? IM_COL32(255, 255, 255, 255) : ink,
                                        csel ? 0 : border, &g_eng.scroll_l)) {
                            std::lock_guard<std::mutex> lk(g_eng.skin_mtx);
                            g_eng.ui_skin_cat_filter = ci;
                            cat_f = ci;
                            // Auto-select first weapon in the chosen category (great for tapping Knives!)
                            for (size_t wi = 0; wi < g_eng.skin_catalog.size(); ++wi) {
                                const auto& g = g_eng.skin_catalog[wi];
                                const bool ok = (ci == 0) ||
                                                (ci == 7 && g_eng.skin_targets.count(g.weapon_id)) ||
                                                (ci >= 1 && ci <= 6 && g.category == static_cast<uint8_t>(ci));
                                if (ok) { g_eng.ui_selected_wpn_idx = static_cast<int>(wi); sel_wi = static_cast<int>(wi); break; }
                            }
                        }
                    }
                    ImGui::SetCursorScreenPos(ImVec2(r0.x, r0.y + ch4 + 4.0f * S));
                }
                ImGui::Dummy(ImVec2(1, 4.0f * S));

                int shown_w = 0;
                for (size_t wi = 0; wi < cat_copy.size(); ++wi) {
                    const auto& g = cat_copy[wi];
                    const auto it_t = tgt_copy.find(g.weapon_id);
                    const bool has_sw = (it_t != tgt_copy.end() && it_t->second != 0);
                    if (cat_f == 7 && !has_sw) continue;
                    if (cat_f >= 1 && cat_f <= 6 && g.category != static_cast<uint8_t>(cat_f)) continue;
                    ++shown_w;

                    const bool is_sel = (static_cast<int>(wi) == sel_wi);
                    std::string wlbl = g.weapon_name;
                    if (has_sw) {
                        for (const auto& s : g.skins) {
                            if (s.skin_id == it_t->second) {
                                wlbl += "  -  " + s.skin_name;
                                break;
                            }
                        }
                    } else {
                        wlbl += " (" + std::to_string(g.skins.size()) + ")";
                    }
                    char wid_id[32]; std::snprintf(wid_id, sizeof(wid_id), "##sk_w_%zu", wi);
                    if (DrawPillBtn(ld, wid_id, wlbl.c_str(), lw, 34.0f * S, S * 0.94f,
                                    is_sel ? WithAlphaU32(accent, op) : trackBg,
                                    is_sel ? IM_COL32(255, 255, 255, 255) : (has_sw ? IM_COL32(58, 218, 128, 255) : ink),
                                    is_sel ? 0 : border, &g_eng.scroll_l)) {
                        std::lock_guard<std::mutex> lk(g_eng.skin_mtx);
                        g_eng.ui_selected_wpn_idx = static_cast<int>(wi);
                        g_eng.ui_pick_source_mode = false;
                    }
                    ImGui::Dummy(ImVec2(1, 5.0f * S));
                }
                if (shown_w == 0) {
                    DrawUiText(ld, ImGui::GetCursorScreenPos(), 12.0f * S, muted,
                               cat_f == 7 ? "No active skins yet." : "Loading weapons...", false);
                    ImGui::Dummy(ImVec2(1, 18.0f * S));
                }
            } else {
                if (DrawToggleRow(ld, "##s_sp", "Protected Layer (Screen Hide)", cfg.streamproof, lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l)) {
                    g_eng.streamproof_flag.store(cfg.streamproof, std::memory_order_relaxed);
                }
                DrawToggleRow(ld, "##s_ht", "Hide Toast Banners", cfg.hide_toasts, lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                ImGui::Dummy(ImVec2(1, 6.0f * S));
                static const char* kPillLbl[3] = { "Pill: Full Island", "Pill: Stealth Dot", "Pill: Ghost (Invisible)" };
                if (DrawPillBtn(ld, "##s_pm", kPillLbl[std::clamp(cfg.pill_mode, 0, 2)], lw, 40.0f * S, S,
                                cfg.pill_mode > 0 ? WithAlphaU32(accent, op) : trackBg,
                                cfg.pill_mode > 0 ? IM_COL32(255, 255, 255, 255) : ink, cfg.pill_mode > 0 ? 0 : border, &g_eng.scroll_l)) {
                    cfg.pill_mode = (cfg.pill_mode + 1) % 3;
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                    if (cfg.pill_mode == 2) SetToast("Ghost Pill: tap top-center to reopen");
                }
                ImGui::Dummy(ImVec2(1, 6.0f * S));
                DrawToggleRow(ld, "##s_td",   "Touch Debug Dot",  cfg.show_touch_dot, lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                if (DrawToggleRow(ld, "##s_st", "Stretch Screen", cfg.stretch_enabled, lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l)) {
                    ApplyStretchScreenState(cfg.stretch_enabled, cfg.stretch_preset);
                }
                ImGui::Dummy(ImVec2(1, 6.0f * S));
                DrawSliderRow(ld, "##s_op",   "UI Opacity",       cfg.ui_alpha, 0.55f, 1.0f, "%.2f", lw, S, accent, ink, muted, trackBg, op, g_eng.scroll_l);
                ImGui::Dummy(ImVec2(1, 6.0f * S));
                static const char* kRotLbl[5] = { "Touch Rot: Auto", "Touch Rot: 0 deg", "Touch Rot: 90 deg", "Touch Rot: 180 deg", "Touch Rot: 270 deg" };
                const int ridx = std::clamp(cfg.touch_rot_override + 1, 0, 4);
                if (DrawPillBtn(ld, "##s_rot", kRotLbl[ridx], lw, 40.0f * S, S, trackBg, ink, border, &g_eng.scroll_l)) {
                    cfg.touch_rot_override = (cfg.touch_rot_override >= 3) ? -1 : (cfg.touch_rot_override + 1);
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                }
                ImGui::Dummy(ImVec2(1, 10.0f * S));
                const bool sealed = g_eng.hook_sealed.load(std::memory_order_acquire);
                if (DrawPillBtn(ld, "##s_seal",
                                sealed ? "Hook Sealed" : "Seal Kernel Hook",
                                lw, 40.0f * S, S,
                                sealed ? trackBg : WithAlphaU32(accent, op),
                                sealed ? ink : IM_COL32(255, 255, 255, 255),
                                sealed ? border : 0,
                                &g_eng.scroll_l)) {
                    if (!sealed) {
                        g_eng.seal_hook_req.store(true, std::memory_order_release);
                        g_eng.cfg_dirty.store(true, std::memory_order_release);
                    } else {
                        SetToast("Already sealed for this boot", 1800);
                    }
                }
            }
            ImGui::Dummy(ImVec2(1, 10.0f * S));
        }
        ImGui::EndChild();

        const ImVec2 rPanePos(rp0.x + 10.0f * S, bodyY + 10.0f * S);
        const ImVec2 rPaneSz(colW - 20.0f * S, bodyH - 20.0f * S);
        ImGui::SetCursorScreenPos(rPanePos);
        if (ImGui::BeginChild("##dc_right", rPaneSz, false, ImGuiWindowFlags_NoScrollbar)) {
            UpdateSmoothTouchScroll(g_eng.scroll_r, rPanePos, rPaneSz, S, cfg.active_page);
            ImDrawList* rd = ImGui::GetWindowDrawList();
            const float rw = rPaneSz.x - 4.0f * S;
            const float rh = 46.0f * S;
            if (cfg.active_page == 0) {
                DrawUiText(rd, ImGui::GetCursorScreenPos(), 14.5f * S, ink, "Quick Actions", true);
                ImGui::Dummy(ImVec2(1, 24.0f * S));
                if (DrawPillBtn(rd, "##h_ini", "Reload C-OPS Profile", rw, 42.0f * S, S,
                                WithAlphaU32(accent, op), IM_COL32(255, 255, 255, 255), 0, &g_eng.scroll_r)) {
                    g_eng.reload_ini_req.store(true, std::memory_order_release);
                }
                ImGui::Dummy(ImVec2(1, 9.0f * S));
                if (DrawPillBtn(rd, "##h_sav", "Save Config", rw, 42.0f * S, S, trackBg, ink, border, &g_eng.scroll_r)) {
                    SaveConfigToFile(cfg);
                }
                ImGui::Dummy(ImVec2(1, 9.0f * S));
                const bool isRec = (g_eng.record_pid.load() > 0);
                if (DrawPillBtn(rd, "##h_rec", isRec ? "Stop Screen Record" : "Start Screen Record", rw, 42.0f * S, S,
                                isRec ? IM_COL32(226, 56, 72, 255) : trackBg,
                                isRec ? IM_COL32(255, 255, 255, 255) : ink, border, &g_eng.scroll_r)) {
                    ToggleRootScreenRecord();
                }
                ImGui::Dummy(ImVec2(1, 9.0f * S));
                if (DrawPillBtn(rd, "##h_prb", "Save Diag Log", rw, 42.0f * S, S, trackBg, ink, border, &g_eng.scroll_r)) {
                    g_eng.dump_probe_req.store(true, std::memory_order_release);
                }
            } else if (cfg.active_page == 1) {
                DrawToggleRow(rd, "##v_ln",   "Snaplines",        cfg.esp_line,        rw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_r);
                DrawToggleRow(rd, "##v_cnt",  "Enemy Counter",    cfg.esp_count,       rw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_r);
                DrawToggleRow(rd, "##v_alrt", "Offscreen Arrows", cfg.esp_alert,       rw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_r);
                DrawToggleRow(rd, "##v_thr",  "Threat Warning",   cfg.esp_threat_warn, rw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_r);
                DrawToggleRow(rd, "##v_xh",   "Crosshair / FOV",  cfg.crosshair_fov,   rw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_r);
                ImGui::Dummy(ImVec2(1, 6.0f * S));
                if (DrawPillBtn(rd, "##v_sty", cfg.esp_style == 0 ? "ESP Theme: Classic" : "ESP Theme: Ghibli",
                                rw, 42.0f * S, S, WithAlphaU32(accent, op), IM_COL32(255, 255, 255, 255), 0, &g_eng.scroll_r)) {
                    cfg.esp_style = (cfg.esp_style == 0) ? 1 : 0;
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                }
                ImGui::Dummy(ImVec2(1, 8.0f * S));
                static const char* kPCol[5] = { "Enemy: Sky Blue", "Enemy: Crimson", "Enemy: Sakura", "Enemy: Gold", "Enemy: White" };
                static const char* kBCol[4] = { "Ally: Emerald", "Ally: Cyan", "Ally: Amber", "Ally: Lavender" };
                const float cw2 = (rw - 8.0f * S) * 0.5f;
                const ImVec2 cp0 = ImGui::GetCursorScreenPos();
                if (DrawPillBtn(rd, "##v_pcol", kPCol[std::clamp(cfg.player_col_id, 0, 4)],
                                cw2, 38.0f * S, S, trackBg, PlayerPresetColor(cfg.player_col_id), border, &g_eng.scroll_r)) {
                    cfg.player_col_id = (cfg.player_col_id + 1) % 5;
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                }
                ImGui::SetCursorScreenPos(ImVec2(cp0.x + cw2 + 8.0f * S, cp0.y));
                if (DrawPillBtn(rd, "##v_bcol", kBCol[std::clamp(cfg.bot_col_id, 0, 3)],
                                cw2, 38.0f * S, S, trackBg, BotPresetColor(cfg.bot_col_id), border, &g_eng.scroll_r)) {
                    cfg.bot_col_id = (cfg.bot_col_id + 1) % 4;
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                }
                ImGui::SetCursorScreenPos(ImVec2(cp0.x, cp0.y + 46.0f * S));
                if (DrawPillBtn(rd, "##v_bst", cfg.esp_box_style == 0 ? "Classic Box: Corner" : "Classic Box: Full",
                                rw, 40.0f * S, S, trackBg, ink, border, &g_eng.scroll_r)) {
                    cfg.esp_box_style = (cfg.esp_box_style == 0) ? 1 : 0;
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                }
                ImGui::Dummy(ImVec2(1, 8.0f * S));
                static const char* kSkelLbl[3] = { "Skeleton: Smart Live", "Skeleton: Pure Unity", "Skeleton: Static" };
                if (DrawPillBtn(rd, "##v_skm", kSkelLbl[std::clamp(cfg.esp_skel_mode, 0, 2)],
                                rw, 40.0f * S, S, trackBg, ink, border, &g_eng.scroll_r)) {
                    cfg.esp_skel_mode = (cfg.esp_skel_mode + 1) % 3;
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                }
                ImGui::Dummy(ImVec2(1, 8.0f * S));
                static const char* kLineLbl[3] = { "Snapline: Top", "Snapline: Center", "Snapline: Bottom" };
                if (DrawPillBtn(rd, "##v_lnt", kLineLbl[std::clamp(cfg.esp_line_target, 0, 2)],
                                rw, 40.0f * S, S, trackBg, ink, border, &g_eng.scroll_r)) {
                    cfg.esp_line_target = (cfg.esp_line_target + 1) % 3;
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                }
                ImGui::Dummy(ImVec2(1, 8.0f * S));
                DrawSliderRow(rd, "##v_md", "Max ESP Distance", cfg.max_dist, 40.0f, 400.0f, "%.0fm", rw, S, accent, ink, muted, trackBg, op, g_eng.scroll_r);
                DrawSliderRow(rd, "##v_st", "Skeleton Width",   cfg.skel_thick, 1.0f, 3.5f, "%.1fpx", rw, S, accent, ink, muted, trackBg, op, g_eng.scroll_r);
                DrawSliderRow(rd, "##v_fv", "FOV Circle Size",  cfg.fov_radius, 40.0f, 320.0f, "%.0fpx", rw, S, accent, ink, muted, trackBg, op, g_eng.scroll_r);
            } else if (cfg.active_page == 2) {
                DrawUiText(rd, ImGui::GetCursorScreenPos(), 14.2f * S, ink, "Safe Aimlock (Auto-Cal)", true);
                ImGui::Dummy(ImVec2(1, 20.0f * S));
                char calbuf[96];
                const char* los_lbl = (ws.aa_ctrl == 0) ? "NO CTRL" : (ws.aa_has_vis_target ? "VISIBLE" : "WALL/NONE");
                std::snprintf(calbuf, sizeof(calbuf), "Cal: %s | LOS: %s",
                              ws.look_cal_ok ? "READY" : "WAIT", los_lbl);
                const ImU32 los_col = ws.aa_has_vis_target ? IM_COL32(58, 218, 128, 255)
                                    : (ws.aa_ctrl == 0 ? IM_COL32(246, 178, 56, 255) : muted);
                DrawUiText(rd, ImGui::GetCursorScreenPos(), 12.2f * S, los_col, calbuf, true);
                ImGui::Dummy(ImVec2(1, 18.0f * S));
                DrawToggleRow(rd, "##al_en",  "Enable Soft Aimlock", cfg.aim_lock_enabled, rw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_r);
                DrawToggleRow(rd, "##al_vis", "Visible Only (No Wall)", cfg.aim_vis_only, rw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_r);
                DrawToggleRow(rd, "##al_tch", "Only While Touching", cfg.aim_touch_only, rw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_r);
                DrawToggleRow(rd, "##al_rgt", "Ignore Move Stick", cfg.aim_right_only, rw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_r);
                ImGui::Dummy(ImVec2(1, 6.0f * S));
                if (DrawPillBtn(rd, "##al_bn", cfg.aim_target_bone == 0 ? "Target Bone: Head" : "Target Bone: Chest",
                                rw, 38.0f * S, S, trackBg, ink, border, &g_eng.scroll_r)) {
                    cfg.aim_target_bone = (cfg.aim_target_bone == 0) ? 1 : 0;
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                }
                ImGui::Dummy(ImVec2(1, 6.0f * S));
                DrawSliderRow(rd, "##al_sm", "Lock Strength",   cfg.aim_smooth, 0.05f, 0.90f, "%.2f", rw, S, accent, ink, muted, trackBg, op, g_eng.scroll_r);
                DrawSliderRow(rd, "##al_fv", "Lock FOV Radius", cfg.fov_radius, 35.0f, 320.0f, "%.0fpx", rw, S, accent, ink, muted, trackBg, op, g_eng.scroll_r);
                ImGui::Dummy(ImVec2(1, 8.0f * S));
                DrawUiText(rd, ImGui::GetCursorScreenPos(), 14.2f * S, ink, "Safe Pitch Recoil", true);
                ImGui::Dummy(ImVec2(1, 20.0f * S));
                DrawToggleRow(rd, "##rc_en", "Enable Pitch Recoil", cfg.recoil_enabled, rw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_r);
                DrawSliderRow(rd, "##rc_rd", "Recoil Reduction",    cfg.recoil_reduce, 0.0f, 1.0f, "%.2f", rw, S, accent, ink, muted, trackBg, op, g_eng.scroll_r);
                ImGui::Dummy(ImVec2(1, 8.0f * S));
                if (DrawPillBtn(rd, "##cb_on", "One-Tap: Silent Aim + Recoil", rw, 40.0f * S, S,
                                WithAlphaU32(accent, op), IM_COL32(255, 255, 255, 255), 0, &g_eng.scroll_r)) {
                    cfg.sa_enabled = true; cfg.sa_vis_only = true; cfg.sa_gate_mode = 0;
                    cfg.sa_target_bone = 0; cfg.sa_fov_radius = 85.0f; cfg.sa_max_deg = 10.0f;
                    cfg.aim_lock_enabled = false;
                    cfg.recoil_enabled = true; cfg.recoil_reduce = 0.60f;
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                    SetToast("Silent Aim + Recoil ON");
                }
                ImGui::Dummy(ImVec2(1, 6.0f * S));
                if (DrawPillBtn(rd, "##cb_off", "Restore All Combat (OFF)", rw, 40.0f * S, S,
                                IM_COL32(214, 54, 70, 255), IM_COL32(255, 255, 255, 255), 0, &g_eng.scroll_r)) {
                    cfg.aim_lock_enabled = false; cfg.recoil_enabled = false;
                    cfg.sa_enabled = false;
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                    SetToast("Restoring Vanilla C-OPS Combat...");
                }
            } else if (cfg.active_page == 3) {
                DrawUiText(rd, ImGui::GetCursorScreenPos(), 14.5f * S, ink, "Radar Position (or Drag)", true);
                ImGui::Dummy(ImVec2(1, 24.0f * S));
                if (DrawPillBtn(rd, "##r_tl", "Snap Top-Left", rw, 42.0f * S, S, trackBg, ink, border, &g_eng.scroll_r)) {
                    g_eng.radar_x = 24.0f * S; g_eng.radar_y = 90.0f * S;
                }
                ImGui::Dummy(ImVec2(1, 9.0f * S));
                if (DrawPillBtn(rd, "##r_tr", "Snap Top-Right", rw, 42.0f * S, S, trackBg, ink, border, &g_eng.scroll_r)) {
                    g_eng.radar_x = sw - cfg.radar_size * S - 24.0f * S; g_eng.radar_y = 90.0f * S;
                }
                ImGui::Dummy(ImVec2(1, 10.0f * S));
                DrawSliderRow(rd, "##r_td", "Threat Alert Dist", cfg.threat_dist_m, 8.0f, 80.0f, "%.0fm", rw, S, accent, ink, muted, trackBg, op, g_eng.scroll_r);
            } else if (cfg.active_page == 4) {
                SkinWeaponGroup active_grp{};
                uint32_t active_tgt_id = 0, active_src_id = 0;
                int tier_f = 0;
                bool has_grp = false, pick_src = false;
                {
                    std::lock_guard<std::mutex> lk(g_eng.skin_mtx);
                    pick_src = g_eng.ui_pick_source_mode;
                    tier_f   = g_eng.ui_skin_tier_filter;
                    if (!g_eng.skin_catalog.empty()) {
                        const int idx = std::clamp(g_eng.ui_selected_wpn_idx, 0, static_cast<int>(g_eng.skin_catalog.size()) - 1);
                        active_grp = g_eng.skin_catalog[static_cast<size_t>(idx)];
                        has_grp = true;
                        auto it = g_eng.skin_targets.find(active_grp.weapon_id);
                        if (it != g_eng.skin_targets.end()) active_tgt_id = it->second;
                        auto its = g_eng.skin_sources.find(active_grp.weapon_id);
                        active_src_id = (its != g_eng.skin_sources.end() && its->second != 0) ? its->second : active_grp.default_skin_id;
                    }
                }
                if (!has_grp) {
                    DrawUiText(rd, ImGui::GetCursorScreenPos(), 14.5f * S, ink, "Skin List", true);
                    ImGui::Dummy(ImVec2(1, 22.0f * S));
                    DrawUiText(rd, ImGui::GetCursorScreenPos(), 12.2f * S, muted, "Tap Reload on the left to load skins.", false);
                } else {
                    const ImVec2 rh0 = ImGui::GetCursorScreenPos();
                    DrawUiText(rd, rh0, 14.5f * S, ink, active_grp.weapon_name.c_str(), true);
                    char cntb[32]; std::snprintf(cntb, sizeof(cntb), "%zu skins", active_grp.skins.size());
                    const ImVec2 csz = CalcTextSz(cntb, 12.0f * S, false);
                    DrawUiText(rd, ImVec2(rh0.x + rw - csz.x - 4.0f * S, rh0.y + 2.0f * S), 12.0f * S, muted, cntb, false);
                    ImGui::Dummy(ImVec2(1, 20.0f * S));
                    DrawUiText(rd, ImGui::GetCursorScreenPos(), 11.4f * S, muted, "Applies on next buy or respawn.", false);
                    ImGui::Dummy(ImVec2(1, 16.0f * S));

                    // Clean 1-row Rarity Tier Filter Bar (All | T7 | T6 | T5 | T4-1)
                    static const char* kTiers[5] = { "All", "T7", "T6", "T5", "T4-1" };
                    static const ImU32 kTCol[5]  = {
                        0, IM_COL32(255, 196, 48, 255), IM_COL32(244, 78, 92, 255),
                        IM_COL32(226, 88, 232, 255), IM_COL32(64, 174, 255, 255)
                    };
                    const float tw5 = (rw - 16.0f * S) * 0.20f;
                    const float th5 = 28.0f * S;
                    const ImVec2 tr0 = ImGui::GetCursorScreenPos();
                    for (int ti = 0; ti < 5; ++ti) {
                        const bool tsel = (tier_f == ti);
                        ImGui::SetCursorScreenPos(ImVec2(tr0.x + ti * (tw5 + 4.0f * S), tr0.y));
                        char tid[24]; std::snprintf(tid, sizeof(tid), "##sk_tf_%d", ti);
                        const ImU32 fg_t = tsel ? IM_COL32(255, 255, 255, 255) : (ti == 0 ? ink : kTCol[ti]);
                        if (DrawPillBtn(rd, tid, kTiers[ti], tw5, th5, S * 0.86f,
                                        tsel ? WithAlphaU32(ti == 0 ? accent : kTCol[ti], op) : trackBg,
                                        fg_t, tsel ? 0 : border, &g_eng.scroll_r)) {
                            std::lock_guard<std::mutex> lk(g_eng.skin_mtx);
                            g_eng.ui_skin_tier_filter = ti;
                            tier_f = ti;
                        }
                    }
                    ImGui::SetCursorScreenPos(ImVec2(tr0.x, tr0.y + th5 + 6.0f * S));

                    // Compact Source & Reset row
                    std::string src_nm = "Default";
                    for (const auto& s : active_grp.skins) if (s.skin_id == active_src_id) { src_nm = s.skin_name; break; }
                    char sbtn[64];
                    std::snprintf(sbtn, sizeof(sbtn), pick_src ? "Tap Owned Skin (or Cancel)" : "From: %s", src_nm.c_str());
                    const ImVec2 sr0 = ImGui::GetCursorScreenPos();
                    const float reset_w = (active_tgt_id != 0) ? (74.0f * S) : 0.0f;
                    const float src_w   = (active_tgt_id != 0) ? (rw - reset_w - 6.0f * S) : rw;
                    if (DrawPillBtn(rd, "##sk_src_m", sbtn, src_w, 32.0f * S, S * 0.90f,
                                    pick_src ? IM_COL32(232, 152, 36, 255) : trackBg,
                                    pick_src ? IM_COL32(255, 255, 255, 255) : muted,
                                    pick_src ? 0 : border, &g_eng.scroll_r)) {
                        std::lock_guard<std::mutex> lk(g_eng.skin_mtx);
                        g_eng.ui_pick_source_mode = !g_eng.ui_pick_source_mode;
                    }
                    if (active_tgt_id != 0) {
                        ImGui::SetCursorScreenPos(ImVec2(sr0.x + src_w + 6.0f * S, sr0.y));
                        if (DrawPillBtn(rd, "##sk_clr_w", "Reset", reset_w, 32.0f * S, S * 0.90f,
                                        IM_COL32(214, 54, 70, 255), IM_COL32(255, 255, 255, 255), 0, &g_eng.scroll_r)) {
                            std::lock_guard<std::mutex> lk(g_eng.skin_mtx);
                            g_eng.skin_targets.erase(active_grp.weapon_id);
                            g_eng.skin_sources.erase(active_grp.weapon_id);
                            g_eng.ui_pick_source_mode = false;
                            ++g_eng.skin_targets_ver;
                            g_eng.cfg_dirty.store(true, std::memory_order_release);
                            SetToast("Reset " + active_grp.weapon_name);
                        }
                    }
                    ImGui::SetCursorScreenPos(ImVec2(sr0.x, sr0.y + 38.0f * S));

                    int shown_s = 0;
                    for (size_t si = 0; si < active_grp.skins.size(); ++si) {
                        const auto& sk = active_grp.skins[si];
                        if (tier_f == 1 && sk.tier != 7U) continue;
                        if (tier_f == 2 && sk.tier != 6U) continue;
                        if (tier_f == 3 && sk.tier != 5U) continue;
                        if (tier_f == 4 && sk.tier >= 5U) continue;
                        ++shown_s;

                        const bool is_sel = pick_src ? (sk.skin_id == active_src_id) : (active_tgt_id != 0 && active_tgt_id == sk.skin_id);
                        const char* rtag = is_sel ? (pick_src ? "SRC" : "ON") : nullptr;
                        char bid[32]; std::snprintf(bid, sizeof(bid), "##sk_it_%zu", si);
                        if (DrawSkinItemRow(rd, bid, sk.tier, sk.skin_name.c_str(), rtag, is_sel,
                                            rw, 34.0f * S, S, accent, trackBg, ink, border, op, g_eng.scroll_r)) {
                            std::lock_guard<std::mutex> lk(g_eng.skin_mtx);
                            if (g_eng.ui_pick_source_mode) {
                                g_eng.skin_sources[active_grp.weapon_id] = sk.skin_id;
                                g_eng.ui_pick_source_mode = false;
                                SetToast("From: " + sk.skin_name);
                            } else if (sk.skin_id == active_src_id) {
                                g_eng.skin_targets.erase(active_grp.weapon_id);
                                SetToast("Reset " + active_grp.weapon_name);
                            } else {
                                g_eng.skin_targets[active_grp.weapon_id] = sk.skin_id;
                                SetToast(active_grp.weapon_name + ": " + sk.skin_name);
                            }
                            ++g_eng.skin_targets_ver;
                            g_eng.cfg_dirty.store(true, std::memory_order_release);
                        }
                        ImGui::Dummy(ImVec2(1, 4.0f * S));
                    }
                    if (shown_s == 0) {
                        DrawUiText(rd, ImGui::GetCursorScreenPos(), 12.0f * S, muted, "No skins in this tier.", false);
                        ImGui::Dummy(ImVec2(1, 18.0f * S));
                    }
                }
            } else {
                DrawUiText(rd, ImGui::GetCursorScreenPos(), 14.5f * S, ink, "Studio Theme", true);
                ImGui::Dummy(ImVec2(1, 22.0f * S));
                static const char* kTh[THEME_COUNT] = { "Dawn", "Sky", "Night", "Amber", "Cyan", "Emerald", "Light Glass", "Sakura" };
                const float tw = (rw - 8.0f * S) * 0.5f, th = 36.0f * S;
                for (int ti = 0; ti < THEME_COUNT; ti += 2) {
                    const ImVec2 r0 = ImGui::GetCursorScreenPos();
                    for (int k = 0; k < 2 && (ti + k) < THEME_COUNT; ++k) {
                        const int idx = ti + k;
                        ImGui::SetCursorScreenPos(ImVec2(r0.x + k * (tw + 8.0f * S), r0.y));
                        char bid[24]; std::snprintf(bid, sizeof(bid), "##th_%d", idx);
                        const bool sel = (cfg.theme_id == idx);
                        if (DrawPillBtn(rd, bid, kTh[idx], tw, th, S,
                                        sel ? WithAlphaU32(ThemeAccentCol(idx), op) : trackBg,
                                        sel ? IM_COL32(255, 255, 255, 255) : ink, sel ? 0 : border, &g_eng.scroll_r)) {
                            cfg.theme_id = idx;
                        }
                    }
                    ImGui::SetCursorScreenPos(ImVec2(r0.x, r0.y + th + 7.0f * S));
                }
                ImGui::Dummy(ImVec2(1, 10.0f * S));
                const ImVec2 b0 = ImGui::GetCursorScreenPos();
                if (DrawPillBtn(rd, "##s_rst", "Reset Defaults", tw, 42.0f * S, S, trackBg, ink, border, &g_eng.scroll_r)) {
                    const int kt = cfg.theme_id; const float ka = cfg.ui_alpha;
                    cfg = OverlayConfig{}; cfg.menu_open = true; cfg.active_page = 5;
                    g_eng.skin_restore_req.store(true, std::memory_order_release);
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                    cfg.theme_id = kt; cfg.ui_alpha = ka;
                    g_eng.pill_off_x = 0.0f; g_eng.pill_off_y = 0.0f;
                    ApplyStretchScreenState(false, 0);
                    SetToast("Defaults restored (All OFF)");
                }
                ImGui::SetCursorScreenPos(ImVec2(b0.x + tw + 8.0f * S, b0.y));
                if (DrawPillBtn(rd, "##s_exit", "Exit Menu", tw, 42.0f * S, S,
                                IM_COL32(220, 48, 66, 255), IM_COL32(255, 255, 255, 255), 0, &g_eng.scroll_r)) {
                    g_eng.exit_requested.store(true); g_eng.running.store(false);
                }
            }
            ImGui::Dummy(ImVec2(1, 10.0f * S));
        }
        ImGui::EndChild();
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

// =========================================================================
// EGL + GLES3 Render Thread (0ms Live Camera VP Projection)
// =========================================================================
static void RenderThreadMain() {
    prctl(PR_SET_NAME, "RenderThread", 0, 0, 0);
    EGLDisplay dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, nullptr, nullptr)) { g_eng.running.store(false); return; }

    const EGLint cfg_attr[] = {
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE
    };
    EGLConfig egl_cfg = nullptr; EGLint num_cfg = 0;
    if (!eglChooseConfig(dpy, cfg_attr, &egl_cfg, 1, &num_cfg) || num_cfg < 1) { eglTerminate(dpy); g_eng.running.store(false); return; }
    const EGLint ctx_attr[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    EGLContext ctx = eglCreateContext(dpy, egl_cfg, EGL_NO_CONTEXT, ctx_attr);
    if (ctx == EGL_NO_CONTEXT) { eglTerminate(dpy); g_eng.running.store(false); return; }

    EGLSurface egl_surf = EGL_NO_SURFACE;
    auto bind_win = [&](ANativeWindow* w) -> bool {
        if (egl_surf != EGL_NO_SURFACE) {
            eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            eglDestroySurface(dpy, egl_surf);
            egl_surf = EGL_NO_SURFACE;
        }
        if (!w) return false;
        egl_surf = eglCreateWindowSurface(dpy, egl_cfg, w, nullptr);
        if (egl_surf == EGL_NO_SURFACE || !eglMakeCurrent(dpy, egl_surf, egl_surf, ctx)) return false;
        eglSwapInterval(dpy, 1);
        return true;
    };
    {
        std::lock_guard<std::mutex> lk(g_eng.win_mtx);
        if (!bind_win(g_eng.active_win)) { eglDestroyContext(dpy, ctx); eglTerminate(dpy); g_eng.running.store(false); return; }
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.MouseDragThreshold = 10.0f;

    ImFontConfig fc; fc.FontDataOwnedByAtlas = false; fc.OversampleH = 2; fc.OversampleV = 1;
    g_eng.body_font  = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(StudioUI::RegularFontData), StudioUI::RegularFontDataSize, 24.0f, &fc);
    g_eng.title_font = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(StudioUI::HeadingFontData), StudioUI::HeadingFontDataSize, 26.0f, &fc);
    if (!g_eng.body_font) g_eng.body_font = io.Fonts->AddFontDefault();
    if (!g_eng.title_font) g_eng.title_font = g_eng.body_font;
    io.FontDefault = g_eng.body_font;
    ImGui::GetStyle().ScrollbarSize = 12.0f;
    ImGui::GetStyle().ScrollbarRounding = 6.0f;
    ImGui_ImplOpenGL3_Init("#version 300 es");

    byte_mem::Client cam_cli;
    for (int attempt = 0; attempt < 20 && g_eng.running.load(std::memory_order_relaxed); ++attempt) {
        const int shared = g_eng.shared_drv_fd.exchange(-1, std::memory_order_acq_rel);
        if (shared >= 0) { cam_cli.AdoptFd(shared); break; }
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
    if (!cam_cli.IsOpen() && !g_eng.hook_sealed.load(std::memory_order_acquire)) {
        if (!cam_cli.Open(g_eng.dev_path)) {
            const std::string fb = DC_STR("/dev/diag_ipc0");
            cam_cli.Open(fb);
        }
    }
    int32_t cam_cli_pid = 0;

    auto prev_tp = std::chrono::steady_clock::now();
    while (g_eng.running.load(std::memory_order_relaxed)) {
        {
            std::lock_guard<std::mutex> lk(g_eng.win_mtx);
            if (g_eng.has_pending_win) {
                ANativeWindow* old = g_eng.active_win;
                g_eng.active_win = g_eng.pending_win;
                g_eng.pending_win = nullptr;
                g_eng.has_pending_win = false;
                bind_win(g_eng.active_win);
                if (old) ANativeWindow_release(old);
            }
        }
        const auto now_tp = std::chrono::steady_clock::now();
        io.DeltaTime = std::clamp(std::chrono::duration<float>(now_tp - prev_tp).count(), 1.0f / 240.0f, 0.1f);
        prev_tp = now_tp;

        const int w = g_eng.screen_w.load(std::memory_order_relaxed);
        const int h = g_eng.screen_h.load(std::memory_order_relaxed);
        if (w <= 0 || h <= 0) { std::this_thread::sleep_for(std::chrono::milliseconds(16)); continue; }
        io.DisplaySize = ImVec2(static_cast<float>(w), static_cast<float>(h));

        std::vector<TouchEvent> tevs;
        bool has_more_touch = false;
        bool t_active = false; float t_x = 0.0f, t_y = 0.0f;
        {
            std::lock_guard<std::mutex> lk(g_eng.touch_mtx);
            t_active = g_eng.touch_active; t_x = g_eng.last_touch_x; t_y = g_eng.last_touch_y;
            if (!g_eng.touch_queue.empty()) {
                size_t take = 0;
                const bool first_down = g_eng.touch_queue[0].down;
                while (take < g_eng.touch_queue.size() && g_eng.touch_queue[take].down == first_down) ++take;
                tevs.assign(g_eng.touch_queue.begin(), g_eng.touch_queue.begin() + static_cast<ptrdiff_t>(take));
                g_eng.touch_queue.erase(g_eng.touch_queue.begin(), g_eng.touch_queue.begin() + static_cast<ptrdiff_t>(take));
                has_more_touch = !g_eng.touch_queue.empty();
            }
        }
        if (has_more_touch) g_eng.touch_dirty.store(true, std::memory_order_release);
        for (const auto& te : tevs) {
            io.AddMousePosEvent(te.x, te.y);
            io.AddMouseButtonEvent(0, te.down);
        }

        OverlayConfig cfg{};
        { std::lock_guard<std::mutex> lk(g_eng.cfg_mtx); cfg = g_eng.cfg; }
        WorldSnapshot ws{};
        { std::lock_guard<std::mutex> lk(g_eng.snap_mtx); ws = g_eng.snap; }

        // 0ms Render-Time VP + Camera Position Refresh
        float live_vp[16]{};
        bool has_live_vp = ws.has_vp;
        byte_mem::Vec3 live_cam_pos = ws.has_cam_pos ? ws.cam_pos : ws.local_pos;
        if (has_live_vp) std::memcpy(live_vp, ws.vp, sizeof(live_vp));
        if (cfg.esp_enabled && ws.cops_pid > 0 && cam_cli.IsOpen()) {
            if (cam_cli_pid != ws.cops_pid) { cam_cli.SetTargetPid(ws.cops_pid); cam_cli_pid = ws.cops_pid; }
            if ((ws.vp_source == 1 || ws.vp_source == 2) && byte_mem::Client::IsLikelyUserPtr(ws.native_cam)) {
                int dummy_src = 0;
                float fresh[16]{};
                CamBasis3D fresh_basis{};
                if (ReadNativeCameraVP(cam_cli, ws.native_cam,
                                       g_eng.active_w2c_off.load(std::memory_order_relaxed),
                                       g_eng.active_proj_off.load(std::memory_order_relaxed),
                                       g_eng.active_prev_vp_off.load(std::memory_order_relaxed),
                                       fresh, dummy_src, &fresh_basis)) {
                    std::memcpy(live_vp, fresh, sizeof(live_vp));
                    has_live_vp = true;
                    if (fresh_basis.valid) live_cam_pos = fresh_basis.pos;
                }
            } else if (ws.vp_source == 3 && byte_mem::Client::IsLikelyUserPtr(ws.cam_static_fields)) {
                float fresh[16]{};
                if (cam_cli.ReadRaw(ws.cam_static_fields + ws.vp_static_off, fresh, sizeof(fresh)) &&
                    IsPlausibleVPMatrix(fresh)) {
                    std::memcpy(live_vp, fresh, sizeof(fresh));
                    has_live_vp = true;
                }
            }
        }

        // 120Hz Micro-Extrapolation (updates head, box_top, and root in lockstep!)
        if (cfg.esp_enabled && !ws.enemies.empty() && ws.snap_tp.time_since_epoch().count() > 0) {
            const float render_dt = std::clamp(std::chrono::duration<float>(now_tp - ws.snap_tp).count(), 0.0f, 0.018f);
            if (render_dt > 0.001f) {
                for (auto& e : ws.enemies) {
                    const float spd2 = e.vel.x * e.vel.x + e.vel.y * e.vel.y + e.vel.z * e.vel.z;
                    if (spd2 < 0.04f || spd2 > 225.0f) continue;
                    const float dx = e.vel.x * render_dt, dy = e.vel.y * render_dt, dz = e.vel.z * render_dt;
                    e.head.x    += dx; e.head.y    += dy; e.head.z    += dz;
                    e.box_top.x += dx; e.box_top.y += dy; e.box_top.z += dz;
                    e.root.x    += dx; e.root.y    += dy; e.root.z    += dz;
                    for (int si = 0; si < e.skel_cnt; ++si) {
                        e.skel[si].a.x += dx; e.skel[si].a.y += dy; e.skel[si].a.z += dz;
                        e.skel[si].b.x += dx; e.skel[si].b.y += dy; e.skel[si].b.z += dz;
                    }
                }
            }
        }

        const float sw = static_cast<float>(w), sh = static_cast<float>(h);
        const float S = std::clamp(std::min(sw, sh) / 720.0f, 0.85f, 1.55f);
        const float animTime = static_cast<float>(std::chrono::duration<double>(now_tp.time_since_epoch()).count());

        ImGui_ImplOpenGL3_NewFrame();
        ImGui::NewFrame();

        DrawEspAndRadar(ws, live_vp, has_live_vp, live_cam_pos, cfg, sw, sh, S, animTime);
        DrawDynamicIslandAndMenu(cfg, ws, sw, sh, S);
        if (cfg.show_touch_dot && t_active) {
            ImGui::GetForegroundDrawList()->AddCircleFilled(ImVec2(t_x, t_y), 8.0f * S, IM_COL32(255, 92, 92, 220), 16);
        }

        g_eng.streamproof_flag.store(cfg.streamproof, std::memory_order_relaxed);
        { std::lock_guard<std::mutex> lk(g_eng.cfg_mtx); g_eng.cfg = cfg; }

        ImGui::Render();
        glViewport(0, 0, w, h);
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        {
            std::lock_guard<std::mutex> lk(g_eng.shot_mtx);
            if (g_eng.shot_req) {
                g_eng.shot_req = false;
                g_eng.shot_w = w; g_eng.shot_h = h;
                g_eng.shot_rgba.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 4U);
                glFinish();
                glPixelStorei(GL_PACK_ALIGNMENT, 1);
                glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, g_eng.shot_rgba.data());
                g_eng.shot_ready = true;
            }
        }

        eglSwapBuffers(dpy, egl_surf);
        const bool any_vis = cfg.esp_enabled || cfg.radar_enabled || cfg.menu_open || cfg.crosshair_fov || cfg.esp_threat_warn || cfg.sa_enabled;
        if (!any_vis && !has_more_touch && !g_eng.touch_dirty.exchange(false, std::memory_order_acq_rel)) {
            for (int sl = 0; sl < 10 && g_eng.running.load(std::memory_order_relaxed); ++sl) {
                if (g_eng.touch_dirty.load(std::memory_order_acquire) ||
                    g_eng.cfg_dirty.load(std::memory_order_relaxed)) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(6));
            }
        }
    }

    ImGui_ImplOpenGL3_Shutdown();
    ImGui::DestroyContext();
    if (egl_surf != EGL_NO_SURFACE) {
        eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        eglDestroySurface(dpy, egl_surf);
    }
    eglDestroyContext(dpy, ctx);
    eglTerminate(dpy);
    std::lock_guard<std::mutex> lk(g_eng.win_mtx);
    if (g_eng.active_win)  { ANativeWindow_release(g_eng.active_win);  g_eng.active_win = nullptr; }
    if (g_eng.pending_win) { ANativeWindow_release(g_eng.pending_win); g_eng.pending_win = nullptr; }
}

} // namespace

extern "C" {

JNIEXPORT jint JNICALL Java_DisplayCompositorHost_nativeStart(
    JNIEnv* env, jclass, jstring jdev, jobject jsurface, jint w, jint h, jint rot) {
    if (g_eng.running.load()) return 0;
    const char* cdev = env->GetStringUTFChars(jdev, nullptr);
    g_eng.dev_path = cdev ? cdev : "";
    if (cdev) env->ReleaseStringUTFChars(jdev, cdev);
    {
        std::lock_guard<std::mutex> lk(g_eng.cfg_mtx);
        LoadConfigFromFile(g_eng.cfg);
        g_eng.streamproof_flag.store(g_eng.cfg.streamproof, std::memory_order_relaxed);
    }
    ANativeWindow* win = ANativeWindow_fromSurface(env, jsurface);
    if (!win) return -1;
    g_eng.screen_w.store(w); g_eng.screen_h.store(h); g_eng.display_rot.store(rot);
    { std::lock_guard<std::mutex> lk(g_eng.win_mtx); g_eng.active_win = win; g_eng.pending_win = nullptr; g_eng.has_pending_win = false; }
    g_eng.exit_requested.store(false);
    g_eng.shared_drv_fd.store(-1, std::memory_order_release);
    g_eng.seal_hook_req.store(false, std::memory_order_release);
    g_eng.hook_sealed.store(false, std::memory_order_release);
    g_eng.running.store(true);
    g_eng.touch_thread  = std::thread(TouchThreadMain);
    g_eng.reader_thread = std::thread(ReaderThreadMain);
    g_eng.render_thread = std::thread(RenderThreadMain);
    return 0;
}

JNIEXPORT void JNICALL Java_DisplayCompositorHost_nativeSwapSurface(
    JNIEnv* env, jclass, jobject jsurface, jint w, jint h, jint rot) {
    ANativeWindow* win = ANativeWindow_fromSurface(env, jsurface);
    if (!win) return;
    g_eng.screen_w.store(w); g_eng.screen_h.store(h); g_eng.display_rot.store(rot);
    std::lock_guard<std::mutex> lk(g_eng.win_mtx);
    if (g_eng.pending_win) ANativeWindow_release(g_eng.pending_win);
    g_eng.pending_win = win; g_eng.has_pending_win = true;
}

JNIEXPORT void JNICALL Java_DisplayCompositorHost_nativeStop(JNIEnv*, jclass) {
    g_eng.running.store(false);
    if (g_eng.render_thread.joinable()) g_eng.render_thread.join();
    if (g_eng.reader_thread.joinable()) g_eng.reader_thread.join();
    if (g_eng.touch_thread.joinable())  g_eng.touch_thread.join();
    {
        const int rem = g_eng.shared_drv_fd.exchange(-1, std::memory_order_acq_rel);
        if (rem >= 0) ::close(rem);
    }
    g_eng.seal_hook_req.store(false, std::memory_order_release);
    if (g_eng.stretch_applied.exchange(false))
        std::system(DC_STR("wm size reset >/dev/null 2>&1").c_str());
}

JNIEXPORT jboolean JNICALL Java_DisplayCompositorHost_nativeIsRunning(JNIEnv*, jclass) {
    return g_eng.running.load() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_DisplayCompositorHost_nativeIsProtected(JNIEnv*, jclass) {
    return g_eng.streamproof_flag.load(std::memory_order_relaxed) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jbyteArray JNICALL Java_DisplayCompositorHost_nativeTakeFrame(
    JNIEnv* env, jclass, jintArray jmeta) {
    std::vector<uint8_t> rgba;
    int w = 0, h = 0; bool inc = true;
    {
        std::lock_guard<std::mutex> lk(g_eng.shot_mtx);
        if (!g_eng.shot_ready) return nullptr;
        g_eng.shot_ready = false;
        w = g_eng.shot_w; h = g_eng.shot_h; inc = g_eng.shot_include_overlay;
        rgba.swap(g_eng.shot_rgba);
    }
    if (jmeta && env->GetArrayLength(jmeta) >= 3) {
        jint meta[3] = { w, h, inc ? 1 : 0 };
        env->SetIntArrayRegion(jmeta, 0, 3, meta);
    }
    const jsize len = static_cast<jsize>(rgba.size());
    jbyteArray out = env->NewByteArray(len);
    if (out && len > 0) env->SetByteArrayRegion(out, 0, len, reinterpret_cast<const jbyte*>(rgba.data()));
    return out;
}

JNIEXPORT void JNICALL Java_DisplayCompositorHost_nativeNotifyToast(
    JNIEnv* env, jclass, jstring jmsg) {
    if (!jmsg) return;
    const char* cmsg = env->GetStringUTFChars(jmsg, nullptr);
    if (cmsg) { SetToast(cmsg, 3000); env->ReleaseStringUTFChars(jmsg, cmsg); }
}

} // extern "C"
