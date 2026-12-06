#define _POSIX_C_SOURCE 200809L

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#define DEFAULT_IP "127.0.0.1"
#define DEFAULT_PORT 9090
#define DEFAULT_COUNT 5
#define DEFAULT_TIMEOUT_MS 1500
#define MAX_DGRAM_LEN 2048
#define MAX_TRACK_SEQ 1024

static bool parse_ack(const char *buf, uint32_t *seq_out, const char **echo_out) {
    if (strncmp(buf, "ACK:", 4) != 0) {
        return false;
    }
    const char *p = buf + 4;
    char *endptr = NULL;
    unsigned long seq = strtoul(p, &endptr, 10);
    if (endptr == p || seq == 0 || seq > UINT32_MAX) {
        return false;
    }
    if (strncmp(endptr, "|ECHO:", 6) != 0) {
        return false;
    }
    *seq_out = (uint32_t)seq;
    *echo_out = endptr + 6;
    return true;
}

static void print_usage(const char *prog) {
    fprintf(stderr,
            "Usage: %s [server_ip] [port] [options]\n"
            "Options:\n"
            "  --count N       Number of datagrams to send (default: %d)\n"
            "  --timeout-ms M  Receive timeout in milliseconds (default: %d)\n"
            "  --skip-seq N    Skip sending sequence N (demonstrate missing seq)\n"
            "  --dup-seq N     Send sequence N twice (demonstrate repeated seq)\n",
            prog, DEFAULT_COUNT, DEFAULT_TIMEOUT_MS);
}

int main(int argc, char *argv[]) {
    const char *server_ip = DEFAULT_IP;
    uint16_t port = DEFAULT_PORT;
    uint32_t count = DEFAULT_COUNT;
    long timeout_ms = DEFAULT_TIMEOUT_MS;
    uint32_t skip_seq = 0;
    uint32_t dup_seq = 0;

    int pos_idx = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--count") == 0 && i + 1 < argc) {
            count = (uint32_t)strtoul(argv[++i], NULL, 10);
            if (count == 0 || count > MAX_TRACK_SEQ - 1) {
                fprintf(stderr, "Count must be between 1 and %d\n", MAX_TRACK_SEQ - 1);
                return EXIT_FAILURE;
            }
        } else if (strcmp(argv[i], "--timeout-ms") == 0 && i + 1 < argc) {
            timeout_ms = strtol(argv[++i], NULL, 10);
            if (timeout_ms <= 0) {
                fprintf(stderr, "Timeout must be > 0 ms\n");
                return EXIT_FAILURE;
            }
        } else if (strcmp(argv[i], "--skip-seq") == 0 && i + 1 < argc) {
            skip_seq = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--dup-seq") == 0 && i + 1 < argc) {
            dup_seq = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_usage(argv[0]);
            return EXIT_SUCCESS;
        } else if (argv[i][0] != '-') {
            if (pos_idx == 0) {
                server_ip = argv[i];
            } else if (pos_idx == 1) {
                char *endptr = NULL;
                long parsed = strtol(argv[i], &endptr, 10);
                if (*endptr != '\0' || parsed <= 0 || parsed > 65535) {
                    print_usage(argv[0]);
                    return EXIT_FAILURE;
                }
                port = (uint16_t)parsed;
            } else {
                print_usage(argv[0]);
                return EXIT_FAILURE;
            }
            pos_idx++;
        } else {
            print_usage(argv[0]);
            return EXIT_FAILURE;
        }
    }

    int sock_fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock_fd < 0) {
        perror("socket");
        return EXIT_FAILURE;
    }

    struct timeval tv;
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;
    if (setsockopt(sock_fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) < 0) {
        perror("setsockopt(SO_RCVTIMEO)");
        close(sock_fd);
        return EXIT_FAILURE;
    }

    struct sockaddr_in server_addr;
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(port);
    if (inet_pton(AF_INET, server_ip, &server_addr.sin_addr) <= 0) {
        fprintf(stderr, "Invalid IPv4 address: %s\n", server_ip);
        close(sock_fd);
        return EXIT_FAILURE;
    }

    /* Bind implicitly by connecting UDP socket so getsockname() reports local IP:port */
    if (connect(sock_fd, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) {
        perror("connect");
        close(sock_fd);
        return EXIT_FAILURE;
    }

    struct sockaddr_in local_addr;
    socklen_t local_len = sizeof(local_addr);
    char local_ip[INET_ADDRSTRLEN] = "unknown";
    uint16_t local_port = 0;
    if (getsockname(sock_fd, (struct sockaddr *)&local_addr, &local_len) == 0) {
        inet_ntop(AF_INET, &local_addr.sin_addr, local_ip, sizeof(local_ip));
        local_port = ntohs(local_addr.sin_port);
    }

    printf("============================================================\n");
    printf(" Meridian College UDP Client\n");
    printf(" Local endpoint : %s:%u\n", local_ip, local_port);
    printf(" Server endpoint: %s:%u\n", server_ip, port);
    printf(" Datagrams: %u | Receive timeout: %ld ms\n", count, timeout_ms);
    printf("============================================================\n");
    fflush(stdout);

    bool seen_ack[MAX_TRACK_SEQ];
    memset(seen_ack, 0, sizeof(seen_ack));

    uint32_t sent_count = 0;
    uint32_t acked_count = 0;
    uint32_t timeout_count = 0;
    uint32_t dup_ack_count = 0;
    uint32_t missing_ack_count = 0;
    uint32_t last_ack_seq = 0;

    for (uint32_t seq = 1; seq <= count; seq++) {
        if (skip_seq > 0 && seq == skip_seq) {
            printf("[SKIP] Intentionally skipping seq=%u to simulate missing datagram\n", seq);
            fflush(stdout);
            continue;
        }

        uint32_t repeats = (dup_seq > 0 && seq == dup_seq) ? 2 : 1;
        for (uint32_t r = 0; r < repeats; r++) {
            char send_buf[MAX_DGRAM_LEN];
            int send_len = snprintf(send_buf, sizeof(send_buf),
                                    "SEQ:%u|MSG:Meridian campus datagram %u", seq, seq);

            ssize_t sent = send(sock_fd, send_buf, (size_t)send_len, 0);
            if (sent < 0) {
                perror("send");
                continue;
            }
            sent_count++;
            printf("[SEND] %s:%u -> %s:%u | seq=%u%s\n",
                   local_ip, local_port, server_ip, port, seq,
                   (r > 0) ? " (REPEATED)" : "");
            fflush(stdout);

            /* Wait for reply (may receive a duplicate/late ACK before the expected one) */
            while (true) {
                char recv_buf[MAX_DGRAM_LEN];
                struct sockaddr_in from_addr;
                socklen_t from_len = sizeof(from_addr);
                ssize_t n = recvfrom(sock_fd, recv_buf, sizeof(recv_buf) - 1, 0,
                                     (struct sockaddr *)&from_addr, &from_len);
                if (n < 0) {
                    if (errno == EAGAIN || errno == EWOULDBLOCK) {
                        timeout_count++;
                        printf("[TIMEOUT] No reply for seq=%u within %ld ms "
                               "(packet lost or server unreachable)\n",
                               seq, timeout_ms);
                        fflush(stdout);
                        break;
                    }
                    if (errno == EINTR) {
                        continue;
                    }
                    perror("recvfrom");
                    break;
                }
                recv_buf[n] = '\0';

                char from_ip[INET_ADDRSTRLEN] = "unknown";
                inet_ntop(AF_INET, &from_addr.sin_addr, from_ip, sizeof(from_ip));
                uint16_t from_port = ntohs(from_addr.sin_port);

                uint32_t ack_seq = 0;
                const char *echo_msg = NULL;
                if (!parse_ack(recv_buf, &ack_seq, &echo_msg)) {
                    printf("[WARN] From %s:%u | Non-ACK reply: \"%s\"\n",
                           from_ip, from_port, recv_buf);
                    fflush(stdout);
                    break;
                }

                if (ack_seq < MAX_TRACK_SEQ && seen_ack[ack_seq]) {
                    dup_ack_count++;
                    printf("[RECV] From %s:%u -> %s:%u | ack_seq=%u | status=DUPLICATE | msg=\"%s\"\n",
                           from_ip, from_port, local_ip, local_port, ack_seq, echo_msg);
                    fflush(stdout);
                    if (ack_seq == seq) {
                        break;
                    }
                    continue;
                }

                if (ack_seq < MAX_TRACK_SEQ) {
                    seen_ack[ack_seq] = true;
                }
                acked_count++;

                const char *order_status = "IN_ORDER";
                if (ack_seq > last_ack_seq + 1) {
                    missing_ack_count += (ack_seq - last_ack_seq - 1);
                    order_status = "GAP_DETECTED";
                }
                if (ack_seq > last_ack_seq) {
                    last_ack_seq = ack_seq;
                }

                printf("[RECV] From %s:%u -> %s:%u | ack_seq=%u | status=%s | msg=\"%s\"\n",
                       from_ip, from_port, local_ip, local_port, ack_seq,
                       order_status, echo_msg);
                fflush(stdout);

                if (ack_seq == seq) {
                    break;
                }
            }
        }
    }

    printf("------------------------------------------------------------\n");
    printf(" Summary: sent=%u | acked=%u | timeouts=%u | dup_acks=%u | gaps=%u\n",
           sent_count, acked_count, timeout_count, dup_ack_count, missing_ack_count);
    printf("------------------------------------------------------------\n");

    close(sock_fd);
    return EXIT_SUCCESS;
}
