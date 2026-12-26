#!/usr/bin/env bash
# Launch SOMA VR on Linux through Proton and the host's OpenXR runtime.
#   soma-vr.sh          VR
#   soma-vr.sh --flat   flatscreen, without the mod (needed once, to create the prefix)
#
# Settings (environment variables):
#   SOMA_DIR      folder containing Soma.exe and the installed mod (required)
#   PROTON        Proton's "proton" script (default: Proton - Experimental)
#   SOMA_PREFIX   Proton prefix (default: ~/.local/share/soma-vr/prefix)
set -euo pipefail

die() { echo "[soma-vr] $*" >&2; exit 1; }

STEAM_DIR="${STEAM_COMPAT_CLIENT_INSTALL_PATH:-$HOME/.steam/steam}"
PROTON="${PROTON:-$STEAM_DIR/steamapps/common/Proton - Experimental/proton}"
SOMA_PREFIX="${SOMA_PREFIX:-${XDG_DATA_HOME:-$HOME/.local/share}/soma-vr/prefix}"

[ -n "${SOMA_DIR:-}" ] || die "set SOMA_DIR to the folder containing Soma.exe"
[ -f "$SOMA_DIR/Soma.exe" ] || die "no Soma.exe in $SOMA_DIR (the Windows version of SOMA is required)"
[ -f "$PROTON" ] || die "Proton not found at $PROTON; set PROTON"

# Absolute paths, since the script changes directory and restarts itself.
SELF=$(realpath "$0")
export SOMA_DIR=$(realpath "$SOMA_DIR") PROTON=$(realpath "$PROTON") SOMA_PREFIX=$(realpath -m "$SOMA_PREFIX")

export STEAM_COMPAT_DATA_PATH="$SOMA_PREFIX"
export STEAM_COMPAT_CLIENT_INSTALL_PATH="$STEAM_DIR"
export SteamAppId=282140 SteamGameId=282140
mkdir -p "$SOMA_PREFIX"
cd "$SOMA_DIR"

if [ "${1:-}" = "--flat" ]; then
    exec "$PROTON" run "$SOMA_DIR/Soma.exe"
fi

[ -f "$SOMA_PREFIX/pfx/system.reg" ] || die "no Proton prefix yet; run '$0 --flat' once first"
[ -f hpl3vr_inject.exe ] || die "the SOMA VR mod is not installed in $SOMA_DIR"
command -v gamescope >/dev/null || die "gamescope is required"
if pgrep -x Soma.exe >/dev/null; then die "SOMA is already running"; fi

# Same executables the Windows launcher accepts.
case "$(sha256sum Soma.exe | cut -d' ' -f1)" in
    7c424e6055dda5b3aa41d4b3a9d6ffdebb8f4b50fa8a38769dee82d080b79113) DLL=hpl3vr.dll ;;       # Steam
    395cd54830c8e66e22166e71ac6fe95fd3bb5433b898737836744a6d178a0a6a) DLL=hpl3vr-store.dll ;; # GOG, Epic
    *) die "this Soma.exe is not a build the mod supports" ;;
esac

# The mod needs exact window sizes that can exceed the monitor (about 3078x3096 in
# gameplay on a Quest 3). Desktop compositors and Wine shrink such windows, which
# crops the headset image, so give the game a large virtual screen.
if [ -z "${SOMA_VR_NESTED:-}" ]; then
    export SOMA_VR_NESTED=1
    exec gamescope -W 1280 -H 720 -w 4096 -h 4096 -- "$SELF" "$@"
fi

# wineopenxr cannot bind OpenGL sessions. The API layer in xr-wgl-layer/ rebinds
# them to Wine's EGL context, so Wine must use EGL instead of its GLX default.
export XR_WINE_WGL_LAYER=1 WINE_USE_EGL=1

# Same settings as SOMA-VR-Settings.ps1. Fullscreen breaks the mod's window sizing.
# SOMA reads <profile>_user_settings.cfg, not user_settings.cfg.
python3 - "$SOMA_PREFIX/pfx/drive_c/users/steamuser/Documents/My Games/Soma/Main" \
    "$SOMA_DIR/config/default_user_settings.cfg" <<'PY'
import glob, os, sys
import xml.etree.ElementTree as ET

directory, defaults = sys.argv[1:]
os.makedirs(directory, exist_ok=True)
paths = glob.glob(os.path.join(glob.escape(directory), "*_user_settings.cfg"))
for path in paths or [os.path.join(directory, "Default_user_settings.cfg")]:
    with open(path if os.path.exists(path) else defaults, encoding="utf-8-sig") as f:
        root = ET.fromstring(f"<r>{f.read()}</r>")  # XML fragment, several top-level tags
    for tag, values in {
        "Screen": {"Width": "1920", "Height": "1080", "FullScreen": "false", "Vsync": "false"},
        "Engine": {"LimitFPS": "false", "SleepWhenOutOfFocus": "false"},
        "Input": {"SmoothMouse": "false"},
        "Graphics": {"SSAOActive": "false"},
    }.items():
        node = root.find(tag)
        if node is None:
            node = ET.SubElement(root, tag)
            node.tail = "\n"
        node.attrib.update(values)
    with open(path + ".tmp", "w", encoding="utf-8") as f:
        f.write("".join(ET.tostring(node, encoding="unicode") for node in root))
    os.replace(path + ".tmp", path)
PY

STARTED=$(mktemp)
SOMA_PID=
trap '[ -z "$SOMA_PID" ] || kill "$SOMA_PID" 2>/dev/null || true; rm -f "$STARTED"' EXIT

# Creating SOMA suspended and injecting before it resumes hangs under Wine, so
# start it normally and inject as soon as the process exists. Injecting several
# seconds late loads the mod but never starts VR.
echo "[soma-vr] starting SOMA"
"$PROTON" run "$SOMA_DIR/Soma.exe" &
SOMA_PID=$!
for _ in $(seq 1 300); do
    pgrep -x Soma.exe >/dev/null && break
    sleep 0.1
done

echo "[soma-vr] injecting $DLL"
# The injector waits at a "press Enter to close" prompt whose window can take focus
# from SOMA, so close it once the mod has started writing its log.
"$PROTON" run "$SOMA_DIR/hpl3vr_inject.exe" Soma.exe "$DLL" </dev/null &
for _ in $(seq 1 40); do
    [ hpl3vr.log -nt "$STARTED" ] && break
    sleep 0.5
done
if [ hpl3vr.log -nt "$STARTED" ]; then
    sleep 1
else
    echo "[soma-vr] WARNING: the VR mod did not load; SOMA will stay flat" >&2
fi
pkill -f 'hpl3vr_inject\.exe Soma\.exe' || true

echo "[soma-vr] SOMA is running; quit SOMA or press Ctrl-C to stop"
wait "$SOMA_PID" || true
