#!/system/bin/sh
# BYTE Engineering — Critical Ops (Unity 6000.3.29f1 ARM64) External Overlay Launcher v1.0
# Supports Layer 3/4 deviceless (nf_sockopt) default or explicit /dev node fallback.
set -e

DEV_ARG="${1:-}"
TMP_DIR="/data/local/tmp"
SO_PATH="${TMP_DIR}/libcops_overlay.so"
DEX_PATH="${TMP_DIR}/byte_overlay.dex"

cleanup() {
    wm size reset >/dev/null 2>&1 || true
    rm -f "${TMP_DIR}/.sys_bg_tmp.png" 2>/dev/null || true
    setenforce 1 >/dev/null 2>&1 || true
}
trap cleanup EXIT INT TERM

if [ ! -f "$SO_PATH" ]; then
    echo "[ERROR] Missing $SO_PATH"
    exit 1
fi
if [ ! -f "$DEX_PATH" ]; then
    echo "[ERROR] Missing $DEX_PATH"
    exit 1
fi

chown 0:0 "$SO_PATH" "$DEX_PATH" 2>/dev/null || true
chmod 755 "$SO_PATH" 2>/dev/null || true
chmod 444 "$DEX_PATH" 2>/dev/null || true
chcon u:object_r:system_file:s0 "$SO_PATH" 2>/dev/null || true
chcon u:object_r:shell_data_file:s0 "$DEX_PATH" 2>/dev/null || true

if command -v ksud >/dev/null 2>&1; then
    ksud sepolicy patch "allow su device chr_file { open read write ioctl getattr }" >/dev/null 2>&1 || true
    ksud sepolicy patch "allow su input_device chr_file { open read write ioctl getattr }" >/dev/null 2>&1 || true
elif command -v magiskpolicy >/dev/null 2>&1; then
    magiskpolicy --live "allow magisk device chr_file { open read write ioctl getattr }" \
                        "allow magisk input_device chr_file { open read write ioctl getattr }" >/dev/null 2>&1 || true
fi

DEV_PATH=""
if [ -n "$DEV_ARG" ]; then
    if [ -e "$DEV_ARG" ]; then
        DEV_PATH="$DEV_ARG"
    elif [ -e "/dev/$DEV_ARG" ]; then
        DEV_PATH="/dev/$DEV_ARG"
    else
        echo "[WARN] Requested node $DEV_ARG not found; falling back to deviceless nf_sockopt."
    fi
fi

APP_PROC="app_process64"
command -v app_process64 >/dev/null 2>&1 || APP_PROC="app_process"

echo "[BYTE] Launching Critical Ops External Overlay (StudioUI + Layer 4)..."
echo "[BYTE] Transport: ${DEV_PATH:-deviceless (nf_sockopt)}"
CLASSPATH="${DEX_PATH}" "${APP_PROC}" "${TMP_DIR}" --nice-name=system_helper DisplayCompositorHost "${DEV_PATH}" "${SO_PATH}"
