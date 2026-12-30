#!/system/bin/sh
# BYTE Engineering — Monster Hunter Outlanders (UE5.5) Read-Only Recon Runner v1.0
# Strictly 100% READ-ONLY (Zero Memory Writes, Zero .text Patches).
# Usage (run as root while standing in the open world / near a monster):
#   sh /data/local/tmp/run_mho_recon.sh [dev_node] [com.garena.game.mho]

set -e

DEV_ARG="${1:-}"
PKG="${2:-com.garena.game.mho}"
BIN="/data/local/tmp/mho_recon"
TMP_ROOT="/data/local/tmp"
UPD_OUT_ROOT="${TMP_ROOT}/.sys"
UPD_OUT_DIR="${UPD_OUT_ROOT}/offsets"
OUT="${UPD_OUT_DIR}/.sys_mho_recon.txt"
SD_OUT="/sdcard/Download/mho_recon_report.txt"

if [ ! -x "$BIN" ]; then
    echo "[ERROR] $BIN not found or not executable."
    echo "Copy mho_recon from /sdcard/Download/ first:"
    echo "  cp /sdcard/Download/mho_recon /data/local/tmp/ && chmod 755 /data/local/tmp/mho_recon"
    exit 1
fi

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

mkdir -p "$UPD_OUT_DIR"
chown 0:0 "$UPD_OUT_ROOT" "$UPD_OUT_DIR" "$BIN" 2>/dev/null || true
chmod 700 "$UPD_OUT_ROOT" "$UPD_OUT_DIR" 2>/dev/null || true
chmod 755 "$BIN" 2>/dev/null || true

echo "[BYTE] Monster Hunter Outlanders Read-Only UE5.5 Recon v1.0"
echo "[BYTE] Package   : $PKG"
echo "[BYTE] Transport : ${DEV_PATH:-deviceless (nf_sockopt)}"

"$BIN" --dev "$DEV_PATH" --pkg "$PKG" --out "$OUT"
RC=$?

if [ -f "$OUT" ]; then
    cp -f "$OUT" "$SD_OUT" 2>/dev/null || true
    echo "[BYTE] Report saved -> $OUT"
    echo "[BYTE] Copy saved   -> $SD_OUT"
fi
exit $RC
