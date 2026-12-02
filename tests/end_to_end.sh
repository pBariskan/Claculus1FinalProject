#!/usr/bin/env bash
# End-to-end test: start a real server and two real clients (alice and bob),
# then check that a public message, a private message, /list and a file
# transfer all work.
# Usage: end_to_end.sh <chat_server> <chat_client>
set -euo pipefail

SERVER="$1"
CLIENT="$2"
PORT=$(( 20000 + RANDOM % 20000 ))
WORK=$(mktemp -d)
cd "$WORK"  # received files land in $WORK/downloads

cleanup() {
    kill "$SERVER_PID" 2>/dev/null || true
    rm -rf "$WORK"
}

"$SERVER" "$PORT" 2>server.log &
SERVER_PID=$!
trap cleanup EXIT

# Wait until the server accepts connections (up to about 5 seconds).
for _ in $(seq 50); do
    if (exec 3<>"/dev/tcp/127.0.0.1/$PORT") 2>/dev/null; then break; fi
    sleep 0.1
done

# A 200 KB file of random bytes for alice to send.
head -c 200000 /dev/urandom > photo.bin

# bob stays connected long enough to receive everything, then quits.
( sleep 2; echo "/quit" ) | "$CLIENT" 127.0.0.1 "$PORT" bob > bob.out &
BOB_PID=$!
sleep 0.5

( sleep 0.3
  echo "hello from alice"
  echo "/msg bob just for you"
  echo "/list"
  echo "/send bob $WORK/photo.bin"
  sleep 0.5
  echo "/quit" ) | "$CLIENT" 127.0.0.1 "$PORT" alice > alice.out
wait "$BOB_PID"

failed=0
expect() {  # expect <file> <text that must appear in it>
    if ! grep -qF -- "$2" "$1"; then
        echo "MISSING in $1: $2"
        failed=1
    fi
}
expect bob.out   "[alice] hello from alice"
expect bob.out   "[PM from alice] just for you"
expect bob.out   "* Received photo.bin (200000 bytes) from alice"
expect alice.out "[PM to bob] just for you"
expect alice.out "* Online (2): "
expect alice.out "* Sent photo.bin (200000 bytes) to bob"
expect alice.out "* Bye!"

if ! cmp -s photo.bin downloads/photo.bin; then
    echo "received file differs from the sent file"
    failed=1
fi

if [ "$failed" -ne 0 ]; then
    echo "--- bob.out";    cat bob.out
    echo "--- alice.out";  cat alice.out
    echo "--- server.log"; cat server.log
    exit 1
fi
echo "end-to-end OK"
