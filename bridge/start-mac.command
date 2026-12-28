#!/bin/bash
# Sets up (once) and runs the ClauDS bridge on a Mac. In Terminal: bash start-mac.command
cd "$(dirname "$0")" || exit 1
export PATH="$HOME/.local/bin:/opt/homebrew/bin:/usr/local/bin:$PATH"
if ! command -v claude >/dev/null; then echo "Claude Code isn't installed. See https://code.claude.com, then sign in once with: claude"; exit 1; fi
ENV="$HOME/.clauds/python"

# Some installed Pythons are broken in ways that only show here, so try each until one gives a working environment.
make_env() {
  for p in python3.13 python3.12 python3.11 python3.10 python3 /usr/bin/python3; do
    command -v "$p" >/dev/null || continue
    "$p" -c 'import sys; sys.exit(sys.version_info < (3, 9))' 2>/dev/null || continue
    rm -rf "$ENV"
    if "$p" -m venv "$ENV" >/dev/null 2>&1 && "$ENV/bin/python" -m pip --version >/dev/null 2>&1; then echo "Using $("$ENV/bin/python" --version)"; return 0; fi
    echo "$p can't be used here, trying another..."
  done
  if command -v uv >/dev/null; then rm -rf "$ENV"; uv venv --quiet --seed --python 3.12 "$ENV" && return 0; fi
  rm -rf "$ENV"; return 1
}

if [ ! -f "$ENV/.ready" ]; then
  echo "First run: setting up (this needs the internet, takes a few minutes, and happens once)..."
  mkdir -p "$HOME/.clauds"
  if ! make_env; then
    echo "None of the Pythons on this Mac work. Install one from https://www.python.org/downloads/ and run this again."; exit 1
  fi
  PIP=("$ENV/bin/python" -m pip -q --disable-pip-version-check install)
  "${PIP[@]}" pillow || echo "Pictures and photos will be off: Pillow didn't install."
  "${PIP[@]}" faster-whisper || echo "Voice input will be off: faster-whisper didn't install."
  touch "$ENV/.ready"
  read -r -p "Show your other Claude Code sessions from this Mac on the console too? [y/N] " a
  case "$a" in y|Y|yes) "$ENV/bin/python" clauds_bridge.py sync on;; esac
  read -r -p "Drag a project folder here to share it with the Code tab, or just press Enter to skip: " d
  d="${d%"${d##*[! ]}"}"; d="${d//\\/}"; d="${d#\'}"; d="${d%\'}"
  [ -n "$d" ] && "$ENV/bin/python" clauds_bridge.py add "$d"
fi
# caffeinate keeps the Mac awake for as long as the bridge runs
exec caffeinate -is "$ENV/bin/python" clauds_bridge.py
