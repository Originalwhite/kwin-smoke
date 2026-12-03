#!/bin/bash
# Runs a throwaway nested KWin with the freshly built smoke effect, in a window on the
# current desktop. Nothing is installed; a crash only takes down this window.
#   dev/nested.sh --exit-with-session dev/cycle.sh
# Set HYPRSMOKE_DUMP=<dir> to save snapshot/canvas PNGs at fixed frames.
ROOT=$(cd "$(dirname "$0")/.." && pwd)
mkdir -p "$ROOT/dev/stage/kwin/effects/plugins"
ln -sfn "$ROOT/build/hyprsmoke.so" "$ROOT/dev/stage/kwin/effects/plugins/hyprsmoke.so"

export XDG_RUNTIME_DIR=${XDG_RUNTIME_DIR:-/run/user/$(id -u)}
# The host compositor's socket (over SSH WAYLAND_DISPLAY is unset).
HOST=${WAYLAND_DISPLAY:-$(cd "$XDG_RUNTIME_DIR" && ls wayland-? 2>/dev/null | head -1)}
export WAYLAND_DISPLAY=$HOST
export QT_PLUGIN_PATH=$ROOT/dev/stage
export XDG_CONFIG_HOME=$ROOT/dev/testconfig
export QT_FORCE_STDERR_LOGGING=1
export QT_LOGGING_RULES="kwin_effect_hyprsmoke.info=true"
exec dbus-run-session kwin_wayland --wayland-display "$HOST" --width 1400 --height 900 \
    --socket wayland-smoke --no-lockscreen "$@"
