#!/usr/bin/env python3
"""
BYTE Engineering — CODM Stage 3.9 Patcher
  1) overlay/byte_overlay.cpp:
       - Silent Aim (S-Aim): Fire-Synced Quaternion Snap + Vanilla Camera Snap-Back
       - Aim Bone Priority: Head / Body / Near Crosshair (4-bone screen-space solver)
       - Target Priority: Near Crosshair / Closest Distance / Lowest HP
       - 10-Finger Fire-Zone Trigger + Cyan [FIRE] Calibration Ring + Velocity Lead
       - Upgraded Soft Aimlock (shares Head / Body / Near Crosshair priority)
       - Zero plaintext stealth leaks; strict All-OFF boot; compatible with BYTE_NO_TEXT_PATCH
  2) client/codm_auto_update.cpp:
       - 100% Read-Only S-Aim Recon Pass -> /sdcard/Download/codm_saim_recon.txt
         (weapon/fire-ray TiMi method reflection + ELF .text code cave & .bss slot scan)
"""
import os
import sys

OV_PATH = "overlay/byte_overlay.cpp"
AU_PATH = "client/codm_auto_update.cpp"


def replace_once(src: str, old: str, new: str, label: str) -> str:
    cnt = src.count(old)
    if cnt != 1:
        sys.exit(f"[FAIL] Anchor '{label}' matched {cnt} times (expected 1).")
    return src.replace(old, new, 1)


def patch_overlay() -> None:
    if not os.path.exists(OV_PATH):
        sys.exit(f"[ERROR] Missing {OV_PATH}")
    with open(OV_PATH, "r", encoding="utf-8") as f:
        ov = f.read()

    if "saim_bone_prio" in ov:
        print(f"[SKIP] {OV_PATH} already patched with Stage 3.9 S-Aim.")
        return

    # 1. Bump config version 306 -> 307 (keeps All-OFF defaults clean)
    ov = replace_once(
        ov,
        "static constexpr int kConfigVersion = 306;",
        "static constexpr int kConfigVersion = 307;",
        "kConfigVersion",
    )

    # 2. Add S-Aim & Aim Priority settings to OverlayConfig (strictly OFF on boot)
    ov = replace_once(
        ov,
        """    // Native COW Aim Assist (GetAssitAimSpeed) + Soft Aimlock (Strictly OFF on boot; auto-restores on OFF/Exit!)
    bool aa_native_enabled = false;
    float aa_strength = 3.5f;        // Native GetAssitAimSpeed return float (1.0 .. 12.0)
    bool aim_lock_enabled = false;   // Optional external quaternion smooth pull
    bool aim_touch_only = true;      // Passive safety filter: Soft Aimlock only pulls while screen is touched
    int aim_target_bone = 0;         // 0=Head, 1=Chest
    float aim_smooth = 0.16f;        // Blend factor per tick (0.05 .. 0.45)""",
        """    // Silent Aim (S-Aim: Fire-Synced Quaternion Snap + Camera Restore; Strictly OFF on boot!)
    bool saim_enabled = false;
    int saim_bone_prio = 2;          // 0=Head, 1=Body, 2=Near Crosshair (Head/Neck/Body/Hips)
    int saim_target_prio = 0;        // 0=Near Crosshair, 1=Closest Dist, 2=Lowest HP
    int saim_trigger = 0;            // 0=Fire Button Zone, 1=Any Touch, 2=Always
    bool saim_snap_restore = true;   // Restore pre-shot camera quaternion on fire release
    bool saim_skip_bots = false;     // Skip AI bots when locked
    float saim_fov = 160.0f;         // 40..360 px
    float saim_strength = 1.00f;     // 0.50..1.00 (1.00 = instant 1-frame snap)
    float saim_lead = 0.05f;         // 0.00..0.20 s velocity lead
    float saim_fire_x = 0.84f;       // Normalized Fire button X (0.10..0.95)
    float saim_fire_y = 0.72f;       // Normalized Fire button Y (0.10..0.95)
    float saim_fire_r = 0.11f;       // Fire zone radius fraction of min(sw,sh)

    // Native COW Aim Assist (GetAssitAimSpeed) + Soft Aimlock (Strictly OFF on boot; auto-restores on OFF/Exit!)
    bool aa_native_enabled = false;
    float aa_strength = 3.5f;        // Native GetAssitAimSpeed return float (1.0 .. 12.0)
    bool aim_lock_enabled = false;   // Optional external quaternion smooth pull
    bool aim_touch_only = true;      // Passive safety filter: Soft Aimlock only pulls while screen is touched
    int aim_target_bone = 2;         // 0=Head, 1=Body, 2=Near Crosshair
    float aim_smooth = 0.16f;        // Blend factor per tick (0.05 .. 0.45)""",
        "OverlayConfig_saim",
    )

    # 3. Store live Neck / Chest / Hips aim bones on EnemySnap for accurate Near-Crosshair bone priority
    ov = replace_once(
        ov,
        """    byte_mem::Vec3 head{};
    byte_mem::Vec3 root{};
    byte_mem::Vec3 vel{}; // EMA m/s for silky 120Hz render-time micro-extrapolation""",
        """    byte_mem::Vec3 head{};
    byte_mem::Vec3 neck{};
    byte_mem::Vec3 chest{};
    byte_mem::Vec3 hips{};
    byte_mem::Vec3 root{};
    bool has_aim_bones = false;
    byte_mem::Vec3 vel{}; // EMA m/s for silky 120Hz render-time micro-extrapolation""",
        "EnemySnap_bones",
    )

    # 4. Add S-Aim telemetry to WorldSnapshot
    ov = replace_once(
        ov,
        "    bool aim_lock_locked = false;",
        """    bool aim_lock_locked = false;
    bool saim_locked = false;
    bool saim_firing = false;
    bool saim_has_dot = false;
    byte_mem::Vec3 saim_dot_world{};
    std::string saim_diag = "IDLE";""",
        "WorldSnapshot_saim",
    )

    # 5. Add multi-touch Fire-Zone atomics to EngineState
    ov = replace_once(
        ov,
        "    std::atomic<bool> hook_sealed{false};",
        """    std::atomic<bool> hook_sealed{false};
    std::atomic<bool> saim_fire_zone_down{false};
    std::atomic<bool> saim_any_touch_down{false};
    std::atomic<float> saim_fire_nx{0.84f};
    std::atomic<float> saim_fire_ny{0.72f};
    std::atomic<float> saim_fire_nr{0.11f};""",
        "EngineState_saim_atomics",
    )

    # 6. Persist S-Aim tuning in SaveConfigToFile & LoadConfigFromFile (keep saim_enabled OFF on boot)
    ov = replace_once(
        ov,
        """    std::fprintf(f, "aa_strength=%.2f\\naim_touch_only=%d\\naim_target_bone=%d\\naim_smooth=%.2f\\n",
                 c.aa_strength, c.aim_touch_only ? 1 : 0, c.aim_target_bone, c.aim_smooth);""",
        """    std::fprintf(f, "aa_strength=%.2f\\naim_touch_only=%d\\naim_target_bone=%d\\naim_smooth=%.2f\\n",
                 c.aa_strength, c.aim_touch_only ? 1 : 0, c.aim_target_bone, c.aim_smooth);
    std::fprintf(f, "saim_bone_prio=%d\\nsaim_target_prio=%d\\nsaim_trigger=%d\\nsaim_snap_restore=%d\\nsaim_skip_bots=%d\\n",
                 c.saim_bone_prio, c.saim_target_prio, c.saim_trigger, c.saim_snap_restore ? 1 : 0, c.saim_skip_bots ? 1 : 0);
    std::fprintf(f, "saim_fov=%.1f\\nsaim_strength=%.2f\\nsaim_lead=%.3f\\nsaim_fire_x=%.3f\\nsaim_fire_y=%.3f\\nsaim_fire_r=%.3f\\n",
                 c.saim_fov, c.saim_strength, c.saim_lead, c.saim_fire_x, c.saim_fire_y, c.saim_fire_r);""",
        "SaveConfigToFile_saim",
    )

    ov = replace_once(
        ov,
        '    c.aim_target_bone   = std::clamp(gi("aim_target_bone", 0), 0, 1);',
        """    c.aim_target_bone   = std::clamp(gi("aim_target_bone", 2), 0, 2);
    c.saim_enabled      = false; // Strict All-OFF on boot
    c.saim_bone_prio    = std::clamp(gi("saim_bone_prio", 2), 0, 2);
    c.saim_target_prio  = std::clamp(gi("saim_target_prio", 0), 0, 2);
    c.saim_trigger      = std::clamp(gi("saim_trigger", 0), 0, 2);
    c.saim_snap_restore = gi("saim_snap_restore", 1) != 0;
    c.saim_skip_bots    = gi("saim_skip_bots", 0) != 0;
    c.saim_fov          = std::clamp(gf("saim_fov", 160.0f), 40.0f, 360.0f);
    c.saim_strength     = std::clamp(gf("saim_strength", 1.00f), 0.50f, 1.00f);
    c.saim_lead         = std::clamp(gf("saim_lead", 0.05f), 0.0f, 0.20f);
    c.saim_fire_x       = std::clamp(gf("saim_fire_x", 0.84f), 0.10f, 0.95f);
    c.saim_fire_y       = std::clamp(gf("saim_fire_y", 0.72f), 0.10f, 0.95f);
    c.saim_fire_r       = std::clamp(gf("saim_fire_r", 0.11f), 0.04f, 0.24f);""",
        "LoadConfigFromFile_saim",
    )

    # 7. Track all 10 touch slots in TouchThreadMain for simultaneous Move + Fire claw detection
    ov = replace_once(
        ov,
        """            } else if (e.type == EV_SYN && e.code == SYN_REPORT) {
                if (pending_lift) {""",
        """            } else if (e.type == EV_SYN && e.code == SYN_REPORT) {
                {
                    const float sw = static_cast<float>(g_eng.screen_w.load(std::memory_order_relaxed));
                    const float sh = static_cast<float>(g_eng.screen_h.load(std::memory_order_relaxed));
                    int rot = g_eng.display_rot.load(std::memory_order_relaxed);
                    const int rot_ov = g_eng.touch_rot_override.load(std::memory_order_relaxed);
                    if (rot_ov >= 0 && rot_ov <= 3) rot = rot_ov;
                    const float fx = g_eng.saim_fire_nx.load(std::memory_order_relaxed) * sw;
                    const float fy = g_eng.saim_fire_ny.load(std::memory_order_relaxed) * sh;
                    const float fr = g_eng.saim_fire_nr.load(std::memory_order_relaxed) * std::min(sw, sh);
                    const float fr2 = fr * fr;
                    bool any_d = false, fire_d = false;
                    for (int s = 0; s < kMaxSlots; ++s) {
                        if (!slots[s].down) continue;
                        any_d = true;
                        if (!slots[s].has_pos || sw <= 10.0f || sh <= 10.0f) continue;
                        const float nx = std::clamp(static_cast<float>(slots[s].x - min_x) / static_cast<float>(std::max(1, max_x - min_x)), 0.0f, 1.0f);
                        const float ny = std::clamp(static_cast<float>(slots[s].y - min_y) / static_cast<float>(std::max(1, max_y - min_y)), 0.0f, 1.0f);
                        float sx = nx * sw, sy = ny * sh;
                        if (rot == 1) { sx = ny * sw; sy = (1.0f - nx) * sh; }
                        else if (rot == 2) { sx = (1.0f - nx) * sw; sy = (1.0f - ny) * sh; }
                        else if (rot == 3) { sx = (1.0f - ny) * sw; sy = nx * sh; }
                        const float ddx = sx - fx, ddy = sy - fy;
                        if (ddx * ddx + ddy * ddy <= fr2) fire_d = true;
                    }
                    g_eng.saim_any_touch_down.store(any_d, std::memory_order_relaxed);
                    g_eng.saim_fire_zone_down.store(fire_d, std::memory_order_relaxed);
                }
                if (pending_lift) {""",
        "TouchThreadMain_fire_zone",
    )

    # 8. Replace TickSoftAimlock target loop with shared Priority Solver + add CodmSilentAimState
    ov = replace_once(
        ov,
        """static bool TickSoftAimlock(const byte_mem::Client& cli, const RuntimeCodmOffsets& co,
                            const OverlayConfig& cfg, const WorldSnapshot& ws, bool is_touching) {
    static uint64_t last_target_pawn = 0;
    static std::chrono::steady_clock::time_point dwell_until{};
    if (!cfg.aim_lock_enabled || !ws.has_vp || ws.enemies.empty()) { last_target_pawn = 0; return false; }
    if (cfg.aim_touch_only && !is_touching) { last_target_pawn = 0; return false; }
    if (!byte_mem::Client::IsLikelyUserPtr(ws.local_pawn)) { last_target_pawn = 0; return false; }

    const byte_mem::Vec3 eye = ws.has_cam_pos ? ws.cam_pos :
                               (ws.has_local_pos ? byte_mem::Vec3{ ws.local_pos.x, ws.local_pos.y + 1.55f, ws.local_pos.z } : byte_mem::Vec3{});
    if (!IsPlausibleWorldCoord(eye)) return false;

    const float sw = static_cast<float>(g_eng.screen_w.load(std::memory_order_relaxed));
    const float sh = static_cast<float>(g_eng.screen_h.load(std::memory_order_relaxed));
    if (sw <= 10.0f || sh <= 10.0f) return false;
    const float S = std::clamp(std::min(sw, sh) / 720.0f, 0.85f, 1.55f);
    const float cx = sw * 0.5f, cy = sh * 0.5f;
    const float max_r = std::clamp(cfg.fov_radius * S, 30.0f, std::max(sw, sh) * 0.6f);
    const float max_r2 = max_r * max_r;

    const EnemySnap* best = nullptr;
    byte_mem::Vec3 best_pt{};
    float best_d2 = max_r2;

    for (const auto& e : ws.enemies) {
        if (cfg.hb_skip_bots && e.is_bot) continue;
        byte_mem::Vec3 aim_pt = e.head;
        if (cfg.aim_target_bone == 1) {
            aim_pt = byte_mem::Vec3{ (e.head.x + e.root.x) * 0.5f, e.head.y - 0.38f, (e.head.z + e.root.z) * 0.5f };
        }
        float sx = 0, sy = 0;
        if (!WorldToScreenVP(ws.vp, aim_pt, sw, sh, sx, sy)) continue;
        const float dx = sx - cx, dy = sy - cy;
        const float d2 = dx * dx + dy * dy;
        if (d2 < best_d2) {
            best_d2 = d2;
            best = &e;
            best_pt = aim_pt;
        }
    }
    if (!best) { last_target_pawn = 0; return false; }""",
        """struct AimSelection {
    const EnemySnap* enemy = nullptr;
    byte_mem::Vec3 aim_pt{};
    const char* bone_tag = "HEAD";
    float screen_d2 = 0.0f;
};

static AimSelection SelectPriorityAimTarget(const WorldSnapshot& ws, float sw, float sh,
                                            float fov_px, int bone_prio, int target_prio,
                                            bool skip_bots, float lead_sec) {
    AimSelection res{};
    if (!ws.has_vp || ws.enemies.empty() || sw <= 10.0f || sh <= 10.0f) return res;
    const float S = std::clamp(std::min(sw, sh) / 720.0f, 0.85f, 1.55f);
    const float cx = sw * 0.5f, cy = sh * 0.5f;
    const float max_r = std::clamp(fov_px * S, 30.0f, std::max(sw, sh) * 0.65f);
    const float max_r2 = max_r * max_r;
    const float lead = std::clamp(lead_sec, 0.0f, 0.25f);

    float best_score = 1e30f;
    for (const auto& e : ws.enemies) {
        if (skip_bots && e.is_bot) continue;
        auto add_lead = [&](const byte_mem::Vec3& p) -> byte_mem::Vec3 {
            if (lead <= 1e-4f) return p;
            return byte_mem::Vec3{ p.x + e.vel.x * lead, p.y + e.vel.y * lead, p.z + e.vel.z * lead };
        };
        const byte_mem::Vec3 p_head = add_lead(e.head);
        const byte_mem::Vec3 p_neck = add_lead(e.has_aim_bones ? e.neck
            : byte_mem::Vec3{ e.head.x, e.head.y - 0.18f, e.head.z });
        const byte_mem::Vec3 p_body = add_lead(e.has_aim_bones ? e.chest
            : byte_mem::Vec3{ (e.head.x + e.root.x) * 0.5f, e.head.y - 0.38f, (e.head.z + e.root.z) * 0.5f });
        const byte_mem::Vec3 p_hips = add_lead(e.has_aim_bones ? e.hips
            : byte_mem::Vec3{ e.root.x, e.root.y + 0.88f, e.root.z });

        byte_mem::Vec3 chosen{};
        const char* tag = "HEAD";
        float chosen_d2 = max_r2 + 1.0f;

        if (bone_prio == 0) {
            float sx = 0, sy = 0;
            if (!WorldToScreenVP(ws.vp, p_head, sw, sh, sx, sy)) continue;
            chosen_d2 = (sx - cx) * (sx - cx) + (sy - cy) * (sy - cy);
            chosen = p_head; tag = "HEAD";
        } else if (bone_prio == 1) {
            float sx = 0, sy = 0;
            if (!WorldToScreenVP(ws.vp, p_body, sw, sh, sx, sy)) continue;
            chosen_d2 = (sx - cx) * (sx - cx) + (sy - cy) * (sy - cy);
            chosen = p_body; tag = "BODY";
        } else {
            // Near Crosshair: evaluate all 4 live aim bones and pick the closest to crosshair!
            const byte_mem::Vec3 cands[4] = { p_head, p_neck, p_body, p_hips };
            const char* tags[4] = { "HEAD", "NECK", "BODY", "HIPS" };
            for (int bi = 0; bi < 4; ++bi) {
                float sx = 0, sy = 0;
                if (!WorldToScreenVP(ws.vp, cands[bi], sw, sh, sx, sy)) continue;
                const float d2 = (sx - cx) * (sx - cx) + (sy - cy) * (sy - cy);
                if (d2 < chosen_d2) {
                    chosen_d2 = d2;
                    chosen = cands[bi];
                    tag = tags[bi];
                }
            }
        }

        if (chosen_d2 > max_r2) continue;
        float score = chosen_d2;
        if (target_prio == 1) {
            score = (e.dist > 0.1f ? e.dist : 999.0f) * 1000.0f + std::sqrt(chosen_d2);
        } else if (target_prio == 2) {
            score = std::clamp(e.hp, 1.0f, 2000.0f) * 1000.0f + std::sqrt(chosen_d2);
        }
        if (score < best_score) {
            best_score = score;
            res.enemy = &e;
            res.aim_pt = chosen;
            res.bone_tag = tag;
            res.screen_d2 = chosen_d2;
        }
    }
    return res;
}

static bool WriteAimRotQuats(const byte_mem::Client& cli, const RuntimeCodmOffsets& co,
                             uint64_t local_pawn, const Quat4& q) {
    const uint32_t q_offs[4] = { co.pawn_aim_rot0, co.pawn_aim_rot1, co.pawn_aim_rot2, co.pawn_aim_rot3 };
    bool any_wrote = false;
    for (int i = 0; i < 4; ++i) {
        if (q_offs[i] == 0) continue;
        if (i > 0) {
            Quat4 neighbor{};
            if (!cli.ReadRaw(local_pawn + q_offs[i], &neighbor, sizeof(neighbor))) continue;
            const float nlen = std::sqrt(neighbor.x * neighbor.x + neighbor.y * neighbor.y + neighbor.z * neighbor.z + neighbor.w * neighbor.w);
            if (!std::isfinite(nlen) || nlen < 0.85f || nlen > 1.15f) continue;
        }
        if (cli.WriteRaw(local_pawn + q_offs[i], &q, sizeof(q))) any_wrote = true;
    }
    return any_wrote;
}

struct CodmSilentAimState {
    bool was_snapped = false;
    bool has_saved_q = false;
    uint64_t bound_pawn = 0;
    Quat4 saved_q{ 0, 0, 0, 1 };
    std::string diag = "IDLE";

    void Restore(const byte_mem::Client& cli, const RuntimeCodmOffsets& co) {
        if (was_snapped && has_saved_q && cli.IsOpen() && byte_mem::Client::IsLikelyUserPtr(bound_pawn)) {
            WriteAimRotQuats(cli, co, bound_pawn, saved_q);
        }
        was_snapped = false;
        has_saved_q = false;
        bound_pawn = 0;
        diag = "IDLE";
    }

    void Tick(const byte_mem::Client& cli, const RuntimeCodmOffsets& co,
              const OverlayConfig& cfg, WorldSnapshot& ws) {
        if (!cfg.saim_enabled || !byte_mem::Client::IsLikelyUserPtr(ws.local_pawn) || !ws.has_vp) {
            if (was_snapped) Restore(cli, co);
            else diag = cfg.saim_enabled ? "WAITING" : "IDLE";
            ws.saim_diag = diag;
            return;
        }
        if (bound_pawn != 0 && bound_pawn != ws.local_pawn) {
            was_snapped = false; has_saved_q = false; bound_pawn = ws.local_pawn;
        }

        const float sw = static_cast<float>(g_eng.screen_w.load(std::memory_order_relaxed));
        const float sh = static_cast<float>(g_eng.screen_h.load(std::memory_order_relaxed));
        const AimSelection sel = SelectPriorityAimTarget(
            ws, sw, sh, cfg.saim_fov, cfg.saim_bone_prio, cfg.saim_target_prio,
            cfg.saim_skip_bots, cfg.saim_lead);

        if (sel.enemy) {
            ws.saim_has_dot = true;
            ws.saim_dot_world = sel.aim_pt;
        }

        bool trig = false;
        if (cfg.saim_trigger == 0) trig = g_eng.saim_fire_zone_down.load(std::memory_order_relaxed);
        else if (cfg.saim_trigger == 1) trig = g_eng.saim_any_touch_down.load(std::memory_order_relaxed);
        else trig = true;
        if (cfg.menu_open) trig = false;
        ws.saim_firing = trig;

        if (!trig || !sel.enemy) {
            if (was_snapped) {
                if (cfg.saim_snap_restore && has_saved_q) {
                    WriteAimRotQuats(cli, co, ws.local_pawn, saved_q);
                }
                was_snapped = false;
                has_saved_q = false;
            }
            diag = sel.enemy ? (std::string("READY:") + sel.bone_tag) : "ARMED";
            ws.saim_diag = diag;
            return;
        }

        const byte_mem::Vec3 eye = ws.has_cam_pos ? ws.cam_pos :
                                   (ws.has_local_pos ? byte_mem::Vec3{ ws.local_pos.x, ws.local_pos.y + 1.55f, ws.local_pos.z } : byte_mem::Vec3{});
        if (!IsPlausibleWorldCoord(eye)) { ws.saim_diag = "NO_CAM"; return; }

        bool qok = false;
        const Quat4 tgt_q = MakeUnityLookQuat(eye, sel.aim_pt, qok);
        if (!qok) { ws.saim_diag = "BAD_ANGLE"; return; }

        Quat4 cur_q{};
        if (!cli.ReadRaw(ws.local_pawn + co.pawn_aim_rot0, &cur_q, sizeof(cur_q))) { ws.saim_diag = "READ_ERR"; return; }
        const float clen = std::sqrt(cur_q.x * cur_q.x + cur_q.y * cur_q.y + cur_q.z * cur_q.z + cur_q.w * cur_q.w);
        if (!std::isfinite(clen) || clen < 0.85f || clen > 1.15f) { ws.saim_diag = "BAD_QUAT"; return; }

        if (!was_snapped) {
            saved_q = cur_q;
            has_saved_q = true;
            bound_pawn = ws.local_pawn;
        }
        const float pw = std::clamp(cfg.saim_strength, 0.50f, 1.00f);
        const Quat4 out_q = (pw >= 0.99f) ? tgt_q : NlerpQuat(cur_q, tgt_q, pw);
        if (WriteAimRotQuats(cli, co, ws.local_pawn, out_q)) {
            was_snapped = true;
            ws.saim_locked = true;
            diag = std::string("LOCKED:") + sel.bone_tag;
        } else {
            diag = "WRITE_ERR";
        }
        ws.saim_diag = diag;
    }
};

static bool TickSoftAimlock(const byte_mem::Client& cli, const RuntimeCodmOffsets& co,
                            const OverlayConfig& cfg, const WorldSnapshot& ws, bool is_touching) {
    static uint64_t last_target_pawn = 0;
    static std::chrono::steady_clock::time_point dwell_until{};
    if (!cfg.aim_lock_enabled || cfg.saim_enabled || !ws.has_vp || ws.enemies.empty()) { last_target_pawn = 0; return false; }
    if (cfg.aim_touch_only && !is_touching) { last_target_pawn = 0; return false; }
    if (!byte_mem::Client::IsLikelyUserPtr(ws.local_pawn)) { last_target_pawn = 0; return false; }

    const byte_mem::Vec3 eye = ws.has_cam_pos ? ws.cam_pos :
                               (ws.has_local_pos ? byte_mem::Vec3{ ws.local_pos.x, ws.local_pos.y + 1.55f, ws.local_pos.z } : byte_mem::Vec3{});
    if (!IsPlausibleWorldCoord(eye)) return false;

    const float sw = static_cast<float>(g_eng.screen_w.load(std::memory_order_relaxed));
    const float sh = static_cast<float>(g_eng.screen_h.load(std::memory_order_relaxed));
    const AimSelection sel = SelectPriorityAimTarget(
        ws, sw, sh, cfg.fov_radius, cfg.aim_target_bone, cfg.saim_target_prio,
        cfg.hb_skip_bots, 0.0f);
    const EnemySnap* best = sel.enemy;
    const byte_mem::Vec3 best_pt = sel.aim_pt;
    if (!best) { last_target_pawn = 0; return false; }""",
        "TickSoftAimlock_and_CodmSilentAimState",
    )

    # 9. Instantiate CodmSilentAimState in ReaderThreadMain (outer scope), reset on PID change, wire want_read, read live aim bones, call Tick & Restore
    ov = replace_once(
        ov,
        "    NativeAimAssistState aa_state{};",
        "    NativeAimAssistState aa_state{};\n    CodmSilentAimState saim_state{};",
        "ReaderThreadMain_saim_decl",
    )
    ov = replace_once(
        ov,
        "                aa_state.ClearForDeadProcess();",
        "                aa_state.ClearForDeadProcess();\n                saim_state.was_snapped = false; saim_state.has_saved_q = false; saim_state.bound_pawn = 0; saim_state.diag = \"IDLE\";",
        "ReaderThreadMain_saim_dead_reset",
    )
    ov = replace_once(
        ov,
        "        const bool want_read = cfg.esp_enabled || cfg.radar_enabled || cfg.esp_threat_warn || cfg.hb_enabled || hb_state.HasBackups() || cfg.aa_native_enabled || aa_state.patched || cfg.aim_lock_enabled || dump_req;",
        """        g_eng.saim_fire_nx.store(cfg.saim_fire_x, std::memory_order_relaxed);
        g_eng.saim_fire_ny.store(cfg.saim_fire_y, std::memory_order_relaxed);
        g_eng.saim_fire_nr.store(cfg.saim_fire_r, std::memory_order_relaxed);
        const bool want_read = cfg.esp_enabled || cfg.radar_enabled || cfg.esp_threat_warn || cfg.hb_enabled || hb_state.HasBackups() || cfg.aa_native_enabled || aa_state.patched || cfg.aim_lock_enabled || cfg.saim_enabled || saim_state.was_snapped || dump_req;""",
        "ReaderThreadMain_want_read",
    )

    ov = replace_once(
        ov,
        """                                    if (std::fabs(es.head.y - es.root.y) < 0.25f || std::fabs(es.head.y - es.root.y) > 2.6f) {
                                        es.root = { es.head.x, es.head.y - 1.55f, es.head.z };
                                    }""",
        """                                    if (std::fabs(es.head.y - es.root.y) < 0.25f || std::fabs(es.head.y - es.root.y) > 2.6f) {
                                        es.root = { es.head.x, es.head.y - 1.55f, es.head.z };
                                    }
                                    if (cfg.saim_enabled || cfg.aim_lock_enabled) {
                                        byte_mem::Vec3 bn{}, bs{}, bh{};
                                        const bool ok_n = ReadPawnFieldTransform(cli, pawn, co.pawn_neck_bone,  co, bn) && Vec3Dist(bn, es.head) < 0.7f;
                                        const bool ok_s = ReadPawnFieldTransform(cli, pawn, co.pawn_spine_bone, co, bs) && Vec3Dist(bs, es.head) < 1.2f;
                                        const bool ok_h = ReadPawnFieldTransform(cli, pawn, co.pawn_hips_bone,  co, bh) && Vec3Dist(bh, es.head) < 1.5f;
                                        es.neck  = ok_n ? bn : byte_mem::Vec3{ es.head.x, es.head.y - 0.18f, es.head.z };
                                        es.chest = ok_s ? bs : byte_mem::Vec3{ (es.head.x + es.root.x) * 0.5f, es.head.y - 0.38f, (es.head.z + es.root.z) * 0.5f };
                                        es.hips  = ok_h ? bh : byte_mem::Vec3{ es.root.x, es.root.y + 0.88f, es.root.z };
                                        es.has_aim_bones = true;
                                    }""",
        "EnemySnap_read_aim_bones",
    )

    ov = replace_once(
        ov,
        """        aa_state.Tick(cli, co, cfg, cached_pid, cached_unity);
        bool cur_touching = false;
        if (cfg.aim_lock_enabled && cfg.aim_touch_only) {
            std::lock_guard<std::mutex> lk(g_eng.touch_mtx);
            cur_touching = g_eng.touch_active;
        }
        ws.aim_lock_locked  = TickSoftAimlock(cli, co, cfg, ws, cur_touching);""",
        """        aa_state.Tick(cli, co, cfg, cached_pid, cached_unity);
        saim_state.Tick(cli, co, cfg, ws);
        bool cur_touching = false;
        if (cfg.aim_lock_enabled && cfg.aim_touch_only) {
            cur_touching = g_eng.saim_any_touch_down.load(std::memory_order_relaxed);
        }
        ws.aim_lock_locked  = TickSoftAimlock(cli, co, cfg, ws, cur_touching);""",
        "ReaderThreadMain_saim_tick",
    )

    ov = replace_once(
        ov,
        """    if (aa_state.patched) aa_state.Restore(cli);
    if (hb_state.HasBackups()) hb_state.RestoreAll(cli, co);""",
        """    if (saim_state.was_snapped) saim_state.Restore(cli, co);
    if (aa_state.patched) aa_state.Restore(cli);
    if (hb_state.HasBackups()) hb_state.RestoreAll(cli, co);""",
        "ReaderThreadMain_saim_restore",
    )

    # 10. Render S-Aim FOV Circle + Live Locked Bone Dot + Cyan [FIRE] Alignment Ring
    ov = replace_once(
        ov,
        """    if (cfg.crosshair_fov || cfg.aim_lock_enabled) {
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
    }""",
        """    if (cfg.crosshair_fov || cfg.aim_lock_enabled || cfg.saim_enabled) {
        ImDrawList* xdl = cfg.menu_open ? ImGui::GetForegroundDrawList() : bg;
        const ImVec2 c(sw * 0.5f, sh * 0.5f);
        if (cfg.crosshair_type == 0 || cfg.saim_enabled) {
            const float use_fov = cfg.saim_enabled ? cfg.saim_fov : cfg.fov_radius;
            const float rad = std::clamp(use_fov * S, 10.0f, std::max(sw, sh));
            const ImU32 ringCol = ws.saim_locked ? IM_COL32(255, 76, 92, 235)
                                : ws.saim_has_dot ? WithAlphaU32(accent, 0.90f)
                                                  : IM_COL32(232, 248, 255, 185);
            xdl->AddCircle(c, rad, IM_COL32(0, 0, 0, 100), 64, 2.6f);
            xdl->AddCircle(c, rad, ringCol, 64, 1.6f);
        }
        if (cfg.crosshair_fov && cfg.crosshair_type == 1) {
            const float arm = 10.0f * S;
            xdl->AddLine(ImVec2(c.x - arm, c.y), ImVec2(c.x + arm, c.y), accent, 1.8f);
            xdl->AddLine(ImVec2(c.x, c.y - arm), ImVec2(c.x, c.y + arm), accent, 1.8f);
        } else if (cfg.crosshair_fov && cfg.crosshair_type == 2) {
            const float arm = 8.0f * S;
            xdl->AddLine(ImVec2(c.x - arm, c.y - arm), ImVec2(c.x + arm, c.y + arm), accent, 1.8f);
            xdl->AddLine(ImVec2(c.x + arm, c.y - arm), ImVec2(c.x - arm, c.y + arm), accent, 1.8f);
        }
        if (cfg.saim_enabled && ws.saim_has_dot && has_live_vp && !cfg.menu_open) {
            float tx = 0, ty = 0;
            if (WorldToScreenVP(live_vp, ws.saim_dot_world, sw, sh, tx, ty)) {
                const ImU32 lc = ws.saim_locked ? IM_COL32(255, 76, 92, 240) : WithAlphaU32(accent, 0.85f);
                bg->AddLine(c, ImVec2(tx, ty), WithAlphaU32(lc, 0.55f), 1.3f);
                bg->AddCircle(ImVec2(tx, ty), 7.0f * uiScale, lc, 20, 1.8f);
                bg->AddCircleFilled(ImVec2(tx, ty), 2.5f * uiScale, IM_COL32(255, 255, 255, 245), 12);
            }
        }
    }
    if (cfg.menu_open && cfg.active_page == 2 && cfg.saim_enabled && cfg.saim_trigger == 0) {
        ImDrawList* fdl = ImGui::GetForegroundDrawList();
        const ImVec2 fp(std::clamp(cfg.saim_fire_x, 0.10f, 0.95f) * sw,
                        std::clamp(cfg.saim_fire_y, 0.10f, 0.95f) * sh);
        const float fr = std::clamp(cfg.saim_fire_r, 0.04f, 0.24f) * std::min(sw, sh);
        fdl->AddCircleFilled(fp, fr, IM_COL32(64, 232, 255, 36), 36);
        fdl->AddCircle(fp, fr, IM_COL32(64, 232, 255, 235), 36, 2.2f);
        DrawOutlinedText(fdl, ImVec2(fp.x - 24.0f * S, fp.y - 7.0f * S), 13.0f * S, IM_COL32(64, 232, 255, 255), "[FIRE]", true);
    }""",
        "RenderEsp_saim_visuals",
    )

    # 11. Wake RenderThread when S-Aim is ON
    ov = replace_once(
        ov,
        "        const bool any_vis = cfg.esp_enabled || cfg.radar_enabled || cfg.menu_open || cfg.crosshair_fov || cfg.esp_threat_warn;",
        "        const bool any_vis = cfg.esp_enabled || cfg.radar_enabled || cfg.menu_open || cfg.crosshair_fov || cfg.esp_threat_warn || cfg.saim_enabled;",
        "RenderThreadMain_any_vis",
    )

    # 12. Upgrade Combat Tab UI (Left: S-Aim + Head/Body/Near Crosshair + Target Priority + Trigger + Fire Zone;
    #     keeps Native Aim Assist + Soft Aimlock right below; Right: Hitbox + Restore All turns S-Aim OFF too!)
    ov = replace_once(
        ov,
        """            } else if (cfg.active_page == 2) {
                DrawUiText(ld, ImGui::GetCursorScreenPos(), 14.2f * S, ink, "Native Aim Assist (COW)", true);
                ImGui::Dummy(ImVec2(1, 20.0f * S));
                char aabuf[96];
                std::snprintf(aabuf, sizeof(aabuf), "Status: %s", ws.aa_diag.c_str());
                DrawUiText(ld, ImGui::GetCursorScreenPos(), 12.2f * S,
                           ws.aa_native_active ? IM_COL32(58, 218, 128, 255) : muted, aabuf, true);
                ImGui::Dummy(ImVec2(1, 18.0f * S));
                DrawToggleRow(ld, "##aa_nat",  "Native Aim Assist",    cfg.aa_native_enabled, lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                DrawSliderRow(ld, "##aa_str",  "Assist Strength",      cfg.aa_strength, 1.0f, 12.0f, "%.1fx", lw, S, accent, ink, muted, trackBg, op, g_eng.scroll_l);
                ImGui::Dummy(ImVec2(1, 10.0f * S));
                DrawUiText(ld, ImGui::GetCursorScreenPos(), 14.2f * S, ink, "Soft Aimlock (External)", true);
                ImGui::Dummy(ImVec2(1, 20.0f * S));
                DrawToggleRow(ld, "##al_en",   "Enable Soft Aimlock",  cfg.aim_lock_enabled, lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                DrawToggleRow(ld, "##al_tch",  "Only While Touching",  cfg.aim_touch_only,   lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                ImGui::Dummy(ImVec2(1, 6.0f * S));
                if (DrawPillBtn(ld, "##al_bn", cfg.aim_target_bone == 0 ? "Target Bone: Head" : "Target Bone: Chest",
                                lw, 38.0f * S, S, trackBg, ink, border, &g_eng.scroll_l)) {
                    cfg.aim_target_bone = (cfg.aim_target_bone == 0) ? 1 : 0;
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                }
                ImGui::Dummy(ImVec2(1, 6.0f * S));
                DrawSliderRow(ld, "##al_sm",   "Lock Smoothness",      cfg.aim_smooth, 0.05f, 0.45f, "%.2f", lw, S, accent, ink, muted, trackBg, op, g_eng.scroll_l);
                DrawSliderRow(ld, "##al_fv",   "Lock FOV Radius",      cfg.fov_radius, 40.0f, 320.0f, "%.0fpx", lw, S, accent, ink, muted, trackBg, op, g_eng.scroll_l);""",
        """            } else if (cfg.active_page == 2) {
                DrawUiText(ld, ImGui::GetCursorScreenPos(), 14.2f * S, ink, "Silent Aim (S-Aim · Heap)", true);
                ImGui::Dummy(ImVec2(1, 20.0f * S));
                char sbuf[96];
                std::snprintf(sbuf, sizeof(sbuf), "S-Aim: %s | Fire:%d", ws.saim_diag.c_str(), ws.saim_firing ? 1 : 0);
                DrawUiText(ld, ImGui::GetCursorScreenPos(), 12.2f * S,
                           ws.saim_locked ? IM_COL32(255, 92, 108, 255) : (cfg.saim_enabled ? IM_COL32(58, 218, 128, 255) : muted), sbuf, true);
                ImGui::Dummy(ImVec2(1, 18.0f * S));
                DrawToggleRow(ld, "##sa_en",   "Enable S-Aim",         cfg.saim_enabled,      lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                DrawToggleRow(ld, "##sa_rst",  "Snap-Back Restore",    cfg.saim_snap_restore, lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                DrawToggleRow(ld, "##sa_nob",  "Players Only (No Bots)", cfg.saim_skip_bots,  lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                ImGui::Dummy(ImVec2(1, 6.0f * S));
                static const char* kBoneLbl[3] = { "Head", "Body", "Near Xhair" };
                const float pw3 = (lw - 12.0f * S) / 3.0f;
                const ImVec2 bp0 = ImGui::GetCursorScreenPos();
                for (int bi = 0; bi < 3; ++bi) {
                    ImGui::SetCursorScreenPos(ImVec2(bp0.x + bi * (pw3 + 6.0f * S), bp0.y));
                    char bid[24]; std::snprintf(bid, sizeof(bid), "##sa_bp_%d", bi);
                    const bool sel = (cfg.saim_bone_prio == bi);
                    if (DrawPillBtn(ld, bid, kBoneLbl[bi], pw3, 36.0f * S, S,
                                    sel ? WithAlphaU32(accent, op) : trackBg,
                                    sel ? IM_COL32(255, 255, 255, 255) : ink, sel ? 0 : border, &g_eng.scroll_l)) {
                        cfg.saim_bone_prio = bi;
                        cfg.aim_target_bone = bi;
                        g_eng.cfg_dirty.store(true, std::memory_order_release);
                    }
                }
                ImGui::SetCursorScreenPos(ImVec2(bp0.x, bp0.y + 44.0f * S));
                static const char* kPrioLbl[3] = { "Target: Near Crosshair", "Target: Closest Dist", "Target: Lowest HP" };
                if (DrawPillBtn(ld, "##sa_tp", kPrioLbl[std::clamp(cfg.saim_target_prio, 0, 2)],
                                lw, 36.0f * S, S, trackBg, ink, border, &g_eng.scroll_l)) {
                    cfg.saim_target_prio = (cfg.saim_target_prio + 1) % 3;
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                }
                ImGui::Dummy(ImVec2(1, 6.0f * S));
                static const char* kTrigLbl[3] = { "Trigger: Fire Button Zone", "Trigger: Any Touch", "Trigger: Always On" };
                if (DrawPillBtn(ld, "##sa_tr", kTrigLbl[std::clamp(cfg.saim_trigger, 0, 2)],
                                lw, 36.0f * S, S, trackBg, ink, border, &g_eng.scroll_l)) {
                    cfg.saim_trigger = (cfg.saim_trigger + 1) % 3;
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                }
                ImGui::Dummy(ImVec2(1, 6.0f * S));
                DrawSliderRow(ld, "##sa_fov",  "S-Aim FOV Radius",     cfg.saim_fov,      40.0f, 360.0f, "%.0fpx", lw, S, accent, ink, muted, trackBg, op, g_eng.scroll_l);
                DrawSliderRow(ld, "##sa_str",  "Snap Power",           cfg.saim_strength, 0.50f, 1.00f,  "%.2f",   lw, S, accent, ink, muted, trackBg, op, g_eng.scroll_l);
                DrawSliderRow(ld, "##sa_ld",   "Velocity Lead",        cfg.saim_lead,     0.00f, 0.20f,  "%.2fs",  lw, S, accent, ink, muted, trackBg, op, g_eng.scroll_l);
                if (cfg.saim_trigger == 0) {
                    DrawSliderRow(ld, "##sa_fx", "Fire Zone X ([FIRE])", cfg.saim_fire_x, 0.10f, 0.95f, "%.2f", lw, S, accent, ink, muted, trackBg, op, g_eng.scroll_l);
                    DrawSliderRow(ld, "##sa_fy", "Fire Zone Y ([FIRE])", cfg.saim_fire_y, 0.10f, 0.95f, "%.2f", lw, S, accent, ink, muted, trackBg, op, g_eng.scroll_l);
                    DrawSliderRow(ld, "##sa_fr", "Fire Zone Size",       cfg.saim_fire_r, 0.04f, 0.24f, "%.2f", lw, S, accent, ink, muted, trackBg, op, g_eng.scroll_l);
                }
                ImGui::Dummy(ImVec2(1, 10.0f * S));
                DrawUiText(ld, ImGui::GetCursorScreenPos(), 14.2f * S, ink, "Native Aim Assist (COW)", true);
                ImGui::Dummy(ImVec2(1, 20.0f * S));
                char aabuf[96];
                std::snprintf(aabuf, sizeof(aabuf), "Status: %s", ws.aa_diag.c_str());
                DrawUiText(ld, ImGui::GetCursorScreenPos(), 12.2f * S,
                           ws.aa_native_active ? IM_COL32(58, 218, 128, 255) : muted, aabuf, true);
                ImGui::Dummy(ImVec2(1, 18.0f * S));
                DrawToggleRow(ld, "##aa_nat",  "Native Aim Assist",    cfg.aa_native_enabled, lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                DrawSliderRow(ld, "##aa_str",  "Assist Strength",      cfg.aa_strength, 1.0f, 12.0f, "%.1fx", lw, S, accent, ink, muted, trackBg, op, g_eng.scroll_l);
                ImGui::Dummy(ImVec2(1, 10.0f * S));
                DrawUiText(ld, ImGui::GetCursorScreenPos(), 14.2f * S, ink, "Soft Aimlock (External)", true);
                ImGui::Dummy(ImVec2(1, 20.0f * S));
                DrawToggleRow(ld, "##al_en",   "Enable Soft Aimlock",  cfg.aim_lock_enabled, lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                DrawToggleRow(ld, "##al_tch",  "Only While Touching",  cfg.aim_touch_only,   lw, rh, S, accent, ink, trackBg, dark, op, g_eng.scroll_l);
                DrawSliderRow(ld, "##al_sm",   "Lock Smoothness",      cfg.aim_smooth, 0.05f, 0.45f, "%.2f", lw, S, accent, ink, muted, trackBg, op, g_eng.scroll_l);
                DrawSliderRow(ld, "##al_fv",   "Lock FOV Radius",      cfg.fov_radius, 40.0f, 320.0f, "%.0fpx", lw, S, accent, ink, muted, trackBg, op, g_eng.scroll_l);""",
        "Combat_Left_UI",
    )

    ov = replace_once(
        ov,
        """                    cfg.crosshair_fov = false; cfg.hb_enabled = false;
                    cfg.aa_native_enabled = false; cfg.aim_lock_enabled = false;""",
        """                    cfg.crosshair_fov = false; cfg.hb_enabled = false;
                    cfg.aa_native_enabled = false; cfg.aim_lock_enabled = false; cfg.saim_enabled = false;""",
        "Home_All_OFF",
    )
    ov = replace_once(
        ov,
        """                    cfg.hb_enabled = false; cfg.hb_head = 0.0f; cfg.hb_body = 0.0f;
                    cfg.aa_native_enabled = false; cfg.aim_lock_enabled = false;""",
        """                    cfg.hb_enabled = false; cfg.hb_head = 0.0f; cfg.hb_body = 0.0f;
                    cfg.aa_native_enabled = false; cfg.aim_lock_enabled = false; cfg.saim_enabled = false;""",
        "Restore_All_Combat_OFF",
    )

    with open(OV_PATH, "w", encoding="utf-8", newline="\n") as f:
        f.write(ov)
    print(f"[OK] Patched {OV_PATH} -> Stage 3.9 (S-Aim + Head/Body/Near Crosshair Priority)")


def patch_updater() -> None:
    if not os.path.exists(AU_PATH):
        sys.exit(f"[ERROR] Missing {AU_PATH}")
    with open(AU_PATH, "r", encoding="utf-8") as f:
        au = f.read()

    if "codm_saim_recon.txt" in au:
        print(f"[SKIP] {AU_PATH} already has S-Aim Recon Pass.")
        return

    recon_block = r"""
    // =========================================================================
    // 100% Read-Only CODM True S-Aim Recon Pass -> /sdcard/Download/codm_saim_recon.txt
    //   1) Dumps ARM64 prologues of Pawn aim/weapon/firing methods
    //   2) Reflects weapon/fire/shoot/bullet/aim classes in TiMi Arena + live equipped weapon
    //   3) Parses libunity.so ELF64 PT_LOAD headers for zeroed .text cave & .bss slot
    // =========================================================================
    {
        FILE* sf = std::fopen("/sdcard/Download/codm_saim_recon.txt", "wb");
        if (!sf) sf = std::fopen("/data/local/tmp/codm_saim_recon.txt", "wb");
        if (sf) {
            std::fprintf(sf, "=== CODM True S-Aim Recon (100%% Read-Only) ===\n");
            std::fprintf(sf, "UnityBase=0x%llx Span=0x%llx LocalPawn=0x%llx\n",
                         static_cast<unsigned long long>(unity_base),
                         static_cast<unsigned long long>(unity_span),
                         static_cast<unsigned long long>(pos_pawn));

            auto dump_insns = [&](const char* label, uint64_t rva) {
                if (rva == 0 || rva >= unity_span) return;
                uint32_t w[16]{};
                if (!cli.ReadRaw(unity_base + rva, w, sizeof(w))) return;
                std::fprintf(sf, "  [CODE] %-36s @ 0x%08llX:", label, static_cast<unsigned long long>(rva));
                for (int i = 0; i < 16; ++i) {
                    if ((i & 7) == 0) std::fprintf(sf, "\n    ");
                    std::fprintf(sf, "%08X ", w[i]);
                }
                std::fprintf(sf, "\n");
            };

            std::fprintf(sf, "\n--- 1) Core Pawn Aim/Weapon Prologues ---\n");
            dump_insns("Pawn::GetCurrentWeapon", out.rva_pawn_cur_weapon.val);
            dump_insns("Pawn::set_AimRotation",  out.rva_pawn_set_aim_rot.val);
            dump_insns("Pawn::IsAiming",         out.rva_pawn_is_aiming.val);
            dump_insns("Pawn::get_IsFiring",     out.rva_pawn_is_firing.val);
            dump_insns("Weapon::IsFiringImpl",   out.rva_weapon_firing_impl.val);

            std::fprintf(sf, "\n--- 2) Live LocalPawn Equipped Weapon Sub-Objects ---\n");
            if (pos_pawn != 0 && lay.methods_off != 0) {
                std::unordered_set<uint64_t> seen_wk;
                for (uint32_t off = 0x40U; off < 0x900U; off += 8U) {
                    uint64_t ptr = 0;
                    if (!ReadPagedVal<uint64_t>(cli, pos_pawn + off, ptr) || !IsLikelyPtr(ptr)) continue;
                    ptr = Untag(ptr);
                    uint64_t kl = 0;
                    if (!ReadPagedVal<uint64_t>(cli, ptr, kl) || !tm.IsInArena(Untag(kl))) continue;
                    kl = Untag(kl);
                    if (!seen_wk.insert(kl).second) continue;
                    std::string chain;
                    auto wfs = ReflectTimiFields(cli, tm, kl, lay, 6, &chain);
                    std::string lo = chain;
                    for (char& ch : lo) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                    if (lo.find("weapon") == std::string::npos && lo.find("gun") == std::string::npos &&
                        lo.find("fire") == std::string::npos && lo.find("shoot") == std::string::npos &&
                        lo.find("aim") == std::string::npos) continue;
                    std::fprintf(sf, "  LocalPawn+0x%03X -> obj=0x%llx chain=%s (fields=%zu)\n",
                                 off, static_cast<unsigned long long>(ptr), chain.c_str(), wfs.size());
                    auto wms = ReflectTimiMethods(cli, tm, kl, unity_base, unity_span, lay, 8);
                    int dumped = 0;
                    for (const auto& m : wms) {
                        std::string ml = m.name;
                        for (char& ch : ml) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                        if (ml.find("fire") != std::string::npos || ml.find("shoot") != std::string::npos ||
                            ml.find("dir") != std::string::npos || ml.find("ray") != std::string::npos ||
                            ml.find("bullet") != std::string::npos || ml.find("muzzle") != std::string::npos ||
                            ml.find("spread") != std::string::npos || ml.find("aim") != std::string::npos) {
                            std::fprintf(sf, "    method %-36s rva=0x%08llX\n",
                                         m.name.c_str(), static_cast<unsigned long long>(m.rva));
                            if (dumped++ < 12) dump_insns(m.name.c_str(), m.rva);
                        }
                    }
                }
            }

            std::fprintf(sf, "\n--- 3) TiMi Arena Fire-Ray / Bullet-Direction Candidates ---\n");
            if (lay.methods_off != 0) {
                int cls_hit = 0, meth_hit = 0;
                for (const auto& kv : classes_by_lower) {
                    const std::string& cn = kv.first;
                    if (cn.find("weapon") == std::string::npos && cn.find("fire") == std::string::npos &&
                        cn.find("shoot") == std::string::npos && cn.find("bullet") == std::string::npos &&
                        cn.find("ballistic") == std::string::npos && cn.find("raycast") == std::string::npos) continue;
                    if (kv.second.empty() || cls_hit >= 60) continue;
                    ++cls_hit;
                    auto ms = ReflectTimiMethods(cli, tm, kv.second[0].klass, unity_base, unity_span, lay, 4);
                    for (const auto& m : ms) {
                        std::string ml = m.name;
                        for (char& ch : ml) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                        const bool hit =
                            (ml.find("firedir") != std::string::npos) || (ml.find("shootdir") != std::string::npos) ||
                            (ml.find("bulletdir") != std::string::npos) || (ml.find("muzzledir") != std::string::npos) ||
                            (ml.find("fireray") != std::string::npos) || (ml.find("shootray") != std::string::npos) ||
                            (ml.find("crosshairray") != std::string::npos) || (ml.find("aimdir") != std::string::npos) ||
                            (ml.find("calcdir") != std::string::npos) || (ml.find("getspread") != std::string::npos) ||
                            (ml.find("dofire") != std::string::npos) || (ml.find("tryfire") != std::string::npos) ||
                            (ml.find("spawnbullet") != std::string::npos) || (ml.find("createbullet") != std::string::npos);
                        if (!hit) continue;
                        std::fprintf(sf, "  %-28s :: %-32s rva=0x%08llX\n",
                                     cn.c_str(), m.name.c_str(), static_cast<unsigned long long>(m.rva));
                        if (meth_hit++ < 20) dump_insns((cn + "::" + m.name).c_str(), m.rva);
                    }
                }
            }

            std::fprintf(sf, "\n--- 4) ELF64 Zeroed .text Code Cave & .bss Data Cave ---\n");
            uint8_t ehdr[64]{};
            if (cli.ReadRaw(unity_base, ehdr, sizeof(ehdr)) &&
                ehdr[0] == 0x7F && ehdr[1] == 'E' && ehdr[2] == 'L' && ehdr[3] == 'F' && ehdr[4] == 2) {
                uint64_t phoff = 0; uint16_t phent = 0, phnum = 0;
                std::memcpy(&phoff, ehdr + 32, 8);
                std::memcpy(&phent, ehdr + 54, 2);
                std::memcpy(&phnum, ehdr + 56, 2);
                if (phent == 56 && phnum > 0 && phnum <= 64) {
                    for (uint16_t pi = 0; pi < phnum; ++pi) {
                        uint8_t ph[56]{};
                        if (!cli.ReadRaw(unity_base + phoff + static_cast<uint64_t>(pi) * 56ULL, ph, sizeof(ph))) continue;
                        uint32_t p_type = 0, p_flags = 0;
                        uint64_t p_vaddr = 0, p_filesz = 0, p_memsz = 0;
                        std::memcpy(&p_type,   ph + 0,  4);
                        std::memcpy(&p_flags,  ph + 4,  4);
                        std::memcpy(&p_vaddr,  ph + 16, 8);
                        std::memcpy(&p_filesz, ph + 32, 8);
                        std::memcpy(&p_memsz,  ph + 40, 8);
                        if (p_type != 1U) continue; // PT_LOAD
                        const bool is_x = (p_flags & 1U) != 0U;
                        const bool is_w = (p_flags & 2U) != 0U;
                        std::fprintf(sf, "  PT_LOAD[%u] flags=%c%c%c vaddr=0x%llX filesz=0x%llX memsz=0x%llX\n",
                                     pi, (p_flags & 4U) ? 'R' : '-', is_w ? 'W' : '-', is_x ? 'X' : '-',
                                     static_cast<unsigned long long>(p_vaddr),
                                     static_cast<unsigned long long>(p_filesz),
                                     static_cast<unsigned long long>(p_memsz));
                        if (is_x && p_memsz >= 4096ULL) {
                            const uint64_t seg_end = (p_vaddr + p_memsz + 0xFFFULL) & ~0xFFFULL;
                            const uint64_t scan_va = unity_base + (seg_end - 4096ULL);
                            uint8_t tail[4096]{};
                            if (cli.ReadRaw(scan_va, tail, sizeof(tail))) {
                                size_t zrun = 0;
                                for (int bi = 4095; bi >= 0; --bi) {
                                    if (tail[bi] == 0) ++zrun; else break;
                                }
                                if (zrun >= 256U) {
                                    const uint64_t cave_rva = (seg_end - zrun + 15ULL) & ~15ULL;
                                    std::fprintf(sf, "    -> ZERO_TEXT_CAVE rva=0x%08llX (%zu zero bytes)\n",
                                                 static_cast<unsigned long long>(cave_rva), zrun);
                                }
                            }
                        }
                        if (is_w && !is_x && p_memsz > p_filesz + 128ULL) {
                            const uint64_t bss_end = (p_vaddr + p_memsz + 0xFFFULL) & ~0xFFFULL;
                            const uint64_t scan_va = unity_base + (bss_end - 4096ULL);
                            uint8_t tail[4096]{};
                            if (cli.ReadRaw(scan_va, tail, sizeof(tail))) {
                                size_t zrun = 0;
                                for (int bi = 4095; bi >= 0; --bi) {
                                    if (tail[bi] == 0) ++zrun; else break;
                                }
                                if (zrun >= 64U) {
                                    const uint64_t bss_rva = (bss_end - 64ULL) & ~15ULL;
                                    std::fprintf(sf, "    -> ZERO_BSS_SLOT  rva=0x%08llX (%zu zero bytes)\n",
                                                 static_cast<unsigned long long>(bss_rva), zrun);
                                }
                            }
                        }
                    }
                }
            }
            std::fclose(sf);
            log.Printf("[SAIM] Wrote read-only S-Aim recon -> /sdcard/Download/codm_saim_recon.txt\n");
        }
    }

    const FieldVal* all_fields[] = {"""

    au = replace_once(au, "    const FieldVal* all_fields[] = {", recon_block, "codm_auto_update_saim_recon")
    with open(AU_PATH, "w", encoding="utf-8", newline="\n") as f:
        f.write(au)
    print(f"[OK] Patched {AU_PATH} -> Read-Only S-Aim Recon Pass")


if __name__ == "__main__":
    patch_overlay()
    patch_updater()
    print("[DONE] Both CODM Stage 3.9 files patched cleanly.")
