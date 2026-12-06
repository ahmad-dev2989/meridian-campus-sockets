#!/usr/bin/env bash
set -euo pipefail

PORT="${1:-8080}"
LOG_DIR="logs"
mkdir -p "$LOG_DIR"

echo "Starting TCP server on port $PORT..."
./bin/tcp_server "$PORT" > "$LOG_DIR/tcp_server.log" 2>&1 &
SERVER_PID=$!

cleanup() {
    kill "$SERVER_PID" 2>/dev/null || true
    wait "$SERVER_PID" 2>/dev/null || true
}
trap cleanup EXIT

sleep 0.5

echo "Launching 3 simultaneous TCP clients..."
(
    printf "ECHO Client 1 hello\nTIME\nCOUNT Meridian College Campus\nUPPER hello world\nINVALID_CMD\nQUIT\n"
) | ./bin/tcp_client 127.0.0.1 "$PORT" > "$LOG_DIR/tcp_client_1.log" &
PID1=$!

(
    printf "ECHO Client 2 concurrent\nCOUNT one two three four\nUPPER computer networks lab\nECHO\nQUIT\n"
) | ./bin/tcp_client 127.0.0.1 "$PORT" > "$LOG_DIR/tcp_client_2.log" &
PID2=$!

(
    printf "TIME\nUPPER tcp pthreads test\nECHO Client 3 active\nUNKNOWN_OP test\nQUIT\n"
) | ./bin/tcp_client 127.0.0.1 "$PORT" > "$LOG_DIR/tcp_client_3.log" &
PID3=$!

wait "$PID1" "$PID2" "$PID3"
sleep 0.3

echo "=== TCP Server Log ==="
cat "$LOG_DIR/tcp_server.log"
echo "=== Client 1 Log ==="
cat "$LOG_DIR/tcp_client_1.log"
echo "=== Client 2 Log ==="
cat "$LOG_DIR/tcp_client_2.log"
echo "=== Client 3 Log ==="
cat "$LOG_DIR/tcp_client_3.log"
echo "TCP concurrent test completed. Logs saved in $LOG_DIR/."
