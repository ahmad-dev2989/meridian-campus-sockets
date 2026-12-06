<div align="center">

<!-- Animated Wave Header -->
<img src="https://capsule-render.vercel.app/api?type=waving&color=0:0F172A,50:1E3A8A,100:06B6D4&height=210&section=header&text=Meridian%20Campus%20Sockets&fontSize=42&fontColor=FFFFFF&fontAlignY=38&animation=fadeIn&desc=Concurrent%20TCP%20and%20Sequence-Aware%20UDP%20Client-Server%20Suite&descSize=16&descAlignY=62" width="100%" alt="Meridian Campus Sockets Banner" />

<!-- Animated Typing Subtitle -->
<a href="https://github.com/ahmad-dev2989/meridian-campus-sockets">
  <img src="https://readme-typing-svg.demolab.com?font=JetBrains+Mono&weight=600&size=18&duration=2800&pause=900&color=06B6D4&center=true&vCenter=true&multiline=false&width=760&height=42&lines=Concurrent+TCP+Server+(pthread)+%E2%80%A2+ECHO+%7C+TIME+%7C+COUNT+%7C+UPPER;Sequence-Aware+UDP+Client%2FServer+%E2%80%A2+SO_RCVTIMEO+%26+Gap+Detection;POSIX+Sockets+in+C11+%E2%80%A2+Ubuntu+Linux+%2B+Wireshark+Packet+Analysis" alt="Typing Animation" />
</a>

<br/>

<!-- Badges -->
<p>
  <img src="https://img.shields.io/badge/Language-C11_(POSIX)-06B6D4?style=for-the-badge&logo=c&logoColor=white" alt="C11" />
  <img src="https://img.shields.io/badge/Concurrency-pthread-6366F1?style=for-the-badge&logo=linux&logoColor=white" alt="pthread" />
  <img src="https://img.shields.io/badge/Platform-Ubuntu_22.04%2F24.04-0F172A?style=for-the-badge&logo=ubuntu&logoColor=06B6D4" alt="Ubuntu" />
  <img src="https://img.shields.io/badge/Analysis-Wireshark-10B981?style=for-the-badge&logo=wireshark&logoColor=white" alt="Wireshark" />
</p>

</div>

---

## Architecture Overview

> **Meridian Campus Sockets** is a lightweight, POSIX-compliant TCP and UDP client-server suite written in **C11**, featuring multi-threaded connection handling, application-layer sequence/timeout tracking, and Wireshark packet inspection workflows.

```mermaid
flowchart LR
    subgraph TCP["TCP Concurrent Service (Port 8080)"]
        direction TB
        C1["Client 1"] -->|SYN / PSH / FIN| TS["tcp_server (pthread)"]
        C2["Client 2"] -->|SYN / PSH / FIN| TS
        C3["Client 3+"] -->|SYN / PSH / FIN| TS
        TS -->|ECHO · TIME · COUNT · UPPER| C1
    end

    subgraph UDP["UDP Sequence & Timeout Service (Port 9090)"]
        direction TB
        UC["udp_client (SO_RCVTIMEO)"] -->|"SEQ:1..5 | MSG:..."| US["udp_server"]
        US -->|"ACK:1..5 | ECHO:..."| UC
    end

    TCP -.->|Capture on lo| WS["Wireshark (.pcapng)"]
    UDP -.->|Capture on lo| WS
```

---

## Project Structure

```text
meridian-campus-sockets/
├── Makefile                  # Strict C11 build (-Wall -Wextra -Werror)
├── README.md                 # Documentation & Wireshark capture guide
├── src/
│   ├── tcp_server.c          # Persistent multi-threaded TCP server (pthread)
│   ├── tcp_client.c          # Interactive & piped TCP client
│   ├── udp_server.c          # Sequence-tracking UDP server (--drop-seq / --dup-seq)
│   └── udp_client.c          # UDP client with SO_RCVTIMEO & gap/duplicate detection
├── scripts/
│   ├── test_tcp.sh           # Automated 3-client concurrent TCP test
│   └── test_udp.sh           # Automated 5-datagram + fault-simulation UDP test
├── logs/                     # Generated test logs
└── captures/                 # Wireshark .pcap / .pcapng files
```

---

## Quick Start (Ubuntu 22.04 / 24.04 LTS)

### 1. Install Dependencies & Build

```bash
sudo apt update && sudo apt install -y build-essential wireshark tshark
git clone https://github.com/ahmad-dev2989/meridian-campus-sockets.git
cd meridian-campus-sockets
make
```

<details>
<summary><b>Manual gcc build commands (without Make)</b></summary>

```bash
mkdir -p bin
gcc -Wall -Wextra -Werror -std=c11 -O2 src/tcp_server.c -o bin/tcp_server -pthread
gcc -Wall -Wextra -Werror -std=c11 -O2 src/tcp_client.c -o bin/tcp_client
gcc -Wall -Wextra -Werror -std=c11 -O2 src/udp_server.c -o bin/udp_server
gcc -Wall -Wextra -Werror -std=c11 -O2 src/udp_client.c -o bin/udp_client
```

</details>

---

## Features & Usage

### 1. Concurrent TCP Server & Client

| Feature | Details |
| :--- | :--- |
| **Concurrency** | Detached `pthread` per client; verified with **3+ simultaneous clients** |
| **Client Tracking** | Logs client `IP:port` on connect, every request, and disconnect |
| **Operations** | `ECHO <text>`, `TIME`, `COUNT <text>`, `UPPER <text>`, `QUIT` |
| **Resilience** | Rejects empty, non-printable, overlong, or unknown commands without crashing; `SIGPIPE` ignored |

**Run Automated 3-Client Concurrent Test:**
```bash
chmod +x scripts/test_tcp.sh
./scripts/test_tcp.sh 8080
```

<details>
<summary><b>Run TCP server & clients manually across terminals</b></summary>

```bash
# Terminal 1 (Server)
./bin/tcp_server 8080

# Terminals 2, 3, 4 (3 Simultaneous Clients)
./bin/tcp_client 127.0.0.1 8080
```

</details>

---

### 2. Sequence-Aware UDP Server & Client

| Feature | Details |
| :--- | :--- |
| **Datagram Exchange** | Sends **5+ datagrams** (`--count N`, default `5`) |
| **Sequence Numbers** | Requests: `SEQ:<n>\|MSG:<text>` · Replies: `ACK:<n>\|ECHO:<text>` |
| **Endpoint Display** | Prints local and remote `IP:port` on every send and receive |
| **Receive Timeout** | `SO_RCVTIMEO` (default `1500 ms`) prints `[TIMEOUT]` on lost replies |
| **Anomaly Detection** | Flags `DUPLICATE`, `REPEATED/OLD`, `MISSING_SEQ`, and `GAP_DETECTED` |

**Run Automated UDP Normal + Timeout/Duplicate Test:**
```bash
chmod +x scripts/test_udp.sh
./scripts/test_udp.sh 9090
```

<details>
<summary><b>Simulate packet loss (timeout) & duplicate sequences manually</b></summary>

```bash
# Server drops ACK for seq=3 (triggers client timeout) and duplicates ACK for seq=4
./bin/udp_server 9090 --drop-seq 3 --dup-seq 4

# Client sends 5 datagrams with seq=2 sent twice
./bin/udp_client 127.0.0.1 9090 --count 5 --timeout-ms 1000 --dup-seq 2
```

</details>

---

## Wireshark Packet Capture Guide

Capture live loopback (`lo`) traffic while running `test_tcp.sh` or `test_udp.sh`:

```bash
# TCP session capture
sudo tshark -i lo -f "tcp port 8080" -w captures/tcp_session.pcapng

# UDP session capture
sudo tshark -i lo -f "udp port 9090" -w captures/udp_session.pcapng
```

### Inspection Checklist

- [x] **TCP Lifecycle:** Inspect `SYN`, `SYN-ACK`, `ACK`, `Seq`/`Ack` numbers, `PSH-ACK` payloads, and `FIN-ACK` teardown (`tcp.port == 8080`).
- [x] **UDP Exchange:** Inspect source/destination IPs, ports, UDP length, and `SEQ:<n>` / `ACK:<n>` payloads (`udp.port == 9090`).
- [x] **Timeout & Duplicate Behavior:** Observe the dropped `seq=3` request (no `ACK:3` reply → `SO_RCVTIMEO` timeout) and duplicate `SEQ:2` / `ACK:4` frames.
- [x] **Protocol Comparison:** Compare TCP's connection-oriented stream reliability with UDP's connectionless datagrams and application-level sequencing.

---

<div align="center">

<!-- Animated Wave Footer -->
<img src="https://capsule-render.vercel.app/api?type=waving&color=0:06B6D4,50:1E3A8A,100:0F172A&height=110&section=footer&text=Meridian%20Campus%20Sockets&fontSize=18&fontColor=E2E8F0&fontAlignY=65" width="100%" alt="Footer" />

</div>
