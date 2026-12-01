#!/bin/sh
# ctest emulator: runs a Windows test binary under wine.
#
# A cold wine start launches wineserver and its services with the caller's
# stderr, which is ctest's output pipe. ctest then waits about 6 s per test for
# the pipe to close after the test itself has exited. Starting them up front,
# detached from that pipe, keeps a serial run at a fraction of a second per test.
#
# Usage: wine-run.sh <wine> <program> [args...]
wine=$1
shift
if command -v wineserver >/dev/null 2>&1 && ! pgrep -u "$(id -u)" -x wineserver >/dev/null 2>&1; then
    wineserver -p60 </dev/null >/dev/null 2>&1
    "$wine" cmd /c exit </dev/null >/dev/null 2>&1
fi
# A crashing test would otherwise open winedbg's crash dialog and block the run.
WINEDLLOVERRIDES="${WINEDLLOVERRIDES:+$WINEDLLOVERRIDES;}winedbg.exe=d"
export WINEDLLOVERRIDES
exec "$wine" "$@"
