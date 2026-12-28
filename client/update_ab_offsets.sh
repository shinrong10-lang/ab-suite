#!/system/bin/sh
# BYTE Engineering — Arena Breakout Global Root Auto-Offset Updater v2.1
# Strictly 100% READ-ONLY (Zero Memory Writes, Zero .text Patches).
# Now includes live Native Thermal Vision offset discovery (SGPCThermalViewComponent + MPC_SceneParams).
#
# Usage (run as root while inside Shooting Range or a Raid):
#   sh /data/local/tmp/update_ab_offsets.sh                          -> emits .hpp + .cpp + .ini + report
#   sh /data/local/tmp/update_ab_offsets.sh hpp                      -> emits ab_offsets.hpp only
#   sh /data/local/tmp/update_ab_offsets.sh cpp                      -> emits ab_offsets.cpp only
#   sh /data/local/tmp/update_ab_offsets.sh /sdcard/Download/my.hpp  -> auto-detects .hpp from filename
#   sh /data/local/tmp/update_ab_offsets.sh /sdcard/Download/my.cpp  -> auto-detects .cpp from filename

set -e

ARG1="${1:-both}"
DEV_ARG="${2:-}"
PKG="${3:-com.proximabeta.mf.uamo}"
BIN="/data/local/tmp/ab_auto_update"
TMP_ROOT="/data/local/tmp"
UPD_OUT_ROOT="${TMP_ROOT}/.sys"
UPD_OUT_DIR="${UPD_OUT_ROOT}/offsets"

if [ ! -x "$BIN" ]; then
    echo "[ERROR] $BIN not found or not executable."
    echo "Copy ab_auto_update from /sdcard/Download/ first:"
    echo "  cp /sdcard/Download/ab_auto_update /data/local/tmp/ && chmod 755 /data/local/tmp/ab_auto_update"
    exit 1
fi

# Layer 3/4 deviceless support: default to "" (nf_sockopt handshake) if no /dev node is passed
DEV_PATH=""
if [ -n "$DEV_ARG" ]; then
    if [ -e "$DEV_ARG" ]; then
        DEV_PATH="$DEV_ARG"
    elif [ -e "/dev/$DEV_ARG" ]; then
        DEV_PATH="/dev/$DEV_ARG"
    else
        echo "[ERROR] Requested driver node ($DEV_ARG) not found."
        exit 1
    fi
fi

VER_NAME="$(dumpsys package "$PKG" 2>/dev/null | grep -m 1 'versionName=' | sed 's/.*versionName=//' | tr -d ' \r\n')"
VER_CODE="$(dumpsys package "$PKG" 2>/dev/null | grep -m 1 'versionCode=' | sed 's/.*versionCode=//' | awk '{print $1}' | tr -d ' \r\n')"
[ -z "$VER_NAME" ] && VER_NAME="unknown"
[ -z "$VER_CODE" ] && VER_CODE="0"

mkdir -p "$UPD_OUT_DIR"
chown 0:0 "$UPD_OUT_ROOT" "$UPD_OUT_DIR" "$BIN" 2>/dev/null || true
chmod 700 "$UPD_OUT_ROOT" "$UPD_OUT_DIR" 2>/dev/null || true
chmod 755 "$BIN" 2>/dev/null || true

echo "[BYTE] Arena Breakout Global Auto-Offset Updater v2.1 (100% Read-Only + Thermal Vision)"
echo "[BYTE] Detected Package: $PKG | Version: $VER_NAME (code $VER_CODE)"
echo "[BYTE] Transport       : ${DEV_PATH:-deviceless (nf_sockopt)}"

case "$ARG1" in
    hpp|header)
        OUT_HPP="${UPD_OUT_DIR}/.sys_compat_offsets.hpp"
        REPORT="${UPD_OUT_DIR}/.sys_ab_report.txt"
        "$BIN" --dev "$DEV_PATH" --pkg "$PKG" --ver "$VER_NAME" --vcode "$VER_CODE" \
               --out-hpp "$OUT_HPP" --out-report "$REPORT"
        echo "[BYTE] Ready Header -> $OUT_HPP"
        ;;
    cpp|source)
        OUT_CPP="${UPD_OUT_DIR}/.sys_compat_offsets.cpp"
        REPORT="${UPD_OUT_DIR}/.sys_ab_report.txt"
        "$BIN" --dev "$DEV_PATH" --pkg "$PKG" --ver "$VER_NAME" --vcode "$VER_CODE" \
               --out-cpp "$OUT_CPP" --out-report "$REPORT"
        echo "[BYTE] Ready Source -> $OUT_CPP"
        ;;
    both|all)
        OUT_HPP="${UPD_OUT_DIR}/.sys_compat_offsets.hpp"
        OUT_CPP="${UPD_OUT_DIR}/.sys_compat_offsets.cpp"
        OUT_INI="${UPD_OUT_DIR}/.sys_compat_offsets.ini"
        REPORT="${UPD_OUT_DIR}/.sys_ab_report.txt"
        rm -f "$OUT_INI" 2>/dev/null || true
        "$BIN" --dev "$DEV_PATH" --pkg "$PKG" --ver "$VER_NAME" --vcode "$VER_CODE" \
               --out-hpp "$OUT_HPP" --out-cpp "$OUT_CPP" --out-ini "$OUT_INI" --out-report "$REPORT"
        if [ -s "$OUT_INI" ] && grep -q "CoreVerified=1" "$OUT_INI" 2>/dev/null; then
            [ -f "${TMP_ROOT}/.dc_a_off.dat" ] && cp -f "${TMP_ROOT}/.dc_a_off.dat" "${TMP_ROOT}/.dc_a_off.dat.bak" 2>/dev/null || true
            cp -f "$OUT_INI" "${TMP_ROOT}/.dc_a_off.dat" 2>/dev/null || true
            chmod 600 "${TMP_ROOT}/.dc_a_off.dat" "${TMP_ROOT}/.dc_a_off.dat.bak" 2>/dev/null || true
            echo "[BYTE] CoreVerified=1 -> installed ${TMP_ROOT}/.dc_a_off.dat (backup .bak)"
        else
            echo "[WARN] CoreVerified=1 missing (enter Shooting Range/Raid and re-run; skipped overwriting .dc_a_off.dat)"
        fi
        echo "[BYTE] Ready Bundle -> $UPD_OUT_DIR/"
        ;;
    *.hpp|*.h|*.hh)
        REPORT="${UPD_OUT_DIR}/.sys_ab_report.txt"
        "$BIN" --dev "$DEV_PATH" --pkg "$PKG" --ver "$VER_NAME" --vcode "$VER_CODE" \
               --out-hpp "$ARG1" --out-report "$REPORT"
        echo "[BYTE] Auto-detected HEADER mode -> $ARG1"
        ;;
    *.cpp|*.cc|*.cxx)
        REPORT="${UPD_OUT_DIR}/.sys_ab_report.txt"
        "$BIN" --dev "$DEV_PATH" --pkg "$PKG" --ver "$VER_NAME" --vcode "$VER_CODE" \
               --out-cpp "$ARG1" --out-report "$REPORT"
        echo "[BYTE] Auto-detected CPP mode -> $ARG1"
        ;;
    *.ini)
        REPORT="${UPD_OUT_DIR}/.sys_ab_report.txt"
        "$BIN" --dev "$DEV_PATH" --pkg "$PKG" --ver "$VER_NAME" --vcode "$VER_CODE" \
               --out-ini "$ARG1" --out-report "$REPORT"
        echo "[BYTE] Auto-detected INI mode -> $ARG1"
        ;;
    *)
        echo "[ERROR] Unrecognized output mode/file: $ARG1"
        echo "Use: hpp | cpp | both | /path/to/file.hpp | /path/to/file.cpp | /path/to/file.ini"
        exit 1
        ;;
esac
