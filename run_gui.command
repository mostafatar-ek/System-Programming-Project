#!/bin/bash
# Double-click this file (macOS) to open the GUI.
# Apple's built-in python3 has Tk 8.5, which hangs on recent macOS, so use Python 3.12 through uv when available.
export PATH="/opt/homebrew/bin:/usr/local/bin:$HOME/.local/bin:$PATH"
cd "$(dirname "$0")"
if command -v uv >/dev/null 2>&1; then
    exec uv run --python 3.12 --no-project python gui.py "$@"
fi
exec python3 gui.py "$@"
