#!/usr/bin/env bash
# End-to-end test: start a real server, connect two real clients, and check
# that a public message, a private message and /list all arrive.
# Usage: end_to_end.sh <chat_server> <chat_client>
set -euo pipefail

SERVER="$1"
CLIENT="$2"
PORT=$(( 20000 + RANDOM % 20000 ))
WORK=$(mktemp -d)

cleanup() {
    kill "$SERVER_PID" 2>/dev/null || true
    rm -rf "$WORK"
}

"$SERVER" "$PORT" 2>"$WORK/server.log" &
SERVER_PID=$!
trap cleanup EXIT

# Wait until the server accepts connections (up to ~5 s).
for _ in $(seq 50); do
    if (exec 3<>"/dev/tcp/127.0.0.1/$PORT") 2>/dev/null; then break; fi
    sleep 0.1
done

# bob stays connected long enough to hear alice, then quits.
( sleep 1.5; echo "/quit" ) | "$CLIENT" 127.0.0.1 "$PORT" bob >"$WORK/bob.out" &
BOB_PID=$!
sleep 0.5

( sleep 0.3
  echo "hello from alice"
  echo "/msg bob just for you"
  echo "/list"
  sleep 0.3
  echo "/quit" ) | "$CLIENT" 127.0.0.1 "$PORT" alice >"$WORK/alice.out"
wait "$BOB_PID"

fail=0
expect() {  # expect <file> <fixed string>
    if ! grep -qF -- "$2" "$1"; then
        echo "MISSING in $(basename "$1"): $2"
        fail=1
    fi
}
expect "$WORK/bob.out"   "[alice] hello from alice"
expect "$WORK/bob.out"   "[PM from alice] just for you"
expect "$WORK/alice.out" "[PM to bob] just for you"
expect "$WORK/alice.out" "* Online (2): "
expect "$WORK/alice.out" "* Bye!"

if [ "$fail" -ne 0 ]; then
    echo "--- bob.out";   cat "$WORK/bob.out"
    echo "--- alice.out"; cat "$WORK/alice.out"
    echo "--- server.log"; cat "$WORK/server.log"
    exit 1
fi
echo "end-to-end OK"
