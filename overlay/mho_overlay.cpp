// Monster Hunter Outlanders (UE5.5 ARM64) External Display Host Module (Layer 1 + 2 + 3 + 4 Stealth)
// Strict All-OFF defaults on boot; Frame-0 Protected Layer; zero .text patches; automatic vanilla restore on Combat Lab OFF/Exit.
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
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "imgui.h"
#include "imgui_impl_opengl3.h"

#include "StudioFonts.h"
#include "byte_mem_client.hpp"
#include "mho_offsets.hpp"

namespace {

static constexpr double kPiD = 3.14159265358979323846;
static constexpr double kDeg2RadD = kPiD / 180.0;
static constexpr int    kConfigVersion = 109;

// Layer-4 stack-decoded paths (zero plaintext in .rodata)
static inline std::string PathRuntimeOffsets() { return DC_STR("/data/local/tmp/.dc_m_off.dat"); }
static inline std::string PathDebugDump()      { return DC_STR("/data/local/tmp/.dc_m_diag.txt"); }
static inline std::string PathConfigFile()     { return DC_STR("/data/local/tmp/.dc_m_prefs.dat"); }

struct Vec3d {
    double x = 0.0, y = 0.0, z = 0.0;
};

enum StudioThemeId {
    THEME_DAWN = 0,
    THEME_SKY = 1,
    THEME_NIGHT = 2,
    THEME_AMBER = 3,
    THEME_CYAN = 4,
    THEME_EMERALD = 5,
    THEME_WHITE_SKY = 6,
    THEME_SAKURA = 7,
    THEME_COUNT = 8
};

enum EntityKind : uint8_t {
    ENT_BOSS = 0,
    ENT_SMALL_MON = 1,
    ENT_TREASURE = 2,
    ENT_FLORA = 3,
    ENT_ENDEMIC = 4,
    ENT_WORLD = 5
};

struct RuntimeMhoOffsets {
    bool loaded_ini = false;
    uint64_t rva_fname_cur = mho::kRvaFNamePoolCurBlock;
    uint64_t rva_fname_blocks = mho::kRvaFNamePoolBlocks;
    uint64_t rva_guobj = mho::kRvaGUObjectArrayObjs;
    uint64_t rva_gworld = mho::kRvaGWorld;
    uint32_t fname_hdr = mho::kFNameHeaderBytes;
    uint32_t fname_shift = mho::kFNameLenShift;
    uint32_t fname_stride = mho::kFNameStride;
    uint8_t  fname_xor = mho::kFNameXorKey;
    uint32_t uobj_chunk_sz = mho::kUObjectChunkSize;
    uint32_t uobj_stride = mho::kUObjectItemStride;
    uint64_t uobj_cls = mho::kUObjectClassPrivate;
    uint64_t uobj_outer = mho::kUObjectOuterPrivate;
    uint64_t uobj_name = mho::kUObjectNamePrivate;
    uint64_t ref_super = mho::kUStructSuperStruct;
    uint64_t world_persistent_lvl = mho::kWorldPersistentLevel;
    uint64_t world_levels = mho::kWorldLevels;
    uint64_t world_game_state = mho::kWorldGameState;
    uint64_t world_owning_gi = mho::kWorldOwningGameInst;
    uint64_t level_actors = mho::kLevelActorsArray;
    uint64_t gi_local_players = mho::kGameInstLocalPlayers;
    uint64_t lp_player_controller = mho::kLocalPlayerController;
    uint64_t pc_ack_pawn = mho::kControllerAckPawn;
    uint64_t pc_cam_mgr = mho::kControllerCamManager;
    uint64_t cam_pov_primary = mho::kCamMgrPovPrimary;
    uint64_t cam_pov_fallback = mho::kCamMgrPovFallback;
    uint64_t pov_fov_off = mho::kPovFovOff;
    bool     lwc_double = (mho::kLwcIsDouble != 0U);
    uint64_t actor_time_dilation = mho::kActorTimeDilation;
    uint64_t actor_root_comp = mho::kActorRootComponent;
    uint64_t scene_rel_loc = mho::kSceneRelLocation;
    uint64_t char_mesh = mho::kCharacterMesh;
    uint64_t char_attr_comp = mho::kCharAttrComp;
    uint64_t char_atk_comp = 0x00001038ULL;       // ArashiPlayerAttackComponent_C
    uint64_t atk_eff_thr_off = 0x00000250ULL;     // DamageComputationArgumentCache.EffectiveAttackThreshold (4 floats)
    uint64_t rva_part_break_flat = 0x114320F0ULL; // ArashiDamageComputationParameter::SumPartBreakFlatBonus
    uint64_t rva_part_break_pct  = 0x11432120ULL; // ArashiDamageComputationParameter::SumPartBreakPercentageBonus
    uint64_t char_survival_comp = mho::kCharSurvivalComp;
    uint64_t survival_curr_weight = mho::kSurvivalCurrWeight;
    uint64_t mon_is_boss = mho::kMonsterIsBoss;
    uint64_t mon_is_small = mho::kMonsterIsSmall;
    uint64_t mon_attr_comp = mho::kMonsterAttrComp;
    uint64_t mon_break_comp = mho::kMonsterBreakPartComp;
    uint64_t break_bonus = mho::kBreakPartBonus;
    uint64_t mon_state_view = mho::kMonsterStateViewComp;
    uint64_t state_broken_parts = mho::kStateViewBrokenParts;
    uint64_t mon_adl_comp = mho::kMonsterAdlComp;
    uint64_t adl_move_mult = mho::kAdlMoveSpeedMult;
    uint64_t mon_atk_speed = mho::kMonsterAttackSpeed;
    uint64_t attr_coll_off = mho::kAttrCollectionOff;
    uint64_t attr_snap_off = 0x000003F0ULL;       // ArashiCombatAttributeSnapshot::AttributeFactorCollection
    uint64_t attr_snap_bak = 0x00009690ULL;       // Mirrored CombatSnapshot backup slab

    uint32_t idx_attack = mho::kAttrIdxAttack;
    uint32_t idx_defence = mho::kAttrIdxDefence;
    uint32_t idx_max_health = mho::kAttrIdxMaxHealth;
    uint32_t idx_affinity_rate = mho::kAttrIdxAffinityRate;
    uint32_t idx_affinity_dmg = mho::kAttrIdxAffinityDamage;
    uint32_t idx_bonus_dmg = mho::kAttrIdxBonusDamage;
    uint32_t idx_phys_dmg_pct = mho::kAttrIdxPhysDmgPct;
    uint32_t idx_dmg_pct = mho::kAttrIdxDmgPct;
    uint32_t idx_dmg_res_pct = mho::kAttrIdxDmgResPct;
    uint32_t idx_water_dmg = mho::kAttrIdxWaterDmg;
    uint32_t idx_fire_dmg = mho::kAttrIdxFireDmg;
    uint32_t idx_ice_dmg = mho::kAttrIdxIceDmg;
    uint32_t idx_thunder_dmg = mho::kAttrIdxThunderDmg;
    uint32_t idx_dragon_dmg = mho::kAttrIdxDragonDmg;
    uint32_t idx_stamina_max = mho::kAttrIdxStaminaMax;
    uint32_t idx_health = mho::kAttrIdxHealth;
    uint32_t idx_combine_en = mho::kAttrIdxCombineEnergy;
    uint32_t idx_combine_max = mho::kAttrIdxCombineEnergyMax;
    uint32_t idx_bow_en = mho::kAttrIdxBowEnergy;
    uint32_t idx_hbg_bullet = mho::kAttrIdxHbgBulletNum;
    uint32_t idx_stamina = mho::kAttrIdxStamina;
    uint32_t idx_satiation_max = mho::kAttrIdxSatiationMax;
    uint32_t idx_satiation = mho::kAttrIdxSatiation;
    uint32_t idx_pet_stamina = mho::kAttrIdxPetStamina;
    uint32_t idx_glider_en = mho::kAttrIdxGliderEnergy;
    uint32_t idx_glider_max = mho::kAttrIdxGliderEnergyMax;
    uint32_t idx_cur_rage = mho::kAttrIdxCurRage;
    uint32_t idx_max_rage = mho::kAttrIdxMaxRage;
    uint32_t idx_cur_mon_stam = mho::kAttrIdxCurMonStamina;
    uint32_t idx_max_mon_stam = mho::kAttrIdxMaxMonStamina;
    uint32_t idx_phys_dmg_ratio = mho::kAttrIdxPhysDmgRatio;
    uint32_t idx_invincible = 215U;
    uint32_t idx_rsss_energy = 332U;
    uint32_t idx_rsss_max = 333U;
    uint32_t idx_attack_level = 392U;
};

static RuntimeMhoOffsets LoadRuntimeOffsets() {
    RuntimeMhoOffsets o{};
    std::ifstream ifs(PathRuntimeOffsets());
    if (!ifs.is_open()) return o;
    std::vector<std::pair<std::string, std::string>> kvs;
    std::string line;
    int uver = 0;
    while (std::getline(ifs, line)) {
        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq);
        std::string v = line.substr(eq + 1);
        while (!v.empty() && (v.back() == '\r' || v.back() == '\n' || v.back() == ' ')) v.pop_back();
        if (k == "updater_ver") uver = std::atoi(v.c_str());
        kvs.emplace_back(std::move(k), std::move(v));
    }
    if (uver < 10) return o;
    int applied = 0;
    for (const auto& kv : kvs) {
        const std::string& k = kv.first;
        const uint64_t uv = std::strtoull(kv.second.c_str(), nullptr, 0);
        if (k == "kRvaFNamePoolCurBlock" && uv) { o.rva_fname_cur = uv; applied++; }
        else if (k == "kRvaFNamePoolBlocks" && uv) { o.rva_fname_blocks = uv; applied++; }
        else if (k == "kRvaGUObjectArrayObjs" && uv) { o.rva_guobj = uv; applied++; }
        else if (k == "kRvaGWorld" && uv) { o.rva_gworld = uv; applied++; }
        else if (k == "kFNameHeaderBytes" && uv) o.fname_hdr = static_cast<uint32_t>(uv);
        else if (k == "kFNameLenShift" && uv) o.fname_shift = static_cast<uint32_t>(uv);
        else if (k == "kFNameStride" && uv) o.fname_stride = static_cast<uint32_t>(uv);
        else if (k == "kFNameXorKey") o.fname_xor = static_cast<uint8_t>(uv);
        else if (k == "kUObjectChunkSize" && uv >= 4096ULL) o.uobj_chunk_sz = static_cast<uint32_t>(uv);
        else if (k == "kUObjectItemStride" && uv >= 16ULL) o.uobj_stride = static_cast<uint32_t>(uv);
        else if (k == "kUObjectClassPrivate" && uv) o.uobj_cls = uv;
        else if (k == "kUObjectOuterPrivate" && uv) o.uobj_outer = uv;
        else if (k == "kUObjectNamePrivate" && uv) o.uobj_name = uv;
        else if (k == "kUStructSuperStruct" && uv) o.ref_super = uv;
        else if (k == "kWorldPersistentLevel" && uv) o.world_persistent_lvl = uv;
        else if (k == "kWorldLevels" && uv) o.world_levels = uv;
        else if (k == "kWorldGameState" && uv) o.world_game_state = uv;
        else if (k == "kWorldOwningGameInst" && uv) o.world_owning_gi = uv;
        else if (k == "kLevelActorsArray" && uv) o.level_actors = uv;
        else if (k == "kGameInstLocalPlayers" && uv) o.gi_local_players = uv;
        else if (k == "kLocalPlayerController" && uv) o.lp_player_controller = uv;
        else if (k == "kControllerAckPawn" && uv) o.pc_ack_pawn = uv;
        else if (k == "kControllerCamManager" && uv) o.pc_cam_mgr = uv;
        else if (k == "kCamMgrPovPrimary" && uv) o.cam_pov_primary = uv;
        else if (k == "kCamMgrPovFallback" && uv) o.cam_pov_fallback = uv;
        else if (k == "kPovFovOff" && uv) o.pov_fov_off = uv;
        else if (k == "kLwcIsDouble") o.lwc_double = (uv != 0ULL);
        else if (k == "kActorTimeDilation" && uv) o.actor_time_dilation = uv;
        else if (k == "kActorRootComponent" && uv) o.actor_root_comp = uv;
        else if (k == "kSceneRelLocation" && uv) o.scene_rel_loc = uv;
        else if (k == "kCharacterMesh" && uv) o.char_mesh = uv;
        else if (k == "kCharAttrComp" && uv) o.char_attr_comp = uv;
        else if (k == "kCharSurvivalComp" && uv) o.char_survival_comp = uv;
        else if (k == "kSurvivalCurrWeight" && uv) o.survival_curr_weight = uv;
        else if (k == "kMonsterIsBoss" && uv) o.mon_is_boss = uv;
        else if (k == "kMonsterIsSmall" && uv) o.mon_is_small = uv;
        else if (k == "kMonsterAttrComp" && uv) o.mon_attr_comp = uv;
        else if (k == "kMonsterBreakPartComp" && uv) o.mon_break_comp = uv;
        else if (k == "kBreakPartBonus" && uv) o.break_bonus = uv;
        else if (k == "kMonsterStateViewComp" && uv) o.mon_state_view = uv;
        else if (k == "kStateViewBrokenParts" && uv) o.state_broken_parts = uv;
        else if (k == "kMonsterAdlComp" && uv) o.mon_adl_comp = uv;
        else if (k == "kAdlMoveSpeedMult" && uv) o.adl_move_mult = uv;
        else if (k == "kMonsterAttackSpeed" && uv) o.mon_atk_speed = uv;
        else if (k == "kAttrCollectionOff" && uv) o.attr_coll_off = uv;
        else if (k == "kAttrIdxAttack" && uv) o.idx_attack = static_cast<uint32_t>(uv);
        else if (k == "kAttrIdxDefence" && uv) o.idx_defence = static_cast<uint32_t>(uv);
        else if (k == "kAttrIdxMaxHealth" && uv) o.idx_max_health = static_cast<uint32_t>(uv);
        else if (k == "kAttrIdxAffinityRate" && uv) o.idx_affinity_rate = static_cast<uint32_t>(uv);
        else if (k == "kAttrIdxAffinityDamage" && uv) o.idx_affinity_dmg = static_cast<uint32_t>(uv);
        else if (k == "kAttrIdxBonusDamage" && uv) o.idx_bonus_dmg = static_cast<uint32_t>(uv);
        else if (k == "kAttrIdxPhysDmgPct" && uv) o.idx_phys_dmg_pct = static_cast<uint32_t>(uv);
        else if (k == "kAttrIdxDmgPct" && uv) o.idx_dmg_pct = static_cast<uint32_t>(uv);
        else if (k == "kAttrIdxDmgResPct" && uv) o.idx_dmg_res_pct = static_cast<uint32_t>(uv);
        else if (k == "kAttrIdxStaminaMax" && uv) o.idx_stamina_max = static_cast<uint32_t>(uv);
        else if (k == "kAttrIdxHealth" && uv) o.idx_health = static_cast<uint32_t>(uv);
        else if (k == "kAttrIdxCombineEnergy" && uv) o.idx_combine_en = static_cast<uint32_t>(uv);
        else if (k == "kAttrIdxCombineEnergyMax" && uv) o.idx_combine_max = static_cast<uint32_t>(uv);
        else if (k == "kAttrIdxBowEnergy" && uv) o.idx_bow_en = static_cast<uint32_t>(uv);
        else if (k == "kAttrIdxHbgBulletNum" && uv) o.idx_hbg_bullet = static_cast<uint32_t>(uv);
        else if (k == "kAttrIdxStamina" && uv) o.idx_stamina = static_cast<uint32_t>(uv);
        else if (k == "kAttrIdxSatiationMax" && uv) o.idx_satiation_max = static_cast<uint32_t>(uv);
        else if (k == "kAttrIdxSatiation" && uv) o.idx_satiation = static_cast<uint32_t>(uv);
        else if (k == "kAttrIdxPetStamina" && uv) o.idx_pet_stamina = static_cast<uint32_t>(uv);
        else if (k == "kAttrIdxGliderEnergy" && uv) o.idx_glider_en = static_cast<uint32_t>(uv);
        else if (k == "kAttrIdxGliderEnergyMax" && uv) o.idx_glider_max = static_cast<uint32_t>(uv);
        else if (k == "kAttrIdxCurRage" && uv) o.idx_cur_rage = static_cast<uint32_t>(uv);
        else if (k == "kAttrIdxMaxRage" && uv) o.idx_max_rage = static_cast<uint32_t>(uv);
        else if (k == "kAttrIdxCurMonStamina" && uv) o.idx_cur_mon_stam = static_cast<uint32_t>(uv);
        else if (k == "kAttrIdxMaxMonStamina" && uv) o.idx_max_mon_stam = static_cast<uint32_t>(uv);
        else if (k == "kAttrIdxPhysDmgRatio" && uv) o.idx_phys_dmg_ratio = static_cast<uint32_t>(uv);
    }
    o.loaded_ini = (applied >= 3);
    return o;
}

// Strict All-OFF defaults on boot
struct OverlayConfig {
    bool  menu_open = false;
    int   active_page = 0; // 0=Home, 1=Visuals, 2=Loot, 3=Combat, 4=Radar, 5=Settings
    int   theme_id = THEME_WHITE_SKY;
    int   menu_size = 1; // 0=Compact, 1=Large (default), 2=XL
    float ui_alpha = 0.96f;
    bool  streamproof = true;
    int   pill_mode = 0; // 0=Full, 1=Stealth Dot, 2=Ghost
    bool  show_touch_dot = false;
    int   touch_rot_override = -1;

    // Visuals (100% Read-Only Clean Monster Bars — no boxes, names OFF by default)
    bool  esp_enabled = false;
    bool  esp_boss_only = false;
    bool  esp_hp_bar = true;
    bool  esp_rage_bar = true;
    bool  esp_exhaust_bar = true;
    bool  esp_name = false;
    bool  esp_distance = false;
    bool  esp_line = false;
    int   esp_line_target = 0; // 0=Top, 1=Center, 2=Bottom
    bool  esp_alert = true;
    bool  esp_count = true;
    float monster_max_dist = 320.0f;
    int   w2s_aspect_mode = 0; // 0=Auto, 1=XFOV, 2=YFOV 16:9

    // Loot, Auto-Grab (Vacuum), Auto-Open & Toggleable TP
    bool  loot_show_labels = false;    // Keep OFF for clean screen (Auto Grab still works without text clutter!)
    bool  loot_treasures = false;
    bool  loot_flora = false;
    bool  loot_endemic = false;
    bool  loot_world = false;
    float loot_max_dist = 80.0f;
    float loot_max_shown = 24.0f;
    float loot_text_size = 13.5f;

    bool  loot_auto_grab = false;      // Magnet/vacuum real loot nodes & chests to hunter
    float loot_grab_dist = 45.0f;      // 5m..120m grab radius
    bool  loot_fast_gather = false;    // Speeds up gather/open animation ~3.5x while standing at loot
    bool  loot_auto_open = false;      // Optional auto-tap Interact button when real loot <=3.5m
    float loot_open_interval = 0.65f;  // 0.35s..2.00s tap interval
    float loot_open_tap_x = 0.71f;     // Normalized screen X of Open/Gather button (0.10..0.95)
    float loot_open_tap_y = 0.51f;     // Normalized screen Y of Open/Gather button (0.10..0.95)

    bool  tp_enabled = false;          // Master ON/OFF Teleport toggle
    int   tp_mode = 0;                 // 0=Lock Mob/Boss, 1=Farm Chests, 2=Farm All Loot
    float tp_height = 90.0f;           // cm above target (0..250, safe ground)
    float tp_hop_delay = 2.2f;         // seconds per chest/loot in Farm mode (0.8..6.0)

    // Combat Lab (Heap-Only, Strictly OFF on boot, auto-restores vanilla on OFF/Map/Exit)
    bool  cbt_dmg_mult = false;
    float cbt_dmg_scale = 25.0f;       // 1.0x..1000.0x (EffectiveAttackFloor + AttributeCollection)
    bool  cbt_inst_part_break = false; // COW .text patch SumPartBreakFlatBonus/Pct + BreakableBonus
    bool  cbt_mob_one_hp = false;      // Sets nearby monsters HP/MaxHP = 1.0
    bool  cbt_crit_100 = false;
    bool  cbt_weakspot = false;
    float cbt_weakspot_scale = 2.5f;   // 1.0x..10.0x
    bool  cbt_hp_mult = false;         // 1x..1000x MaxHP + live fill
    float cbt_hp_scale = 100.0f;
    bool  cbt_invincible = false;
    bool  cbt_def_mult = false;
    float cbt_def_scale = 5.0f;        // 1.0x..20.0x
    bool  cbt_inf_stamina = false;
    bool  cbt_inf_gauge = false;
    bool  cbt_hunter_speed = false;
    float cbt_hunter_speed_val = 1.35f;// 1.0x..1.8x (crash-safe UE5.5 cap)
    bool  cbt_mon_slow = false;
    float cbt_mon_slow_val = 0.35f;    // 0.20x..1.0x (safe floor avoids /0 freeze)
    bool  cbt_zero_mon_atk = false;
    bool  cbt_zero_weight = false;
    bool  cbt_mob_magnet = false;      // Vacuum nearby monsters in front of hunter
    float cbt_mob_magnet_dist = 35.0f; // 5m..100m
    bool  cbt_boss_exhaust = false;    // Lock Boss Stamina=0 & Rage=0 (no enrage, exhausted)

    // 2D Circular Mini-Radar
    bool  radar_enabled = false;
    bool  radar_rotate = true;
    bool  radar_show_loot = false;
    float radar_range = 160.0f;
    float radar_size = 185.0f;
};

struct EntitySnap {
    uint64_t actor = 0;
    EntityKind kind = ENT_SMALL_MON;
    std::string label;
    Vec3d pos{};
    float dist_m = 0.0f;
    float hp = 0.0f;
    float max_hp = 0.0f;
    float rage = 0.0f;
    float max_rage = 0.0f;
    float stamina = 0.0f;
    float max_stamina = 0.0f;
    int32_t broken_parts = 0;
    bool is_flying = false;
};

struct Ue5Camera {
    bool   valid = false;
    Vec3d  loc{};
    double pitch = 0.0, yaw = 0.0, roll = 0.0;
    float  fov = 90.0f;
    Vec3d  fwd{ 1.0, 0.0, 0.0 };
    Vec3d  right{ 0.0, 1.0, 0.0 };
    Vec3d  up{ 0.0, 0.0, 1.0 };
};

struct WorldSnapshot {
    int32_t pid = -1;
    uint64_t mod_base = 0;
    uint64_t gworld = 0;
    uint64_t local_pawn = 0;
    uint64_t pet_actor = 0;
    uint64_t sample_mon = 0;
    std::string sample_mon_cls;
    std::string map_name = "WAIT";
    std::string gw_diag = "WAIT";
    std::string cbt_diag = "IDLE";
    Ue5Camera cam{};
    bool has_local_pos = false;
    Vec3d local_pos{};
    int levels_scanned = 0;
    int total_actors = 0;
    int count_boss = 0;
    int count_small = 0;
    int count_loot = 0;
    float local_base_atk = 0.0f;
    float local_snap_atk = 0.0f;
    float local_atk = 0.0f;
    float local_def = 0.0f;
    float local_hp = 0.0f;
    float local_max_hp = 0.0f;
    float local_stam = 0.0f;
    int levels_total = 0;
    int drop_boss_only = 0, drop_dead = 0, drop_dist = 0, drop_root = 0;
    bool cfg_boss_only = false;
    std::vector<std::string> nearby_actors_diag;
    std::vector<std::pair<std::string, int>> sample_classes;
    std::vector<EntitySnap> entities;
};

struct TouchEvent { float x = 0.0f; float y = 0.0f; bool down = false; };

struct TouchScrollState {
    bool active = false, dragging = false, suppress_clicks = false, slider_locked = false;
    ImVec2 start_pos{0, 0}, last_pos{0, 0};
    float velocity = 0.0f;
    int last_page = -1;
};

struct EngineState {
    std::atomic<bool> running{false};
    std::atomic<bool> exit_requested{false};
    std::atomic<bool> streamproof_flag{true};
    std::atomic<int>  screen_w{2712};
    std::atomic<int>  screen_h{1220};
    std::atomic<int>  display_rot{1};
    std::atomic<int>  touch_rot_override{-1};
    std::atomic<bool> touch_dirty{false};
    std::atomic<bool> cfg_dirty{true};

    // Lock-free render-thread camera refresh
    std::atomic<int32_t>  live_pid{0};
    std::atomic<uint64_t> live_cam_mgr{0};
    std::atomic<uint64_t> live_pov_p1{mho::kCamMgrPovPrimary};
    std::atomic<uint64_t> live_pov_p2{mho::kCamMgrPovFallback};
    std::atomic<bool>     live_lwc_dbl{true};

    std::string dev_path;

    std::mutex win_mtx;
    ANativeWindow* active_win = nullptr;
    ANativeWindow* pending_win = nullptr;
    bool has_pending_win = false;

    std::mutex cfg_mtx;
    OverlayConfig cfg;

    std::mutex snap_mtx;
    WorldSnapshot snap;

    std::mutex touch_mtx;
    std::vector<TouchEvent> touch_queue;
    bool touch_active = false;
    float last_touch_x = 0.0f, last_touch_y = 0.0f;

    std::mutex toast_mtx;
    std::string toast_msg;
    std::chrono::steady_clock::time_point toast_until{};
    std::atomic<pid_t> record_pid{-1};
    std::string record_path;

    std::atomic<bool> shot_requested{false};
    std::mutex shot_mtx;
    bool shot_ready = false;
    int shot_w = 0, shot_h = 0;
    bool shot_include_overlay = true;
    std::vector<uint8_t> shot_rgba;

    std::atomic<int>  shared_drv_fd{-1};
    std::atomic<bool> seal_hook_req{false};
    std::atomic<bool> hook_sealed{false};
    std::atomic<bool> dump_debug_req{false};
    std::atomic<bool> reload_ini_req{false};
    std::atomic<int>  tp_target_req{0}; // 0=none, 1=one-shot mob, 2=one-shot treasure, 3=skip/next, 4=save pos, 5=return pos, 6=reset visited
    std::atomic<bool>    auto_open_trigger{false};
    std::atomic<int>     auto_open_px{0};
    std::atomic<int>     auto_open_py{0};
    std::atomic<bool>    game_ui_paused{false};     // Auto-pauses Auto-Open when user opens Shop/Achievements/Map/Bag
    std::atomic<bool>    user_finger_down{false};   // True while real finger is on touchscreen
    std::atomic<int64_t> last_user_touch_ms{0};     // Steady-clock ms of last real finger activity
    std::thread          tap_thread;

    ImFont* body_font = nullptr;
    ImFont* title_font = nullptr;
    TouchScrollState scroll_l{};
    TouchScrollState scroll_r{};

    std::thread render_thread;
    std::thread reader_thread;
    std::thread touch_thread;
};

static EngineState g_eng;

static void SetToast(const std::string& msg, int duration_ms = 2200) {
    std::lock_guard<std::mutex> lk(g_eng.toast_mtx);
    g_eng.toast_msg = msg;
    g_eng.toast_until = std::chrono::steady_clock::now() + std::chrono::milliseconds(duration_ms);
}

static inline bool TestBit(const uint8_t* bits, int bit) {
    return (bits[bit / 8] & (1u << (bit % 8))) != 0;
}

static inline bool IsValidPtr(uint64_t raw) {
    const uint64_t u = byte_mem::Client::UntagUserPtr(raw);
    return u >= 0x10000000ULL && u < 0x0001000000000000ULL && (u & 0x7ULL) == 0ULL;
}

static std::string ToLowerStr(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// =========================================================================
// Config Persistence
// =========================================================================
static void SaveConfigToFile(const OverlayConfig& c) {
    FILE* f = std::fopen(PathConfigFile().c_str(), "w");
    if (!f) { SetToast("Save failed"); return; }
    std::fprintf(f, "cfg_ver=%d\ntheme_id=%d\nmenu_size=%d\nui_alpha=%.3f\nprotected_layer=%d\npill_mode=%d\ntouch_rot=%d\n",
                 kConfigVersion, c.theme_id, c.menu_size, c.ui_alpha, c.streamproof ? 1 : 0, c.pill_mode, c.touch_rot_override);
    std::fprintf(f, "esp_enabled=%d\nesp_boss_only=%d\nesp_hp_bar=%d\nesp_rage_bar=%d\n",
                 c.esp_enabled ? 1 : 0, c.esp_boss_only ? 1 : 0,
                 c.esp_hp_bar ? 1 : 0, c.esp_rage_bar ? 1 : 0);
    std::fprintf(f, "esp_name=%d\nesp_distance=%d\nesp_line=%d\nesp_line_target=%d\nesp_alert=%d\nesp_count=%d\n",
                 c.esp_name ? 1 : 0, c.esp_distance ? 1 : 0, c.esp_line ? 1 : 0, c.esp_line_target,
                 c.esp_alert ? 1 : 0, c.esp_count ? 1 : 0);
    std::fprintf(f, "monster_max_dist=%.1f\nw2s_aspect_mode=%d\n", c.monster_max_dist, c.w2s_aspect_mode);
    std::fprintf(f, "loot_show_labels=%d\nloot_treasures=%d\nloot_flora=%d\nloot_endemic=%d\nloot_world=%d\nloot_max_dist=%.1f\nloot_max_shown=%.0f\nloot_text_size=%.1f\n",
                 c.loot_show_labels ? 1 : 0, c.loot_treasures ? 1 : 0, c.loot_flora ? 1 : 0, c.loot_endemic ? 1 : 0, c.loot_world ? 1 : 0,
                 c.loot_max_dist, c.loot_max_shown, c.loot_text_size);
    std::fprintf(f, "loot_grab_dist=%.1f\nloot_open_interval=%.2f\nloot_open_tap_x=%.3f\nloot_open_tap_y=%.3f\ntp_mode=%d\ntp_height=%.1f\ntp_hop_delay=%.2f\n",
                 c.loot_grab_dist, c.loot_open_interval, c.loot_open_tap_x, c.loot_open_tap_y, c.tp_mode, c.tp_height, c.tp_hop_delay);
    std::fprintf(f, "radar_enabled=%d\nradar_rotate=%d\nradar_show_loot=%d\nradar_range=%.1f\nradar_size=%.1f\n",
                 c.radar_enabled ? 1 : 0, c.radar_rotate ? 1 : 0, c.radar_show_loot ? 1 : 0, c.radar_range, c.radar_size);
    std::fclose(f);
    SetToast("Config saved");
}

static void LoadConfigFromFile(OverlayConfig& c) {
    std::ifstream ifs(PathConfigFile());
    if (!ifs.is_open()) return;
    std::vector<std::pair<std::string, std::string>> kvs;
    std::string line;
    int ver = 0;
    while (std::getline(ifs, line)) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        if (k == "cfg_ver") ver = std::atoi(v.c_str());
        kvs.emplace_back(std::move(k), std::move(v));
    }
    if (ver != kConfigVersion) return;
    for (const auto& kv : kvs) {
        const std::string& k = kv.first;
        const int iv = std::atoi(kv.second.c_str());
        const float fv = static_cast<float>(std::atof(kv.second.c_str()));
        if (k == "theme_id") c.theme_id = std::clamp(iv, 0, THEME_COUNT - 1);
        else if (k == "menu_size") c.menu_size = std::clamp(iv, 0, 2);
        else if (k == "ui_alpha") c.ui_alpha = std::clamp(fv, 0.60f, 1.0f);
        else if (k == "protected_layer") c.streamproof = (iv != 0);
        else if (k == "pill_mode") c.pill_mode = std::clamp(iv, 0, 2);
        else if (k == "touch_rot") c.touch_rot_override = std::clamp(iv, -1, 3);
        else if (k == "esp_enabled") c.esp_enabled = (iv != 0);
        else if (k == "esp_boss_only") c.esp_boss_only = (iv != 0);
        else if (k == "loot_show_labels") c.loot_show_labels = (iv != 0);
        else if (k == "esp_hp_bar") c.esp_hp_bar = (iv != 0);
        else if (k == "esp_rage_bar") c.esp_rage_bar = (iv != 0);
        else if (k == "esp_name") c.esp_name = (iv != 0);
        else if (k == "esp_distance") c.esp_distance = (iv != 0);
        else if (k == "esp_line") c.esp_line = (iv != 0);
        else if (k == "esp_line_target") c.esp_line_target = std::clamp(iv, 0, 2);
        else if (k == "esp_alert") c.esp_alert = (iv != 0);
        else if (k == "esp_count") c.esp_count = (iv != 0);
        else if (k == "monster_max_dist") c.monster_max_dist = std::clamp(fv, 40.0f, 500.0f);
        else if (k == "w2s_aspect_mode") c.w2s_aspect_mode = std::clamp(iv, 0, 2);
        else if (k == "loot_treasures") c.loot_treasures = (iv != 0);
        else if (k == "loot_flora") c.loot_flora = (iv != 0);
        else if (k == "loot_endemic") c.loot_endemic = (iv != 0);
        else if (k == "loot_world") c.loot_world = (iv != 0);
        else if (k == "loot_max_dist") c.loot_max_dist = std::clamp(fv, 15.0f, 200.0f);
        else if (k == "loot_max_shown") c.loot_max_shown = std::clamp(fv, 4.0f, 48.0f);
        else if (k == "loot_text_size") c.loot_text_size = std::clamp(fv, 11.0f, 20.0f);
        else if (k == "radar_enabled") c.radar_enabled = (iv != 0);
        else if (k == "radar_rotate") c.radar_rotate = (iv != 0);
        else if (k == "radar_show_loot") c.radar_show_loot = (iv != 0);
        else if (k == "radar_range") c.radar_range = std::clamp(fv, 40.0f, 350.0f);
        else if (k == "loot_grab_dist") c.loot_grab_dist = std::clamp(fv, 5.0f, 150.0f);
        else if (k == "loot_open_interval") c.loot_open_interval = std::clamp(fv, 0.35f, 2.0f);
        else if (k == "loot_open_tap_x") c.loot_open_tap_x = std::clamp(fv, 0.10f, 0.95f);
        else if (k == "loot_open_tap_y") c.loot_open_tap_y = std::clamp(fv, 0.10f, 0.95f);
        else if (k == "tp_mode") c.tp_mode = std::clamp(iv, 0, 2);
        else if (k == "tp_height") c.tp_height = std::clamp(fv, 0.0f, 500.0f);
        else if (k == "tp_hop_delay") c.tp_hop_delay = std::clamp(fv, 0.8f, 6.0f);
        else if (k == "radar_size") c.radar_size = std::clamp(fv, 130.0f, 300.0f);
    }
    // Never auto-enable Combat Lab / TP / Vacuum writes on boot
    c.loot_auto_grab = c.loot_fast_gather = c.loot_auto_open = c.tp_enabled = false;
    c.cbt_dmg_mult = c.cbt_inst_part_break = c.cbt_mob_one_hp = c.cbt_crit_100 = c.cbt_weakspot = c.cbt_hp_mult = c.cbt_invincible = c.cbt_def_mult = false;
    c.cbt_inf_stamina = c.cbt_inf_gauge = c.cbt_hunter_speed = c.cbt_mon_slow = c.cbt_zero_mon_atk = c.cbt_zero_weight = c.cbt_mob_magnet = c.cbt_boss_exhaust = false;
    c.menu_open = false;
}

static void TriggerRootScreenshot() {
    g_eng.shot_requested.store(true, std::memory_order_release);
    SetToast("Capturing composite PNG...", 1600);
}

static void ToggleRootScreenRecord() {
    const pid_t cur = g_eng.record_pid.load();
    if (cur > 0) {
        kill(cur, SIGINT);
        g_eng.record_pid.store(-1);
        std::string saved = g_eng.record_path;
        std::thread([cur, saved]() {
            int st = 0; waitpid(cur, &st, 0);
            if (!saved.empty()) {
                char cmd[512];
                std::snprintf(cmd, sizeof(cmd),
                              "am broadcast -a android.intent.action.MEDIA_SCANNER_SCAN_FILE -d 'file://%s' >/dev/null 2>&1",
                              saved.c_str());
                std::system(cmd);
            }
        }).detach();
        SetToast("Recording saved");
        return;
    }
    char path[128];
    std::snprintf(path, sizeof(path), "/sdcard/Movies/VID_%lld.mp4", static_cast<long long>(std::time(nullptr)));
    std::system("mkdir -p /sdcard/Movies");
    pid_t pid = fork();
    if (pid == 0) { execl("/system/bin/screenrecord", "screenrecord", "--time-limit", "180", path, nullptr); _exit(127); }
    else if (pid > 0) { g_eng.record_path = path; g_eng.record_pid.store(pid); SetToast("Recording started..."); }
}

static void AutoOpenTapThreadMain() {
    prctl(PR_SET_NAME, "UiSync", 0, 0, 0);
    while (g_eng.running.load(std::memory_order_relaxed)) {
        if (!g_eng.auto_open_trigger.exchange(false, std::memory_order_acq_rel)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(40));
            continue;
        }
        if (g_eng.user_finger_down.load(std::memory_order_relaxed) ||
            g_eng.game_ui_paused.load(std::memory_order_acquire)) continue;
        const int tx = g_eng.auto_open_px.load(std::memory_order_relaxed);
        const int ty = g_eng.auto_open_py.load(std::memory_order_relaxed);
        if (tx <= 0 || ty <= 0) continue;
        char xs[16], ys[16];
        std::snprintf(xs, sizeof(xs), "%d", tx);
        std::snprintf(ys, sizeof(ys), "%d", ty);
        const std::string bin_input = DC_STR("/system/bin/input");
        const pid_t pid = fork();
        if (pid == 0) {
            const int nfd = open("/dev/null", O_WRONLY);
            if (nfd >= 0) { dup2(nfd, 1); dup2(nfd, 2); close(nfd); }
            execl(bin_input.c_str(), "input", "tap", xs, ys, nullptr);
            _exit(127);
        } else if (pid > 0) {
            int st = 0;
            waitpid(pid, &st, 0);
        }
    }
}

// =========================================================================
// Read-Only Touchscreen Reader (UI & Radar only — zero injection)
// =========================================================================
static int OpenTouchscreenDevice(int& out_min_x, int& out_max_x, int& out_min_y, int& out_max_y) {
    const std::string in_dir = DC_STR("/dev/input");
    DIR* dir = opendir(in_dir.c_str());
    if (!dir) return -1;
    int best_fd = -1, best_area = 0;
    struct dirent* ent = nullptr;
    while ((ent = readdir(dir)) != nullptr) {
        if (std::strncmp(ent->d_name, "event", 5) != 0) continue;
        std::string path = in_dir + "/" + ent->d_name;
        int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK);
        if (fd < 0) continue;
        uint8_t ev_bits[(EV_MAX + 7) / 8]{};
        uint8_t abs_bits[(ABS_MAX + 7) / 8]{};
        if (ioctl(fd, EVIOCGBIT(0, sizeof(ev_bits)), ev_bits) >= 0 && TestBit(ev_bits, EV_ABS) &&
            ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(abs_bits)), abs_bits) >= 0 &&
            TestBit(abs_bits, ABS_MT_POSITION_X) && TestBit(abs_bits, ABS_MT_POSITION_Y)) {
            struct input_absinfo ax{}, ay{};
            if (ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &ax) == 0 &&
                ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &ay) == 0 &&
                ax.maximum > 100 && ay.maximum > 100) {
                const int area = (ax.maximum - ax.minimum) + (ay.maximum - ay.minimum);
                if (area > best_area) {
                    if (best_fd >= 0) close(best_fd);
                    best_fd = fd; best_area = area;
                    out_min_x = ax.minimum; out_max_x = ax.maximum;
                    out_min_y = ay.minimum; out_max_y = ay.maximum;
                    continue;
                }
            }
        }
        close(fd);
    }
    closedir(dir);
    return best_fd;
}

static void TouchThreadMain() {
    prctl(PR_SET_NAME, "InputReader", 0, 0, 0);
    int min_x = 0, max_x = 1220, min_y = 0, max_y = 2712;
    int fd = OpenTouchscreenDevice(min_x, max_x, min_y, max_y);
    if (fd < 0) return;

    int cur_slot = 0, raw_x = 0, raw_y = 0;
    bool slot0_down = false, dirty = false;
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
                if (e.code == ABS_MT_SLOT) cur_slot = e.value;
                else if (cur_slot == 0) {
                    if (e.code == ABS_MT_TRACKING_ID) { slot0_down = (e.value >= 0); dirty = true; }
                    else if (e.code == ABS_MT_POSITION_X) { raw_x = e.value; dirty = true; }
                    else if (e.code == ABS_MT_POSITION_Y) { raw_y = e.value; dirty = true; }
                }
            } else if (e.type == EV_KEY && e.code == BTN_TOUCH) {
                slot0_down = (e.value != 0); dirty = true;
            } else if (e.type == EV_SYN && e.code == SYN_REPORT && dirty) {
                dirty = false;
                const float nx = std::clamp(static_cast<float>(raw_x - min_x) / static_cast<float>(std::max(1, max_x - min_x)), 0.0f, 1.0f);
                const float ny = std::clamp(static_cast<float>(raw_y - min_y) / static_cast<float>(std::max(1, max_y - min_y)), 0.0f, 1.0f);
                const float sw = static_cast<float>(g_eng.screen_w.load(std::memory_order_relaxed));
                const float sh = static_cast<float>(g_eng.screen_h.load(std::memory_order_relaxed));
                int rot = g_eng.display_rot.load(std::memory_order_relaxed);
                const int rot_ov = g_eng.touch_rot_override.load(std::memory_order_relaxed);
                if (rot_ov >= 0 && rot_ov <= 3) rot = rot_ov;
                float sx = nx * sw, sy = ny * sh;
                if (rot == 1) { sx = ny * sw; sy = (1.0f - nx) * sh; }
                else if (rot == 2) { sx = (1.0f - nx) * sw; sy = (1.0f - ny) * sh; }
                else if (rot == 3) { sx = (1.0f - ny) * sw; sy = nx * sh; }
                const int64_t now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now().time_since_epoch()).count();
                g_eng.user_finger_down.store(slot0_down, std::memory_order_relaxed);
                g_eng.last_user_touch_ms.store(now_ms, std::memory_order_relaxed);
                if (slot0_down && sw > 100.0f && sh > 100.0f) {
                    const float rx = sx / sw, ry = sy / sh;
                    const bool in_top_ui   = (ry < 0.16f && (rx < 0.38f || rx > 0.62f)); // Shop/Events/Achieve/Bag/Mail/Map (exclude center menu pill)
                    const bool in_minimap  = (rx < 0.26f && ry < 0.44f);
                    const bool in_right_ui = (rx > 0.88f && ry < 0.62f);
                    const bool in_joystick = (rx < 0.34f && ry > 0.54f);
                    if (in_top_ui || in_minimap || in_right_ui) {
                        g_eng.game_ui_paused.store(true, std::memory_order_release);
                    } else if (in_joystick) {
                        g_eng.game_ui_paused.store(false, std::memory_order_release);
                    }
                }
                {
                    std::lock_guard<std::mutex> lk(g_eng.touch_mtx);
                    if (g_eng.touch_queue.size() < 64) g_eng.touch_queue.push_back(TouchEvent{ sx, sy, slot0_down });
                    g_eng.touch_active = slot0_down; g_eng.last_touch_x = sx; g_eng.last_touch_y = sy;
                }
                g_eng.touch_dirty.store(true, std::memory_order_release);
            }
        }
    }
    close(fd);
}

// =========================================================================
// UE5.5 Engine Helpers (Real libUnreal.so + FNamePool + Double LWC W2S)
// =========================================================================
static bool ResolveRealModuleBase(int32_t pid, uint64_t& out_base) {
    out_base = 0;
    char pbuf[64];
    const std::string maps_fmt = DC_STR("/proc/%d/maps");
    std::snprintf(pbuf, sizeof(pbuf), maps_fmt.c_str(), pid);
    std::ifstream f(pbuf);
    if (!f.is_open()) return false;

    struct Seg { uint64_t s, e, off; bool exec; };
    const std::string target_mod = DC_STR("libUnreal.so");
    std::vector<Seg> segs;
    std::string line;
    while (std::getline(f, line)) {
        if (line.find(target_mod) == std::string::npos) continue;
        std::istringstream iss(line);
        std::string rng, perms, off_s;
        if (!(iss >> rng >> perms >> off_s)) continue;
        const size_t dash = rng.find('-');
        if (dash == std::string::npos) continue;
        Seg sg{};
        sg.s = std::strtoull(rng.substr(0, dash).c_str(), nullptr, 16);
        sg.e = std::strtoull(rng.substr(dash + 1).c_str(), nullptr, 16);
        sg.off = std::strtoull(off_s.c_str(), nullptr, 16);
        sg.exec = (perms.size() >= 3 && perms[2] == 'x');
        segs.push_back(sg);
    }
    if (segs.empty()) return false;

    std::vector<std::vector<size_t>> clusters;
    for (size_t i = 0; i < segs.size(); ++i) {
        bool start_new = clusters.empty();
        if (!start_new) {
            const auto& prev = segs[clusters.back().back()];
            const uint64_t gap = (segs[i].s >= prev.e) ? (segs[i].s - prev.e) : UINT64_MAX;
            if (gap > (64ULL << 20)) start_new = true;
            else if (segs[i].off == 0 && prev.off == 0 && !prev.exec && (prev.e - prev.s) >= (16ULL << 20)) start_new = true;
        }
        if (start_new) clusters.emplace_back();
        clusters.back().push_back(i);
    }

    uint64_t best_score = 0;
    for (const auto& cl : clusters) {
        bool has_exec = false;
        for (size_t idx : cl) if (segs[idx].exec) has_exec = true;
        if (!has_exec) continue;
        const bool has_off0 = (segs[cl.front()].off == 0ULL);
        const uint64_t score = (segs[cl.back()].e - segs[cl.front()].s) + (has_off0 ? (1ULL << 40) : 0ULL);
        if (score > best_score) { best_score = score; out_base = segs[cl.front()].s; }
    }
    return out_base != 0;
}

class CachedFNamePool {
public:
    void Reset(uint64_t mod_base, const RuntimeMhoOffsets& ro) {
        blocks_va_ = mod_base ? (mod_base + ro.rva_fname_blocks) : 0ULL;
        hdr_bytes_ = ro.fname_hdr;
        len_shift_ = ro.fname_shift;
        stride_    = ro.fname_stride;
        xor_key_   = ro.fname_xor;
        blocks_.clear();
        names_.clear();
    }

    std::string Get(const byte_mem::Client& cli, uint32_t idx) {
        if (!blocks_va_) return "";
        if (idx == 0) return "None";
        auto it = names_.find(idx);
        if (it != names_.end()) return it->second;
        const uint32_t blk = idx >> 16;
        const uint32_t off = (idx & 0xFFFFU) * stride_;
        if (blk >= 8192U) return "";
        uint64_t bptr = 0;
        auto bit = blocks_.find(blk);
        if (bit != blocks_.end()) bptr = bit->second;
        else {
            uint64_t rb = 0;
            if (!cli.Read<uint64_t>(blocks_va_ + static_cast<uint64_t>(blk) * 8ULL, rb) || !IsValidPtr(rb)) return "";
            bptr = byte_mem::Client::UntagUserPtr(rb);
            blocks_[blk] = bptr;
        }
        uint8_t buf[136] = {};
        if (!cli.ReadRaw(bptr + off, buf, sizeof(buf))) return "";
        uint16_t hdr = 0; std::memcpy(&hdr, buf, 2);
        const bool wide = (hdr & 1U) != 0U;
        const uint32_t len = static_cast<uint32_t>(hdr >> len_shift_);
        if (len == 0 || len > 120U) return "";
        std::string out; out.reserve(len);
        if (!wide) {
            for (uint32_t i = 0; i < len; ++i) {
                const char c = static_cast<char>(buf[hdr_bytes_ + i] ^ xor_key_);
                if (c < 32 || c >= 127) return "";
                out.push_back(c);
            }
        } else {
            for (uint32_t i = 0; i < len && (i * 2 + 1) < 120U; ++i) {
                uint16_t wc = 0; std::memcpy(&wc, buf + hdr_bytes_ + i * 2, 2);
                wc ^= xor_key_;
                if (wc >= 32 && wc < 127) out.push_back(static_cast<char>(wc));
            }
        }
        if (names_.size() < 65536U) names_[idx] = out;
        return out;
    }

private:
    uint64_t blocks_va_ = 0;
    uint32_t hdr_bytes_ = 2, len_shift_ = 6, stride_ = 2;
    uint8_t  xor_key_ = 0;
    std::unordered_map<uint32_t, uint64_t> blocks_;
    std::unordered_map<uint32_t, std::string> names_;
};

static inline double WrapAngle180D(double deg) {
    double r = std::remainder(deg, 360.0);
    if (r == -180.0) r = 180.0;
    return r;
}

static void BuildUe5CameraAxes(Ue5Camera& cam) {
    const double rp = cam.pitch * kDeg2RadD;
    const double ry = cam.yaw   * kDeg2RadD;
    const double rr = cam.roll  * kDeg2RadD;
    const double sp = std::sin(rp), cp = std::cos(rp);
    const double sy = std::sin(ry), cy = std::cos(ry);
    const double sr = std::sin(rr), cr = std::cos(rr);
    cam.fwd   = { cp * cy, cp * sy, sp };
    cam.right = { sr * sp * cy - cr * sy, sr * sp * sy + cr * cy, -sr * cp };
    cam.up    = { -(cr * sp * cy + sr * sy), cy * sr - cr * sp * sy, cr * cp };
}

static bool ReadValidUe5Pov(const byte_mem::Client& cli, uint64_t cam_mgr, uint64_t pov_off,
                            bool is_double, Ue5Camera& out) {
    uint8_t raw[0x38] = {};
    if (!cli.ReadRaw(cam_mgr + pov_off, raw, sizeof(raw))) return false;
    if (is_double) {
        double d[6] = {};
        float fov = 0.0f;
        std::memcpy(d, raw, 48);
        std::memcpy(&fov, raw + 0x30, 4);
        if (!std::isfinite(fov)) return false;
        for (double v : d) if (!std::isfinite(v)) return false;
        const double lmag = std::fabs(d[0]) + std::fabs(d[1]) + std::fabs(d[2]);
        if (lmag < 5.0 || lmag > 5e8) return false;
        if (std::fabs(d[3]) > 360.5 || std::fabs(d[4]) > 360.5 || std::fabs(d[5]) > 360.5) return false;
        if (fov < 10.0f || fov > 145.0f) return false;
        out.valid = true;
        out.loc = { d[0], d[1], d[2] };
        out.pitch = WrapAngle180D(d[3]);
        out.yaw   = WrapAngle180D(d[4]);
        out.roll  = WrapAngle180D(d[5]);
        out.fov   = fov;
        BuildUe5CameraAxes(out);
        return true;
    } else {
        float f[7] = {};
        std::memcpy(f, raw, 28);
        for (float v : f) if (!std::isfinite(v)) return false;
        const float lmag = std::fabs(f[0]) + std::fabs(f[1]) + std::fabs(f[2]);
        if (lmag < 5.0f || lmag > 5e7f || f[6] < 10.0f || f[6] > 145.0f) return false;
        out.valid = true;
        out.loc = { f[0], f[1], f[2] };
        out.pitch = WrapAngle180D(f[3]);
        out.yaw   = WrapAngle180D(f[4]);
        out.roll  = WrapAngle180D(f[5]);
        out.fov   = f[6];
        BuildUe5CameraAxes(out);
        return true;
    }
}

static bool ProjectUE5(const Ue5Camera& cam, const Vec3d& world, float sw, float sh,
                       float& out_sx, float& out_sy, float& out_depth, int aspect_mode = 0) {
    if (!cam.valid) return false;
    const double dx = world.x - cam.loc.x;
    const double dy = world.y - cam.loc.y;
    const double dz = world.z - cam.loc.z;
    const double tz = dx * cam.fwd.x   + dy * cam.fwd.y   + dz * cam.fwd.z;
    const double tx = dx * cam.right.x + dy * cam.right.y + dz * cam.right.z;
    const double ty = dx * cam.up.x    + dy * cam.up.y    + dz * cam.up.z;
    out_depth = static_cast<float>(tz);
    if (!std::isfinite(tz) || tz < 1.0) return false;
    const double half_w = sw * 0.5;
    const double half_h = sh * 0.5;
    const double tan_hf = std::tan(std::clamp(static_cast<double>(cam.fov), 10.0, 145.0) * 0.5 * kDeg2RadD);
    if (tan_hf < 0.005) return false;
    const bool use_yfov_169 = (aspect_mode == 2) || (aspect_mode == 0 && (sw / std::max(1.0f, sh)) > 1.85f);
    const double ref_half_w = use_yfov_169 ? (half_h * (16.0 / 9.0)) : half_w;
    const double focal = ref_half_w / tan_hf;
    out_sx = static_cast<float>(half_w + (tx * focal) / tz);
    out_sy = static_cast<float>(half_h - (ty * focal) / tz);
    return std::isfinite(out_sx) && std::isfinite(out_sy);
}

struct RootTransformSlots {
    uint64_t c2w_off = 0; // Discovered ComponentToWorld.Translation offset on USceneComponent
    bool probed = false;
};

static bool WriteSceneLocFull(const byte_mem::Client& cli, uint64_t root, uint64_t rel_off,
                              bool is_double, const Vec3d& dst,
                              std::unordered_map<uint64_t, RootTransformSlots>& slot_cache) {
    if (!IsValidPtr(root)) return false;
    root = byte_mem::Client::UntagUserPtr(root);
    auto& sl = slot_cache[root];
    if (!sl.probed && is_double) {
        sl.probed = true;
        uint8_t buf[0x280] = {};
        if (cli.ReadRaw(root + rel_off, buf, sizeof(buf))) {
            double ref[3] = {};
            std::memcpy(ref, buf, 24);
            if (std::isfinite(ref[0]) && std::isfinite(ref[1]) && std::isfinite(ref[2]) &&
                (std::fabs(ref[0]) + std::fabs(ref[1]) + std::fabs(ref[2])) > 10.0) {
                for (uint32_t o = 0x20U; o + 24U <= sizeof(buf); o += 8U) {
                    double cand[3] = {};
                    std::memcpy(cand, buf + o, 24);
                    if (std::fabs(cand[0] - ref[0]) < 2.0 &&
                        std::fabs(cand[1] - ref[1]) < 2.0 &&
                        std::fabs(cand[2] - ref[2]) < 2.0) {
                        sl.c2w_off = rel_off + o;
                        break;
                    }
                }
            }
        }
    }
    if (is_double) {
        const double d[3] = { dst.x, dst.y, dst.z };
        const bool ok = cli.WriteRaw(root + rel_off, d, sizeof(d));
        if (sl.c2w_off != 0) cli.WriteRaw(root + sl.c2w_off, d, sizeof(d));
        return ok;
    } else {
        const float f[3] = { static_cast<float>(dst.x), static_cast<float>(dst.y), static_cast<float>(dst.z) };
        return cli.WriteRaw(root + rel_off, f, sizeof(f));
    }
}

static bool ReadSceneLoc(const byte_mem::Client& cli, uint64_t root, uint64_t loc_off, bool is_double, Vec3d& out) {
    if (!IsValidPtr(root)) return false;
    root = byte_mem::Client::UntagUserPtr(root);
    if (is_double) {
        double d[3] = {};
        if (!cli.ReadRaw(root + loc_off, d, sizeof(d))) return false;
        if (!std::isfinite(d[0]) || !std::isfinite(d[1]) || !std::isfinite(d[2])) return false;
        if (std::fabs(d[0]) + std::fabs(d[1]) + std::fabs(d[2]) < 1.0) return false;
        out = { d[0], d[1], d[2] };
        return true;
    } else {
        float f[3] = {};
        if (!cli.ReadRaw(root + loc_off, f, sizeof(f))) return false;
        if (!std::isfinite(f[0]) || !std::isfinite(f[1]) || !std::isfinite(f[2])) return false;
        if (std::fabs(f[0]) + std::fabs(f[1]) + std::fabs(f[2]) < 1.0f) return false;
        out = { f[0], f[1], f[2] };
        return true;
    }
}

// =========================================================================
// Class Classifier & Friendly Monster / Gathering Name Formatter
// =========================================================================
struct CachedClassInfo {
    std::string raw_name;
    std::string label;
    bool rejected = false;
    bool is_monster = false;
    bool is_flying = false;
    bool is_loot = false;
    EntityKind loot_kind = ENT_FLORA;
};

static std::string FormatMhoLabel(const std::string& cls, bool is_monster) {
    const std::string lo = ToLowerStr(cls);
    if (is_monster) {
        if (lo.find("dazeilong") != std::string::npos) return "Great Jagras";
        if (lo.find("xiaozeilong_rgz") != std::string::npos) return "Radiant Jagras";
        if (lo.find("xiaozeilong") != std::string::npos) return "Jagras";
        if (lo.find("manelong") != std::string::npos) return "Anjanath";
        if (lo.find("shicaolong") != std::string::npos) return "Aptonoth";
        if (lo.find("ciguantulong") != std::string::npos) return (lo.find("_rgz") != std::string::npos) ? "Radiant Kestodon (F)" : "Kestodon (F)";
        if (lo.find("xiongguangtulong") != std::string::npos) return (lo.find("_rgz") != std::string::npos) ? "Radiant Kestodon (M)" : "Kestodon (M)";
        if (lo.find("baoyilong_rgz") != std::string::npos) return "Radiant Kestodon";
        if (lo.find("baoyilong") != std::string::npos) return "Kestodon";
        if (lo.find("ironhelmcrab") != std::string::npos) return "Hermitaur";
        if (lo.find("huolong") != std::string::npos || lo.find("rathalos") != std::string::npos) return "Rathalos";
        if (lo.find("cihuolong") != std::string::npos || lo.find("rathian") != std::string::npos) return "Rathian";
        if (lo.find("feileilong") != std::string::npos) return "Tobi-Kadachi";
        if (lo.find("duyaoniao") != std::string::npos) return "Pukei-Pukei";
        if (lo.find("saoniao") != std::string::npos) return "Kulu-Ya-Ku";
        if (lo.find("tunilong") != std::string::npos) return "Barroth";
        if (lo.find("fushulong") != std::string::npos) return "Paolumu";
        if (lo.find("jiaolong") != std::string::npos) return "Diablos";
        if (lo.find("hugeworm") != std::string::npos) return "Great Vespoid";
        if (lo.find("jufeng_rgz") != std::string::npos) return "Radiant Vespoid";
        if (lo.find("jufeng") != std::string::npos) return "Vespoid";
        if (lo.find("worm") != std::string::npos) return "Vespoid";
    } else {
        if (lo.find("treasure_lutake") != std::string::npos) return "Rare Chest";
        if (lo.find("treasure") != std::string::npos) return "Treasure";
        if (lo.find("honey") != std::string::npos) return "Honey";
        if (lo.find("herb") != std::string::npos) return "Herb";
        if (lo.find("chili") != std::string::npos) return "Chili";
        if (lo.find("uchikeshi") != std::string::npos) return "Nulberry";
        if (lo.find("antidote") != std::string::npos) return "Antidote Herb";
        if (lo.find("wheat") != std::string::npos) return "Wheat";
        if (lo.find("paralysismushroom") != std::string::npos) return "Parashroom";
        if (lo.find("mushroom") != std::string::npos) return "Mushroom";
        if (lo.find("renascencegrass") != std::string::npos) return "Revive Grass";
        if (lo.find("poisoncup") != std::string::npos) return "Poisoncup";
        if (lo.find("feisanhetao") != std::string::npos) return "Scatternut";
        if (lo.find("anesthesia") != std::string::npos) return "Sleep Herb";
        if (lo.find("edore") != std::string::npos || lo.find("ore_crystal") != std::string::npos) return "Crystal Ore";
        if (lo.find("seacalappa") != std::string::npos) return "Sea Crab";
        if (lo.find("bonemound") != std::string::npos || lo.find("bonepile") != std::string::npos) return "Bonepile";
        if (lo.find("fruit") != std::string::npos || lo.find("seed") != std::string::npos) return "Fruit/Seed";
        if (lo.find("flashfly") != std::string::npos) return "Flashfly";
        if (lo.find("runyingchong") != std::string::npos) return "Scout Bug";
        if (lo.find("mabiwasiwa") != std::string::npos) return "Paratoad";
        if (lo.find("sleepwasiwa") != std::string::npos) return "Sleeptoad";
        if (lo.find("blissbill") != std::string::npos) return "Blissbill";
        if (lo.find("vinetraptree") != std::string::npos) return "Vine Trap";
        if (lo.find("cottonspore") != std::string::npos) return "Spore Grass";
        if (lo.find("fishingfallpoint") != std::string::npos) return "Fishing Spot";
    }
    std::string s = cls;
    if (s.rfind("BP_", 0) == 0 || s.rfind("bp_", 0) == 0) s = s.substr(3);
    if (s.size() > 2 && s.substr(s.size() - 2) == "_C") s.resize(s.size() - 2);
    for (char& c : s) if (c == '_') c = ' ';
    if (s.size() > 20) s.resize(20);
    return s.empty() ? "Target" : s;
}

static CachedClassInfo ClassifyMhoClass(const byte_mem::Client& cli, CachedFNamePool& fn,
                                        uint64_t cls_ptr, const RuntimeMhoOffsets& ro) {
    CachedClassInfo ci{};
    uint32_t fi = 0;
    if (cli.Read<uint32_t>(cls_ptr + ro.uobj_name, fi)) ci.raw_name = fn.Get(cli, fi);
    const std::string& nm = ci.raw_name;
    if (nm.empty() || nm == "None") { ci.rejected = true; return ci; }

    const std::string lo = ToLowerStr(nm);
    if (lo.find("controller") != std::string::npos || lo.find("volume") != std::string::npos ||
        lo.find("camera") != std::string::npos || lo.find("light") != std::string::npos ||
        lo.find("audio") != std::string::npos || lo.find("particle") != std::string::npos ||
        lo.find("reflection") != std::string::npos || lo.find("bullet_") != std::string::npos ||
        lo.find("pathnode") != std::string::npos || lo.find("staticmesh") != std::string::npos ||
        lo.find("foliage") != std::string::npos || lo.find("proxy") != std::string::npos ||
        lo.find("scoutfly") != std::string::npos || lo.find("spline") != std::string::npos ||
        lo.find("gamemode") != std::string::npos || lo.find("gamestate") != std::string::npos ||
        lo.find("manager") != std::string::npos || lo.find("landscape") != std::string::npos ||
        lo.find("hud") != std::string::npos || lo.find("nav") != std::string::npos ||
        lo.find("trigger") != std::string::npos || lo.find("spawn") != std::string::npos ||
        lo.find("targetcollection") != std::string::npos || lo.find("escaperoute") != std::string::npos ||
        lo.find("pteryxpoint") != std::string::npos || lo.find("bp_atlas") != std::string::npos ||
        lo.find("huntinglock") != std::string::npos || lo.find("phantombuilding") != std::string::npos ||
        lo.find("paralysisvine") != std::string::npos || lo.find("collisionproxy") != std::string::npos ||
        lo.find("huntingpet") != std::string::npos || lo.find("mhcharacter") != std::string::npos) {
        ci.rejected = true;
        return ci;
    }

    // 1. Classify Gathering / Treasure / Endemic FIRST (before SuperStruct walk, so FlashFly/Paratoad/ScoutBug never become [BOSS]!)
    if (lo.find("treasure") != std::string::npos || lo.find("chest") != std::string::npos ||
        lo.find("supplybox") != std::string::npos) {
        ci.is_loot = true; ci.loot_kind = ENT_TREASURE; ci.label = FormatMhoLabel(nm, false);
        return ci;
    }
    if (lo.find("flashfly") != std::string::npos || lo.find("runyingchong") != std::string::npos ||
        lo.find("bp_em_") != std::string::npos || lo.find("wasiwa") != std::string::npos ||
        lo.find("blissbill") != std::string::npos || lo.find("dragonfly") != std::string::npos) {
        ci.is_loot = true; ci.loot_kind = ENT_ENDEMIC; ci.label = FormatMhoLabel(nm, false);
        return ci;
    }
    if (lo.find("herb") != std::string::npos || lo.find("honey") != std::string::npos ||
        lo.find("chili") != std::string::npos || lo.find("mushroom") != std::string::npos ||
        lo.find("berry") != std::string::npos || lo.find("fruit") != std::string::npos ||
        lo.find("wheat") != std::string::npos || lo.find("plant") != std::string::npos ||
        lo.find("seed") != std::string::npos || lo.find("ore") != std::string::npos ||
        lo.find("crystal") != std::string::npos || lo.find("mineral") != std::string::npos ||
        lo.find("bonepile") != std::string::npos || lo.find("bonemound") != std::string::npos) {
        ci.is_loot = true; ci.loot_kind = ENT_FLORA;
        ci.label = FormatMhoLabel(nm, false);
        return ci;
    }
    if (lo.find("destructible") != std::string::npos || lo.find("fishingfallpoint") != std::string::npos) {
        ci.is_loot = true; ci.loot_kind = ENT_WORLD; ci.label = FormatMhoLabel(nm, false);
        return ci;
    }

    const bool is_npc_or_pet = (lo.find("_npc_") != std::string::npos || lo.find("mhnpc") != std::string::npos ||
                                lo.find("tanfan") != std::string::npos || lo.find("companion") != std::string::npos);

    // 2. Walk SuperStruct chain ONLY for true combat monsters (MHMonsterBase / MHMonster_C — NOT MHCreatureBase!)
    if (!is_npc_or_pet) {
        uint64_t cur = cls_ptr;
        for (int hop = 0; hop < 14 && IsValidPtr(cur); ++hop) {
            uint32_t sfi = 0;
            if (cli.Read<uint32_t>(cur + ro.uobj_name, sfi)) {
                const std::string snm = fn.Get(cli, sfi);
                if (snm == "MHMonsterBase" || snm == "MHMonster_C") {
                    ci.is_monster = true;
                    ci.is_flying = (lo.find("wingdrake") != std::string::npos || lo.find("mernos") != std::string::npos ||
                                    lo.find("yilong") != std::string::npos || lo.find("worm") != std::string::npos ||
                                    lo.find("vespoid") != std::string::npos || lo.find("jufeng") != std::string::npos || lo.find("bird") != std::string::npos);
                    ci.label = FormatMhoLabel(nm, true);
                    return ci;
                }
                if (snm == "Object" || snm == "Actor" || snm.empty()) break;
            }
            uint64_t sup = 0;
            if (!cli.Read<uint64_t>(cur + ro.ref_super, sup)) break;
            cur = byte_mem::Client::UntagUserPtr(sup);
        }
    }

    // 3. Name-based fallback for known monsters (including Radiant _RGZ variants)
    if (!is_npc_or_pet &&
        (lo.find("dazeilong") != std::string::npos || lo.find("xiaozeilong") != std::string::npos ||
         lo.find("manelong") != std::string::npos || lo.find("shicaolong") != std::string::npos ||
         lo.find("baoyilong") != std::string::npos || lo.find("ironhelmcrab") != std::string::npos ||
         lo.find("huolong") != std::string::npos || lo.find("feileilong") != std::string::npos ||
         lo.find("duyaoniao") != std::string::npos || lo.find("saoniao") != std::string::npos ||
         lo.find("tunilong") != std::string::npos || lo.find("fushulong") != std::string::npos ||
         lo.find("jiaolong") != std::string::npos || lo.find("leilanglong") != std::string::npos ||
         lo.find("xunlong") != std::string::npos || lo.find("hugeworm") != std::string::npos ||
         lo.find("bp_worm") != std::string::npos)) {
        ci.is_monster = true;
        ci.label = FormatMhoLabel(nm, true);
        return ci;
    }

    ci.rejected = true;
    return ci;
}

// =========================================================================
// Combat Lab — Heap-Only Attribute Manager (Full Vanilla Snapshot & Restore)
// =========================================================================
struct MonsterVanilla {
    uint64_t cls_ptr = 0;
    uint64_t attr_comp = 0;
    uint64_t break_comp = 0;
    uint64_t adl_comp = 0;
    bool has_phys = false;   float orig_phys = 1.0f;
    bool has_break = false;  float orig_break = 1.0f;
    bool has_move = false;   double orig_move = 1.0;
    bool has_atks = false;   double orig_atks = 1.0;
    bool has_matk = false;   float  orig_matk = 0.0f;
    bool has_mhp  = false;   float  orig_mhp  = 0.0f;
    bool dirty_weak = false;
    bool dirty_slow = false;
    bool dirty_matk = false;
    bool dirty_mhp  = false;
};

struct CombatLabState {
    uint64_t bound_mod  = 0;
    uint64_t bound_pawn = 0;
    uint64_t bound_attr = 0;
    uint64_t bound_atk_comp = 0;
    uint64_t bound_surv = 0;
    bool has_orig = false;
    bool has_orig_atk_cache = false;
    bool has_orig_snap = false;
    uint32_t snap_atk_idx = 2U;
    float orig_snap_atk = 0.0f;
    float orig_snap_atk_bak = 0.0f;
    float cur_snap_atk = 0.0f;

    float orig_atk = 0.0f;
    float orig_def = 0.0f;
    float orig_max_hp = 100.0f;
    float orig_aff_rate = 0.0f;
    float orig_aff_dmg = 0.0f;
    float orig_bonus_dmg = 0.0f;
    float orig_phys_pct = 0.0f;
    float orig_dmg_pct = 0.0f;
    float orig_water = 0.0f;
    float orig_fire = 0.0f;
    float orig_ice = 0.0f;
    float orig_thunder = 0.0f;
    float orig_dragon = 0.0f;
    float orig_dmg_res_pct = 0.0f;
    float orig_atk_lvl = 0.0f;
    float orig_time_dil = 1.0f;
    float orig_eff_cache[4] = { 5.0f, 5.0f, 0.0f, 0.0f };

    bool dirty_dmg = false;
    bool dirty_hp = false;
    bool dirty_part_patch = false;
    bool dirty_crit = false;
    bool dirty_invinc = false;
    bool dirty_def = false;
    bool dirty_speed = false;

    float last_written_atk = 0.0f;
    float last_written_spd = 1.0f;
    std::string diag = "IDLE";
    std::unordered_map<uint64_t, MonsterVanilla> mon_cache;
    std::chrono::steady_clock::time_point last_tick{};

    void RestorePartBreakPatch(const byte_mem::Client& cli, const RuntimeMhoOffsets& ro) {
        if (!dirty_part_patch || !bound_mod) return;
        static constexpr uint32_t kOrigFlat[4] = { 0x2F00E400U, 0xB984A808U, 0x35000048U, 0xD65F03C0U };
        static constexpr uint32_t kOrigPct[4]  = { 0x2F00E400U, 0xB984B808U, 0x35000048U, 0xD65F03C0U };
        cli.WriteTextPatch(bound_mod + ro.rva_part_break_flat, kOrigFlat, sizeof(kOrigFlat));
        cli.WriteTextPatch(bound_mod + ro.rva_part_break_pct,  kOrigPct,  sizeof(kOrigPct));
        dirty_part_patch = false;
    }

    void RestoreAll(const byte_mem::Client& cli, const RuntimeMhoOffsets& ro) {
        RestorePartBreakPatch(cli, ro);
        if (IsValidPtr(bound_atk_comp) && has_orig_atk_cache && dirty_dmg) {
            cli.WriteRaw(bound_atk_comp + ro.atk_eff_thr_off, orig_eff_cache, sizeof(orig_eff_cache));
        }
        if (IsValidPtr(bound_attr) && has_orig) {
            const uint64_t base = bound_attr + ro.attr_coll_off;
            if (dirty_dmg) {
                if (has_orig_snap) {
                    cli.WriteRaw(bound_attr + ro.attr_snap_off + snap_atk_idx * 4ULL, &orig_snap_atk, 4);
                    cli.WriteRaw(bound_attr + ro.attr_snap_bak + snap_atk_idx * 4ULL, &orig_snap_atk_bak, 4);
                }
                cli.WriteRaw(base + ro.idx_attack * 4ULL, &orig_atk, 4);
                cli.WriteRaw(base + ro.idx_bonus_dmg * 4ULL, &orig_bonus_dmg, 4);
                cli.WriteRaw(base + ro.idx_phys_dmg_pct * 4ULL, &orig_phys_pct, 4);
                cli.WriteRaw(base + ro.idx_dmg_pct * 4ULL, &orig_dmg_pct, 4);
                cli.WriteRaw(base + ro.idx_water_dmg * 4ULL, &orig_water, 4);
                cli.WriteRaw(base + ro.idx_fire_dmg * 4ULL, &orig_fire, 4);
                cli.WriteRaw(base + ro.idx_ice_dmg * 4ULL, &orig_ice, 4);
                cli.WriteRaw(base + ro.idx_thunder_dmg * 4ULL, &orig_thunder, 4);
                cli.WriteRaw(base + ro.idx_dragon_dmg * 4ULL, &orig_dragon, 4);
                if (orig_atk_lvl > 1.0f) cli.WriteRaw(base + ro.idx_attack_level * 4ULL, &orig_atk_lvl, 4);
                dirty_dmg = false;
            }
            if (dirty_crit) {
                cli.WriteRaw(base + ro.idx_affinity_rate * 4ULL, &orig_aff_rate, 4);
                cli.WriteRaw(base + ro.idx_affinity_dmg * 4ULL, &orig_aff_dmg, 4);
                dirty_crit = false;
            }
            if (dirty_hp) {
                cli.WriteRaw(base + ro.idx_max_health * 4ULL, &orig_max_hp, 4);
                cli.WriteRaw(base + ro.idx_health * 4ULL, &orig_max_hp, 4);
                dirty_hp = false;
            }
            if (dirty_invinc) {
                const float z = 0.0f;
                cli.WriteRaw(base + ro.idx_invincible * 4ULL, &z, 4);
                dirty_invinc = false;
            }
            if (dirty_def) {
                cli.WriteRaw(base + ro.idx_defence * 4ULL, &orig_def, 4);
                cli.WriteRaw(base + ro.idx_dmg_res_pct * 4ULL, &orig_dmg_res_pct, 4);
                dirty_def = false;
            }
        }
        if (IsValidPtr(bound_pawn) && dirty_speed) {
            cli.WriteRaw(bound_pawn + ro.actor_time_dilation, &orig_time_dil, 4);
            dirty_speed = false;
        }
        for (auto& kv : mon_cache) {
            auto& mv = kv.second;
            // Verify actor wasn't GC'd / recycled before writing vanilla values back!
            uint64_t cur_cls = 0;
            if (!cli.Read<uint64_t>(kv.first + ro.uobj_cls, cur_cls) ||
                byte_mem::Client::UntagUserPtr(cur_cls) != mv.cls_ptr) continue;
            if (mv.dirty_weak) {
                if (mv.has_phys && IsValidPtr(mv.attr_comp))
                    cli.WriteRaw(mv.attr_comp + ro.attr_coll_off + ro.idx_phys_dmg_ratio * 4ULL, &mv.orig_phys, 4);
                if (mv.has_break && IsValidPtr(mv.break_comp))
                    cli.WriteRaw(mv.break_comp + ro.break_bonus, &mv.orig_break, 4);
                mv.dirty_weak = false;
            }
            if (mv.dirty_slow) {
                if (mv.has_move && IsValidPtr(mv.adl_comp))
                    cli.WriteRaw(mv.adl_comp + ro.adl_move_mult, &mv.orig_move, 8);
                if (mv.has_atks && IsValidPtr(kv.first))
                    cli.WriteRaw(kv.first + ro.mon_atk_speed, &mv.orig_atks, 8);
                mv.dirty_slow = false;
            }
            if (mv.dirty_matk) {
                if (mv.has_matk && IsValidPtr(mv.attr_comp))
                    cli.WriteRaw(mv.attr_comp + ro.attr_coll_off + ro.idx_attack * 4ULL, &mv.orig_matk, 4);
                mv.dirty_matk = false;
            }
            if (mv.dirty_mhp) {
                if (mv.has_mhp && IsValidPtr(mv.attr_comp))
                    cli.WriteRaw(mv.attr_comp + ro.attr_coll_off + ro.idx_max_health * 4ULL, &mv.orig_mhp, 4);
                mv.dirty_mhp = false;
            }
        }
        mon_cache.clear();
        has_orig = false; has_orig_atk_cache = false; has_orig_snap = false;
        bound_pawn = 0; bound_attr = 0; bound_atk_comp = 0; bound_surv = 0;
        diag = "IDLE";
    }
};

static void StepCombatLab(const byte_mem::Client& cli, const RuntimeMhoOffsets& ro,
                          const OverlayConfig& cfg, uint64_t mod_base, uint64_t local_pawn,
                          const std::vector<uint64_t>& monster_ptrs,
                          bool fast_gather_pulse,
                          const std::chrono::steady_clock::time_point& now,
                          CombatLabState& st) {
    st.bound_mod = mod_base;
    const bool any_cbt = cfg.cbt_dmg_mult || cfg.cbt_inst_part_break || cfg.cbt_mob_one_hp ||
                         cfg.cbt_crit_100 || cfg.cbt_weakspot || cfg.cbt_hp_mult ||
                         cfg.cbt_invincible || cfg.cbt_def_mult || cfg.cbt_inf_stamina || cfg.cbt_inf_gauge ||
                         cfg.cbt_hunter_speed || cfg.cbt_mon_slow || cfg.cbt_zero_mon_atk || cfg.cbt_zero_weight ||
                         cfg.cbt_boss_exhaust || fast_gather_pulse;

    if (!IsValidPtr(local_pawn)) {
        if (st.has_orig || st.dirty_part_patch || !st.mon_cache.empty()) st.RestoreAll(cli, ro);
        return;
    }
    if (!any_cbt) {
        if (st.dirty_dmg || st.dirty_hp || st.dirty_part_patch || st.dirty_crit || st.dirty_invinc || st.dirty_def || st.dirty_speed || !st.mon_cache.empty()) {
            st.RestoreAll(cli, ro);
        }
        st.diag = "IDLE";
        return;
    }

    if (st.bound_pawn != local_pawn) {
        st.RestoreAll(cli, ro);
        st.bound_pawn = local_pawn;
        uint64_t ac = 0, atkc = 0, sc = 0;
        if (cli.Read<uint64_t>(local_pawn + ro.char_attr_comp, ac) && IsValidPtr(ac))
            st.bound_attr = byte_mem::Client::UntagUserPtr(ac);
        if (cli.Read<uint64_t>(local_pawn + ro.char_atk_comp, atkc) && IsValidPtr(atkc))
            st.bound_atk_comp = byte_mem::Client::UntagUserPtr(atkc);
        if (cli.Read<uint64_t>(local_pawn + ro.char_survival_comp, sc) && IsValidPtr(sc))
            st.bound_surv = byte_mem::Client::UntagUserPtr(sc);
    }
    if (!IsValidPtr(st.bound_attr)) { st.diag = "NO_ATTR"; return; }

    const uint64_t abase = st.bound_attr + ro.attr_coll_off;
    if (!st.has_orig) {
        float probe_atk = 0.0f, probe_def = 0.0f;
        if (!cli.Read<float>(abase + ro.idx_attack * 4ULL, probe_atk) ||
            !std::isfinite(probe_atk) || probe_atk < 5.0f || probe_atk > 100000.0f) {
            st.diag = "WAIT_STATS";
            return;
        }
        cli.Read<float>(abase + ro.idx_defence * 4ULL, probe_def);
        st.orig_atk = probe_atk;
        st.orig_def = (std::isfinite(probe_def) && probe_def >= 5.0f) ? probe_def : 50.0f;
        cli.Read<float>(abase + ro.idx_affinity_rate * 4ULL, st.orig_aff_rate);
        cli.Read<float>(abase + ro.idx_affinity_dmg * 4ULL, st.orig_aff_dmg);
        cli.Read<float>(abase + ro.idx_bonus_dmg * 4ULL, st.orig_bonus_dmg);
        cli.Read<float>(abase + ro.idx_phys_dmg_pct * 4ULL, st.orig_phys_pct);
        cli.Read<float>(abase + ro.idx_dmg_pct * 4ULL, st.orig_dmg_pct);
        cli.Read<float>(abase + ro.idx_water_dmg * 4ULL, st.orig_water);
        cli.Read<float>(abase + ro.idx_fire_dmg * 4ULL, st.orig_fire);
        cli.Read<float>(abase + ro.idx_ice_dmg * 4ULL, st.orig_ice);
        cli.Read<float>(abase + ro.idx_thunder_dmg * 4ULL, st.orig_thunder);
        cli.Read<float>(abase + ro.idx_dragon_dmg * 4ULL, st.orig_dragon);
        cli.Read<float>(abase + ro.idx_dmg_res_pct * 4ULL, st.orig_dmg_res_pct);
        cli.Read<float>(abase + ro.idx_attack_level * 4ULL, st.orig_atk_lvl);
        float probe_mhp = 100.0f;
        if (cli.Read<float>(abase + ro.idx_max_health * 4ULL, probe_mhp) && std::isfinite(probe_mhp) && probe_mhp >= 20.0f && probe_mhp <= 5000.0f)
            st.orig_max_hp = probe_mhp;
        if (IsValidPtr(st.bound_atk_comp)) {
            float ec[4] = {};
            if (cli.ReadRaw(st.bound_atk_comp + ro.atk_eff_thr_off, ec, sizeof(ec)) &&
                std::isfinite(ec[0]) && std::isfinite(ec[1]) && ec[0] >= 0.0f && ec[0] < 1000.0f) {
                std::memcpy(st.orig_eff_cache, ec, sizeof(ec));
                st.has_orig_atk_cache = true;
            }
        }
        if (!cli.Read<float>(local_pawn + ro.actor_time_dilation, st.orig_time_dil) ||
            !std::isfinite(st.orig_time_dil) || st.orig_time_dil < 0.2f || st.orig_time_dil > 3.0f) {
            st.orig_time_dil = 1.0f;
        }
        // Locate Player's exact BaseAtk factor slot inside CombatSnapshot (+0x03F0) & Backup (+0x9690)
        float sf16[16] = {};
        if (cli.ReadRaw(st.bound_attr + ro.attr_snap_off, sf16, sizeof(sf16))) {
            uint32_t found_idx = 2U;
            for (uint32_t si = 0; si < 16U; ++si) {
                if (std::isfinite(sf16[si]) && std::fabs(sf16[si] - st.orig_atk) < 0.5f) {
                    found_idx = si;
                    break;
                }
            }
            st.snap_atk_idx = found_idx;
            st.orig_snap_atk = (std::isfinite(sf16[found_idx]) && sf16[found_idx] > 1.0f) ? sf16[found_idx] : st.orig_atk;
            float bval = st.orig_snap_atk;
            cli.Read<float>(st.bound_attr + ro.attr_snap_bak + found_idx * 4ULL, bval);
            st.orig_snap_atk_bak = (std::isfinite(bval) && bval > 1.0f) ? bval : st.orig_snap_atk;
            st.has_orig_snap = true;
        }
        st.has_orig = true;
    }

    if (std::chrono::duration_cast<std::chrono::milliseconds>(now - st.last_tick).count() < 100) return;
    st.last_tick = now;

    // Live DS Stickiness check on Attack before rewriting
    std::string ds_tag = "ACTIVE";
    if (cfg.cbt_dmg_mult && st.dirty_dmg && st.last_written_atk > 1.0f) {
        float cur_a = 0.0f;
        if (cli.Read<float>(abase + ro.idx_attack * 4ULL, cur_a)) {
            if (std::fabs(cur_a - st.last_written_atk) < 1.0f) ds_tag = "LOCKED";
            else ds_tag = "DS_REVERT";
        }
    }

    // 1. REAL Damage Multiplier (EffectiveAttackFloor/Threshold on ArashiPlayerAttackComponent + AttributeCollection)
    if (cfg.cbt_dmg_mult) {
        const float sc = std::clamp(cfg.cbt_dmg_scale, 1.0f, 1000.0f);
        const float new_atk = std::max(10.0f, st.orig_atk) * sc;
        const float new_bonus = st.orig_bonus_dmg + std::max(10.0f, st.orig_atk) * (sc - 1.0f);
        const float pct_bonus = (sc - 1.0f) * 10000.0f;
        const float nw = st.orig_water * sc, nf = st.orig_fire * sc, ni = st.orig_ice * sc;
        const float nt = st.orig_thunder * sc, nd = st.orig_dragon * sc;
        cli.WriteRaw(abase + ro.idx_attack * 4ULL, &new_atk, 4);
        cli.WriteRaw(abase + ro.idx_bonus_dmg * 4ULL, &new_bonus, 4);
        cli.WriteRaw(abase + ro.idx_dmg_pct * 4ULL, &pct_bonus, 4);
        cli.WriteRaw(abase + ro.idx_phys_dmg_pct * 4ULL, &pct_bonus, 4);
        cli.WriteRaw(abase + ro.idx_water_dmg * 4ULL, &nw, 4);
        cli.WriteRaw(abase + ro.idx_fire_dmg * 4ULL, &nf, 4);
        cli.WriteRaw(abase + ro.idx_ice_dmg * 4ULL, &ni, 4);
        cli.WriteRaw(abase + ro.idx_thunder_dmg * 4ULL, &nt, 4);
        cli.WriteRaw(abase + ro.idx_dragon_dmg * 4ULL, &nd, 4);
        if (st.orig_atk_lvl > 1.0f) {
            const float new_al = st.orig_atk_lvl * sc;
            cli.WriteRaw(abase + ro.idx_attack_level * 4ULL, &new_al, 4);
        }
        // Write Hunter's OWN CombatSnapshot (+0x03F0) & Backup (+0x9690) attack factor so PLAYER swings get 1000x damage!
        if (st.has_orig_snap) {
            const float new_snap = std::max(10.0f, st.orig_snap_atk) * sc;
            cli.WriteRaw(st.bound_attr + ro.attr_snap_off + st.snap_atk_idx * 4ULL, &new_snap, 4);
            cli.WriteRaw(st.bound_attr + ro.attr_snap_bak + st.snap_atk_idx * 4ULL, &new_snap, 4);
            st.cur_snap_atk = new_snap;
        }
        // Native C++ ApplyEffectiveAttackConstVariable (+0x250..+0x25C) floor override!
        if (IsValidPtr(st.bound_atk_comp)) {
            const float eff[4] = { 10000000.0f, new_atk, 10000000.0f, new_atk * 0.5f };
            cli.WriteRaw(st.bound_atk_comp + ro.atk_eff_thr_off, eff, sizeof(eff));
        }
        st.last_written_atk = new_atk;
        st.dirty_dmg = true;
    } else if (st.dirty_dmg) {
        if (st.has_orig_snap) {
            cli.WriteRaw(st.bound_attr + ro.attr_snap_off + st.snap_atk_idx * 4ULL, &st.orig_snap_atk, 4);
            cli.WriteRaw(st.bound_attr + ro.attr_snap_bak + st.snap_atk_idx * 4ULL, &st.orig_snap_atk_bak, 4);
            st.cur_snap_atk = st.orig_snap_atk;
        }
        cli.WriteRaw(abase + ro.idx_attack * 4ULL, &st.orig_atk, 4);
        cli.WriteRaw(abase + ro.idx_bonus_dmg * 4ULL, &st.orig_bonus_dmg, 4);
        cli.WriteRaw(abase + ro.idx_dmg_pct * 4ULL, &st.orig_dmg_pct, 4);
        cli.WriteRaw(abase + ro.idx_phys_dmg_pct * 4ULL, &st.orig_phys_pct, 4);
        cli.WriteRaw(abase + ro.idx_water_dmg * 4ULL, &st.orig_water, 4);
        cli.WriteRaw(abase + ro.idx_fire_dmg * 4ULL, &st.orig_fire, 4);
        cli.WriteRaw(abase + ro.idx_ice_dmg * 4ULL, &st.orig_ice, 4);
        cli.WriteRaw(abase + ro.idx_thunder_dmg * 4ULL, &st.orig_thunder, 4);
        cli.WriteRaw(abase + ro.idx_dragon_dmg * 4ULL, &st.orig_dragon, 4);
        if (st.orig_atk_lvl > 1.0f) cli.WriteRaw(abase + ro.idx_attack_level * 4ULL, &st.orig_atk_lvl, 4);
        if (IsValidPtr(st.bound_atk_comp) && st.has_orig_atk_cache) {
            cli.WriteRaw(st.bound_atk_comp + ro.atk_eff_thr_off, st.orig_eff_cache, sizeof(st.orig_eff_cache));
        }
        st.dirty_dmg = false;
    }

    // 1b. Instant Part Break (Verified COW .text patch on SumPartBreakFlat/Pct + Monster BreakableBonus=10000x!)
    if (cfg.cbt_inst_part_break && !st.dirty_part_patch && mod_base != 0 && cli.HasTextPatch()) {
        static constexpr uint32_t kOrigFlat[4]  = { 0x2F00E400U, 0xB984A808U, 0x35000048U, 0xD65F03C0U };
        static constexpr uint32_t kOrigPct[4]   = { 0x2F00E400U, 0xB984B808U, 0x35000048U, 0xD65F03C0U };
        // MOVZ X8, #0x40F8, LSL #48; MOVK X8, #0x6A00, LSL #32; FMOV D0, X8; RET -> returns double 100000.0
        static constexpr uint32_t kPatch100k[4] = { 0xD2E81F08U, 0xF2CD4008U, 0x9E670100U, 0xD65F03C0U };
        uint32_t cur_f[4] = {}, cur_p[4] = {};
        if (cli.ReadTextPatch(mod_base + ro.rva_part_break_flat, cur_f, sizeof(cur_f)) &&
            cli.ReadTextPatch(mod_base + ro.rva_part_break_pct, cur_p, sizeof(cur_p))) {
            const bool f_ok = (std::memcmp(cur_f, kOrigFlat, sizeof(cur_f)) == 0) ||
                              (std::memcmp(cur_f, kPatch100k, sizeof(cur_f)) == 0);
            const bool p_ok = (std::memcmp(cur_p, kOrigPct, sizeof(cur_p)) == 0) ||
                              (std::memcmp(cur_p, kPatch100k, sizeof(cur_p)) == 0);
            if (f_ok && p_ok) {
                if (cli.WriteTextPatch(mod_base + ro.rva_part_break_flat, kPatch100k, sizeof(kPatch100k)) &&
                    cli.WriteTextPatch(mod_base + ro.rva_part_break_pct,  kPatch100k, sizeof(kPatch100k))) {
                    st.dirty_part_patch = true;
                }
            }
        }
    } else if (!cfg.cbt_inst_part_break && st.dirty_part_patch) {
        st.RestorePartBreakPatch(cli, ro);
    }

    // 2a. HP Multiplier (1x..1000x MaxHealth + live HP fill)
    if (cfg.cbt_hp_mult) {
        const float hsc = std::clamp(cfg.cbt_hp_scale, 1.0f, 1000.0f);
        const float new_mhp = std::max(100.0f, st.orig_max_hp) * hsc;
        cli.WriteRaw(abase + ro.idx_max_health * 4ULL, &new_mhp, 4);
        cli.WriteRaw(abase + ro.idx_health * 4ULL, &new_mhp, 4);
        st.dirty_hp = true;
    } else if (st.dirty_hp) {
        cli.WriteRaw(abase + ro.idx_max_health * 4ULL, &st.orig_max_hp, 4);
        cli.WriteRaw(abase + ro.idx_health * 4ULL, &st.orig_max_hp, 4);
        st.dirty_hp = false;
    }

    // 2b. Godmode (Invincible idx[215] + Continuous Full HP Fill)
    if (cfg.cbt_invincible) {
        const float one = 1.0f;
        float cur_mhp = st.orig_max_hp;
        cli.Read<float>(abase + ro.idx_max_health * 4ULL, cur_mhp);
        if (!std::isfinite(cur_mhp) || cur_mhp < 10.0f) cur_mhp = st.orig_max_hp;
        cli.WriteRaw(abase + ro.idx_invincible * 4ULL, &one, 4);
        cli.WriteRaw(abase + ro.idx_health * 4ULL, &cur_mhp, 4);
        st.dirty_invinc = true;
    } else if (st.dirty_invinc) {
        const float zero = 0.0f;
        cli.WriteRaw(abase + ro.idx_invincible * 4ULL, &zero, 4);
        st.dirty_invinc = false;
    }

    // 2. 100% Affinity (Crit)
    if (cfg.cbt_crit_100) {
        const float aff100 = 10000.0f;
        const float crit_dmg = std::max(st.orig_aff_dmg, 5000.0f);
        cli.WriteRaw(abase + ro.idx_affinity_rate * 4ULL, &aff100, 4);
        cli.WriteRaw(abase + ro.idx_affinity_dmg * 4ULL, &crit_dmg, 4);
        st.dirty_crit = true;
    } else if (st.dirty_crit) {
        cli.WriteRaw(abase + ro.idx_affinity_rate * 4ULL, &st.orig_aff_rate, 4);
        cli.WriteRaw(abase + ro.idx_affinity_dmg * 4ULL, &st.orig_aff_dmg, 4);
        st.dirty_crit = false;
    }

    // 3. Defense Multiplier
    if (cfg.cbt_def_mult) {
        const float sc = std::clamp(cfg.cbt_def_scale, 1.0f, 20.0f);
        const float new_def = std::max(10.0f, st.orig_def) * sc;
        const float res_pct = std::min(9500.0f, (sc - 1.0f) * 800.0f);
        cli.WriteRaw(abase + ro.idx_defence * 4ULL, &new_def, 4);
        cli.WriteRaw(abase + ro.idx_dmg_res_pct * 4ULL, &res_pct, 4);
        st.dirty_def = true;
    } else if (st.dirty_def) {
        cli.WriteRaw(abase + ro.idx_defence * 4ULL, &st.orig_def, 4);
        cli.WriteRaw(abase + ro.idx_dmg_res_pct * 4ULL, &st.orig_dmg_res_pct, 4);
        st.dirty_def = false;
    }

    // 4. Infinite Stamina / Glider / Pet / Satiation
    if (cfg.cbt_inf_stamina) {
        float smax = 100.0f, gmax = 50.0f, satmax = 100.0f;
        cli.Read<float>(abase + ro.idx_stamina_max * 4ULL, smax);
        cli.Read<float>(abase + ro.idx_glider_max * 4ULL, gmax);
        cli.Read<float>(abase + ro.idx_satiation_max * 4ULL, satmax);
        if (!std::isfinite(smax) || smax < 10.0f) smax = 100.0f;
        if (!std::isfinite(gmax) || gmax < 10.0f) gmax = 50.0f;
        if (!std::isfinite(satmax) || satmax < 10.0f) satmax = 100.0f;
        const float pmax = 100.0f;
        cli.WriteRaw(abase + ro.idx_stamina * 4ULL, &smax, 4);
        cli.WriteRaw(abase + ro.idx_glider_en * 4ULL, &gmax, 4);
        cli.WriteRaw(abase + ro.idx_pet_stamina * 4ULL, &pmax, 4);
        cli.WriteRaw(abase + ro.idx_satiation * 4ULL, &satmax, 4);
    }

    // 5. Infinite Weapon & Combine/Ultimate Gauges (fixed BowEnergy=100 + RSSSEnergy=10000!)
    if (cfg.cbt_inf_gauge) {
        float cmax = 100.0f, rmax = 10000.0f;
        cli.Read<float>(abase + ro.idx_combine_max * 4ULL, cmax);
        cli.Read<float>(abase + ro.idx_rsss_max * 4ULL, rmax);
        if (!std::isfinite(cmax) || cmax < 10.0f) cmax = 100.0f;
        if (!std::isfinite(rmax) || rmax < 100.0f) rmax = 10000.0f;
        const float bow_full = 100.0f, hbg8 = 8.0f;
        cli.WriteRaw(abase + ro.idx_combine_en * 4ULL, &cmax, 4);
        cli.WriteRaw(abase + ro.idx_rsss_energy * 4ULL, &rmax, 4);
        cli.WriteRaw(abase + ro.idx_bow_en * 4ULL, &bow_full, 4);
        cli.WriteRaw(abase + ro.idx_hbg_bullet * 4ULL, &hbg8, 4);
    }

    // 6. Hunter Speed + Fast Gather Anim Skip (3.5x ONLY while standing still at loot, 1.0x..1.8x while moving)
    if (fast_gather_pulse || cfg.cbt_hunter_speed) {
        const float sp = fast_gather_pulse ? 3.5f : std::clamp(cfg.cbt_hunter_speed_val, 1.0f, 1.8f);
        float cur_td = 1.0f;
        if (!st.dirty_speed || std::fabs(sp - st.last_written_spd) > 0.005f ||
            (cli.Read<float>(local_pawn + ro.actor_time_dilation, cur_td) && std::fabs(cur_td - sp) > 0.02f)) {
            cli.WriteRaw(local_pawn + ro.actor_time_dilation, &sp, 4);
            st.last_written_spd = sp;
        }
        st.dirty_speed = true;
    } else if (st.dirty_speed) {
        cli.WriteRaw(local_pawn + ro.actor_time_dilation, &st.orig_time_dil, 4);
        st.last_written_spd = st.orig_time_dil;
        st.dirty_speed = false;
    }

    // 7. Zero Bag Weight
    if (cfg.cbt_zero_weight && IsValidPtr(st.bound_surv)) {
        const float z = 0.0f;
        cli.WriteRaw(st.bound_surv + ro.survival_curr_weight, &z, 4);
    }

    // 8. Monster Weakspot / Fast Part-Break, Monster Slow & Zero Monster Attack
    if (cfg.cbt_weakspot || cfg.cbt_inst_part_break || cfg.cbt_mon_slow || cfg.cbt_zero_mon_atk || cfg.cbt_mob_one_hp || cfg.cbt_boss_exhaust) {
        // Prune despawned/GC'd monsters from cache so we never touch freed heap memory
        for (auto it = st.mon_cache.begin(); it != st.mon_cache.end(); ) {
            if (std::find(monster_ptrs.begin(), monster_ptrs.end(), it->first) == monster_ptrs.end())
                it = st.mon_cache.erase(it);
            else ++it;
        }
        for (uint64_t mp : monster_ptrs) {
            if (!IsValidPtr(mp)) continue;
            uint64_t mcls = 0;
            if (!cli.Read<uint64_t>(mp + ro.uobj_cls, mcls) || !IsValidPtr(mcls)) continue;
            mcls = byte_mem::Client::UntagUserPtr(mcls);
            auto& mv = st.mon_cache[mp];
            if (mv.cls_ptr == 0) mv.cls_ptr = mcls;
            else if (mv.cls_ptr != mcls) { mv = MonsterVanilla{}; mv.cls_ptr = mcls; }
            if (cfg.cbt_weakspot || cfg.cbt_inst_part_break) {
                if (cfg.cbt_weakspot && !mv.has_phys) {
                    uint64_t ma = 0;
                    if (cli.Read<uint64_t>(mp + ro.mon_attr_comp, ma) && IsValidPtr(ma)) {
                        mv.attr_comp = byte_mem::Client::UntagUserPtr(ma);
                        if (cli.Read<float>(mv.attr_comp + ro.attr_coll_off + ro.idx_phys_dmg_ratio * 4ULL, mv.orig_phys) &&
                            std::isfinite(mv.orig_phys) && mv.orig_phys > 0.01f) {
                            mv.has_phys = true;
                        }
                    }
                }
                if (!mv.has_break) {
                    uint64_t mb = 0;
                    if (cli.Read<uint64_t>(mp + ro.mon_break_comp, mb) && IsValidPtr(mb)) {
                        mv.break_comp = byte_mem::Client::UntagUserPtr(mb);
                        if (cli.Read<float>(mv.break_comp + ro.break_bonus, mv.orig_break) &&
                            std::isfinite(mv.orig_break) && mv.orig_break > 0.01f) {
                            mv.has_break = true;
                        }
                    }
                }
                const float ws = std::clamp(cfg.cbt_weakspot_scale, 1.0f, 10.0f);
                if (cfg.cbt_weakspot && mv.has_phys) {
                    const float np = mv.orig_phys * ws;
                    cli.WriteRaw(mv.attr_comp + ro.attr_coll_off + ro.idx_phys_dmg_ratio * 4ULL, &np, 4);
                    mv.dirty_weak = true;
                }
                if (mv.has_break) {
                    const float nb = cfg.cbt_inst_part_break ? 10000.0f : (mv.orig_break * ws);
                    cli.WriteRaw(mv.break_comp + ro.break_bonus, &nb, 4);
                    mv.dirty_weak = true;
                }
            } else if (mv.dirty_weak) {
                if (mv.has_phys && IsValidPtr(mv.attr_comp))
                    cli.WriteRaw(mv.attr_comp + ro.attr_coll_off + ro.idx_phys_dmg_ratio * 4ULL, &mv.orig_phys, 4);
                if (mv.has_break && IsValidPtr(mv.break_comp))
                    cli.WriteRaw(mv.break_comp + ro.break_bonus, &mv.orig_break, 4);
                mv.dirty_weak = false;
            }
            if (cfg.cbt_mon_slow) {
                if (!mv.has_move) {
                    uint64_t adl = 0;
                    if (cli.Read<uint64_t>(mp + ro.mon_adl_comp, adl) && IsValidPtr(adl)) {
                        mv.adl_comp = byte_mem::Client::UntagUserPtr(adl);
                        if (cli.Read<double>(mv.adl_comp + ro.adl_move_mult, mv.orig_move) &&
                            std::isfinite(mv.orig_move) && mv.orig_move >= 0.1 && mv.orig_move <= 5.0) {
                            mv.has_move = true;
                        }
                    }
                }
                if (!mv.has_atks && mv.has_move) {
                    if (cli.Read<double>(mp + ro.mon_atk_speed, mv.orig_atks) &&
                        std::isfinite(mv.orig_atks) && mv.orig_atks >= 0.1 && mv.orig_atks <= 5.0) {
                        mv.has_atks = true;
                    }
                }
                const double sl = static_cast<double>(std::clamp(cfg.cbt_mon_slow_val, 0.20f, 1.0f));
                if (mv.has_move) {
                    const double nm = mv.orig_move * sl;
                    cli.WriteRaw(mv.adl_comp + ro.adl_move_mult, &nm, 8);
                    mv.dirty_slow = true;
                }
                if (mv.has_atks) {
                    const double na = mv.orig_atks * sl;
                    cli.WriteRaw(mp + ro.mon_atk_speed, &na, 8);
                    mv.dirty_slow = true;
                }
            } else if (mv.dirty_slow) {
                if (mv.has_move && IsValidPtr(mv.adl_comp))
                    cli.WriteRaw(mv.adl_comp + ro.adl_move_mult, &mv.orig_move, 8);
                if (mv.has_atks)
                    cli.WriteRaw(mp + ro.mon_atk_speed, &mv.orig_atks, 8);
                mv.dirty_slow = false;
            }
            if (cfg.cbt_zero_mon_atk) {
                if (!IsValidPtr(mv.attr_comp)) {
                    uint64_t ma = 0;
                    if (cli.Read<uint64_t>(mp + ro.mon_attr_comp, ma) && IsValidPtr(ma))
                        mv.attr_comp = byte_mem::Client::UntagUserPtr(ma);
                }
                if (IsValidPtr(mv.attr_comp)) {
                    if (!mv.has_matk) {
                        if (cli.Read<float>(mv.attr_comp + ro.attr_coll_off + ro.idx_attack * 4ULL, mv.orig_matk) &&
                            std::isfinite(mv.orig_matk) && mv.orig_matk > 0.1f) {
                            mv.has_matk = true;
                        }
                    }
                    if (mv.has_matk) {
                        const float z_atk = 0.0f;
                        cli.WriteRaw(mv.attr_comp + ro.attr_coll_off + ro.idx_attack * 4ULL, &z_atk, 4);
                        mv.dirty_matk = true;
                    }
                }
            } else if (mv.dirty_matk) {
                if (mv.has_matk && IsValidPtr(mv.attr_comp))
                    cli.WriteRaw(mv.attr_comp + ro.attr_coll_off + ro.idx_attack * 4ULL, &mv.orig_matk, 4);
                mv.dirty_matk = false;
            }
            if (cfg.cbt_mob_one_hp) {
                if (!IsValidPtr(mv.attr_comp)) {
                    uint64_t ma = 0;
                    if (cli.Read<uint64_t>(mp + ro.mon_attr_comp, ma) && IsValidPtr(ma))
                        mv.attr_comp = byte_mem::Client::UntagUserPtr(ma);
                }
                if (IsValidPtr(mv.attr_comp)) {
                    if (!mv.has_mhp) {
                        if (cli.Read<float>(mv.attr_comp + ro.attr_coll_off + ro.idx_max_health * 4ULL, mv.orig_mhp) &&
                            std::isfinite(mv.orig_mhp) && mv.orig_mhp > 2.0f) {
                            mv.has_mhp = true;
                        }
                    }
                    if (mv.has_mhp) {
                        const float one_hp = 1.0f;
                        cli.WriteRaw(mv.attr_comp + ro.attr_coll_off + ro.idx_health * 4ULL, &one_hp, 4);
                        mv.dirty_mhp = true;
                    }
                }
            } else if (mv.dirty_mhp) {
                if (mv.has_mhp && IsValidPtr(mv.attr_comp))
                    cli.WriteRaw(mv.attr_comp + ro.attr_coll_off + ro.idx_max_health * 4ULL, &mv.orig_mhp, 4);
                mv.dirty_mhp = false;
            }
            if (cfg.cbt_boss_exhaust) {
                if (!IsValidPtr(mv.attr_comp)) {
                    uint64_t ma = 0;
                    if (cli.Read<uint64_t>(mp + ro.mon_attr_comp, ma) && IsValidPtr(ma))
                        mv.attr_comp = byte_mem::Client::UntagUserPtr(ma);
                }
                if (IsValidPtr(mv.attr_comp)) {
                    const float z = 0.0f;
                    cli.WriteRaw(mv.attr_comp + ro.attr_coll_off + ro.idx_cur_mon_stam * 4ULL, &z, 4);
                    cli.WriteRaw(mv.attr_comp + ro.attr_coll_off + ro.idx_cur_rage * 4ULL, &z, 4);
                }
            }
        }
    } else if (!st.mon_cache.empty()) {
        for (auto& kv : st.mon_cache) {
            auto& mv = kv.second;
            if (mv.dirty_weak) {
                if (mv.has_phys && IsValidPtr(mv.attr_comp))
                    cli.WriteRaw(mv.attr_comp + ro.attr_coll_off + ro.idx_phys_dmg_ratio * 4ULL, &mv.orig_phys, 4);
                if (mv.has_break && IsValidPtr(mv.break_comp))
                    cli.WriteRaw(mv.break_comp + ro.break_bonus, &mv.orig_break, 4);
                mv.dirty_weak = false;
            }
            if (mv.dirty_slow) {
                if (mv.has_move && IsValidPtr(mv.adl_comp))
                    cli.WriteRaw(mv.adl_comp + ro.adl_move_mult, &mv.orig_move, 8);
                if (mv.has_atks && IsValidPtr(kv.first))
                    cli.WriteRaw(kv.first + ro.mon_atk_speed, &mv.orig_atks, 8);
                mv.dirty_slow = false;
            }
            if (mv.dirty_matk) {
                if (mv.has_matk && IsValidPtr(mv.attr_comp))
                    cli.WriteRaw(mv.attr_comp + ro.attr_coll_off + ro.idx_attack * 4ULL, &mv.orig_matk, 4);
                mv.dirty_matk = false;
            }
            if (mv.dirty_mhp) {
                if (mv.has_mhp && IsValidPtr(mv.attr_comp))
                    cli.WriteRaw(mv.attr_comp + ro.attr_coll_off + ro.idx_max_health * 4ULL, &mv.orig_mhp, 4);
                mv.dirty_mhp = false;
            }
        }
        st.mon_cache.clear();
    }

    st.diag = ds_tag;
}

// =========================================================================
// Kernel Reader Thread (~60-100Hz; 0% BG idle when All OFF)
// =========================================================================
static void DumpReflectedProps(FILE* f, const byte_mem::Client& cli, CachedFNamePool& fn,
                               const RuntimeMhoOffsets& ro, const char* tag, uint64_t obj, int max_hops = 5) {
    if (!IsValidPtr(obj)) return;
    obj = byte_mem::Client::UntagUserPtr(obj);
    uint64_t cls = 0;
    if (!cli.Read<uint64_t>(obj + ro.uobj_cls, cls) || !IsValidPtr(cls)) return;
    cls = byte_mem::Client::UntagUserPtr(cls);
    uint32_t cfi = 0; std::string cnm;
    if (cli.Read<uint32_t>(cls + ro.uobj_name, cfi)) cnm = fn.Get(cli, cfi);
    std::fprintf(f, "  [%s] obj=0x%llx cls=%s\n", tag, static_cast<unsigned long long>(obj), cnm.c_str());

    uint64_t cur_s = cls;
    int shown = 0;
    for (int hop = 0; hop < max_hops && IsValidPtr(cur_s) && shown < 55; ++hop) {
        uint32_t sfi = 0; std::string snm;
        if (cli.Read<uint32_t>(cur_s + ro.uobj_name, sfi)) snm = fn.Get(cli, sfi);
        if (snm == "Object" || snm == "Actor" || snm == "ActorComponent" || snm.empty()) break;
        uint64_t prop = 0;
        if (cli.Read<uint64_t>(cur_s + mho::kUStructChildProperties, prop)) {
            int guard = 0;
            while (IsValidPtr(prop) && guard++ < 120 && shown < 55) {
                prop = byte_mem::Client::UntagUserPtr(prop);
                uint32_t pfi = 0, poff = 0;
                uint64_t pcls = 0, pnext = 0;
                cli.Read<uint64_t>(prop + mho::kFFieldClass, pcls);
                cli.Read<uint64_t>(prop + mho::kFFieldNext, pnext);
                cli.Read<uint32_t>(prop + mho::kFFieldName, pfi);
                cli.Read<uint32_t>(prop + mho::kFPropOffset, poff);
                std::string pnm = fn.Get(cli, pfi);
                std::string tnm;
                if (IsValidPtr(pcls)) {
                    uint32_t tfi = 0;
                    if (cli.Read<uint32_t>(byte_mem::Client::UntagUserPtr(pcls), tfi)) tnm = fn.Get(cli, tfi);
                }
                if (!pnm.empty() && poff < 0x4000U) {
                    if (tnm.find("Float") != std::string::npos) {
                        float v = 0; cli.Read<float>(obj + poff, v);
                        std::fprintf(f, "    +0x%04X %-34s (f32)=%.3f\n", poff, pnm.c_str(), v);
                        shown++;
                    } else if (tnm.find("Double") != std::string::npos) {
                        double v = 0; cli.Read<double>(obj + poff, v);
                        std::fprintf(f, "    +0x%04X %-34s (f64)=%.3f\n", poff, pnm.c_str(), v);
                        shown++;
                    } else if (tnm.find("Int") != std::string::npos) {
                        int32_t v = 0; cli.Read<int32_t>(obj + poff, v);
                        std::fprintf(f, "    +0x%04X %-34s (i32)=%d\n", poff, pnm.c_str(), v);
                        shown++;
                    } else if (tnm.find("Object") != std::string::npos) {
                        uint64_t pv = 0; cli.Read<uint64_t>(obj + poff, pv);
                        pv = byte_mem::Client::UntagUserPtr(pv);
                        std::string pcnm;
                        if (IsValidPtr(pv)) {
                            uint64_t pc2 = 0; uint32_t pfi2 = 0;
                            if (cli.Read<uint64_t>(pv + ro.uobj_cls, pc2) && IsValidPtr(pc2) &&
                                cli.Read<uint32_t>(byte_mem::Client::UntagUserPtr(pc2) + ro.uobj_name, pfi2))
                                pcnm = fn.Get(cli, pfi2);
                        }
                        if (!pcnm.empty()) {
                            std::fprintf(f, "    +0x%04X %-34s (ptr)=0x%llx (%s)\n", poff, pnm.c_str(),
                                         static_cast<unsigned long long>(pv), pcnm.c_str());
                            shown++;
                        }
                    } else if (tnm.find("Array") != std::string::npos || tnm.find("Map") != std::string::npos) {
                        struct { uint64_t d; int32_t c; int32_t m; } ar{};
                        cli.Read(obj + poff, ar);
                        std::fprintf(f, "    +0x%04X %-34s (%s) d=0x%llx cnt=%d max=%d\n", poff, pnm.c_str(),
                                     tnm.c_str(), static_cast<unsigned long long>(byte_mem::Client::UntagUserPtr(ar.d)), ar.c, ar.m);
                        shown++;
                    } else if (tnm.find("Struct") != std::string::npos) {
                        std::fprintf(f, "    +0x%04X %-34s (struct)\n", poff, pnm.c_str());
                        shown++;
                    }
                }
                prop = pnext;
            }
        }
        uint64_t sup = 0;
        if (!cli.Read<uint64_t>(cur_s + ro.ref_super, sup)) break;
        cur_s = byte_mem::Client::UntagUserPtr(sup);
    }
}

static void DumpArmFunc(FILE* f, const byte_mem::Client& cli, uint64_t mod_base,
                        const char* name, uint64_t rva) {
    if (!mod_base || !rva || !cli.HasTextPatch()) return;
    uint32_t ins[64] = {};
    if (!cli.ReadTextPatch(mod_base + rva, ins, sizeof(ins))) {
        std::fprintf(f, "  [%s @ 0x%llX] read_err\n", name, static_cast<unsigned long long>(rva));
        return;
    }
    std::fprintf(f, "  [%s @ 0x%llX]:\n   ", name, static_cast<unsigned long long>(rva));
    uint64_t inner_rva = 0;
    for (int i = 0; i < 64; ++i) {
        if (i < 16) {
            std::fprintf(f, " %08X", ins[i]);
            if ((i & 7) == 7 && i < 15) std::fprintf(f, "\n   ");
        }
        const uint32_t w = ins[i];
        if ((w & 0xFC000000U) == 0x94000000U || (w & 0xFC000000U) == 0x14000000U) {
            int32_t imm26 = static_cast<int32_t>(w & 0x03FFFFFFU);
            if (imm26 & 0x02000000) imm26 |= ~0x03FFFFFF;
            const int64_t tgt = static_cast<int64_t>(rva) + static_cast<int64_t>(i) * 4 + static_cast<int64_t>(imm26) * 4;
            if (tgt > 0x08000000LL && tgt < 0x14000000LL && tgt != 0x0BFC1AD8LL) inner_rva = static_cast<uint64_t>(tgt);
        }
        if (w == 0xD65F03C0U && i >= 2) break;
    }
    std::fprintf(f, "\n");
    if (inner_rva && inner_rva != rva) {
        uint32_t iins[48] = {};
        if (cli.ReadTextPatch(mod_base + inner_rva, iins, sizeof(iins))) {
            std::fprintf(f, "    -> inner @ 0x%llX:\n     ", static_cast<unsigned long long>(inner_rva));
            for (int i = 0; i < 48; ++i) {
                std::fprintf(f, " %08X", iins[i]);
                if ((i & 7) == 7 && i < 47) std::fprintf(f, "\n     ");
                if (iins[i] == 0xD65F03C0U && i >= 4) break;
            }
            std::fprintf(f, "\n");
        }
    }
}

static void DumpDiagLog(const byte_mem::Client& cli, CachedFNamePool& fnames,
                        const WorldSnapshot& ws, const RuntimeMhoOffsets& ro) {
    auto write_to = [&](const std::string& path) -> bool {
        FILE* f = std::fopen(path.c_str(), "wb");
        if (!f) return false;
        std::fprintf(f, "=== Runtime Diag (UE5.5 v2.2) ===\n");
        std::fprintf(f, "PID=%d Map=%s INI=%d GW=%s Cam=%d FOV=%.1f Cbt=%s\n",
                     ws.pid, ws.map_name.c_str(), ro.loaded_ini ? 1 : 0, ws.gw_diag.c_str(),
                     ws.cam.valid ? 1 : 0, ws.cam.fov, ws.cbt_diag.c_str());
        std::fprintf(f, "Local: Pos=(%.1f,%.1f,%.1f) HP=%.0f/%.0f Stam=%.0f BaseAtk=%.1f CurAtk=%.1f Def=%.1f\n",
                     ws.local_pos.x, ws.local_pos.y, ws.local_pos.z,
                     ws.local_hp, ws.local_max_hp, ws.local_stam, ws.local_base_atk, ws.local_atk, ws.local_def);
        std::fprintf(f, "Filter: BossOnly=%d | Drops: bossOnly=%d dead=%d dist=%d root=%d\n", ws.cfg_boss_only ? 1 : 0, ws.drop_boss_only, ws.drop_dead, ws.drop_dist, ws.drop_root);
        std::fprintf(f, "Counts: Levels=%d/%d Total=%d Boss=%d Small=%d Loot=%d\n",
                     ws.levels_scanned, ws.levels_total, ws.total_actors, ws.count_boss, ws.count_small, ws.count_loot);
        if (!ws.nearby_actors_diag.empty()) {
            std::fprintf(f, "Nearby Actors <=35m (%zu):\n", ws.nearby_actors_diag.size());
            for (const auto& s : ws.nearby_actors_diag) std::fprintf(f, "  %s\n", s.c_str());
        }
        for (const auto& e : ws.entities) {
            if (e.kind == ENT_BOSS || e.kind == ENT_SMALL_MON) {
                std::fprintf(f, "  [%s] %-18s %5.1fm HP=%.0f/%.0f Rage=%.2f/%.2f Stam=%.0f/%.0f Parts=%d\n",
                             e.kind == ENT_BOSS ? "BOSS" : "SMAL", e.label.c_str(), e.dist_m,
                             e.hp, e.max_hp, e.rage, e.max_rage, e.stamina, e.max_stamina, e.broken_parts);
            }
        }
        // --- DEEP COMBAT & PART-BREAK PROBE (100% RO) ---
        std::fprintf(f, "\n=== Combat & PartBreak Probe ===\n");
        if (IsValidPtr(ws.local_pawn)) {
            uint64_t lattr = 0, latk = 0;
            cli.Read<uint64_t>(ws.local_pawn + ro.char_attr_comp, lattr);
            cli.Read<uint64_t>(ws.local_pawn + ro.char_atk_comp, latk);
            lattr = byte_mem::Client::UntagUserPtr(lattr);
            latk  = byte_mem::Client::UntagUserPtr(latk);
            std::fprintf(f, "Player pawn=0x%llx Attr=0x%llx AtkComp=0x%llx\n",
                         static_cast<unsigned long long>(ws.local_pawn),
                         static_cast<unsigned long long>(lattr),
                         static_cast<unsigned long long>(latk));
            if (IsValidPtr(latk)) {
                float ec[4] = {}; double ai_m = 0.0;
                cli.ReadRaw(latk + ro.atk_eff_thr_off, ec, sizeof(ec));
                cli.Read<double>(latk + ro.atk_eff_thr_off + 0x60ULL, ai_m);
                std::fprintf(f, "  AtkComp+0x250: Thr=%.1f Floor=%.1f EleThr=%.1f EleFloor=%.1f AiMult=%.3f\n",
                             ec[0], ec[1], ec[2], ec[3], ai_m);
            }
            if (IsValidPtr(lattr)) {
                float snap_f[256] = {};
                if (cli.ReadRaw(lattr + 0x03F0ULL, snap_f, sizeof(snap_f))) {
                    std::fprintf(f, "  CombatSnapshot(+0x03F0) non-zero:");
                    int n = 0;
                    for (int i = 0; i < 256 && n < 24; ++i) {
                        if (std::isfinite(snap_f[i]) && std::fabs(snap_f[i]) > 0.001f && std::fabs(snap_f[i]) < 1e7f) {
                            std::fprintf(f, " [%d]=%.1f", i, snap_f[i]);
                            n++;
                        }
                    }
                    std::fprintf(f, "\n");
                }
            }
        }
        if (IsValidPtr(ws.pet_actor)) {
            uint64_t pattr = 0;
            if (cli.Read<uint64_t>(ws.pet_actor + 0x1520ULL, pattr) && IsValidPtr(pattr)) {
                pattr = byte_mem::Client::UntagUserPtr(pattr);
                float patk = 0, psnap[8] = {};
                cli.Read<float>(pattr + ro.attr_coll_off + ro.idx_attack * 4ULL, patk);
                cli.ReadRaw(pattr + ro.attr_snap_off, psnap, sizeof(psnap));
                std::fprintf(f, "Pet Attr=0x%llx CollAtk=%.1f Snap[1..3]=(%.1f,%.1f,%.1f)\n",
                             static_cast<unsigned long long>(pattr), patk, psnap[1], psnap[2], psnap[3]);
            }
        }
        if (IsValidPtr(ws.sample_mon)) {
            std::fprintf(f, "SampleMon=0x%llx (%s)\n", static_cast<unsigned long long>(ws.sample_mon), ws.sample_mon_cls.c_str());
            uint64_t mbp = 0, msv = 0;
            cli.Read<uint64_t>(ws.sample_mon + ro.mon_break_comp, mbp);
            cli.Read<uint64_t>(ws.sample_mon + ro.mon_state_view, msv);
            if (IsValidPtr(mbp)) DumpReflectedProps(f, cli, fnames, ro, "MON_BREAK_COMP", mbp, 4);
            if (IsValidPtr(msv)) DumpReflectedProps(f, cli, fnames, ro, "MON_STATE_VIEW", msv, 3);
        }
        if (ws.mod_base != 0) {
            std::fprintf(f, "CodeProbe (mod=0x%llx):\n", static_cast<unsigned long long>(ws.mod_base));
            DumpArmFunc(f, cli, ws.mod_base, "F0_ExecDmg",   0x0CD3C484ULL);
            DumpArmFunc(f, cli, ws.mod_base, "F1_EffAtk",    0x0D4B41A4ULL);
            DumpArmFunc(f, cli, ws.mod_base, "F2_MotionVal", 0x0D073368ULL);
            DumpArmFunc(f, cli, ws.mod_base, "F3_CbtScale",  0x0D07A9CCULL);
            DumpArmFunc(f, cli, ws.mod_base, "F4_CalcPart",  0x0C489FD8ULL);
            DumpArmFunc(f, cli, ws.mod_base, "F5_TakeDmg",   0x111D1418ULL);
            DumpArmFunc(f, cli, ws.mod_base, "F6_PBFlat",    ro.rva_part_break_flat);
            DumpArmFunc(f, cli, ws.mod_base, "F7_PBPct",     ro.rva_part_break_pct);
        }
        if (!ws.sample_classes.empty()) {
            std::fprintf(f, "\nTop Actor Classes (across %d levels):\n", ws.levels_scanned);
            for (const auto& sc : ws.sample_classes) {
                std::fprintf(f, "  %4dx  %s\n", sc.second, sc.first.c_str());
            }
        }
        std::fclose(f);
        return true;
    };
    const bool ok1 = write_to(PathDebugDump());
    const std::string sd_diag = DC_STR("/sdcard/Download/mho_diag.txt");
    write_to(sd_diag);
    SetToast(ok1 ? "Saved mho_diag.txt" : "Diag write failed");
}

static void ReaderThreadMain() {
    prctl(PR_SET_NAME, "Binder:3", 0, 0, 0);
    byte_mem::Client cli;
    if (!cli.Open(g_eng.dev_path)) {
        const std::string fb = DC_STR("/dev/diag_ipc0");
        if (!cli.Open(fb)) {
            WorldSnapshot err{};
            err.map_name = "No Driver"; err.gw_diag = "NO_DRV";
            { std::lock_guard<std::mutex> lk(g_eng.snap_mtx); g_eng.snap = std::move(err); }
            SetToast("Driver missing — load kernel module", 4000);
            return;
        }
    }
    g_eng.hook_sealed.store(cli.IsSealed(), std::memory_order_relaxed);
    {
        int dfd = cli.DupFd();
        if (dfd >= 0) {
            int prev = g_eng.shared_drv_fd.exchange(dfd, std::memory_order_acq_rel);
            if (prev >= 0) ::close(prev);
        }
    }

    RuntimeMhoOffsets ro = LoadRuntimeOffsets();
    if (ro.loaded_ini) SetToast("Profile loaded");

    int32_t cached_pid = -1;
    uint64_t cached_base = 0, cached_gworld = 0, cached_cam_mgr = 0;
    CachedFNamePool fnames;
    std::unordered_map<uint64_t, CachedClassInfo> class_cache;
    CombatLabState cbt_st{};
    std::unordered_map<uint64_t, RootTransformSlots> root_slots;
    struct GrabOrig { uint64_t cls = 0; uint64_t root = 0; Vec3d pos{}; };
    std::unordered_map<uint64_t, GrabOrig> grab_cache;
    std::unordered_set<uint64_t> tp_visited;
    uint64_t tp_cur_actor = 0;
    auto tp_cur_since = std::chrono::steady_clock::now();
    bool has_saved_pos = false;
    Vec3d saved_pos{};
    int tp_burst_ticks = 0;
    Vec3d tp_burst_dst{};
    auto last_open_tap_tp = std::chrono::steady_clock::now() - std::chrono::seconds(5);
    bool was_tp_enabled = false;
    bool has_prev_lpos = false;
    Vec3d prev_lpos{};
    int auto_open_burst_used = 0;
    Vec3d last_open_spot{};
    bool has_open_spot = false;
    std::unordered_set<uint64_t> seen_close_loot;
    bool was_idle = false;
    auto last_pid_tp = std::chrono::steady_clock::now() - std::chrono::seconds(5);
    auto last_telem_tp = std::chrono::steady_clock::now() - std::chrono::seconds(5);

    std::vector<uint64_t> raw_ptrs, aptrs, cls_ptrs, mon_ptrs;
    raw_ptrs.reserve(1024); aptrs.reserve(1024); cls_ptrs.reserve(1024); mon_ptrs.reserve(32);

    while (g_eng.running.load(std::memory_order_relaxed)) {
        const auto loop_start = std::chrono::steady_clock::now();
        OverlayConfig cfg;
        { std::lock_guard<std::mutex> lk(g_eng.cfg_mtx); cfg = g_eng.cfg; }
        g_eng.streamproof_flag.store(cfg.streamproof, std::memory_order_relaxed);
        g_eng.touch_rot_override.store(cfg.touch_rot_override, std::memory_order_relaxed);

        if (g_eng.seal_hook_req.exchange(false, std::memory_order_acq_rel)) {
            if (cli.SealHandshake()) { g_eng.hook_sealed.store(true); SetToast("Kernel hook sealed"); }
            else SetToast("Seal unsupported");
        }
        if (g_eng.reload_ini_req.exchange(false, std::memory_order_acq_rel)) {
            ro = LoadRuntimeOffsets();
            cached_gworld = 0; cached_cam_mgr = 0;
            fnames.Reset(cached_base, ro);
            class_cache.clear();
            SetToast(ro.loaded_ini ? "Reloaded profile" : "Using built-in offsets");
        }

        const bool want_loot = cfg.loot_treasures || cfg.loot_flora || cfg.loot_endemic || cfg.loot_world ||
                               cfg.loot_auto_grab || cfg.loot_fast_gather || cfg.loot_auto_open ||
                               (cfg.tp_enabled && cfg.tp_mode != 0) ||
                               (cfg.radar_enabled && cfg.radar_show_loot);
        const bool want_cbt = cfg.cbt_dmg_mult || cfg.cbt_inst_part_break || cfg.cbt_mob_one_hp ||
                              cfg.cbt_crit_100 || cfg.cbt_weakspot || cfg.cbt_hp_mult ||
                              cfg.cbt_invincible || cfg.cbt_def_mult || cfg.cbt_inf_stamina || cfg.cbt_inf_gauge ||
                              cfg.cbt_hunter_speed || cfg.cbt_mon_slow || cfg.cbt_zero_mon_atk || cfg.cbt_zero_weight ||
                              cfg.cbt_mob_magnet || cfg.cbt_boss_exhaust;
        const bool want_read = cfg.esp_enabled || cfg.radar_enabled || want_loot || want_cbt ||
                               cfg.tp_enabled || (tp_burst_ticks > 0) || !grab_cache.empty() ||
                               cbt_st.has_orig || cbt_st.dirty_part_patch || g_eng.dump_debug_req.load(std::memory_order_relaxed) ||
                               (g_eng.tp_target_req.load(std::memory_order_relaxed) != 0);
        const bool want_telem = cfg.menu_open && (cfg.active_page == 0 || cfg.active_page == 3);

        if (!want_read && !want_telem) {
            if (!was_idle) {
                was_idle = true;
                WorldSnapshot empty{};
                empty.pid = cached_pid; empty.map_name = "Idle (All OFF)"; empty.gw_diag = "IDLE";
                { std::lock_guard<std::mutex> lk(g_eng.snap_mtx); g_eng.snap = std::move(empty); }
            }
            for (int sl = 0; sl < 10 && g_eng.running.load(std::memory_order_relaxed); ++sl) {
                if (g_eng.cfg_dirty.exchange(false, std::memory_order_acq_rel) ||
                    g_eng.dump_debug_req.load() || g_eng.reload_ini_req.load()) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(15));
            }
            continue;
        }
        was_idle = false;
        if (!want_read && want_telem) {
            if (std::chrono::duration_cast<std::chrono::milliseconds>(loop_start - last_telem_tp).count() < 400) {
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
                continue;
            }
            last_telem_tp = loop_start;
        }

        // Throttled PID lookup
        const int64_t pid_age = std::chrono::duration_cast<std::chrono::milliseconds>(loop_start - last_pid_tp).count();
        if ((cached_pid <= 0 || cached_base == 0) ? (pid_age >= 1000) : (pid_age >= 2000)) {
            last_pid_tp = loop_start;
            const std::string pkg = DC_STR("com.garena.game.mho");
            const int32_t pid = byte_mem::Client::FindPidByPackage(pkg.c_str());
            if (pid != cached_pid) {
                if (cbt_st.has_orig) cbt_st.RestoreAll(cli, ro);
                cached_pid = pid; cached_base = 0; cached_gworld = 0; cached_cam_mgr = 0;
                g_eng.live_cam_mgr.store(0ULL, std::memory_order_release);
                fnames.Reset(0, ro); class_cache.clear(); root_slots.clear(); grab_cache.clear(); tp_visited.clear(); seen_close_loot.clear(); auto_open_burst_used = 0; tp_burst_ticks = 0;
            }
            if (cached_pid > 0) {
                cli.SetTargetPid(cached_pid);
                if (cached_base == 0 && ResolveRealModuleBase(cached_pid, cached_base)) {
                    fnames.Reset(cached_base, ro);
                }
            }
        }

        g_eng.live_pid.store(cached_pid, std::memory_order_relaxed);
        g_eng.live_pov_p1.store(ro.cam_pov_primary, std::memory_order_relaxed);
        g_eng.live_pov_p2.store(ro.cam_pov_fallback, std::memory_order_relaxed);
        g_eng.live_lwc_dbl.store(ro.lwc_double, std::memory_order_relaxed);

        WorldSnapshot ws{};
        ws.pid = cached_pid; ws.mod_base = cached_base;

        if (cached_pid > 0 && cached_base != 0) {
            uint64_t gw = 0;
            if (cli.Read<uint64_t>(cached_base + ro.rva_gworld, gw) && IsValidPtr(gw)) {
                gw = byte_mem::Client::UntagUserPtr(gw);
                if (gw != cached_gworld) {
                    if (cbt_st.has_orig) cbt_st.RestoreAll(cli, ro);
                    cached_gworld = gw; cached_cam_mgr = 0; root_slots.clear(); grab_cache.clear(); tp_visited.clear(); seen_close_loot.clear(); auto_open_burst_used = 0; tp_burst_ticks = 0;
                }
                ws.gw_diag = "LIVE";
            } else if (cached_gworld != 0) {
                uint64_t chk = 0;
                if (cli.Read<uint64_t>(cached_gworld + ro.world_persistent_lvl, chk) && IsValidPtr(chk)) {
                    gw = cached_gworld; ws.gw_diag = "CACHE";
                } else {
                    if (cbt_st.has_orig) cbt_st.RestoreAll(cli, ro);
                    cached_gworld = 0; cached_cam_mgr = 0;
                    g_eng.live_cam_mgr.store(0ULL, std::memory_order_release);
                    ws.gw_diag = "EXPIRED";
                }
            }

            if (gw != 0) {
                ws.gworld = gw;
                uint32_t wfi = 0;
                if (cli.Read<uint32_t>(gw + ro.uobj_name, wfi)) {
                    std::string mn = fnames.Get(cli, wfi);
                    if (!mn.empty()) ws.map_name = mn;
                }

                // OwningGameInstance -> LocalPlayers[0] -> PlayerController -> LocalPawn & CamMgr
                uint64_t gi = 0, lpa = 0, lp0 = 0, pc = 0, cm = 0, lpawn = 0;
                if (cli.Read<uint64_t>(gw + ro.world_owning_gi, gi) && IsValidPtr(gi) &&
                    cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(gi) + ro.gi_local_players, lpa) && IsValidPtr(lpa) &&
                    cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(lpa), lp0) && IsValidPtr(lp0) &&
                    cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(lp0) + ro.lp_player_controller, pc) && IsValidPtr(pc)) {
                    pc = byte_mem::Client::UntagUserPtr(pc);
                    if (cli.Read<uint64_t>(pc + ro.pc_ack_pawn, lpawn) && IsValidPtr(lpawn))
                        ws.local_pawn = byte_mem::Client::UntagUserPtr(lpawn);
                    if (cli.Read<uint64_t>(pc + ro.pc_cam_mgr, cm) && IsValidPtr(cm)) {
                        cached_cam_mgr = byte_mem::Client::UntagUserPtr(cm);
                        g_eng.live_cam_mgr.store(cached_cam_mgr, std::memory_order_release);
                    }
                }

                if (cached_cam_mgr != 0) {
                    ReadValidUe5Pov(cli, cached_cam_mgr, ro.cam_pov_primary, ro.lwc_double, ws.cam) ||
                    ReadValidUe5Pov(cli, cached_cam_mgr, ro.cam_pov_fallback, ro.lwc_double, ws.cam);
                }

                // Local position + live Local stats
                if (ws.local_pawn != 0) {
                    uint64_t lroot = 0;
                    if (cli.Read<uint64_t>(ws.local_pawn + ro.actor_root_comp, lroot) &&
                        ReadSceneLoc(cli, lroot, ro.scene_rel_loc, ro.lwc_double, ws.local_pos)) {
                        ws.has_local_pos = true;
                    }
                    uint64_t lattr = 0;
                    if (cli.Read<uint64_t>(ws.local_pawn + ro.char_attr_comp, lattr) && IsValidPtr(lattr)) {
                        const uint64_t ab = byte_mem::Client::UntagUserPtr(lattr) + ro.attr_coll_off;
                        cli.Read<float>(ab + ro.idx_attack * 4ULL, ws.local_atk);
                        cli.Read<float>(ab + ro.idx_defence * 4ULL, ws.local_def);
                        cli.Read<float>(ab + ro.idx_health * 4ULL, ws.local_hp);
                        cli.Read<float>(ab + ro.idx_max_health * 4ULL, ws.local_max_hp);
                        cli.Read<float>(ab + ro.idx_stamina * 4ULL, ws.local_stam);
                    }
                }
                if (!ws.has_local_pos && ws.cam.valid) { ws.local_pos = ws.cam.loc; ws.has_local_pos = true; }

                // World Partition Multi-Level Actors scan (PersistentLevel + UWorld::Levels[0..N])
                mon_ptrs.clear();
                const bool diag_now = g_eng.dump_debug_req.load(std::memory_order_relaxed);
                if (want_read) {
                    std::vector<uint64_t> lvl_list;
                    lvl_list.reserve(64);
                    auto add_lvl = [&](uint64_t lp) {
                        lp = byte_mem::Client::UntagUserPtr(lp);
                        if (!IsValidPtr(lp)) return;
                        if (std::find(lvl_list.begin(), lvl_list.end(), lp) == lvl_list.end()) lvl_list.push_back(lp);
                    };
                    uint64_t plvl = 0;
                    if (cli.Read<uint64_t>(gw + ro.world_persistent_lvl, plvl)) add_lvl(plvl);
                    struct { uint64_t data; int32_t cnt; int32_t mx; } larr{};
                    if (cli.Read(gw + ro.world_levels, larr) && IsValidPtr(larr.data) && larr.cnt > 0 && larr.cnt <= 1024) {
                        ws.levels_total = larr.cnt;
                        const int32_t ln = std::min<int32_t>(larr.cnt, 256);
                        std::vector<uint64_t> lps(static_cast<size_t>(ln), 0ULL);
                        if (cli.ReadRaw(byte_mem::Client::UntagUserPtr(larr.data), lps.data(),
                                        static_cast<uint32_t>(lps.size() * 8U))) {
                            for (uint64_t lp : lps) add_lvl(lp);
                        }
                    }

                    aptrs.clear();
                    std::unordered_set<uint64_t> seen_actors;
                    seen_actors.reserve(1024);
                    ws.levels_scanned = static_cast<int>(lvl_list.size());
                    for (uint64_t lv : lvl_list) {
                        struct { uint64_t data; int32_t cnt; int32_t mx; } arr{};
                        if (!cli.Read(lv + ro.level_actors, arr) || !IsValidPtr(arr.data) || arr.cnt <= 0 || arr.cnt > 32768) continue;
                        ws.total_actors += arr.cnt;
                        const int32_t rn = std::min<int32_t>(arr.cnt, 2048);
                        raw_ptrs.assign(static_cast<size_t>(rn), 0ULL);
                        if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(arr.data), raw_ptrs.data(),
                                         static_cast<uint32_t>(raw_ptrs.size() * 8U))) continue;
                        for (uint64_t p : raw_ptrs) {
                            const uint64_t up = byte_mem::Client::UntagUserPtr(p);
                            if (IsValidPtr(up) && up != ws.local_pawn && seen_actors.insert(up).second) {
                                aptrs.push_back(up);
                                if (aptrs.size() >= 4096U) break;
                            }
                        }
                        if (aptrs.size() >= 4096U) break;
                    }

                    if (!aptrs.empty()) {
                        {
                            cls_ptrs.assign(aptrs.size(), 0ULL);
                            std::vector<byte_batch_item> batch;
                            batch.reserve(BYTE_MAX_BATCH_OPS);
                            for (size_t b0 = 0; b0 < aptrs.size(); b0 += BYTE_MAX_BATCH_OPS) {
                                const size_t bn = std::min<size_t>(BYTE_MAX_BATCH_OPS, aptrs.size() - b0);
                                batch.clear();
                                for (size_t i = 0; i < bn; ++i) {
                                    batch.push_back(byte_batch_item{
                                        aptrs[b0 + i] + ro.uobj_cls,
                                        reinterpret_cast<uint64_t>(&cls_ptrs[b0 + i]), 8U, 0
                                    });
                                }
                                if (cli.BatchRead(batch)) {
                                    for (size_t i = 0; i < bn; ++i) {
                                        cls_ptrs[b0 + i] = (batch[i].status == 0)
                                            ? byte_mem::Client::UntagUserPtr(cls_ptrs[b0 + i]) : 0ULL;
                                    }
                                }
                            }

                            std::unordered_map<std::string, int> diag_cls_cnt;
                            std::vector<EntitySnap> loot_cands;
                            for (size_t i = 0; i < aptrs.size(); ++i) {
                                const uint64_t ap = aptrs[i];
                                const uint64_t cp = cls_ptrs[i];
                                if (!IsValidPtr(cp)) continue;
                                auto cit = class_cache.find(cp);
                                if (cit == class_cache.end()) {
                                    auto info_c = ClassifyMhoClass(cli, fnames, cp, ro);
                                    if (class_cache.size() < 4096U) cit = class_cache.emplace(cp, std::move(info_c)).first;
                                    else continue;
                                }
                                const auto& ci = cit->second;
                                if (diag_now && !ci.raw_name.empty()) {
                                    diag_cls_cnt[ci.raw_name]++;
                                    if (ws.pet_actor == 0 && ci.raw_name.find("HuntingPet") != std::string::npos) {
                                        ws.pet_actor = ap;
                                    }
                                    if (ws.sample_mon == 0 && ci.is_monster) {
                                        ws.sample_mon = ap;
                                        ws.sample_mon_cls = ci.raw_name;
                                    }
                                    if (ws.nearby_actors_diag.size() < 40U) {
                                        uint64_t drt = 0; Vec3d dpos{};
                                        if (cli.Read<uint64_t>(ap + ro.actor_root_comp, drt) &&
                                            ReadSceneLoc(cli, drt, ro.scene_rel_loc, ro.lwc_double, dpos)) {
                                            const double ddx = dpos.x - ws.local_pos.x, ddy = dpos.y - ws.local_pos.y, ddz = dpos.z - ws.local_pos.z;
                                            const float ddm = static_cast<float>(std::sqrt(ddx*ddx + ddy*ddy + ddz*ddz) * 0.01);
                                            if (ddm >= 0.5f && ddm <= 35.0f) {
                                                char nb[128];
                                                std::snprintf(nb, sizeof(nb), "%-34s %5.1fm (mon=%d loot=%d rej=%d)",
                                                              ci.raw_name.c_str(), ddm, ci.is_monster ? 1 : 0, ci.is_loot ? 1 : 0, ci.rejected ? 1 : 0);
                                                ws.nearby_actors_diag.emplace_back(nb);
                                            }
                                        }
                                    }
                                }
                                if (ci.rejected) continue;

                                if (ci.is_monster) {
                                    mon_ptrs.push_back(ap);
                                    if (!cfg.esp_enabled && !cfg.radar_enabled && !cfg.tp_enabled && !cfg.cbt_mob_magnet && !g_eng.dump_debug_req.load()) continue;

                                    uint8_t is_boss = 0, is_small = 1;
                                    cli.Read<uint8_t>(ap + ro.mon_is_boss, is_boss);
                                    cli.Read<uint8_t>(ap + ro.mon_is_small, is_small);
                                    const std::string rlo = ToLowerStr(ci.raw_name);
                                    const bool known_boss =
                                        rlo.find("dazeilong") != std::string::npos ||
                                        rlo.find("manelong") != std::string::npos ||
                                        rlo.find("huolong") != std::string::npos ||
                                        rlo.find("feileilong") != std::string::npos ||
                                        rlo.find("duyaoniao") != std::string::npos ||
                                        rlo.find("saoniao") != std::string::npos ||
                                        rlo.find("tunilong") != std::string::npos ||
                                        rlo.find("fushulong") != std::string::npos ||
                                        rlo.find("jiaolong") != std::string::npos ||
                                        rlo.find("leilanglong") != std::string::npos ||
                                        rlo.find("xunlong") != std::string::npos;
                                    ws.cfg_boss_only = cfg.esp_boss_only;
                                    const bool boss = (is_boss == 1U) || known_boss;
                                    if (cfg.esp_boss_only && !boss) { ws.drop_boss_only++; continue; }

                                    uint64_t rt = 0;
                                    Vec3d pos{};
                                    if (!cli.Read<uint64_t>(ap + ro.actor_root_comp, rt) ||
                                        !ReadSceneLoc(cli, rt, ro.scene_rel_loc, ro.lwc_double, pos)) { ws.drop_root++; continue; }
                                    const double dx = pos.x - ws.local_pos.x, dy = pos.y - ws.local_pos.y, dz = pos.z - ws.local_pos.z;
                                    const float dm = static_cast<float>(std::sqrt(dx*dx + dy*dy + dz*dz) * 0.01);
                                    if (dm < 0.5f || dm > cfg.monster_max_dist) { ws.drop_dist++; continue; }

                                    EntitySnap es{};
                                    es.actor = ap;
                                    es.kind = boss ? ENT_BOSS : ENT_SMALL_MON;
                                    es.label = ci.label;
                                    es.is_flying = ci.is_flying;
                                    es.pos = pos;
                                    es.dist_m = dm;

                                    uint64_t mattr = 0;
                                    if (cli.Read<uint64_t>(ap + ro.mon_attr_comp, mattr) && IsValidPtr(mattr)) {
                                        const uint64_t ab = byte_mem::Client::UntagUserPtr(mattr) + ro.attr_coll_off;
                                        cli.Read<float>(ab + ro.idx_health * 4ULL, es.hp);
                                        cli.Read<float>(ab + ro.idx_max_health * 4ULL, es.max_hp);
                                        cli.Read<float>(ab + ro.idx_cur_rage * 4ULL, es.rage);
                                        cli.Read<float>(ab + ro.idx_max_rage * 4ULL, es.max_rage);
                                        cli.Read<float>(ab + ro.idx_cur_mon_stam * 4ULL, es.stamina);
                                        cli.Read<float>(ab + ro.idx_max_mon_stam * 4ULL, es.max_stamina);
                                    }
                                    // Skip confirmed dead monsters
                                    if (es.max_hp > 1.0f && es.hp <= 0.1f) { ws.drop_dead++; continue; }

                                    uint64_t msv = 0;
                                    if (cli.Read<uint64_t>(ap + ro.mon_state_view, msv) && IsValidPtr(msv)) {
                                        struct { uint64_t d; int32_t c; int32_t m; } bp{};
                                        if (cli.Read(byte_mem::Client::UntagUserPtr(msv) + ro.state_broken_parts, bp) &&
                                            bp.c >= 0 && bp.c <= 32) {
                                            es.broken_parts = bp.c;
                                        }
                                    }
                                    if (boss) ws.count_boss++; else ws.count_small++;
                                    ws.entities.push_back(std::move(es));
                                } else if (ci.is_loot && want_loot) {
                                    const bool any_esp_loot = cfg.loot_treasures || cfg.loot_flora || cfg.loot_endemic || cfg.loot_world;
                                    const bool grab_all = (cfg.loot_auto_grab || cfg.loot_fast_gather || cfg.loot_auto_open) && !any_esp_loot;
                                    const bool tp_chest = cfg.tp_enabled && cfg.tp_mode == 1;
                                    const bool tp_all_l = cfg.tp_enabled && cfg.tp_mode == 2;
                                    const bool allow_tr = cfg.loot_treasures || grab_all || tp_chest || tp_all_l || (cfg.radar_enabled && cfg.radar_show_loot);
                                    const bool allow_fl = cfg.loot_flora     || grab_all || tp_all_l;
                                    const bool allow_en = cfg.loot_endemic   || grab_all || tp_all_l;
                                    const bool allow_wd = cfg.loot_world;
                                    if (ci.loot_kind == ENT_TREASURE && !allow_tr) continue;
                                    if (ci.loot_kind == ENT_FLORA    && !allow_fl) continue;
                                    if (ci.loot_kind == ENT_ENDEMIC  && !allow_en) continue;
                                    if (ci.loot_kind == ENT_WORLD    && !allow_wd) continue;

                                    uint64_t rt = 0;
                                    Vec3d pos{};
                                    if (!cli.Read<uint64_t>(ap + ro.actor_root_comp, rt) ||
                                        !ReadSceneLoc(cli, rt, ro.scene_rel_loc, ro.lwc_double, pos)) continue;
                                    const double dx = pos.x - ws.local_pos.x, dy = pos.y - ws.local_pos.y, dz = pos.z - ws.local_pos.z;
                                    const float dm = static_cast<float>(std::sqrt(dx*dx + dy*dy + dz*dz) * 0.01);
                                    const float max_scan_d = std::max(cfg.loot_max_dist, cfg.loot_auto_grab ? cfg.loot_grab_dist : 0.0f);
                                    if (dm > std::max(max_scan_d, cfg.tp_enabled ? 220.0f : 0.0f)) continue;

                                    EntitySnap ls{};
                                    ls.actor = ap; ls.kind = ci.loot_kind; ls.label = ci.label; ls.pos = pos; ls.dist_m = dm;
                                    loot_cands.push_back(std::move(ls));
                                }
                            }

                            std::sort(loot_cands.begin(), loot_cands.end(), [](const EntitySnap& a, const EntitySnap& b) {
                                if ((a.kind == ENT_TREASURE) != (b.kind == ENT_TREASURE)) return a.kind == ENT_TREASURE;
                                return a.dist_m < b.dist_m;
                            });
                            const size_t max_l = static_cast<size_t>(std::clamp(static_cast<int>(cfg.loot_max_shown), 4, 48));
                            for (size_t i = 0; i < std::min(loot_cands.size(), max_l); ++i) {
                                ws.count_loot++;
                                ws.entities.push_back(std::move(loot_cands[i]));
                            }
                            if (diag_now && !diag_cls_cnt.empty()) {
                                std::vector<std::pair<std::string, int>> sc(diag_cls_cnt.begin(), diag_cls_cnt.end());
                                std::sort(sc.begin(), sc.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
                                if (sc.size() > 25U) sc.resize(25U);
                                ws.sample_classes = std::move(sc);
                            }
                        }
                    }
                }

                // -----------------------------------------------------------------
                // A) Safe Dual-Slot UE5.5 Teleport (Menu-Paused + Loaded-Cell Guard)
                // -----------------------------------------------------------------
                auto is_safe_tp_target = [&](const EntitySnap& e) -> bool {
                    if (e.is_flying) return false;
                    if (!ws.has_local_pos) return false;
                    // Reject targets in unloaded World Partition cells (>110m) or deep underground/sky (|dz|>35m)
                    const double dz_m = std::fabs(e.pos.z - ws.local_pos.z) * 0.01;
                    return e.dist_m <= 110.0f && dz_m <= 35.0;
                };
                if (cfg.tp_enabled && !was_tp_enabled && ws.has_local_pos) {
                    saved_pos = ws.local_pos; has_saved_pos = true; // Auto-bookmark safe ground spot!
                }
                was_tp_enabled = cfg.tp_enabled;

                uint64_t lroot = 0;
                if (IsValidPtr(ws.local_pawn) && cli.Read<uint64_t>(ws.local_pawn + ro.actor_root_comp, lroot) && IsValidPtr(lroot)) {
                    lroot = byte_mem::Client::UntagUserPtr(lroot);
                    const int tp_req = g_eng.tp_target_req.exchange(0, std::memory_order_acq_rel);
                    if (tp_req == 4 && ws.has_local_pos) {
                        saved_pos = ws.local_pos; has_saved_pos = true;
                        SetToast("Saved waypoint pos");
                    } else if (tp_req == 5) {
                        if (has_saved_pos) {
                            tp_burst_dst = { saved_pos.x, saved_pos.y, saved_pos.z + 60.0 };
                            tp_burst_ticks = 14;
                            SetToast("Returning to saved pos");
                        } else SetToast("No saved pos yet");
                    } else if (tp_req == 6) {
                        tp_visited.clear(); tp_cur_actor = 0;
                        SetToast("Cleared visited targets");
                    } else if (tp_req == 3) {
                        if (tp_cur_actor != 0) tp_visited.insert(tp_cur_actor);
                        tp_cur_actor = 0;
                        SetToast("Skipping to next target");
                    } else if (tp_req == 1 || tp_req == 2) {
                        const EntitySnap* best = nullptr;
                        for (const auto& e : ws.entities) {
                            const bool match = (tp_req == 1) ? (e.kind == ENT_BOSS || e.kind == ENT_SMALL_MON)
                                                             : (e.kind == ENT_TREASURE);
                            if (!match || !is_safe_tp_target(e)) continue;
                            if (tp_req == 2 && tp_visited.count(e.actor)) continue;
                            if (!best || (tp_req == 1 && e.kind == ENT_BOSS && best->kind != ENT_BOSS) ||
                                (e.kind == best->kind && e.dist_m < best->dist_m)) {
                                best = &e;
                            }
                        }
                        if (best) {
                            if (tp_req == 2) tp_visited.insert(best->actor);
                            const double hz = (tp_req == 1) ? static_cast<double>(std::clamp(cfg.tp_height, 30.0f, 250.0f)) : 75.0;
                            tp_burst_dst = { best->pos.x, best->pos.y, best->pos.z + hz };
                            tp_burst_ticks = 14;
                            SetToast("TP -> " + best->label);
                        } else {
                            if (tp_req == 2 && !tp_visited.empty()) { tp_visited.clear(); SetToast("All safe chests visited — reset"); }
                            else SetToast(tp_req == 1 ? "No grounded mob <=110m" : "No safe chest <=110m");
                        }
                    }

                    if (tp_burst_ticks > 0) {
                        WriteSceneLocFull(cli, lroot, ro.scene_rel_loc, ro.lwc_double, tp_burst_dst, root_slots);
                        tp_burst_ticks--;
                    }

                    // Continuous TP ON/OFF (PAUSED while menu is open so you never fall/faint adjusting sliders!)
                    if (cfg.tp_enabled && !cfg.menu_open && tp_burst_ticks == 0) {
                        const EntitySnap* tgt = nullptr;
                        if (cfg.tp_mode == 0) {
                            for (const auto& e : ws.entities) {
                                if ((e.kind != ENT_BOSS && e.kind != ENT_SMALL_MON) || !is_safe_tp_target(e)) continue;
                                if (!tgt || (e.kind == ENT_BOSS && tgt->kind != ENT_BOSS) ||
                                    (e.kind == tgt->kind && e.dist_m < tgt->dist_m)) tgt = &e;
                            }
                            if (tgt) {
                                const double hz = static_cast<double>(std::clamp(cfg.tp_height, 0.0f, 250.0f));
                                const Vec3d dst{ tgt->pos.x - ws.cam.fwd.x * 200.0, tgt->pos.y - ws.cam.fwd.y * 200.0, tgt->pos.z + hz };
                                WriteSceneLocFull(cli, lroot, ro.scene_rel_loc, ro.lwc_double, dst, root_slots);
                            }
                        } else {
                            for (const auto& e : ws.entities) {
                                if (e.actor == tp_cur_actor && is_safe_tp_target(e)) { tgt = &e; break; }
                            }
                            const double elapsed = std::chrono::duration<double>(loop_start - tp_cur_since).count();
                            if (!tgt || elapsed >= static_cast<double>(std::clamp(cfg.tp_hop_delay, 0.8f, 6.0f))) {
                                if (tp_cur_actor != 0) tp_visited.insert(tp_cur_actor);
                                tgt = nullptr;
                                for (const auto& e : ws.entities) {
                                    const bool ok = (cfg.tp_mode == 1) ? (e.kind == ENT_TREASURE)
                                                                       : (e.kind == ENT_TREASURE || e.kind == ENT_FLORA || e.kind == ENT_ENDEMIC);
                                    if (!ok || !is_safe_tp_target(e) || tp_visited.count(e.actor)) continue;
                                    if (!tgt || (e.kind == ENT_TREASURE && tgt->kind != ENT_TREASURE) ||
                                        (e.kind == tgt->kind && e.dist_m < tgt->dist_m)) tgt = &e;
                                }
                                if (tgt) {
                                    tp_cur_actor = tgt->actor;
                                    tp_cur_since = loop_start;
                                    SetToast("Farm -> " + tgt->label);
                                } else if (!tp_visited.empty()) {
                                    tp_visited.clear(); tp_cur_actor = 0;
                                }
                            }
                            if (tgt) {
                                const Vec3d dst{ tgt->pos.x, tgt->pos.y, tgt->pos.z + 65.0 };
                                WriteSceneLocFull(cli, lroot, ro.scene_rel_loc, ro.lwc_double, dst, root_slots);
                            }
                        }
                    } else if (!cfg.tp_enabled) {
                        tp_cur_actor = 0;
                    }
                }

                // -----------------------------------------------------------------
                // B) Hunter Movement State + Ground-Safe Auto Grab (Vacuum)
                // -----------------------------------------------------------------
                bool hunter_still = false;
                bool hunter_airborne = false;
                if (ws.has_local_pos) {
                    if (has_prev_lpos) {
                        const double mv_xy = std::hypot(ws.local_pos.x - prev_lpos.x, ws.local_pos.y - prev_lpos.y);
                        const double mv_z  = std::fabs(ws.local_pos.z - prev_lpos.z);
                        hunter_still = (mv_xy < 6.0 && mv_z < 5.0);
                        hunter_airborne = (mv_z > 8.0);
                    }
                    // Moving > 1.8m from last Auto-Open spot resets burst budget & clears stale UI pause
                    if (has_open_spot) {
                        const double dspot = std::hypot(ws.local_pos.x - last_open_spot.x, ws.local_pos.y - last_open_spot.y);
                        if (dspot > 180.0) { auto_open_burst_used = 0; has_open_spot = false; }
                    }
                    prev_lpos = ws.local_pos; has_prev_lpos = true;
                }

                bool has_close_loot = false;
                bool found_new_close_loot = false;
                const bool tp_farm_active = cfg.tp_enabled && !cfg.menu_open && cfg.tp_mode != 0;
                if (ws.has_local_pos) {
                    const float gdist = std::clamp(cfg.loot_grab_dist, 5.0f, 120.0f);
                    const Vec3d pull_dst{
                        ws.local_pos.x + ws.cam.fwd.x * 110.0,
                        ws.local_pos.y + ws.cam.fwd.y * 110.0,
                        ws.local_pos.z + 5.0
                    };
                    int pulled_cnt = 0;
                    for (const auto& e : ws.entities) {
                        const bool is_l = (e.kind == ENT_TREASURE || e.kind == ENT_FLORA || e.kind == ENT_ENDEMIC);
                        if (!is_l) continue;
                        if (e.dist_m <= 3.6f) {
                            has_close_loot = true;
                            if (seen_close_loot.insert(e.actor).second) found_new_close_loot = true;
                        }
                        // Don't pull loot while gliding/falling, while TP-farming (avoids mid-air TP loop), or >8 items at once
                        if (!cfg.loot_auto_grab || hunter_airborne || tp_farm_active || pulled_cnt >= 8 || e.dist_m > gdist) continue;
                        if (std::fabs(e.pos.z - ws.local_pos.z) > 1400.0) continue; // Keep grounded within ±14m height
                        uint64_t rt = 0, ac = 0;
                        if (!cli.Read<uint64_t>(e.actor + ro.actor_root_comp, rt) || !IsValidPtr(rt)) continue;
                        if (!cli.Read<uint64_t>(e.actor + ro.uobj_cls, ac) || !IsValidPtr(ac)) continue;
                        rt = byte_mem::Client::UntagUserPtr(rt);
                        ac = byte_mem::Client::UntagUserPtr(ac);
                        auto git = grab_cache.find(e.actor);
                        if (git == grab_cache.end()) {
                            grab_cache.emplace(e.actor, GrabOrig{ ac, rt, e.pos });
                        }
                        WriteSceneLocFull(cli, rt, ro.scene_rel_loc, ro.lwc_double, pull_dst, root_slots);
                        pulled_cnt++;
                        has_close_loot = true;
                        if (seen_close_loot.insert(e.actor).second) found_new_close_loot = true;
                    }
                    if (!cfg.loot_auto_grab && !grab_cache.empty()) {
                        for (const auto& kv : grab_cache) {
                            uint64_t cur_c = 0;
                            if (cli.Read<uint64_t>(kv.first + ro.uobj_cls, cur_c) &&
                                byte_mem::Client::UntagUserPtr(cur_c) == kv.second.cls) {
                                WriteSceneLocFull(cli, kv.second.root, ro.scene_rel_loc, ro.lwc_double, kv.second.pos, root_slots);
                            }
                        }
                        grab_cache.clear();
                    }
                }
                if (found_new_close_loot) { auto_open_burst_used = 0; }
                if (seen_close_loot.size() > 512U) seen_close_loot.clear();

                // -----------------------------------------------------------------
                // C) Fast Gather Anim Skip + Shop/Menu-Safe Auto Open (Max 5 taps/spot)
                // -----------------------------------------------------------------
                const bool ui_paused = g_eng.game_ui_paused.load(std::memory_order_acquire);
                const bool fast_gather_pulse = cfg.loot_fast_gather && !cfg.menu_open && !ui_paused && has_close_loot && hunter_still;

                const int64_t now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(loop_start.time_since_epoch()).count();
                const int64_t since_touch_ms = now_ms - g_eng.last_user_touch_ms.load(std::memory_order_relaxed);
                const bool finger_quiet = !g_eng.user_finger_down.load(std::memory_order_relaxed) && (since_touch_ms >= 1200);

                if (cfg.loot_auto_open && !cfg.menu_open && !ui_paused && finger_quiet &&
                    has_close_loot && auto_open_burst_used < 5) {
                    const int64_t ms_need = static_cast<int64_t>(std::clamp(cfg.loot_open_interval, 0.35f, 2.0f) * 1000.0f);
                    if (std::chrono::duration_cast<std::chrono::milliseconds>(loop_start - last_open_tap_tp).count() >= ms_need) {
                        last_open_tap_tp = loop_start;
                        auto_open_burst_used++;
                        if (ws.has_local_pos) { last_open_spot = ws.local_pos; has_open_spot = true; }
                        const int sw_i = g_eng.screen_w.load(std::memory_order_relaxed);
                        const int sh_i = g_eng.screen_h.load(std::memory_order_relaxed);
                        g_eng.auto_open_px.store(static_cast<int>(std::clamp(cfg.loot_open_tap_x, 0.10f, 0.95f) * sw_i), std::memory_order_relaxed);
                        g_eng.auto_open_py.store(static_cast<int>(std::clamp(cfg.loot_open_tap_y, 0.10f, 0.95f) * sh_i), std::memory_order_relaxed);
                        g_eng.auto_open_trigger.store(true, std::memory_order_release);
                    }
                } else if (!cfg.loot_auto_open) {
                    auto_open_burst_used = 0;
                    g_eng.game_ui_paused.store(false, std::memory_order_relaxed);
                }

                // -----------------------------------------------------------------
                // D) Grounded Monster Magnet (Skips Flying Wingdrakes/Vespoids & Lock-TP conflict!)
                // -----------------------------------------------------------------
                if (cfg.cbt_mob_magnet && !(cfg.tp_enabled && cfg.tp_mode == 0) && !cfg.menu_open && ws.has_local_pos) {
                    const float mdist = std::clamp(cfg.cbt_mob_magnet_dist, 5.0f, 100.0f);
                    const Vec3d mdst{
                        ws.local_pos.x + ws.cam.fwd.x * 380.0,
                        ws.local_pos.y + ws.cam.fwd.y * 380.0,
                        ws.local_pos.z + 10.0
                    };
                    for (const auto& e : ws.entities) {
                        if ((e.kind != ENT_BOSS && e.kind != ENT_SMALL_MON) || e.is_flying) continue;
                        if (e.dist_m > mdist) continue;
                        uint64_t mrt = 0;
                        if (cli.Read<uint64_t>(e.actor + ro.actor_root_comp, mrt) && IsValidPtr(mrt)) {
                            WriteSceneLocFull(cli, mrt, ro.scene_rel_loc, ro.lwc_double, mdst, root_slots);
                        }
                    }
                }

                // Combat Lab step (All OFF -> 0 writes, clean vanilla restore)
                StepCombatLab(cli, ro, cfg, cached_base, ws.local_pawn, mon_ptrs, fast_gather_pulse, loop_start, cbt_st);
                ws.cbt_diag = cbt_st.dirty_part_patch ? (cbt_st.diag + "+PB") : cbt_st.diag;
                ws.local_base_atk = cbt_st.has_orig ? cbt_st.orig_atk : ws.local_atk;
                ws.local_snap_atk = cbt_st.has_orig_snap ? cbt_st.cur_snap_atk : ws.local_base_atk;

                if (g_eng.dump_debug_req.exchange(false)) DumpDiagLog(cli, fnames, ws, ro);
            }
        }

        {
            std::lock_guard<std::mutex> lk(g_eng.snap_mtx);
            g_eng.snap = std::move(ws);
        }

        const int sleep_ms = (cached_pid <= 0 || cached_gworld == 0) ? 100 : 14;
        std::this_thread::sleep_until(loop_start + std::chrono::milliseconds(sleep_ms));
    }

    for (const auto& kv : grab_cache) {
        uint64_t cur_c = 0;
        if (cli.Read<uint64_t>(kv.first + ro.uobj_cls, cur_c) &&
            byte_mem::Client::UntagUserPtr(cur_c) == kv.second.cls) {
            WriteSceneLocFull(cli, kv.second.root, ro.scene_rel_loc, ro.lwc_double, kv.second.pos, root_slots);
        }
    }
    if (cbt_st.has_orig || cbt_st.dirty_part_patch || !cbt_st.mon_cache.empty()) cbt_st.RestoreAll(cli, ro);
}

// =========================================================================
// StudioUI Helpers
// =========================================================================
static inline ImFont* SafeBodyFont()  { return g_eng.body_font ? g_eng.body_font : ImGui::GetFont(); }
static inline ImFont* SafeTitleFont() { return g_eng.title_font ? g_eng.title_font : SafeBodyFont(); }

static inline ImVec2 CalcFontSz(const char* text, float px, bool heading = false) {
    ImFont* f = heading ? SafeTitleFont() : SafeBodyFont();
    return f ? f->CalcTextSizeA(px, FLT_MAX, 0.0f, text) : ImGui::CalcTextSize(text);
}

static inline void DrawUiText(ImDrawList* d, ImVec2 pos, float px, ImU32 col, const char* text, bool heading = false) {
    ImFont* f = heading ? SafeTitleFont() : SafeBodyFont();
    d->AddText(f, px, pos, col, text);
}

static inline ImU32 WithAlphaU32(ImU32 col, float a) {
    const uint32_t ua = static_cast<uint32_t>(std::clamp(static_cast<int>(std::lround(a * 255.0f)), 0, 255));
    return (col & 0x00FFFFFFu) | (ua << 24);
}

static inline ImU32 ThemeAccentCol(int theme_id) {
    switch (std::clamp(theme_id, 0, THEME_COUNT - 1)) {
        case THEME_DAWN:      return IM_COL32(184, 148, 255, 255);
        case THEME_SKY:       return IM_COL32(62, 158, 255, 255);
        case THEME_NIGHT:     return IM_COL32(229, 9, 20, 255);
        case THEME_AMBER:     return IM_COL32(242, 164, 56, 255);
        case THEME_CYAN:      return IM_COL32(72, 204, 238, 255);
        case THEME_EMERALD:   return IM_COL32(64, 214, 146, 255);
        case THEME_WHITE_SKY: return IM_COL32(59, 130, 246, 255);
        case THEME_SAKURA:    return IM_COL32(244, 102, 164, 255);
        default:              return IM_COL32(59, 130, 246, 255);
    }
}

static inline bool IsDarkTheme(int theme_id) { return theme_id != THEME_WHITE_SKY; }

static inline void DrawStudioRect(ImDrawList* d, ImVec2 p0, ImVec2 p1, float r,
                                  ImU32 fill, ImU32 border, float border_th,
                                  bool dark, float ui_alpha, bool shadow = false) {
    if (shadow) {
        const ImU32 sh = WithAlphaU32(dark ? IM_COL32(0, 0, 0, 255) : IM_COL32(20, 24, 38, 255),
                                      (dark ? 0.34f : 0.14f) * ui_alpha);
        d->AddRectFilled(ImVec2(p0.x, p0.y + 3.0f), ImVec2(p1.x, p1.y + 5.0f), sh, r + 1.0f);
    }
    if ((fill >> 24) > 0) d->AddRectFilled(p0, p1, fill, r);
    if ((border >> 24) > 0 && border_th > 0.05f) d->AddRect(p0, p1, border, r, 0, border_th);
}

// =========================================================================
// Monster Hunter Outlanders UE5.5 ESP Renderer
// =========================================================================
struct OffscreenCand { float dx, dy, dist_m; ImU32 col; };

static void DrawOffscreenArrow(ImDrawList* draw, float sw, float sh, float uiScale,
                               float dx, float dy, float dist_m, ImU32 col) {
    const float len = std::hypot(dx, dy);
    if (!std::isfinite(len) || len < 1e-4f) return;
    const float ux = dx / len, uy = dy / len, px = -uy, py = ux;
    const float minD = std::min(sw, sh);
    const float rx = std::min(minD * 0.34f, sw * 0.40f), ry = std::min(minD * 0.31f, sh * 0.38f);
    const float cx = sw * 0.5f + ux * rx, cy = sh * 0.5f + uy * ry;
    const float tipL = 15.0f * uiScale, wingB = 8.0f * uiScale, wingW = 8.2f * uiScale, notchB = 2.8f * uiScale;
    const ImVec2 tip(cx + ux * tipL, cy + uy * tipL);
    const ImVec2 lft(cx - ux * wingB + px * wingW, cy - uy * wingB + py * wingW);
    const ImVec2 rgt(cx - ux * wingB - px * wingW, cy - uy * wingB - py * wingW);
    const ImVec2 ntc(cx - ux * notchB, cy - uy * notchB);
    ImVec2 poly[4] = { tip, lft, ntc, rgt };
    draw->AddTriangleFilled(tip, lft, ntc, col);
    draw->AddTriangleFilled(tip, ntc, rgt, col);
    draw->AddPolyline(poly, 4, IM_COL32(8, 10, 14, 235), ImDrawFlags_Closed, 1.5f * uiScale);
    char db[16]; std::snprintf(db, sizeof(db), "%.0fm", dist_m);
    const ImVec2 ts = CalcFontSz(db, 13.0f * uiScale, true);
    const float tx = cx - ux * (wingB + 13.0f * uiScale) - ts.x * 0.5f;
    const float ty = cy - uy * (wingB + 13.0f * uiScale) - ts.y * 0.5f;
    DrawUiText(draw, ImVec2(tx + 1.0f, ty + 1.0f), 13.0f * uiScale, IM_COL32(0, 0, 0, 220), db, true);
    DrawUiText(draw, ImVec2(tx, ty), 13.0f * uiScale, IM_COL32(252, 254, 255, 250), db, true);
}

static void RenderMhoEsp(const WorldSnapshot& ws, const OverlayConfig& cfg, float sw, float sh) {
    // Auto-hide ESP clutter while browsing in-game menus (Forge, Shop, Achievements, Map)
    if (g_eng.game_ui_paused.load(std::memory_order_acquire)) return;

    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    const float uiScale = std::clamp(sh / 1080.0f, 0.90f, 1.35f);
    OffscreenCand offCands[32]; int offCount = 0;

    if (ws.cam.valid) {
        struct LabelRect { float x0, y0, x1, y1; };
        LabelRect placed[32]{}; int placedCnt = 0;

        for (const auto& e : ws.entities) {
            if (e.kind == ENT_BOSS || e.kind == ENT_SMALL_MON) {
                if (!cfg.esp_enabled) continue;
                const bool isBoss = (e.kind == ENT_BOSS);
                const ImU32 col = isBoss ? IM_COL32(255, 76, 76, 255) : IM_COL32(78, 212, 255, 255);
                const double halfH = isBoss ? 145.0 : 65.0;
                const Vec3d topW{ e.pos.x, e.pos.y, e.pos.z + halfH };
                const Vec3d botW{ e.pos.x, e.pos.y, e.pos.z - halfH * 0.6 };

                float hx = 0, hy = 0, hd = 0, fx = 0, fy = 0, fd = 0;
                const bool h_ok = ProjectUE5(ws.cam, topW, sw, sh, hx, hy, hd, cfg.w2s_aspect_mode);
                const bool f_ok = ProjectUE5(ws.cam, botW, sw, sh, fx, fy, fd, cfg.w2s_aspect_mode);
                const bool on_vis = h_ok && f_ok && hd >= 10.0f && fd >= 10.0f;

                float bH = 0, bW = 0, x = 0, y = 0;
                if (on_vis) {
                    bH = std::clamp(std::fabs(fy - hy), 18.0f, sh * 0.85f);
                    bW = std::clamp(bH * (isBoss ? 0.95f : 0.72f), 14.0f, sw * 0.65f);
                    x = (hx + fx) * 0.5f - bW * 0.5f;
                    y = std::min(hy, fy);
                }
                const bool onScreen = on_vis && (x + bW >= 4.0f) && (x <= sw - 4.0f) && (y + bH >= 4.0f) && (y <= sh - 4.0f);
                if (cfg.esp_alert && isBoss && !onScreen && offCount < 32) {
                    const double dx = e.pos.x - ws.cam.loc.x, dy = e.pos.y - ws.cam.loc.y, dz = e.pos.z - ws.cam.loc.z;
                    const float rx = static_cast<float>(dx * ws.cam.right.x + dy * ws.cam.right.y + dz * ws.cam.right.z);
                    const float rz = static_cast<float>(dx * ws.cam.fwd.x   + dy * ws.cam.fwd.y   + dz * ws.cam.fwd.z);
                    offCands[offCount++] = { rx, -rz, e.dist_m, col };
                }
                if (!onScreen) continue;

                const float cx = x + bW * 0.5f;
                if (cfg.esp_line) {
                    ImVec2 start(sw * 0.5f, cfg.esp_line_target == 0 ? (74.0f * uiScale) : (cfg.esp_line_target == 1 ? (sh * 0.5f) : sh));
                    draw->AddLine(start, ImVec2(cx, y), WithAlphaU32(col, 0.55f), 1.3f * uiScale);
                }

                // Clean Live Monster Health Bar + Rage / Exhaust Bars (no bounding box!)
                float topY = y - 4.0f * uiScale;
                if (cfg.esp_exhaust_bar && isBoss && e.max_stamina > 1.0f) {
                    const float barW = std::clamp(bW, 74.0f * uiScale, 130.0f * uiScale), barH = 3.5f * uiScale;
                    const float bx = cx - barW * 0.5f, by = topY - barH;
                    const float sf = std::clamp(e.stamina / e.max_stamina, 0.0f, 1.0f);
                    draw->AddRectFilled(ImVec2(bx, by), ImVec2(bx + barW, by + barH), IM_COL32(10, 12, 18, 195), 2.0f);
                    draw->AddRectFilled(ImVec2(bx, by), ImVec2(bx + barW * sf, by + barH), IM_COL32(72, 206, 255, 255), 2.0f);
                    topY = by - 2.5f * uiScale;
                }
                if (cfg.esp_rage_bar && isBoss && e.max_rage > 0.001f) {
                    const float barW = std::clamp(bW, 74.0f * uiScale, 130.0f * uiScale), barH = 4.0f * uiScale;
                    const float bx = cx - barW * 0.5f, by = topY - barH;
                    const float rf = std::clamp(e.rage / e.max_rage, 0.0f, 1.0f);
                    draw->AddRectFilled(ImVec2(bx, by), ImVec2(bx + barW, by + barH), IM_COL32(10, 12, 18, 195), 2.0f);
                    draw->AddRectFilled(ImVec2(bx, by), ImVec2(bx + barW * rf, by + barH), IM_COL32(255, 148, 38, 255), 2.0f);
                    topY = by - 3.0f * uiScale;
                }
                if (cfg.esp_hp_bar && e.max_hp > 1.0f) {
                    const float barW = std::clamp(bW, 72.0f * uiScale, 130.0f * uiScale), barH = (isBoss ? 6.5f : 4.5f) * uiScale;
                    const float bx = cx - barW * 0.5f, by = topY - barH;
                    const float hf = std::clamp(e.hp / e.max_hp, 0.0f, 1.0f);
                    const ImU32 hpC = (hf > 0.5f) ? IM_COL32(62, 224, 118, 255)
                                    : (hf > 0.25f) ? IM_COL32(255, 198, 48, 255) : IM_COL32(255, 62, 74, 255);
                    draw->AddRectFilled(ImVec2(bx - 1, by - 1), ImVec2(bx + barW + 1, by + barH + 1), IM_COL32(8, 10, 14, 210), 2.5f);
                    draw->AddRectFilled(ImVec2(bx, by), ImVec2(bx + barW * hf, by + barH), hpC, 2.0f);
                    topY = by - 3.0f * uiScale;
                }
                // Optional clean shadow-only text (no dark background boxes!)
                if (cfg.esp_name || cfg.esp_distance) {
                    char buf[80];
                    if (cfg.esp_name && e.max_hp > 1.0f) {
                        if (cfg.esp_distance)
                            std::snprintf(buf, sizeof(buf), "%s %.0f/%.0f (%.0fm)", e.label.c_str(), e.hp, e.max_hp, e.dist_m);
                        else
                            std::snprintf(buf, sizeof(buf), "%s %.0f/%.0f", e.label.c_str(), e.hp, e.max_hp);
                    } else if (cfg.esp_name && cfg.esp_distance) {
                        std::snprintf(buf, sizeof(buf), "%s %.0fm", e.label.c_str(), e.dist_m);
                    } else if (cfg.esp_name) {
                        std::snprintf(buf, sizeof(buf), "%s", e.label.c_str());
                    } else {
                        std::snprintf(buf, sizeof(buf), "%.0fm", e.dist_m);
                    }
                    const float px = (isBoss ? 13.0f : 11.8f) * uiScale;
                    const ImVec2 ts = CalcFontSz(buf, px, true);
                    const float tx = cx - ts.x * 0.5f, ty = topY - ts.y;
                    DrawUiText(draw, ImVec2(tx + 1.0f, ty + 1.0f), px, IM_COL32(0, 0, 0, 225), buf, true);
                    DrawUiText(draw, ImVec2(tx, ty), px, isBoss ? IM_COL32(255, 118, 118, 255) : IM_COL32(246, 250, 255, 245), buf, true);
                }
            } else {
                // Loot ESP labels ONLY when explicitly enabled AND >3.8m away (never stack pulled items on character!)
                if (!cfg.loot_show_labels || e.dist_m <= 3.8f) continue;
                if (e.kind == ENT_TREASURE && !cfg.loot_treasures) continue;
                if (e.kind == ENT_FLORA    && !cfg.loot_flora) continue;
                if (e.kind == ENT_ENDEMIC  && !cfg.loot_endemic) continue;
                if (e.kind == ENT_WORLD    && !cfg.loot_world) continue;

                float sx = 0, sy = 0, dep = 0;
                if (!ProjectUE5(ws.cam, e.pos, sw, sh, sx, sy, dep, cfg.w2s_aspect_mode)) continue;
                if (sx < -20 || sx > sw + 20 || sy < -20 || sy > sh + 20) continue;

                const ImU32 lc = (e.kind == ENT_TREASURE) ? IM_COL32(255, 210, 72, 255)
                               : (e.kind == ENT_FLORA)    ? IM_COL32(110, 238, 158, 245)
                               : (e.kind == ENT_ENDEMIC)  ? IM_COL32(104, 224, 255, 245)
                                                          : IM_COL32(208, 162, 255, 245);
                char lb[48]; std::snprintf(lb, sizeof(lb), "%s %.0fm", e.label.c_str(), e.dist_m);
                const float lpx = std::clamp(cfg.loot_text_size, 11.0f, 18.0f) * uiScale;
                const ImVec2 ts = CalcFontSz(lb, lpx, true);
                if (placedCnt < 32) {
                    float bx = std::clamp(sx - ts.x * 0.5f, 4.0f, std::max(4.0f, sw - ts.x - 4.0f));
                    float by = std::clamp(sy - ts.y - 4.0f * uiScale, 4.0f, std::max(4.0f, sh - ts.y - 4.0f));
                    bool overlap = false;
                    for (int pi = 0; pi < placedCnt; ++pi) {
                        const auto& r = placed[pi];
                        if (bx < r.x1 + 4 && bx + ts.x > r.x0 - 4 && by < r.y1 + 2 && by + ts.y > r.y0 - 2) {
                            overlap = true; break;
                        }
                    }
                    if (overlap) continue; // Skip overlapping clutter instead of stacking tall towers!
                    placed[placedCnt++] = { bx, by, bx + ts.x, by + ts.y };
                    draw->AddCircleFilled(ImVec2(sx, sy), 2.4f * uiScale, lc, 10);
                    DrawUiText(draw, ImVec2(bx + 1.0f, by + 1.0f), lpx, IM_COL32(0, 0, 0, 220), lb, true);
                    DrawUiText(draw, ImVec2(bx, by), lpx, lc, lb, true);
                }
            }
        }
    }

    if (cfg.esp_enabled && cfg.esp_alert && offCount > 0) {
        constexpr int kMaxA = 6;
        if (offCount > kMaxA) {
            std::partial_sort(offCands, offCands + kMaxA, offCands + offCount,
                              [](const OffscreenCand& a, const OffscreenCand& b) { return a.dist_m < b.dist_m; });
            offCount = kMaxA;
        }
        for (int i = 0; i < offCount; ++i)
            DrawOffscreenArrow(draw, sw, sh, uiScale, offCands[i].dx, offCands[i].dy, offCands[i].dist_m, offCands[i].col);
    }

    if (!cfg.menu_open && cfg.esp_enabled && cfg.esp_count && ws.gworld != 0) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), cfg.esp_boss_only ? "BOSS ONLY %d  |  LOOT %d" : "BOSS %d  |  SMALL %d  |  LOOT %d", ws.count_boss, cfg.esp_boss_only ? ws.count_loot : ws.count_small, ws.count_loot);
        const float px = 14.5f * uiScale;
        const ImVec2 ts = CalcFontSz(buf, px, true);
        const float pw = ts.x + 26.0f * uiScale, ph = 34.0f * uiScale;
        const float px0 = (sw - pw) * 0.5f, py0 = 74.0f * uiScale;
        draw->AddRectFilled(ImVec2(px0, py0), ImVec2(px0 + pw, py0 + ph), IM_COL32(12, 14, 20, 224), ph * 0.5f);
        draw->AddRect(ImVec2(px0, py0), ImVec2(px0 + pw, py0 + ph), IM_COL32(255, 255, 255, 70), ph * 0.5f, 0, 1.2f);
        DrawUiText(draw, ImVec2(px0 + 13.0f * uiScale, py0 + (ph - ts.y) * 0.5f), px, IM_COL32(248, 250, 255, 255), buf, true);
    }
}

// =========================================================================
// Draggable Circular 2D Mini-Radar
// =========================================================================
static void RenderRadar2D(const WorldSnapshot& ws, const OverlayConfig& cfg, float sw, float sh) {
    if (!cfg.radar_enabled) return;
    if (!ws.has_local_pos && !cfg.menu_open) return;

    const float radD = std::clamp(cfg.radar_size, 130.0f, 300.0f);
    const float radRange = std::clamp(cfg.radar_range, 40.0f, 350.0f);
    const float winW = radD + 14.0f, winH = radD + 38.0f;
    static ImVec2 s_pos(-1.0f, -1.0f);
    if (s_pos.x < 0.0f) s_pos = ImVec2(sw - winW - 28.0f, std::max(36.0f, sh * 0.04f));
    s_pos.x = std::clamp(s_pos.x, 4.0f, std::max(4.0f, sw - winW - 4.0f));
    s_pos.y = std::clamp(s_pos.y, 4.0f, std::max(4.0f, sh - winH - 4.0f));

    ImGui::SetNextWindowPos(s_pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(winW, winH), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    if (ImGui::Begin("##dc_m_r2d", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground)) {
        ImGui::SetCursorScreenPos(s_pos);
        ImGui::InvisibleButton("##dc_m_rdrag", ImVec2(winW, winH));
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0, 4.0f)) {
            s_pos.x += ImGui::GetIO().MouseDelta.x;
            s_pos.y += ImGui::GetIO().MouseDelta.y;
        }
        ImDrawList* rdl = ImGui::GetWindowDrawList();
        const float r = radD * 0.5f;
        const ImVec2 c(s_pos.x + winW * 0.5f, s_pos.y + 6.0f + r);
        const ImU32 acc = ThemeAccentCol(cfg.theme_id);
        const ImU32 gridC = IM_COL32(150, 170, 205, 68);
        rdl->AddCircleFilled(c, r, IM_COL32(10, 13, 20, 224), 48);
        rdl->AddCircle(c, r * 0.5f, gridC, 32, 1.0f);
        rdl->AddLine(ImVec2(c.x - r + 4, c.y), ImVec2(c.x + r - 4, c.y), gridC, 1.0f);
        rdl->AddLine(ImVec2(c.x, c.y - r + 4), ImVec2(c.x, c.y + r - 4), gridC, 1.0f);

        const float yaw_rad = static_cast<float>(ws.cam.yaw * kDeg2RadD);
        const float fx = std::cos(yaw_rad), fy = std::sin(yaw_rad);
        const float rx = -fy, ry = fx;
        const float scale = (r - 8.0f) / radRange;

        if (ws.has_local_pos) {
            const float maxR = r - 7.0f;
            for (const auto& e : ws.entities) {
                const bool isM = (e.kind == ENT_BOSS || e.kind == ENT_SMALL_MON);
                if (!isM && !cfg.radar_show_loot) continue;
                const float dx = static_cast<float>((e.pos.x - ws.local_pos.x) * 0.01);
                const float dy = static_cast<float>((e.pos.y - ws.local_pos.y) * 0.01);
                float bx = cfg.radar_rotate ? (c.x + (dx * rx + dy * ry) * scale) : (c.x + dy * scale);
                float by = cfg.radar_rotate ? (c.y - (dx * fx + dy * fy) * scale) : (c.y - dx * scale);
                const float ox = bx - c.x, oy = by - c.y, len = std::hypot(ox, oy);
                if (len > maxR && len > 0.001f) { bx = c.x + ox * (maxR / len); by = c.y + oy * (maxR / len); }
                const ImU32 bc = (e.kind == ENT_BOSS) ? IM_COL32(255, 68, 78, 255)
                               : (e.kind == ENT_SMALL_MON) ? IM_COL32(78, 212, 255, 255)
                               : (e.kind == ENT_TREASURE) ? IM_COL32(255, 204, 58, 255)
                                                          : IM_COL32(96, 232, 148, 220);
                rdl->AddCircleFilled(ImVec2(bx, by), (e.kind == ENT_BOSS) ? 6.0f : (isM ? 4.2f : 3.0f), bc, 12);
            }
        }
        rdl->AddCircle(c, r, WithAlphaU32(acc, 0.88f), 48, 1.8f);
        rdl->AddCircleFilled(c, 3.2f, IM_COL32(255, 255, 255, 255), 12);
        char foot[40]; std::snprintf(foot, sizeof(foot), "%.0fm | B:%d S:%d", radRange, ws.count_boss, ws.count_small);
        const ImVec2 fSz = CalcFontSz(foot, 13.0f, true);
        DrawUiText(rdl, ImVec2(c.x - fSz.x * 0.5f, s_pos.y + winH - 22.0f), 13.0f, IM_COL32(245, 240, 255, 255), foot, true);
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

// =========================================================================
// Studio UI Widgets & Control Center (6 Tabs)
// =========================================================================
static inline bool IsScrollSafeTap(const TouchScrollState& st) {
    return !st.dragging && !st.suppress_clicks && ImGui::IsItemHovered() && ImGui::IsMouseReleased(0);
}

static void UpdateSmoothTouchScroll(TouchScrollState& st, ImVec2 ppos, ImVec2 psz, float S, int page) {
    ImGuiIO& io = ImGui::GetIO();
    if (st.last_page != page) {
        st.last_page = page; st.active = st.dragging = st.suppress_clicks = st.slider_locked = false;
        st.velocity = 0.0f; ImGui::SetScrollY(0.0f);
    }
    st.suppress_clicks = false;
    const float maxS = ImGui::GetScrollMaxY();
    const bool inside = io.MousePos.x >= ppos.x && io.MousePos.x <= ppos.x + psz.x &&
                        io.MousePos.y >= ppos.y && io.MousePos.y <= ppos.y + psz.y;
    if (ImGui::IsMouseClicked(0)) {
        st.slider_locked = false;
        if (inside && maxS > 1.0f) { st.active = true; st.dragging = false; st.start_pos = st.last_pos = io.MousePos; st.velocity = 0.0f; }
        else st.active = false;
    }
    if (st.active) {
        if (st.slider_locked) { st.active = st.dragging = false; st.velocity = 0.0f; }
        else if (ImGui::IsMouseDown(0)) {
            const float dyT = std::fabs(io.MousePos.y - st.start_pos.y), dxT = std::fabs(io.MousePos.x - st.start_pos.x);
            if (!st.dragging && dyT > 10.0f * S && dyT >= dxT * 0.75f) st.dragging = true;
            if (st.dragging) {
                const float dy = st.last_pos.y - io.MousePos.y;
                if (std::fabs(dy) > 0.01f) {
                    ImGui::SetScrollY(std::clamp(ImGui::GetScrollY() + dy, 0.0f, maxS));
                    st.velocity = st.velocity * 0.35f + (dy / std::max(io.DeltaTime, 1.0f / 240.0f)) * 0.65f;
                }
            }
            st.last_pos = io.MousePos;
        } else { if (st.dragging) st.suppress_clicks = true; st.active = st.dragging = false; }
    } else if (!ImGui::IsMouseDown(0) && std::fabs(st.velocity) > 8.0f && maxS > 1.0f) {
        const float dt = std::clamp(io.DeltaTime, 1.0f / 240.0f, 0.05f);
        const float ny = ImGui::GetScrollY() + st.velocity * dt;
        if (ny <= 0.0f || ny >= maxS) { ImGui::SetScrollY(std::clamp(ny, 0.0f, maxS)); st.velocity = 0.0f; }
        else { ImGui::SetScrollY(ny); st.velocity *= std::exp(-7.5f * dt); }
    } else if (!ImGui::IsMouseDown(0)) { st.velocity = 0.0f; st.slider_locked = false; }
}

static bool DrawFlatToggleRow(const char* id, const char* title, const char* desc, bool* val,
                              float w, float S, const OverlayConfig& cfg, const TouchScrollState& sc, bool div = true) {
    const bool dark = IsDarkTheme(cfg.theme_id);
    const float op = std::clamp(cfg.ui_alpha, 0.60f, 1.0f);
    const ImU32 acc = ThemeAccentCol(cfg.theme_id);
    const ImU32 ink = WithAlphaU32(dark ? IM_COL32(242, 245, 252, 255) : IM_COL32(28, 33, 46, 255), 0.96f * op);
    const ImU32 mut = WithAlphaU32(dark ? IM_COL32(148, 156, 178, 255) : IM_COL32(126, 134, 152, 255), 0.92f * op);
    const ImU32 divC = WithAlphaU32(dark ? IM_COL32(255, 255, 255, 255) : IM_COL32(24, 34, 58, 255), 0.08f * op);

    const float h = 46.0f * S;
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + w, p.y + h);
    ImDrawList* d = ImGui::GetWindowDrawList();
    ImGui::InvisibleButton(id, ImVec2(w, h));
    const bool tap = IsScrollSafeTap(sc);
    if (tap) *val = !(*val);
    const float cy = p.y + h * 0.5f;
    const ImVec2 tsz = CalcFontSz(title, 14.0f * S, true);
    DrawUiText(d, ImVec2(p.x + 2.0f * S, cy - tsz.y * 0.5f), 14.0f * S, ink, title, true);
    if (desc && desc[0]) {
        const float dx = p.x + 2.0f * S + tsz.x + 8.0f * S;
        const ImVec2 dsz = CalcFontSz(desc, 12.0f * S, false);
        if (dx + dsz.x < q.x - 56.0f * S) DrawUiText(d, ImVec2(dx, cy - dsz.y * 0.5f), 12.0f * S, mut, desc, false);
    }
    const float swW = 44.0f * S, swH = 25.0f * S;
    const ImVec2 s0(q.x - swW - 2.0f * S, cy - swH * 0.5f), s1(s0.x + swW, s0.y + swH);
    d->AddRectFilled(s0, s1, *val ? WithAlphaU32(acc, op) : WithAlphaU32(dark ? IM_COL32(54, 58, 76, 255) : IM_COL32(218, 224, 236, 255), op), swH * 0.5f);
    const float knX = *val ? (s1.x - swH * 0.5f) : (s0.x + swH * 0.5f);
    d->AddCircleFilled(ImVec2(knX, cy), swH * 0.5f - 3.0f * S, WithAlphaU32(IM_COL32(255, 255, 255, 255), op), 16);
    if (div) d->AddLine(ImVec2(p.x, q.y), ImVec2(q.x, q.y), divC, 1.0f);
    ImGui::SetCursorScreenPos(ImVec2(p.x, q.y + 1.0f));
    return tap;
}

static bool DrawPillSeg(const char* id, int* val, const char* const* items, int cnt,
                        float w, float S, const OverlayConfig& cfg, const TouchScrollState& sc) {
    const bool dark = IsDarkTheme(cfg.theme_id);
    const float op = std::clamp(cfg.ui_alpha, 0.60f, 1.0f);
    const ImU32 acc = ThemeAccentCol(cfg.theme_id);
    const ImU32 trackBg = WithAlphaU32(dark ? IM_COL32(34, 38, 52, 255) : IM_COL32(236, 240, 248, 255), op);
    const ImU32 selBg = WithAlphaU32(dark ? IM_COL32(52, 58, 78, 255) : IM_COL32(255, 255, 255, 255), op);
    const ImU32 ink = WithAlphaU32(dark ? IM_COL32(220, 226, 242, 255) : IM_COL32(72, 80, 98, 255), op);
    const float h = 38.0f * S, pad = 4.0f * S;
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + w, p.y + h);
    ImDrawList* d = ImGui::GetWindowDrawList();
    DrawStudioRect(d, p, q, 11.0f * S, trackBg, 0, 0, dark, op, false);
    bool changed = false;
    const float bw = (w - pad * 2.0f) / static_cast<float>(std::max(1, cnt)), bh = h - pad * 2.0f;
    for (int i = 0; i < cnt; ++i) {
        const ImVec2 b0(p.x + pad + i * bw, p.y + pad), b1(b0.x + bw, b0.y + bh);
        char bid[48]; std::snprintf(bid, sizeof(bid), "%s_%d", id, i);
        ImGui::SetCursorScreenPos(b0);
        ImGui::InvisibleButton(bid, ImVec2(bw, bh));
        if (IsScrollSafeTap(sc)) { *val = i; changed = true; }
        const bool sel = (*val == i);
        if (sel) DrawStudioRect(d, b0, b1, 8.0f * S, selBg, WithAlphaU32(acc, 0.25f * op), 1.0f, dark, op, true);
        const ImVec2 ts = CalcFontSz(items[i], 12.6f * S, sel);
        DrawUiText(d, ImVec2(b0.x + (bw - ts.x) * 0.5f, b0.y + (bh - ts.y) * 0.5f), 12.6f * S,
                   sel ? WithAlphaU32(acc, op) : ink, items[i], sel);
    }
    ImGui::SetCursorScreenPos(ImVec2(p.x, q.y + 8.0f * S));
    return changed;
}

static bool DrawGlassSlider(const char* id, const char* label, float* val, float lo, float hi,
                            const char* fmt, float w, float S, const OverlayConfig& cfg, TouchScrollState& sc) {
    const bool dark = IsDarkTheme(cfg.theme_id);
    const float op = std::clamp(cfg.ui_alpha, 0.60f, 1.0f);
    const ImU32 acc = ThemeAccentCol(cfg.theme_id);
    const ImU32 bg = WithAlphaU32(dark ? IM_COL32(34, 38, 52, 255) : IM_COL32(246, 248, 252, 255), op);
    const ImU32 ink = WithAlphaU32(dark ? IM_COL32(236, 240, 250, 255) : IM_COL32(36, 42, 56, 255), op);
    const float h = 48.0f * S;
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + w, p.y + h);
    ImDrawList* d = ImGui::GetWindowDrawList();
    DrawStudioRect(d, p, q, 10.0f * S, bg, WithAlphaU32(acc, 0.14f * op), 1.0f, dark, op, false);
    char vb[32]; std::snprintf(vb, sizeof(vb), fmt, *val);
    DrawUiText(d, ImVec2(p.x + 11.0f * S, p.y + 5.0f * S), 12.2f * S, ink, label, true);
    const ImVec2 vsz = CalcFontSz(vb, 12.2f * S, true);
    DrawUiText(d, ImVec2(q.x - vsz.x - 11.0f * S, p.y + 5.0f * S), 12.2f * S, WithAlphaU32(acc, op), vb, true);
    const float tL = p.x + 13.0f * S, tR = q.x - 13.0f * S, tY = p.y + 33.0f * S, tH = 5.0f * S;
    ImGui::SetCursorScreenPos(ImVec2(tL - 8.0f * S, p.y + 18.0f * S));
    ImGui::InvisibleButton(id, ImVec2((tR - tL) + 16.0f * S, 26.0f * S));
    bool chg = false;
    if (ImGui::IsItemActive() && !sc.dragging) {
        const ImVec2 mp = ImGui::GetIO().MousePos;
        const float dx = std::fabs(mp.x - sc.start_pos.x), dy = std::fabs(mp.y - sc.start_pos.y);
        if (dx > 5.0f * S && dx >= dy) sc.slider_locked = true;
        if (sc.slider_locked || (dx < 5.0f * S && dy < 8.0f * S)) {
            *val = lo + std::clamp((mp.x - tL) / std::max(1.0f, tR - tL), 0.0f, 1.0f) * (hi - lo);
            chg = true;
        }
    }
    const float thX = tL + std::clamp((*val - lo) / std::max(0.0001f, hi - lo), 0.0f, 1.0f) * (tR - tL);
    d->AddRectFilled(ImVec2(tL, tY - tH * 0.5f), ImVec2(tR, tY + tH * 0.5f), WithAlphaU32(IM_COL32(140, 150, 175, 255), 0.35f * op), tH * 0.5f);
    d->AddRectFilled(ImVec2(tL, tY - tH * 0.5f), ImVec2(thX, tY + tH * 0.5f), WithAlphaU32(acc, op), tH * 0.5f);
    d->AddCircleFilled(ImVec2(thX, tY), 7.2f * S, IM_COL32(255, 255, 255, 255), 16);
    d->AddCircle(ImVec2(thX, tY), 7.2f * S, WithAlphaU32(acc, op), 16, 2.0f * S);
    ImGui::SetCursorScreenPos(ImVec2(p.x, q.y + 7.0f * S));
    return chg;
}

static bool DrawActionPill(const char* id, const char* label, float w, float h, float S,
                           ImU32 fill, ImU32 textCol, ImU32 brd, bool dark, float op, const TouchScrollState& sc) {
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + w, p.y + h);
    ImDrawList* d = ImGui::GetWindowDrawList();
    ImGui::InvisibleButton(id, ImVec2(w, h));
    const bool tap = IsScrollSafeTap(sc);
    DrawStudioRect(d, p, q, 10.0f * S, fill, brd, 1.0f, dark, op, false);
    const ImVec2 ts = CalcFontSz(label, 12.8f * S, true);
    DrawUiText(d, ImVec2(p.x + (w - ts.x) * 0.5f, p.y + (h - ts.y) * 0.5f), 12.8f * S, textCol, label, true);
    return tap;
}

static void DrawDynamicIsland(OverlayConfig& cfg, float sw, float sh, float S) {
    const bool stealth = (!cfg.menu_open && cfg.pill_mode == 1);
    const bool ghost   = (!cfg.menu_open && cfg.pill_mode == 2);
    const float pillW = 240.0f * S, pillH = 44.0f * S, glow = 8.0f * S;
    const ImVec2 winSz = stealth ? ImVec2(110.0f * S, 52.0f * S)
                       : ghost   ? ImVec2(170.0f * S, 54.0f * S)
                                 : ImVec2(pillW + glow * 2.0f, pillH + glow * 2.0f);
    static ImVec2 s_off(0.0f, 0.0f);
    static bool s_drag = false;
    const ImVec2 winPos(std::clamp((sw - winSz.x) * 0.5f + s_off.x, 4.0f, std::max(4.0f, sw - winSz.x - 4.0f)),
                        std::clamp(((stealth || ghost) ? 6.0f : 14.0f) * S + s_off.y, 4.0f, std::max(4.0f, sh - winSz.y - 4.0f)));
    ImGui::SetNextWindowPos(winPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(winSz, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    if (ImGui::Begin("##dc_m_bar", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground)) {
        ImGui::SetCursorScreenPos(winPos);
        ImGui::InvisibleButton("##dc_m_bb", winSz);
        if (ImGui::IsItemActivated()) s_drag = false;
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0, 10.0f * S)) {
            s_drag = true; s_off.x += ImGui::GetIO().MouseDelta.x; s_off.y += ImGui::GetIO().MouseDelta.y;
        }
        if (ImGui::IsItemHovered() && ImGui::IsMouseReleased(0) && !s_drag) cfg.menu_open = !cfg.menu_open;
        ImDrawList* d = ImGui::GetWindowDrawList();
        const float op = std::clamp(cfg.ui_alpha, 0.60f, 1.0f);
        const ImU32 acc = ThemeAccentCol(cfg.theme_id);
        const ImU32 dotC = cfg.menu_open ? WithAlphaU32(acc, op) : WithAlphaU32(IM_COL32(74, 222, 128, 255), op);
        if (stealth) {
            const ImVec2 ctr(winPos.x + winSz.x * 0.5f, winPos.y + 16.0f * S);
            d->AddCircleFilled(ctr, 5.5f * S, IM_COL32(16, 18, 24, 56), 14);
            d->AddCircleFilled(ctr, 3.2f * S, WithAlphaU32(dotC, 0.35f), 12);
        } else if (!ghost) {
            const ImVec2 p(winPos.x + glow, winPos.y + glow), q(p.x + pillW, p.y + pillH);
            DrawStudioRect(d, p, q, pillH * 0.5f, WithAlphaU32(IM_COL32(16, 18, 24, 255), 0.95f * op),
                           WithAlphaU32(IM_COL32(255, 255, 255, 255), 0.16f * op), 1.2f, true, op, true);
            const char* lbl = cfg.menu_open ? "Tap to Close Menu" : "Tap to Open Menu";
            const ImVec2 tsz = CalcFontSz(lbl, 14.5f * S, true);
            const float sx = p.x + (pillW - (18.0f * S + tsz.x)) * 0.5f, cy = p.y + pillH * 0.5f;
            d->AddCircleFilled(ImVec2(sx + 4.5f * S, cy), 4.5f * S, dotC, 14);
            DrawUiText(d, ImVec2(sx + 16.0f * S, cy - tsz.y * 0.5f), 14.5f * S, IM_COL32(246, 248, 252, 255), lbl, true);
        }
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

static void RenderControlCenter(const WorldSnapshot& ws, OverlayConfig& cfg, float sw, float sh, float S) {
    if (!cfg.menu_open) return;
    static ImVec2 s_pos(-1.0f, -1.0f), s_sz(0.0f, 0.0f);
    static int s_last_msz = -1;
    if (s_sz.x <= 0.0f || s_last_msz != cfg.menu_size) {
        s_last_msz = cfg.menu_size;
        const float wf = (cfg.menu_size == 0) ? 0.68f : (cfg.menu_size == 2 ? 0.94f : 0.86f);
        const float hf = (cfg.menu_size == 0) ? 0.68f : (cfg.menu_size == 2 ? 0.88f : 0.83f);
        s_sz = ImVec2(std::clamp(sw * wf, 540.0f, sw - 24.0f),
                      std::clamp(sh * hf, 380.0f, sh - 86.0f));
        s_pos = ImVec2(std::floor((sw - s_sz.x) * 0.5f),
                       std::floor(std::max(68.0f * S, (sh - s_sz.y) * 0.5f + 18.0f * S)));
    }
    s_pos.x = std::clamp(s_pos.x, 8.0f, std::max(8.0f, sw - s_sz.x - 8.0f));
    s_pos.y = std::clamp(s_pos.y, 8.0f, std::max(8.0f, sh - s_sz.y - 8.0f));

    const ImVec2 pos = s_pos, size = s_sz, end(pos.x + size.x, pos.y + size.y);
    ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(size, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

    if (ImGui::Begin("##dc_m_win", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground)) {
        ImDrawList* d = ImGui::GetWindowDrawList();
        const bool dark = IsDarkTheme(cfg.theme_id);
        const float op = std::clamp(cfg.ui_alpha, 0.60f, 1.0f);
        const ImU32 acc = ThemeAccentCol(cfg.theme_id);
        const ImU32 shellBg = WithAlphaU32(dark ? IM_COL32(20, 22, 31, 255) : IM_COL32(240, 243, 250, 255), 0.97f * op);
        const ImU32 cardBg  = WithAlphaU32(dark ? IM_COL32(28, 31, 43, 255) : IM_COL32(255, 255, 255, 255), 0.99f * op);
        const ImU32 trackBg = WithAlphaU32(dark ? IM_COL32(34, 38, 52, 255) : IM_COL32(228, 233, 244, 255), 0.98f * op);
        const ImU32 border  = WithAlphaU32(dark ? IM_COL32(255, 255, 255, 255) : IM_COL32(30, 44, 76, 255), (dark ? 0.12f : 0.09f) * op);
        const ImU32 ink     = WithAlphaU32(dark ? IM_COL32(244, 246, 252, 255) : IM_COL32(24, 29, 42, 255), 0.98f * op);
        const ImU32 muted   = WithAlphaU32(dark ? IM_COL32(150, 158, 180, 255) : IM_COL32(118, 126, 144, 255), 0.92f * op);
        const ImU32 mintBg  = WithAlphaU32(IM_COL32(168, 240, 192, 255), op);

        DrawStudioRect(d, pos, end, 22.0f * S, shellBg, border, 1.25f, dark, op, true);

        const float topBarH = 56.0f * S, topMidY = pos.y + topBarH * 0.5f;
        const float navH = 38.0f * S, tabPad = 4.0f * S;
        const float navW = std::min(680.0f * S, size.x - 230.0f * S);
        const ImVec2 n0(pos.x + (size.x - navW) * 0.5f, topMidY - navH * 0.5f), n1(n0.x + navW, n0.y + navH);

        // Side drag zones
        ImGui::SetCursorScreenPos(ImVec2(pos.x + 6 * S, pos.y + 4 * S));
        ImGui::InvisibleButton("##dc_mdrag_l", ImVec2(std::max(20.0f * S, (n0.x - pos.x) - 10 * S), topBarH - 8 * S));
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0, 4 * S)) { s_pos.x += ImGui::GetIO().MouseDelta.x; s_pos.y += ImGui::GetIO().MouseDelta.y; }
        ImGui::SetCursorScreenPos(ImVec2(n1.x + 6 * S, pos.y + 4 * S));
        ImGui::InvisibleButton("##dc_mdrag_r", ImVec2(std::max(20.0f * S, (end.x - n1.x) - 12 * S), topBarH - 8 * S));
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0, 4 * S)) { s_pos.x += ImGui::GetIO().MouseDelta.x; s_pos.y += ImGui::GetIO().MouseDelta.y; }

        // Left Toast / Status badge
        {
            std::string toast_now;
            { std::lock_guard<std::mutex> lk(g_eng.toast_mtx); if (!g_eng.toast_msg.empty() && std::chrono::steady_clock::now() < g_eng.toast_until) toast_now = g_eng.toast_msg; }
            const char* lbl = toast_now.empty() ? "UE5.5" : toast_now.c_str();
            const ImVec2 tsz = CalcFontSz(lbl, 11.2f * S, true);
            const float pw = std::min((n0.x - pos.x) - 22.0f * S, tsz.x + 20.0f * S), ph = 24.0f * S;
            const ImVec2 p0(pos.x + 14.0f * S, topMidY - ph * 0.5f), p1(p0.x + pw, p0.y + ph);
            d->AddRectFilled(p0, p1, toast_now.empty() ? cardBg : mintBg, ph * 0.5f);
            DrawUiText(d, ImVec2(p0.x + 10.0f * S, p0.y + (ph - tsz.y) * 0.5f), 11.2f * S,
                       toast_now.empty() ? ink : IM_COL32(18, 42, 26, 255), lbl, true);
        }

        // 6-Tab Nav Bar
        static const char* kTabs[6] = { "Home", "Visuals", "Loot", "Combat", "Radar", "Settings" };
        DrawStudioRect(d, n0, n1, 12.0f * S, trackBg, border, 1.0f, dark, op, false);
        const float tw = (navW - tabPad * 2.0f) / 6.0f, th = navH - tabPad * 2.0f;
        for (int i = 0; i < 6; ++i) {
            const ImVec2 b0(n0.x + tabPad + i * tw, n0.y + tabPad), b1(b0.x + tw, b0.y + th);
            char tid[24]; std::snprintf(tid, sizeof(tid), "##dc_mt_%d", i);
            ImGui::SetCursorScreenPos(b0);
            if (ImGui::InvisibleButton(tid, ImVec2(tw, th))) cfg.active_page = i;
            const bool sel = (cfg.active_page == i);
            if (sel) DrawStudioRect(d, b0, b1, 9.0f * S, cardBg, WithAlphaU32(acc, 0.25f * op), 1.0f, dark, op, true);
            const ImVec2 ts = CalcFontSz(kTabs[i], 12.6f * S, sel);
            DrawUiText(d, ImVec2(b0.x + (tw - ts.x) * 0.5f, b0.y + (th - ts.y) * 0.5f), 12.6f * S,
                       sel ? WithAlphaU32(acc, op) : muted, kTabs[i], sel);
        }

        // Right version badge
        {
            const char* ver = "STUDIO · 2.2";
            const ImVec2 bsz = CalcFontSz(ver, 11.8f * S, true);
            DrawUiText(d, ImVec2(end.x - bsz.x - 16.0f * S, topMidY - bsz.y * 0.5f), 11.8f * S, muted, ver, true);
        }

        // Split Body
        const float outerPad = 14.0f * S, colGap = 12.0f * S, footerH = 30.0f * S;
        const float bodyY0 = pos.y + topBarH + 4.0f * S, bodyY1 = end.y - footerH;
        const float bodyH = std::max(150.0f * S, bodyY1 - bodyY0);
        const float colW = (size.x - outerPad * 2.0f - colGap) * 0.5f;
        const ImVec2 lb0(pos.x + outerPad, bodyY0), lb1(lb0.x + colW, bodyY1);
        const ImVec2 rb0(lb1.x + colGap, bodyY0), rb1(rb0.x + colW, bodyY1);
        DrawStudioRect(d, lb0, lb1, 16.0f * S, cardBg, border, 1.0f, dark, op, true);
        DrawStudioRect(d, rb0, rb1, 16.0f * S, cardBg, border, 1.0f, dark, op, true);

        const float cp = 14.0f * S;
        const ImVec2 lpPos(lb0.x + cp, lb0.y + cp), lpSz(colW - cp * 2, bodyH - cp * 2);
        const ImVec2 rpPos(rb0.x + cp, rb0.y + cp), rpSz(colW - cp * 2, bodyH - cp * 2);

        // LEFT COLUMN
        ImGui::SetCursorScreenPos(lpPos);
        ImGui::BeginChild("##dc_m_l", lpSz, false, ImGuiWindowFlags_NoBackground);
        {
            UpdateSmoothTouchScroll(g_eng.scroll_l, lpPos, lpSz, S, cfg.active_page);
            ImDrawList* ld = ImGui::GetWindowDrawList();
            const float lw = std::max(140.0f * S, ImGui::GetContentRegionAvail().x - 4.0f * S);
            const ImVec2 p0 = ImGui::GetCursorScreenPos();

            if (cfg.active_page == 0) {
                DrawUiText(ld, p0, 15.5f * S, ink, "Live Hunt Telemetry", true);
                ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + 28.0f * S));
                const ImVec2 tp0 = ImGui::GetCursorScreenPos();
                DrawStudioRect(ld, tp0, ImVec2(tp0.x + lw, tp0.y + 108.0f * S), 12.0f * S, trackBg, WithAlphaU32(acc, 0.35f * op), 1.0f, dark, op, false);
                char l1[128], l2[128], l3[128], l4[128];
                std::snprintf(l1, sizeof(l1), "PID: %d  ·  Map: %s  ·  GW: %s", ws.pid, ws.map_name.c_str(), ws.gw_diag.c_str());
                std::snprintf(l2, sizeof(l2), "Cam: %s (FOV %.1f)  ·  Combat: %s", ws.cam.valid ? "OK" : "WAIT", ws.cam.fov, ws.cbt_diag.c_str());
                std::snprintf(l3, sizeof(l3), "Hunter HP: %.0f/%.0f  Stam: %.0f  Atk: %.0f  Def: %.0f", ws.local_hp, ws.local_max_hp, ws.local_stam, ws.local_atk, ws.local_def);
                std::snprintf(l4, sizeof(l4), "Lvls: %d  ·  Boss: %d  ·  Small: %d  ·  Loot: %d  ·  Act: %d", ws.levels_scanned, ws.count_boss, ws.count_small, ws.count_loot, ws.total_actors);
                DrawUiText(ld, ImVec2(tp0.x + 11 * S, tp0.y + 10 * S), 12.6f * S, WithAlphaU32(acc, op), l1, true);
                DrawUiText(ld, ImVec2(tp0.x + 11 * S, tp0.y + 34 * S), 12.0f * S, ink, l2, false);
                DrawUiText(ld, ImVec2(tp0.x + 11 * S, tp0.y + 58 * S), 12.0f * S, ink, l3, false);
                DrawUiText(ld, ImVec2(tp0.x + 11 * S, tp0.y + 82 * S), 11.8f * S, muted, l4, false);
                ImGui::SetCursorScreenPos(ImVec2(tp0.x, tp0.y + 122.0f * S));

                const float pg = 8.0f * S, pw3 = (lw - pg * 2.0f) / 3.0f, ph = 38.0f * S;
                const ImVec2 bp = ImGui::GetCursorScreenPos();
                if (DrawActionPill("##m_p1", "Hunt Only", pw3, ph, S, WithAlphaU32(acc, op), IM_COL32(255,255,255,255), 0, dark, op, g_eng.scroll_l)) {
                    cfg.esp_enabled = true; cfg.esp_boss_only = false; cfg.radar_enabled = true; cfg.loot_treasures = cfg.loot_flora = cfg.loot_endemic = cfg.loot_world = false;
                    SetToast("Preset: Hunt Only (All Mobs)");
                }
                ImGui::SetCursorScreenPos(ImVec2(bp.x + pw3 + pg, bp.y));
                if (DrawActionPill("##m_p2", "Hunt + Loot", pw3, ph, S, trackBg, ink, border, dark, op, g_eng.scroll_l)) {
                    cfg.esp_enabled = true; cfg.esp_boss_only = false; cfg.radar_enabled = true;
                    cfg.loot_treasures = true; cfg.loot_flora = true; cfg.loot_endemic = true;
                    cfg.loot_show_labels = false; cfg.loot_auto_grab = true; cfg.loot_fast_gather = true;
                    SetToast("Preset: Hunt + Clean Auto Grab");
                }
                ImGui::SetCursorScreenPos(ImVec2(bp.x + (pw3 + pg) * 2.0f, bp.y));
                if (DrawActionPill("##m_p3", "All OFF", pw3, ph, S, trackBg, ink, border, dark, op, g_eng.scroll_l)) {
                    cfg.esp_enabled = cfg.radar_enabled = cfg.loot_show_labels = cfg.loot_treasures = cfg.loot_flora = cfg.loot_endemic = cfg.loot_world = false;
                    cfg.loot_auto_grab = cfg.loot_fast_gather = cfg.loot_auto_open = cfg.tp_enabled = false;
                    cfg.cbt_dmg_mult = cfg.cbt_inst_part_break = cfg.cbt_mob_one_hp = cfg.cbt_crit_100 = cfg.cbt_weakspot = cfg.cbt_hp_mult = cfg.cbt_invincible = cfg.cbt_def_mult = false;
                    cfg.cbt_inf_stamina = cfg.cbt_inf_gauge = cfg.cbt_hunter_speed = cfg.cbt_mon_slow = cfg.cbt_zero_mon_atk = cfg.cbt_zero_weight = cfg.cbt_mob_magnet = cfg.cbt_boss_exhaust = false;
                    SetToast("All OFF (Vanilla)");
                }
            } else if (cfg.active_page == 1) {
                DrawUiText(ld, p0, 15.5f * S, ink, "Monster ESP (Read-Only)", true);
                ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + 26.0f * S));
                DrawFlatToggleRow("##mv_en", "Enable Monster ESP", "Clean bars (no boxes)", &cfg.esp_enabled, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##mv_hp", "Live HP Bar", "Exact Health / MaxHP", &cfg.esp_hp_bar, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##mv_rg", "Rage Meter", "Boss enrage bar", &cfg.esp_rage_bar, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##mv_ex", "Exhaust Bar", "Boss stamina bar", &cfg.esp_exhaust_bar, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##mv_nm", "Monster Name", "English name & HP", &cfg.esp_name, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##mv_ds", "Distance", "Meters (m)", &cfg.esp_distance, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##mv_ln", "Snaplines", "Target guide line", &cfg.esp_line, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##mv_al", "Offscreen Boss Arrows", "Directional alert", &cfg.esp_alert, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##mv_ct", "Top Counter Pill", "Boss / Small / Loot", &cfg.esp_count, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##mv_bo", "Hide Small Mobs", "Keep OFF for all mobs", &cfg.esp_boss_only, lw, S, cfg, g_eng.scroll_l, false);
            } else if (cfg.active_page == 2) {
                DrawUiText(ld, p0, 15.5f * S, ink, "Loot, Grab, Open & TP", true);
                ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + 26.0f * S));
                DrawFlatToggleRow("##ml_ag", "Auto Grab (Vacuum)", "Pull real loot to hunter", &cfg.loot_auto_grab, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##ml_fg", "Fast Gather (Skip Anim)", "3.5x anim while looting", &cfg.loot_fast_gather, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##ml_ao", "Auto Open (UI-Safe)", "Off in Shop/Bag, max 5 taps", &cfg.loot_auto_open, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##ml_tp", "Auto-TP (ON / OFF)", "Lock Mob or Farm Loot", &cfg.tp_enabled, lw, S, cfg, g_eng.scroll_l);
                static const char* kTpM[3] = { "Lock Mob", "Farm Chest", "Farm Loot" };
                DrawPillSeg("##ml_tm", &cfg.tp_mode, kTpM, 3, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##ml_lb", "Show Loot ESP Names", "Keep OFF for clean screen", &cfg.loot_show_labels, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##ml_tr", "Treasures & Chests", "Gold tier chests", &cfg.loot_treasures, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##ml_fl", "Herbs / Honey / Wheat", "Flora & Gather Nodes", &cfg.loot_flora, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##ml_en", "Endemic & FlashFlies", "Toads, bugs & flies", &cfg.loot_endemic, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##ml_wd", "Traps & Fishing", "Vine traps & spots", &cfg.loot_world, lw, S, cfg, g_eng.scroll_l, false);
            } else if (cfg.active_page == 3) {
                DrawUiText(ld, p0, 15.5f * S, ink, "Combat Lab (Heap-Only)", true);
                ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + 26.0f * S));
                DrawFlatToggleRow("##mc_dm", "Damage Multiplier", "EffectiveAtkFloor 1-1000x", &cfg.cbt_dmg_mult, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##mc_pb", "Instant Part Break", "First-hit +100k break", &cfg.cbt_inst_part_break, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##mc_1h", "Mob 1-HP", "Set nearby mobs to 1 HP", &cfg.cbt_mob_one_hp, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##mc_cr", "100% Crit (Affinity)", "Max AffinityRate", &cfg.cbt_crit_100, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##mc_ws", "Weakspot Ratio", "Monster dmg ratio", &cfg.cbt_weakspot, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##mc_hp", "HP Multiplier", "MaxHP x1-1000 + fill", &cfg.cbt_hp_mult, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##mc_iv", "Godmode + Auto-Heal", "Invincible + full HP", &cfg.cbt_invincible, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##mc_df", "Defense Multiplier", "Defence & DmgRes%", &cfg.cbt_def_mult, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##mc_st", "Inf Stamina & Glider", "Player + Pet + Food", &cfg.cbt_inf_stamina, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##mc_gg", "Inf Weapon & Ult", "Bow / HBG / Combine", &cfg.cbt_inf_gauge, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##mc_sp", "Hunter Speed", "TimeDilation boost", &cfg.cbt_hunter_speed, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##mc_ms", "Monster Slow", "Move & Atk slow", &cfg.cbt_mon_slow, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##mc_za", "Zero Monster Attack", "0-Dmg tank mode", &cfg.cbt_zero_mon_atk, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##mc_wt", "Zero Bag Weight", "Unlimited carry", &cfg.cbt_zero_weight, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##mc_mg", "Mob Magnet (Vacuum)", "Pull mobs to weapon", &cfg.cbt_mob_magnet, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##mc_ex", "Boss Exhaust & No-Rage", "Lock Stam=0 & Rage=0", &cfg.cbt_boss_exhaust, lw, S, cfg, g_eng.scroll_l, false);
            } else if (cfg.active_page == 4) {
                DrawUiText(ld, p0, 15.5f * S, ink, "2D Tactical Radar", true);
                ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + 26.0f * S));
                DrawFlatToggleRow("##mr_en", "Circular 2D Radar", "Draggable anywhere", &cfg.radar_enabled, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##mr_rt", "Rotate With Camera", "Live UE5 Yaw", &cfg.radar_rotate, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##mr_lt", "Plot Treasures & Loot", "Show resource blips", &cfg.radar_show_loot, lw, S, cfg, g_eng.scroll_l, false);
            } else {
                DrawUiText(ld, p0, 15.5f * S, ink, "Display & Stealth", true);
                ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + 26.0f * S));
                if (DrawFlatToggleRow("##ms_sp", "Protected Layer", "Hide from capture", &cfg.streamproof, lw, S, cfg, g_eng.scroll_l))
                    g_eng.streamproof_flag.store(cfg.streamproof, std::memory_order_relaxed);
                static const char* kMs[3] = { "Compact", "Large Menu", "XL Menu" };
                DrawPillSeg("##ms_sz", &cfg.menu_size, kMs, 3, lw, S, cfg, g_eng.scroll_l);
                static const char* kPm[3] = { "Full Pill", "Stealth Dot", "Ghost" };
                DrawPillSeg("##ms_pm", &cfg.pill_mode, kPm, 3, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##ms_td", "Touch Debug Dot", "Show live tap point", &cfg.show_touch_dot, lw, S, cfg, g_eng.scroll_l, false);
                ImGui::Dummy(ImVec2(1, 6 * S));
                DrawGlassSlider("##ms_op", "Menu Opacity", &cfg.ui_alpha, 0.60f, 1.0f, "%.2f", lw, S, cfg, g_eng.scroll_l);
                static const char* kRot[5] = { "Auto", "0°", "90°", "180°", "270°" };
                int ridx = cfg.touch_rot_override + 1;
                if (DrawPillSeg("##ms_rt", &ridx, kRot, 5, lw, S, cfg, g_eng.scroll_l)) cfg.touch_rot_override = ridx - 1;
            }
        }
        ImGui::EndChild();

        // RIGHT COLUMN
        ImGui::SetCursorScreenPos(rpPos);
        ImGui::BeginChild("##dc_m_r", rpSz, false, ImGuiWindowFlags_NoBackground);
        {
            UpdateSmoothTouchScroll(g_eng.scroll_r, rpPos, rpSz, S, cfg.active_page);
            ImDrawList* rd = ImGui::GetWindowDrawList();
            const float rw = std::max(140.0f * S, ImGui::GetContentRegionAvail().x - 4.0f * S);
            const float cg = 8.0f * S, hw = (rw - cg) * 0.5f;
            const ImVec2 p0 = ImGui::GetCursorScreenPos();

            if (cfg.active_page == 0) {
                DrawUiText(rd, p0, 15.5f * S, ink, "Tools & Capture", true);
                ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + 28.0f * S));
                const float bh = 44.0f * S;
                const ImVec2 a0 = ImGui::GetCursorScreenPos();
                if (DrawActionPill("##mh_sh", "Screenshot (PNG)", hw, bh, S, WithAlphaU32(acc, op), IM_COL32(255,255,255,255), 0, dark, op, g_eng.scroll_r))
                    TriggerRootScreenshot();
                ImGui::SetCursorScreenPos(ImVec2(a0.x + hw + cg, a0.y));
                const bool isRec = g_eng.record_pid.load() > 0;
                if (DrawActionPill("##mh_rc", isRec ? "Stop Record" : "Screen Record", hw, bh, S,
                                   isRec ? IM_COL32(226,56,72,255) : trackBg, isRec ? IM_COL32(255,255,255,255) : ink, border, dark, op, g_eng.scroll_r))
                    ToggleRootScreenRecord();
                ImGui::SetCursorScreenPos(ImVec2(a0.x, a0.y + bh + 10 * S));
                const ImVec2 a1 = ImGui::GetCursorScreenPos();
                if (DrawActionPill("##mh_sv", "Save Config", hw, bh, S, mintBg, IM_COL32(18,42,26,255), 0, dark, op, g_eng.scroll_r))
                    SaveConfigToFile(cfg);
                ImGui::SetCursorScreenPos(ImVec2(a1.x + hw + cg, a1.y));
                if (DrawActionPill("##mh_dg", "Save Diag Log", hw, bh, S, trackBg, ink, border, dark, op, g_eng.scroll_r))
                    g_eng.dump_debug_req.store(true);
                ImGui::SetCursorScreenPos(ImVec2(a1.x, a1.y + bh + 10 * S));
                const ImVec2 a2 = ImGui::GetCursorScreenPos();
                if (DrawActionPill("##mh_tpm", "TP Nearest Mob", hw, bh, S, trackBg, ink, border, dark, op, g_eng.scroll_r)) {
                    g_eng.tp_target_req.store(1, std::memory_order_release); g_eng.cfg_dirty.store(true);
                }
                ImGui::SetCursorScreenPos(ImVec2(a2.x + hw + cg, a2.y));
                if (DrawActionPill("##mh_tpt", "TP Treasure", hw, bh, S, trackBg, ink, border, dark, op, g_eng.scroll_r)) {
                    g_eng.tp_target_req.store(2, std::memory_order_release); g_eng.cfg_dirty.store(true);
                }
                ImGui::SetCursorScreenPos(ImVec2(a2.x, a2.y + bh + 10 * S));
                const ImVec2 a3 = ImGui::GetCursorScreenPos();
                if (DrawActionPill("##mh_tps", "Save Pos", hw, bh, S, trackBg, ink, border, dark, op, g_eng.scroll_r)) {
                    g_eng.tp_target_req.store(4, std::memory_order_release); g_eng.cfg_dirty.store(true);
                }
                ImGui::SetCursorScreenPos(ImVec2(a3.x + hw + cg, a3.y));
                if (DrawActionPill("##mh_tpr", "Return Pos", hw, bh, S, trackBg, ink, border, dark, op, g_eng.scroll_r)) {
                    g_eng.tp_target_req.store(5, std::memory_order_release); g_eng.cfg_dirty.store(true);
                }
            } else if (cfg.active_page == 1) {
                DrawUiText(rd, p0, 15.5f * S, ink, "ESP Range & W2S", true);
                ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + 26.0f * S));
                DrawGlassSlider("##mv_md", "Max Monster Distance", &cfg.monster_max_dist, 40.0f, 500.0f, "%.0f m", rw, S, cfg, g_eng.scroll_r);
                static const char* kAsp[3] = { "Auto W2S", "XFOV", "YFOV 16:9" };
                DrawPillSeg("##mv_as", &cfg.w2s_aspect_mode, kAsp, 3, rw, S, cfg, g_eng.scroll_r);
                static const char* kLn[3] = { "Top", "Center", "Bottom" };
                DrawPillSeg("##mv_la", &cfg.esp_line_target, kLn, 3, rw, S, cfg, g_eng.scroll_r);
            } else if (cfg.active_page == 2) {
                DrawUiText(rd, p0, 15.5f * S, ink, "Grab, Open & TP Tuning", true);
                ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + 26.0f * S));
                DrawGlassSlider("##ml_gd", "Grab Distance", &cfg.loot_grab_dist, 5.0f, 120.0f, "%.0f m", rw, S, cfg, g_eng.scroll_r);
                DrawGlassSlider("##ml_oi", "Auto Open Delay", &cfg.loot_open_interval, 0.35f, 2.0f, "%.2f s", rw, S, cfg, g_eng.scroll_r);
                DrawGlassSlider("##ml_ox", "Open Btn X (Aim Ring)", &cfg.loot_open_tap_x, 0.10f, 0.95f, "%.2f", rw, S, cfg, g_eng.scroll_r);
                DrawGlassSlider("##ml_oy", "Open Btn Y (Aim Ring)", &cfg.loot_open_tap_y, 0.10f, 0.95f, "%.2f", rw, S, cfg, g_eng.scroll_r);
                DrawGlassSlider("##ml_th", "TP Height Offset", &cfg.tp_height, 0.0f, 250.0f, "%.0f cm", rw, S, cfg, g_eng.scroll_r);
                DrawGlassSlider("##ml_td", "TP Farm Hop Delay", &cfg.tp_hop_delay, 0.8f, 6.0f, "%.1f s", rw, S, cfg, g_eng.scroll_r);
                const ImVec2 lb_p = ImGui::GetCursorScreenPos();
                if (DrawActionPill("##ml_nx", "Next Target", hw, 36.0f * S, S, trackBg, ink, border, dark, op, g_eng.scroll_r)) {
                    g_eng.tp_target_req.store(3, std::memory_order_release); g_eng.cfg_dirty.store(true);
                }
                ImGui::SetCursorScreenPos(ImVec2(lb_p.x + hw + cg, lb_p.y));
                if (DrawActionPill("##ml_rv", "Reset Visited", hw, 36.0f * S, S, trackBg, ink, border, dark, op, g_eng.scroll_r)) {
                    g_eng.tp_target_req.store(6, std::memory_order_release); g_eng.cfg_dirty.store(true);
                }
                ImGui::SetCursorScreenPos(ImVec2(lb_p.x, lb_p.y + 44.0f * S));
                DrawGlassSlider("##ml_md", "Max Loot ESP Dist", &cfg.loot_max_dist, 15.0f, 200.0f, "%.0f m", rw, S, cfg, g_eng.scroll_r);
                DrawGlassSlider("##ml_mc", "Max Loot Labels", &cfg.loot_max_shown, 4.0f, 48.0f, "%.0f items", rw, S, cfg, g_eng.scroll_r);
                DrawGlassSlider("##ml_ts", "Loot Text Size", &cfg.loot_text_size, 11.0f, 20.0f, "%.1f px", rw, S, cfg, g_eng.scroll_r);
            } else if (cfg.active_page == 3) {
                char hdr[96]; std::snprintf(hdr, sizeof(hdr), "Snap %.0f · Atk %.0f · %s", ws.local_snap_atk, ws.local_atk, ws.cbt_diag.c_str());
                DrawUiText(rd, p0, 14.2f * S, WithAlphaU32(acc, op), hdr, true);
                ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + 26.0f * S));
                DrawGlassSlider("##mc_ds", "Damage Multiplier", &cfg.cbt_dmg_scale, 1.0f, 1000.0f, "%.0fx", rw, S, cfg, g_eng.scroll_r);
                DrawGlassSlider("##mc_hp", "HP Multiplier", &cfg.cbt_hp_scale, 1.0f, 1000.0f, "%.0fx", rw, S, cfg, g_eng.scroll_r);
                DrawGlassSlider("##mc_ws", "Weakspot Ratio", &cfg.cbt_weakspot_scale, 1.0f, 10.0f, "%.1fx", rw, S, cfg, g_eng.scroll_r);
                DrawGlassSlider("##mc_df", "Defense Multiplier", &cfg.cbt_def_scale, 1.0f, 20.0f, "%.1fx", rw, S, cfg, g_eng.scroll_r);
                DrawGlassSlider("##mc_hs", "Hunter Speed (Safe)", &cfg.cbt_hunter_speed_val, 1.0f, 1.8f, "%.2fx", rw, S, cfg, g_eng.scroll_r);
                DrawGlassSlider("##mc_ms", "Monster Slow (Safe)", &cfg.cbt_mon_slow_val, 0.20f, 1.0f, "%.2fx", rw, S, cfg, g_eng.scroll_r);
                DrawGlassSlider("##mc_md", "Mob Magnet Dist", &cfg.cbt_mob_magnet_dist, 5.0f, 100.0f, "%.0f m", rw, S, cfg, g_eng.scroll_r);
            } else if (cfg.active_page == 4) {
                DrawUiText(rd, p0, 15.5f * S, ink, "Radar Sizing", true);
                ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + 26.0f * S));
                DrawGlassSlider("##mr_rg", "Radar Range", &cfg.radar_range, 40.0f, 350.0f, "%.0f m", rw, S, cfg, g_eng.scroll_r);
                DrawGlassSlider("##mr_sz", "Radar Diameter", &cfg.radar_size, 130.0f, 300.0f, "%.0f px", rw, S, cfg, g_eng.scroll_r);
            } else {
                DrawUiText(rd, p0, 15.5f * S, ink, "Theme & Profile", true);
                ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + 26.0f * S));
                static const char* kTh[THEME_COUNT] = { "Dawn", "Sky", "Night", "Amber", "Cyan", "Emerald", "Light Glass", "Sakura" };
                for (int ti = 0; ti < THEME_COUNT; ti += 2) {
                    const ImVec2 r0 = ImGui::GetCursorScreenPos();
                    for (int k = 0; k < 2 && (ti + k) < THEME_COUNT; ++k) {
                        const int idx = ti + k;
                        ImGui::SetCursorScreenPos(ImVec2(r0.x + k * (hw + cg), r0.y));
                        char tid[24]; std::snprintf(tid, sizeof(tid), "##mt_%d", idx);
                        const bool sel = (cfg.theme_id == idx);
                        if (DrawActionPill(tid, kTh[idx], hw, 30.0f * S, S, sel ? WithAlphaU32(ThemeAccentCol(idx), op) : trackBg,
                                           sel ? IM_COL32(255,255,255,255) : ink, border, dark, op, g_eng.scroll_r))
                            cfg.theme_id = idx;
                    }
                    ImGui::SetCursorScreenPos(ImVec2(r0.x, r0.y + 36.0f * S));
                }
                ImGui::Dummy(ImVec2(1, 6 * S));
                const ImVec2 b0 = ImGui::GetCursorScreenPos();
                if (DrawActionPill("##ms_rl", "Reload Profile", hw, 40.0f * S, S, trackBg, ink, border, dark, op, g_eng.scroll_r)) {
                    g_eng.reload_ini_req.store(true); g_eng.cfg_dirty.store(true);
                }
                ImGui::SetCursorScreenPos(ImVec2(b0.x + hw + cg, b0.y));
                const bool sealed = g_eng.hook_sealed.load();
                if (DrawActionPill("##ms_sl", sealed ? "Hook Sealed" : "Seal Hook", hw, 40.0f * S, S,
                                   sealed ? mintBg : trackBg, sealed ? IM_COL32(18,42,26,255) : ink, border, dark, op, g_eng.scroll_r)) {
                    if (!sealed) { g_eng.seal_hook_req.store(true); g_eng.cfg_dirty.store(true); }
                }
                ImGui::SetCursorScreenPos(ImVec2(b0.x, b0.y + 48.0f * S));
                const ImVec2 b1 = ImGui::GetCursorScreenPos();
                if (DrawActionPill("##ms_rs", "Reset Defaults", hw, 40.0f * S, S, trackBg, ink, border, dark, op, g_eng.scroll_r)) {
                    const int kt = cfg.theme_id; cfg = OverlayConfig{}; cfg.menu_open = true; cfg.active_page = 5; cfg.theme_id = kt;
                    SetToast("Defaults restored");
                }
                ImGui::SetCursorScreenPos(ImVec2(b1.x + hw + cg, b1.y));
                if (DrawActionPill("##ms_ex", "Exit Menu", hw, 40.0f * S, S, IM_COL32(220,48,66,255), IM_COL32(255,255,255,255), 0, dark, op, g_eng.scroll_r)) {
                    g_eng.exit_requested.store(true); g_eng.running.store(false);
                }
            }
        }
        ImGui::EndChild();
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

static void RenderStudioUi(const WorldSnapshot& ws, float sw, float sh) {
    OverlayConfig cfg;
    { std::lock_guard<std::mutex> lk(g_eng.cfg_mtx); cfg = g_eng.cfg; }
    const float s_mul = (cfg.menu_size == 0) ? 0.88f : (cfg.menu_size == 2 ? 1.24f : 1.12f);
    const float S = std::clamp((std::min(sw, sh) / 680.0f) * s_mul, 0.80f, 1.90f);
    RenderRadar2D(ws, cfg, sw, sh);
    RenderControlCenter(ws, cfg, sw, sh, S);
    DrawDynamicIsland(cfg, sw, sh, S);
    if (cfg.menu_open && cfg.active_page == 2 && cfg.loot_auto_open) {
        ImDrawList* fdl = ImGui::GetForegroundDrawList();
        const ImVec2 tp(std::clamp(cfg.loot_open_tap_x, 0.10f, 0.95f) * sw,
                        std::clamp(cfg.loot_open_tap_y, 0.10f, 0.95f) * sh);
        fdl->AddCircle(tp, 22.0f * S, IM_COL32(64, 232, 255, 240), 24, 2.5f * S);
        fdl->AddLine(ImVec2(tp.x - 14.0f * S, tp.y), ImVec2(tp.x + 14.0f * S, tp.y), IM_COL32(64, 232, 255, 240), 2.0f * S);
        fdl->AddLine(ImVec2(tp.x, tp.y - 14.0f * S), ImVec2(tp.x, tp.y + 14.0f * S), IM_COL32(64, 232, 255, 240), 2.0f * S);
        DrawUiText(fdl, ImVec2(tp.x - 24.0f * S, tp.y + 26.0f * S), 13.0f * S, IM_COL32(64, 232, 255, 255), "[OPEN]", true);
    }
    if (cfg.show_touch_dot) {
        std::lock_guard<std::mutex> lk(g_eng.touch_mtx);
        if (g_eng.touch_active)
            ImGui::GetForegroundDrawList()->AddCircleFilled(ImVec2(g_eng.last_touch_x, g_eng.last_touch_y), 14.0f, IM_COL32(59, 130, 246, 220), 16);
    }
    {
        std::lock_guard<std::mutex> lk(g_eng.cfg_mtx);
        if (std::memcmp(&g_eng.cfg, &cfg, sizeof(OverlayConfig)) != 0) {
            g_eng.cfg = cfg;
            g_eng.cfg_dirty.store(true, std::memory_order_release);
        }
    }
}

// =========================================================================
// EGL + GLES3 Render Thread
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
    io.MouseDragThreshold = 4.0f;

    ImFontConfig fc; fc.FontDataOwnedByAtlas = false; fc.OversampleH = 2; fc.OversampleV = 1;
    g_eng.body_font  = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(StudioUI::RegularFontData), StudioUI::RegularFontDataSize, 24.0f, &fc);
    g_eng.title_font = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(StudioUI::HeadingFontData), StudioUI::HeadingFontDataSize, 26.0f, &fc);
    if (!g_eng.body_font) g_eng.body_font = io.Fonts->AddFontDefault();
    if (!g_eng.title_font) g_eng.title_font = g_eng.body_font;
    io.FontDefault = g_eng.body_font;
    ImGui_ImplOpenGL3_Init("#version 300 es");

    byte_mem::Client cam_cli;
    auto try_attach_cam = [&]() {
        if (cam_cli.IsOpen()) return;
        int sfd = g_eng.shared_drv_fd.exchange(-1, std::memory_order_acq_rel);
        if (sfd >= 0 && cam_cli.AdoptFd(sfd)) return;
        if (!g_eng.hook_sealed.load()) {
            if (!cam_cli.Open(g_eng.dev_path)) { const std::string fb = DC_STR("/dev/diag_ipc0"); cam_cli.Open(fb); }
        }
    };
    try_attach_cam();
    int32_t cam_pid = 0;

    auto prev_tp = std::chrono::steady_clock::now();
    int idle_frames = 0;
    while (g_eng.running.load(std::memory_order_relaxed)) {
        {
            std::lock_guard<std::mutex> lk(g_eng.win_mtx);
            if (g_eng.has_pending_win) {
                ANativeWindow* old = g_eng.active_win;
                g_eng.active_win = g_eng.pending_win;
                g_eng.pending_win = nullptr; g_eng.has_pending_win = false;
                bind_win(g_eng.active_win);
                if (old) ANativeWindow_release(old);
            }
        }
        const auto now_tp = std::chrono::steady_clock::now();
        io.DeltaTime = std::clamp(std::chrono::duration<float>(now_tp - prev_tp).count(), 1.0f / 240.0f, 0.1f);
        prev_tp = now_tp;
        const int w = g_eng.screen_w.load(), h = g_eng.screen_h.load();
        io.DisplaySize = ImVec2(static_cast<float>(w), static_cast<float>(h));

        {
            std::vector<TouchEvent> evs;
            { std::lock_guard<std::mutex> lk(g_eng.touch_mtx); evs.swap(g_eng.touch_queue); }
            for (const auto& ev : evs) { io.AddMousePosEvent(ev.x, ev.y); io.AddMouseButtonEvent(0, ev.down); }
        }

        OverlayConfig cfg; { std::lock_guard<std::mutex> lk(g_eng.cfg_mtx); cfg = g_eng.cfg; }
        const bool any_vis = cfg.menu_open || cfg.esp_enabled || cfg.radar_enabled ||
                             (cfg.loot_show_labels && (cfg.loot_treasures || cfg.loot_flora || cfg.loot_endemic || cfg.loot_world)) ||
                             cfg.show_touch_dot || (g_eng.record_pid.load() > 0);
        const bool had_touch = g_eng.touch_dirty.exchange(false, std::memory_order_acq_rel);
        const bool want_shot = g_eng.shot_requested.load();
        if (!any_vis && !had_touch && !want_shot) {
            if (++idle_frames > 3) {
                for (int sl = 0; sl < 12 && g_eng.running.load(); ++sl) {
                    if (g_eng.touch_dirty.load() || g_eng.shot_requested.load() || g_eng.cfg_dirty.load()) break;
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                }
                continue;
            }
        } else { idle_frames = 0; }

        WorldSnapshot ws; { std::lock_guard<std::mutex> lk(g_eng.snap_mtx); ws = g_eng.snap; }
        if (any_vis && ws.gworld != 0) {
            const int32_t lpid = g_eng.live_pid.load();
            const uint64_t lcm = g_eng.live_cam_mgr.load(std::memory_order_acquire);
            if (lpid > 0 && IsValidPtr(lcm)) {
                try_attach_cam();
                if (cam_cli.IsOpen()) {
                    if (lpid != cam_pid) { cam_cli.SetTargetPid(lpid); cam_pid = lpid; }
                    Ue5Camera fc_cam{};
                    const bool dbl = g_eng.live_lwc_dbl.load();
                    if (ReadValidUe5Pov(cam_cli, lcm, g_eng.live_pov_p1.load(), dbl, fc_cam) ||
                        ReadValidUe5Pov(cam_cli, lcm, g_eng.live_pov_p2.load(), dbl, fc_cam)) {
                        ws.cam = fc_cam;
                    }
                }
            }
        }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui::NewFrame();
        RenderMhoEsp(ws, cfg, static_cast<float>(w), static_cast<float>(h));
        RenderStudioUi(ws, static_cast<float>(w), static_cast<float>(h));
        ImGui::Render();

        glViewport(0, 0, w, h);
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        if (g_eng.shot_requested.exchange(false, std::memory_order_acq_rel)) {
            const bool inc = !cfg.streamproof;
            std::vector<uint8_t> flipped;
            if (inc && w > 0 && h > 0 && w <= 4096 && h <= 4096) {
                const size_t rb = static_cast<size_t>(w) * 4u;
                std::vector<uint8_t> raw(rb * static_cast<size_t>(h));
                glFinish();
                glPixelStorei(GL_PACK_ALIGNMENT, 1);
                glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, raw.data());
                flipped.resize(raw.size());
                for (int row = 0; row < h; ++row)
                    std::memcpy(flipped.data() + static_cast<size_t>(row) * rb, raw.data() + static_cast<size_t>(h - 1 - row) * rb, rb);
            }
            std::lock_guard<std::mutex> lk(g_eng.shot_mtx);
            g_eng.shot_w = w; g_eng.shot_h = h; g_eng.shot_include_overlay = inc;
            g_eng.shot_rgba.swap(flipped); g_eng.shot_ready = true;
        }
        eglSwapBuffers(dpy, egl_surf);
    }

    const pid_t rec = g_eng.record_pid.exchange(-1);
    if (rec > 0) { kill(rec, SIGINT); int st = 0; waitpid(rec, &st, 0); }
    ImGui_ImplOpenGL3_Shutdown();
    ImGui::DestroyContext();
    if (egl_surf != EGL_NO_SURFACE) { eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT); eglDestroySurface(dpy, egl_surf); }
    eglDestroyContext(dpy, ctx);
    eglTerminate(dpy);
    std::lock_guard<std::mutex> lk(g_eng.win_mtx);
    if (g_eng.active_win)  { ANativeWindow_release(g_eng.active_win);  g_eng.active_win  = nullptr; }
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
    g_eng.running.store(true);
    g_eng.touch_thread  = std::thread(TouchThreadMain);
    g_eng.reader_thread = std::thread(ReaderThreadMain);
    g_eng.tap_thread    = std::thread(AutoOpenTapThreadMain);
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
    if (g_eng.tap_thread.joinable())    g_eng.tap_thread.join();
    int rem = g_eng.shared_drv_fd.exchange(-1, std::memory_order_acq_rel);
    if (rem >= 0) ::close(rem);
    g_eng.seal_hook_req.store(false);
}

JNIEXPORT jboolean JNICALL Java_DisplayCompositorHost_nativeIsRunning(JNIEnv*, jclass) {
    return g_eng.running.load() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_DisplayCompositorHost_nativeIsProtected(JNIEnv*, jclass) {
    return g_eng.streamproof_flag.load() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jbyteArray JNICALL Java_DisplayCompositorHost_nativeTakeFrame(JNIEnv* env, jclass, jintArray jmeta) {
    std::vector<uint8_t> rgba;
    int w = 0, h = 0; bool inc = true;
    {
        std::lock_guard<std::mutex> lk(g_eng.shot_mtx);
        if (!g_eng.shot_ready) return nullptr;
        g_eng.shot_ready = false; w = g_eng.shot_w; h = g_eng.shot_h; inc = g_eng.shot_include_overlay;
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

JNIEXPORT void JNICALL Java_DisplayCompositorHost_nativeNotifyToast(JNIEnv* env, jclass, jstring jmsg) {
    if (!jmsg) return;
    const char* cmsg = env->GetStringUTFChars(jmsg, nullptr);
    if (cmsg) { SetToast(cmsg, 3000); env->ReleaseStringUTFChars(jmsg, cmsg); }
}

} // extern "C"
