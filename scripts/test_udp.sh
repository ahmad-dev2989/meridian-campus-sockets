#!/usr/bin/env bash
set -euo pipefail

PORT="${1:-9090}"
LOG_DIR="logs"
mkdir -p "$LOG_DIR"

echo "1) Running normal 5-datagram UDP exchange on port $PORT..."
./bin/udp_server "$PORT" > "$LOG_DIR/udp_server_normal.log" 2>&1 &
SERVER_PID=$!
sleep 0.4

./bin/udp_client 127.0.0.1 "$PORT" --count 5 --timeout-ms 1500 > "$LOG_DIR/udp_client_normal.log"
kill "$SERVER_PID" 2>/dev/null || true
wait "$SERVER_PID" 2>/dev/null || true

echo "2) Running UDP timeout + missing/duplicate sequence demo on port $PORT..."
./bin/udp_server "$PORT" --drop-seq 3 --dup-seq 4 > "$LOG_DIR/udp_server_faults.log" 2>&1 &
SERVER_PID=$!
sleep 0.4

./bin/udp_client 127.0.0.1 "$PORT" --count 5 --timeout-ms 1000 --dup-seq 2 > "$LOG_DIR/udp_client_faults.log"
kill "$SERVER_PID" 2>/dev/null || true
wait "$SERVER_PID" 2>/dev/null || true

echo "=== UDP Normal Client Log ==="
cat "$LOG_DIR/udp_client_normal.log"
echo "=== UDP Faults/Timeout Client Log ==="
cat "$LOG_DIR/udp_client_faults.log"
echo "UDP tests completed. Logs saved in $LOG_DIR/."
