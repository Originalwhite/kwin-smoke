#!/bin/bash
# Test client for the nested session: a light backdrop (smoke is window-coloured), a window to
# drag around, and a calculator that opens and closes every few seconds.
DEV=$(cd "$(dirname "$0")" && pwd)
echo "$DBUS_SESSION_BUS_ADDRESS" > "$DEV/nested.bus"  # for spectacle screenshots of the session
alacritty -o 'colors.primary.background="#c9d1dc"' -o 'window.startup_mode="Maximized"' -e sleep infinity &
sleep 3
kwrite &
sleep 3
while true; do
  kcalc &
  sleep 5
  pkill -x kcalc
  sleep 5
done
