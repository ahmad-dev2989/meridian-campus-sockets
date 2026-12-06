#define _POSIX_C_SOURCE 200809L

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define DEFAULT_PORT 9090
#define MAX_DGRAM_LEN 2048
#define MAX_TRACKED_CLIENTS 64

typedef struct {
    bool in_use;
    char ip[INET_ADDRSTRLEN];
    uint16_t port;
    uint32_t expected_seq;
    uint32_t last_seq;
    bool has_last;
} udp_client_state_t;

static volatile sig_atomic_t keep_running = 1;
static int sock_fd_global = -1;

static void handle_sigint(int sig) {
    (void)sig;
    keep_running = 0;
    if (sock_fd_global >= 0) {
        close(sock_fd_global);
        sock_fd_global = -1;
    }
}

static udp_client_state_t *find_or_create_client(udp_client_state_t *table,
                                                 const char *ip, uint16_t port) {
    int free_idx = -1;
    for (int i = 0; i < MAX_TRACKED_CLIENTS; i++) {
        if (table[i].in_use) {
            if (table[i].port == port && strcmp(table[i].ip, ip) == 0) {
                return &table[i];
            }
        } else if (free_idx == -1) {
            free_idx = i;
        }
    }
    if (free_idx == -1) {
        free_idx = 0; /* Evict slot 0 if table is full */
    }
    memset(&table[free_idx], 0, sizeof(table[free_idx]));
    table[free_idx].in_use = true;
    snprintf(table[free_idx].ip, sizeof(table[free_idx].ip), "%s", ip);
    table[free_idx].port = port;
    table[free_idx].expected_seq = 1;
    table[free_idx].has_last = false;
    return &table[free_idx];
}

static bool parse_datagram(const char *buf, uint32_t *seq_out, const char **msg_out) {
    if (strncmp(buf, "SEQ:", 4) != 0) {
        return false;
    }
    const char *p = buf + 4;
    char *endptr = NULL;
    unsigned long seq = strtoul(p, &endptr, 10);
    if (endptr == p || seq == 0 || seq > UINT32_MAX) {
        return false;
    }
    if (strncmp(endptr, "|MSG:", 5) != 0) {
        return false;
    }
    *seq_out = (uint32_t)seq;
    *msg_out = endptr + 5;
    return true;
}

static void print_usage(const char *prog) {
    fprintf(stderr,
            "Usage: %s [port] [--drop-seq <N>] [--dup-seq <N>]\n"
            "  port         UDP port to listen on (default: %d)\n"
            "  --drop-seq N Intentionally drop reply for sequence N (timeout demo)\n"
            "  --dup-seq N  Intentionally send duplicate reply for sequence N\n",
            prog, DEFAULT_PORT);
}

int main(int argc, char *argv[]) {
    uint16_t port = DEFAULT_PORT;
    uint32_t drop_seq = 0;
    uint32_t dup_seq = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--drop-seq") == 0 && i + 1 < argc) {
            drop_seq = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--dup-seq") == 0 && i + 1 < argc) {
            dup_seq = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_usage(argv[0]);
            return EXIT_SUCCESS;
        } else if (argv[i][0] != '-') {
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
    }

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = handle_sigint;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    int sock_fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock_fd < 0) {
        perror("socket");
        return EXIT_FAILURE;
    }
    sock_fd_global = sock_fd;

    struct sockaddr_in server_addr;
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = htonl(INADDR_ANY);
    server_addr.sin_port = htons(port);

    if (bind(sock_fd, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) {
        perror("bind");
        close(sock_fd);
        return EXIT_FAILURE;
    }

    printf("============================================================\n");
    printf(" Meridian College UDP Server listening on 0.0.0.0:%u\n", port);
    if (drop_seq > 0) {
        printf(" [SIMULATION] Will drop reply for seq=%u\n", drop_seq);
    }
    if (dup_seq > 0) {
        printf(" [SIMULATION] Will send duplicate reply for seq=%u\n", dup_seq);
    }
    printf("============================================================\n");
    fflush(stdout);

    udp_client_state_t clients[MAX_TRACKED_CLIENTS];
    memset(clients, 0, sizeof(clients));

    char buf[MAX_DGRAM_LEN];
    while (keep_running) {
        struct sockaddr_in client_addr;
        socklen_t addr_len = sizeof(client_addr);
        ssize_t n = recvfrom(sock_fd, buf, sizeof(buf) - 1, 0,
                             (struct sockaddr *)&client_addr, &addr_len);
        if (n < 0) {
            if (errno == EINTR || !keep_running) {
                break;
            }
            perror("recvfrom");
            continue;
        }
        buf[n] = '\0';

        char client_ip[INET_ADDRSTRLEN] = "unknown";
        inet_ntop(AF_INET, &client_addr.sin_addr, client_ip, sizeof(client_ip));
        uint16_t client_port = ntohs(client_addr.sin_port);

        uint32_t seq = 0;
        const char *payload = NULL;
        if (!parse_datagram(buf, &seq, &payload)) {
            printf("[INVALID] From %s:%u | raw=\"%s\"\n", client_ip, client_port, buf);
            fflush(stdout);
            const char *err_reply = "ERR|Malformed datagram (expected SEQ:<n>|MSG:<text>)";
            sendto(sock_fd, err_reply, strlen(err_reply), 0,
                   (struct sockaddr *)&client_addr, addr_len);
            continue;
        }

        udp_client_state_t *st = find_or_create_client(clients, client_ip, client_port);
        char status[64];
        if (st->has_last && seq == st->last_seq) {
            snprintf(status, sizeof(status), "DUPLICATE(seq=%u)", seq);
        } else if (seq < st->expected_seq) {
            snprintf(status, sizeof(status), "REPEATED/OLD(expected=%u)", st->expected_seq);
        } else if (seq > st->expected_seq) {
            snprintf(status, sizeof(status), "MISSING_SEQ(expected=%u,got=%u)",
                     st->expected_seq, seq);
            st->expected_seq = seq + 1;
        } else {
            snprintf(status, sizeof(status), "IN_ORDER");
            st->expected_seq = seq + 1;
        }
        st->last_seq = seq;
        st->has_last = true;

        printf("[RECV] From %s:%u -> 0.0.0.0:%u | seq=%u | status=%s | msg=\"%s\"\n",
               client_ip, client_port, port, seq, status, payload);
        fflush(stdout);

        if (drop_seq > 0 && seq == drop_seq) {
            printf("[DROP] Intentionally dropping ACK for seq=%u (timeout test)\n", seq);
            fflush(stdout);
            continue;
        }

        char reply[MAX_DGRAM_LEN];
        int reply_len = snprintf(reply, sizeof(reply), "ACK:%u|ECHO:%s", seq, payload);
        if (reply_len > 0 && (size_t)reply_len < sizeof(reply)) {
            sendto(sock_fd, reply, (size_t)reply_len, 0,
                   (struct sockaddr *)&client_addr, addr_len);
            printf("[SEND] To   %s:%u | ack_seq=%u\n", client_ip, client_port, seq);

            if (dup_seq > 0 && seq == dup_seq) {
                sendto(sock_fd, reply, (size_t)reply_len, 0,
                       (struct sockaddr *)&client_addr, addr_len);
                printf("[SEND] To   %s:%u | ack_seq=%u (SIMULATED DUPLICATE)\n",
                       client_ip, client_port, seq);
            }
            fflush(stdout);
        }
    }

    if (sock_fd_global >= 0) {
        close(sock_fd_global);
    }
    printf("\n[SHUTDOWN] UDP server stopped.\n");
    return EXIT_SUCCESS;
}
