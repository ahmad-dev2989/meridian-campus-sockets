# Meridian Campus Sockets — CL3001 Module B

Client-server TCP and UDP socket programming applications in C (POSIX sockets) with Wireshark capture & analysis instructions for **CL3001 — Computer Networks Lab (Fall 2026)**.

---

## Repository Structure

```text
.
├── Makefile
├── README.md
├── src/
│   ├── tcp_server.c      # Concurrent multi-threaded (pthread) persistent TCP server
│   ├── tcp_client.c      # Interactive / piped TCP client
│   ├── udp_server.c      # Sequence-aware UDP server (supports --drop-seq / --dup-seq)
│   └── udp_client.c      # UDP client with SO_RCVTIMEO timeout & sequence tracking
├── scripts/
│   ├── test_tcp.sh       # Automated test: 3 simultaneous TCP clients + error handling
│   └── test_udp.sh       # Automated test: 5+ UDP datagrams + timeout/duplicate demo
├── logs/                 # Generated test logs
└── captures/             # Place Wireshark .pcap / .pcapng captures here
```

---

## Prerequisites (Ubuntu 22.04 LTS / 24.04 LTS)

```bash
sudo apt update
sudo apt install -y build-essential wireshark tshark
```

---

## Build Instructions

Compile all four binaries into `bin/`:

```bash
make
```

Or compile manually with `gcc`:

```bash
mkdir -p bin
gcc -Wall -Wextra -Werror -std=c11 -O2 src/tcp_server.c -o bin/tcp_server -pthread
gcc -Wall -Wextra -Werror -std=c11 -O2 src/tcp_client.c -o bin/tcp_client
gcc -Wall -Wextra -Werror -std=c11 -O2 src/udp_server.c -o bin/udp_server
gcc -Wall -Wextra -Werror -std=c11 -O2 src/udp_client.c -o bin/udp_client
```

---

## 1. TCP Application (Concurrent Server & Client)

### Features
- Persistent server handling **≥ 3 simultaneous clients** using POSIX threads (`pthread`).
- Displays each client's **IP address and ephemeral port** on connect, request, and disconnect.
- Implements all four required operations plus `QUIT`:
  - `ECHO <text>` — echoes `<text>` back to the client.
  - `TIME` — returns the server's current local date and time.
  - `COUNT <text>` — returns word and character counts (`words=<W> chars=<C>`).
  - `UPPER <text>` — converts `<text>` to uppercase.
  - `QUIT` — closes the client session cleanly.
- Rejects empty, malformed (non-printable/overlong), or unsupported commands with `ERR ...` without crashing, and continues serving other clients after disconnects.

### Run Manually

1. Start the TCP server (default port `8080`):
   ```bash
   ./bin/tcp_server 8080
   ```
2. Open 3+ separate terminals and connect clients:
   ```bash
   ./bin/tcp_client 127.0.0.1 8080
   ```

### Run Automated 3-Client Concurrent Test

```bash
chmod +x scripts/test_tcp.sh
./scripts/test_tcp.sh 8080
```

Logs are saved to `logs/tcp_server.log` and `logs/tcp_client_{1,2,3}.log`.

---

## 2. UDP Application (Sequence Numbers & Receive Timeout)

### Features
- Exchanges **at least 5 datagrams** (configurable via `--count N`, default `5`).
- Includes sequence numbers in both requests (`SEQ:<n>|MSG:<text>`) and replies (`ACK:<n>|ECHO:<text>`).
- Displays local and remote **IP addresses and ports** on every send/receive.
- Configures a short receive timeout (`SO_RCVTIMEO`, default `1500 ms`) and prints a descriptive `[TIMEOUT]` message when a reply is not received in time.
- Detects **missing/out-of-order** (`MISSING_SEQ`, `GAP_DETECTED`) and **repeated/duplicate** (`DUPLICATE`) sequence numbers.

### Run Manually

1. Start the UDP server (default port `9090`):
   ```bash
   ./bin/udp_server 9090
   ```
2. Run the UDP client:
   ```bash
   ./bin/udp_client 127.0.0.1 9090 --count 5 --timeout-ms 1500
   ```

### Simulate Timeout, Missing, and Duplicate Sequences

- **Server drops reply for `seq=3` and duplicates reply for `seq=4`:**
  ```bash
  ./bin/udp_server 9090 --drop-seq 3 --dup-seq 4
  ```
- **Client sends 5 datagrams with `seq=2` duplicated:**
  ```bash
  ./bin/udp_client 127.0.0.1 9090 --count 5 --timeout-ms 1000 --dup-seq 2
  ```

### Run Automated UDP Test

```bash
chmod +x scripts/test_udp.sh
./scripts/test_udp.sh 9090
```

---

## 3. Wireshark Capture & Annotation Guide

Because traffic runs locally on Ubuntu, capture on the **Loopback (`lo`)** interface (or your active NIC if running across two Ubuntu hosts).

### Capture Commands (Wireshark / tshark)

```bash
mkdir -p captures

# Capture TCP traffic on port 8080
sudo tshark -i lo -f "tcp port 8080" -w captures/tcp_session.pcapng

# Capture UDP traffic on port 9090
sudo tshark -i lo -f "udp port 9090" -w captures/udp_session.pcapng
```

*(Alternatively, open **Wireshark GUI**, select `Loopback: lo`, and apply display filter `tcp.port == 8080` or `udp.port == 9090`.)*

### Required Annotations for Report (Section 6.3)
1. **TCP Three-Way Handshake & Termination:**
   - Filter: `tcp.port == 8080`
   - Annotate `SYN`, `SYN-ACK`, `ACK` (source/dest IP & port, initial `Seq` and `Ack` numbers, `PSH, ACK` for `ECHO`/`TIME`/`COUNT`/`UPPER` payloads, and `FIN, ACK` / `ACK` on disconnect).
2. **UDP Datagram Exchange:**
   - Filter: `udp.port == 9090`
   - Annotate source/dest IP & port, UDP length, and `SEQ:<n>|MSG:...` / `ACK:<n>|ECHO:...` payloads.
3. **Timeout / Missing / Duplicate Evidence:**
   - Show the dropped `seq=3` request with no matching `ACK:3` response (triggering the client's `SO_RCVTIMEO` timeout), and duplicate `SEQ:2` / `ACK:4` datagrams.
4. **TCP vs. UDP Comparison:**
   - Contrast TCP's connection-oriented handshake, stream delivery, sequence/ACK reliability, and graceful teardown against UDP's connectionless datagrams and application-level sequence/timeout handling.
