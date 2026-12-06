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
#include <unistd.h>

#define DEFAULT_IP "127.0.0.1"
#define DEFAULT_PORT 8080
#define MAX_LINE_LEN 2048

static int send_all(int fd, const char *buf, size_t len) {
    size_t total = 0;
    while (total < len) {
        ssize_t n = send(fd, buf + total, len - total, 0);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        total += (size_t)n;
    }
    return 0;
}

/*
 * Reads one newline-terminated line from `fd` into `buf` (up to `buf_size - 1`).
 * Returns >0 for bytes read, 0 on EOF, -1 on error.
 */
static ssize_t recv_line(int fd, char *buf, size_t buf_size) {
    size_t idx = 0;
    while (idx < buf_size - 1) {
        char c;
        ssize_t n = recv(fd, &c, 1, 0);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            if (idx == 0) {
                return 0;
            }
            break;
        }
        buf[idx++] = c;
        if (c == '\n') {
            break;
        }
    }
    buf[idx] = '\0';
    return (ssize_t)idx;
}

int main(int argc, char *argv[]) {
    const char *server_ip = DEFAULT_IP;
    uint16_t port = DEFAULT_PORT;

    if (argc >= 2) {
        server_ip = argv[1];
    }
    if (argc >= 3) {
        char *endptr = NULL;
        long parsed = strtol(argv[2], &endptr, 10);
        if (*endptr != '\0' || parsed <= 0 || parsed > 65535) {
            fprintf(stderr, "Usage: %s [server_ip] [port]\n", argv[0]);
            return EXIT_FAILURE;
        }
        port = (uint16_t)parsed;
    }

    int sock_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (sock_fd < 0) {
        perror("socket");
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

    bool interactive = isatty(STDIN_FILENO);
    printf("Connected to %s:%u from local endpoint %s:%u\n",
           server_ip, port, local_ip, local_port);
    if (interactive) {
        printf("Commands: ECHO <text> | TIME | COUNT <text> | UPPER <text> | QUIT\n");
    }
    fflush(stdout);

    char send_buf[MAX_LINE_LEN];
    char recv_buf[MAX_LINE_LEN + 64];

    while (true) {
        if (interactive) {
            printf("> ");
            fflush(stdout);
        }

        if (fgets(send_buf, sizeof(send_buf), stdin) == NULL) {
            /* EOF reached (e.g. Ctrl+D or end of piped input) */
            break;
        }

        size_t len = strlen(send_buf);
        if (len == 0) {
            continue;
        }

        /* Ensure line ends with '\n' */
        if (send_buf[len - 1] != '\n') {
            if (len + 1 < sizeof(send_buf)) {
                send_buf[len] = '\n';
                send_buf[len + 1] = '\0';
                len++;
            } else {
                /* Flush remaining characters of overly long stdin line */
                int ch;
                while ((ch = getchar()) != '\n' && ch != EOF) {
                }
                send_buf[len - 1] = '\n';
            }
        }

        if (send_all(sock_fd, send_buf, len) < 0) {
            perror("send");
            break;
        }

        ssize_t n = recv_line(sock_fd, recv_buf, sizeof(recv_buf));
        if (n < 0) {
            perror("recv");
            break;
        }
        if (n == 0) {
            printf("[INFO] Server closed the connection.\n");
            break;
        }

        printf("[SERVER] %s", recv_buf);
        fflush(stdout);

        if (strncmp(recv_buf, "OK Goodbye", 10) == 0) {
            break;
        }
    }

    close(sock_fd);
    printf("Disconnected (%s:%u).\n", local_ip, local_port);
    return EXIT_SUCCESS;
}
