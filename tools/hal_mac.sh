#!/usr/bin/env bash
# HAL Mac: the HAL on this computer, in a window of his own (see docs/SETUP.md, step 12).
#   tools/hal_mac.sh install            build him, put "HAL Mac.app" in ~/Applications, and give him
#                                       the brain's address and key (run it again after an update)
#   tools/hal_mac.sh open               open him, as double-clicking the app does
#   tools/hal_mac.sh stop               close him (his microphone closes with him)
#   tools/hal_mac.sh status             is he installed, set up and running?
#   tools/hal_mac.sh log                the end of his log
#   tools/hal_mac.sh autostart on|off   open him whenever you log in; no word: is it on?
#   tools/hal_mac.sh remove             take the app away (his settings stay)
set -euo pipefail
cd "$(dirname "$0")/.."
PY=tools/.venv/bin/python
PIO="${PIO:-$HOME/.platformio/penv/bin/pio}"
PROGRAM="${HAL_MAC_PROGRAM:-.pio/build/mac/program}"  # (a test puts a stand-in here)
NAME="HAL Mac"
ID=local.hal9000.mac
APP="$HOME/Applications/$NAME.app"
SUPPORT="$HOME/Library/Application Support/$NAME"
PLIST="$HOME/Library/LaunchAgents/$ID.plist"
BIN="$APP/Contents/MacOS/$NAME"

if [ "$(uname)" != Darwin ]; then
  echo "HAL Mac's app is for macOS. On Linux the same program runs from a terminal:"
  echo "  pio run -e mac && .pio/build/mac/program --root ~/.config/hal-mac"
  exit 1
fi
xml() { printf '%s' "$1" | sed -e 's/&/\&amp;/g' -e 's/</\&lt;/g' -e 's/>/\&gt;/g'; }
installed() { [ -x "$BIN" ] && grep -q "<string>$ID</string>" "$APP/Contents/Info.plist" 2>/dev/null; }
pids() { pgrep -f "$BIN" 2>/dev/null || true; }
running() { [ -n "$(pids)" ]; }
need_app() { installed || { echo "HAL Mac isn't installed yet: tools/hal_mac.sh install"; exit 1; }; }
version() { sed -n 's/.*kHalVersion = "\([0-9.]*\)".*/\1/p' lib/hal_core/src/hal_version.h; }

info() {
  cat <<INFO
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleName</key><string>$NAME</string>
  <key>CFBundleDisplayName</key><string>$NAME</string>
  <key>CFBundleIdentifier</key><string>$ID</string>
  <key>CFBundleExecutable</key><string>$NAME</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>$(version)</string>
  <key>CFBundleVersion</key><string>$(version)</string>
  <key>CFBundleIconFile</key><string>HALMac</string>
  <key>LSMinimumSystemVersion</key><string>11.0</string>
  <key>LSApplicationCategoryType</key><string>public.app-category.utilities</string>
  <key>NSHighResolutionCapable</key><true/>
  <key>NSMicrophoneUsageDescription</key><string>HAL Mac listens for "Hey HAL" and the question that follows. What he hears goes only to the speech recogniser on this computer.</string>
</dict>
</plist>
INFO
}

# The login item: opens the app the way a double-click does, so macOS treats it as the same app.
item() {
  cat <<ITEM
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>Label</key><string>$ID</string>
  <key>ProgramArguments</key>
  <array><string>/usr/bin/open</string><string>-g</string><string>$(xml "$APP")</string></array>
  <key>RunAtLoad</key><true/>
</dict>
</plist>
ITEM
}

# His icon: his eye, drawn by his own program, in the sizes macOS wants. Without it the app
# simply has the plain icon.
icon() {
  local work="$1" out="$2" set="$1/HALMac.iconset" size
  "$PROGRAM" --icon "$work/eye.png" >/dev/null 2>&1 || return 1
  mkdir -p "$set"
  for size in 16 32 128 256 512; do
    sips -z $size $size "$work/eye.png" --out "$set/icon_${size}x${size}.png" >/dev/null 2>&1 || return 1
    sips -z $((size * 2)) $((size * 2)) "$work/eye.png" --out "$set/icon_${size}x${size}@2x.png" >/dev/null 2>&1 || return 1
  done
  iconutil -c icns "$set" -o "$out" >/dev/null 2>&1
}

case "${1:-}" in
  install)
    [ -x "$PY" ] || { echo "Set up the voice tool first: docs/SETUP.md, step 3."; exit 1; }
    if [ "${2:-}" != --no-build ]; then
      [ -x "$PIO" ] || { echo "PlatformIO isn't installed: docs/SETUP.md, step 1."; exit 1; }
      echo "Building HAL Mac..."
      "$PIO" run -e mac 2>&1 | grep -E "SUCCESS|FAILED| error |rror:" | tail -n 5 || true
    fi
    [ -x "$PROGRAM" ] || { echo "His program didn't build ($PROGRAM is missing): pio run -e mac shows why."; exit 1; }
    was_running=no; running && was_running=yes
    [ $was_running = yes ] && { "$0" stop >/dev/null || true; }
    # Put together beside where it will live, then swapped in whole.
    mkdir -p "$HOME/Applications"
    work=$(mktemp -d "$HOME/Applications/.hal-mac.XXXXXX")
    trap 'rm -rf "$work"' EXIT
    new="$work/$NAME.app"
    mkdir -p "$new/Contents/MacOS" "$new/Contents/Resources"
    cp "$PROGRAM" "$new/Contents/MacOS/$NAME"
    chmod 755 "$new/Contents/MacOS/$NAME"
    info > "$new/Contents/Info.plist"
    icon "$work" "$new/Contents/Resources/HALMac.icns" || echo "(No icon could be made: he has the plain one.)"
    # Signed for this computer only, so that macOS knows it is the same app each time it asks
    # about the microphone.
    codesign --force --sign - "$new" >/dev/null 2>&1 || echo "(Couldn't sign the app: macOS may ask about the microphone more often.)"
    if [ -e "$APP" ]; then
      installed || { echo "$APP is something else: move it away first."; exit 1; }
      rm -rf "$APP"
    fi
    mv "$new" "$APP"
    "$PY" -m brain.mac_settings "$SUPPORT/config.txt"
    echo "HAL Mac $(version) is in ~/Applications."
    if [ $was_running = yes ]; then open "$APP"; echo "He was running, and has been opened again."
    else echo "Open him with: tools/hal_mac.sh open   (or double-click HAL Mac in your Applications folder)"; fi
    echo "The first time, macOS asks whether HAL Mac may use the microphone. After an update it may ask again."
    ;;
  open)
    need_app
    open "$APP"
    ;;
  stop)
    if ! running; then echo "not running"; exit 0; fi
    kill $(pids) 2>/dev/null || true
    for _ in $(seq 50); do running || break; sleep 0.1; done
    if running; then kill -9 $(pids) 2>/dev/null || true; fi
    echo "stopped"
    ;;
  status)
    if installed; then echo "installed: $(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$APP/Contents/Info.plist" 2>/dev/null || echo '?')"
    else echo "not installed (tools/hal_mac.sh install)"; exit 1; fi
    if [ -f "$SUPPORT/config.txt" ]; then
      port=$(sed -n 's/^brain_port=\([0-9]*\)$/\1/p' "$SUPPORT/config.txt" | tail -n 1)
      grep -q '^brain_key=.' "$SUPPORT/config.txt" && key="key set" || key="no key"
      if curl -fs -m 1 "http://127.0.0.1:${port:-9100}/health" >/dev/null 2>&1; then brain="answering"; else brain="NOT answering (tools/brain.sh start)"; fi
      echo "settings: the brain on port ${port:-9100}, $key; the brain is $brain"
    else
      echo "settings: none yet (tools/hal_mac.sh install writes them)"
    fi
    if running; then echo "running (pid $(pids | tr '\n' ' '))"; else echo "not running (tools/hal_mac.sh open)"; fi
    [ -f "$PLIST" ] && echo "opens at login: yes" || echo "opens at login: no"
    ;;
  log)
    [ -f "$SUPPORT/hal-mac.log" ] || { echo "No log yet: he writes one when he is opened as an app."; exit 0; }
    tail -n "${2:-30}" "$SUPPORT/hal-mac.log"
    ;;
  autostart)
    case "${2:-}" in
      on)
        need_app
        mkdir -p "$HOME/Library/LaunchAgents"
        launchctl bootout "gui/$(id -u)" "$PLIST" 2>/dev/null || true
        item > "$PLIST"
        launchctl bootstrap "gui/$(id -u)" "$PLIST" 2>/dev/null || { sleep 2; launchctl bootstrap "gui/$(id -u)" "$PLIST"; }
        echo "HAL Mac will open whenever you log in (he is opening now if he wasn't)."
        echo "Undo with: tools/hal_mac.sh autostart off"
        ;;
      off)
        launchctl bootout "gui/$(id -u)" "$PLIST" 2>/dev/null || true
        rm -f "$PLIST"
        echo "HAL Mac no longer opens by himself. (If he is open now, he stays: tools/hal_mac.sh stop)"
        ;;
      print) item ;;  # what "on" would install
      "") [ -f "$PLIST" ] && echo "on" || echo "off" ;;
      *) echo "tools/hal_mac.sh autostart on|off"; exit 1 ;;
    esac
    ;;
  remove)
    "$0" stop >/dev/null || true
    launchctl bootout "gui/$(id -u)" "$PLIST" 2>/dev/null || true
    rm -f "$PLIST"
    if [ -e "$APP" ]; then
      installed || { echo "$APP isn't HAL Mac's app: left alone."; exit 1; }
      rm -rf "$APP"
    fi
    echo "HAL Mac's app is gone. His settings are still in: $SUPPORT"
    ;;
  info) info ;;  # the app's Info.plist, as "install" writes it
  *) sed -n 2,10p "$0"; exit 1 ;;
esac
