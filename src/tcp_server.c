#define _POSIX_C_SOURCE 200809L

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define DEFAULT_PORT 8080
#define BACKLOG 16
#define MAX_LINE_LEN 2048

typedef struct {
    int client_fd;
    char ip[INET_ADDRSTRLEN];
    uint16_t port;
} client_info_t;

static volatile sig_atomic_t keep_running = 1;
static int server_fd_global = -1;
static pthread_mutex_t state_mutex = PTHREAD_MUTEX_INITIALIZER;
static int active_clients = 0;

static void handle_sigint(int sig) {
    (void)sig;
    keep_running = 0;
    if (server_fd_global >= 0) {
        close(server_fd_global);
        server_fd_global = -1;
    }
}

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

static void trim_trailing_newline(char *s) {
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == '\n' || s[len - 1] == '\r')) {
        s[--len] = '\0';
    }
}

static bool has_printable_ascii_only(const char *s) {
    for (size_t i = 0; s[i] != '\0'; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c < 32 || c > 126) {
            return false;
        }
    }
    return true;
}

/*
 * Processes one line from a client and writes the protocol response into `resp`.
 * Returns true if the server should close this client's connection (QUIT).
 */
static bool process_request(const char *line, char *resp, size_t resp_size) {
    if (line[0] == '\0') {
        snprintf(resp, resp_size,
                 "ERR Empty request. Supported: ECHO, TIME, COUNT, UPPER, QUIT\n");
        return false;
    }

    if (!has_printable_ascii_only(line)) {
        snprintf(resp, resp_size,
                 "ERR Malformed request (non-printable characters)\n");
        return false;
    }

    /* Extract command token (up to first space/tab) */
    char cmd[32];
    size_t i = 0;
    while (line[i] != '\0' && !isspace((unsigned char)line[i]) && i < sizeof(cmd) - 1) {
        cmd[i] = (char)toupper((unsigned char)line[i]);
        i++;
    }
    cmd[i] = '\0';

    /* If command token was longer than buffer, reject as unsupported */
    if (line[i] != '\0' && !isspace((unsigned char)line[i])) {
        snprintf(resp, resp_size,
                 "ERR Unsupported command. Supported: ECHO, TIME, COUNT, UPPER, QUIT\n");
        return false;
    }

    /* Advance past whitespace to reach optional argument */
    const char *arg = line + i;
    while (*arg != '\0' && isspace((unsigned char)*arg)) {
        arg++;
    }

    if (strcmp(cmd, "ECHO") == 0) {
        if (*arg == '\0') {
            snprintf(resp, resp_size, "ERR Usage: ECHO <text>\n");
        } else {
            snprintf(resp, resp_size, "OK %s\n", arg);
        }
        return false;
    }

    if (strcmp(cmd, "TIME") == 0) {
        if (*arg != '\0') {
            snprintf(resp, resp_size, "ERR TIME takes no arguments\n");
            return false;
        }
        time_t now = time(NULL);
        struct tm tm_now;
        if (localtime_r(&now, &tm_now) == NULL) {
            snprintf(resp, resp_size, "ERR Failed to read system time\n");
        } else {
            char time_buf[64];
            strftime(time_buf, sizeof(time_buf), "%Y-%m-%d %H:%M:%S", &tm_now);
            snprintf(resp, resp_size, "OK %s\n", time_buf);
        }
        return false;
    }

    if (strcmp(cmd, "COUNT") == 0) {
        if (*arg == '\0') {
            snprintf(resp, resp_size, "ERR Usage: COUNT <text>\n");
            return false;
        }
        size_t chars = strlen(arg);
        size_t words = 0;
        bool in_word = false;
        for (size_t k = 0; arg[k] != '\0'; k++) {
            if (isspace((unsigned char)arg[k])) {
                in_word = false;
            } else if (!in_word) {
                in_word = true;
                words++;
            }
        }
        snprintf(resp, resp_size, "OK words=%zu chars=%zu\n", words, chars);
        return false;
    }

    if (strcmp(cmd, "UPPER") == 0) {
        if (*arg == '\0') {
            snprintf(resp, resp_size, "ERR Usage: UPPER <text>\n");
            return false;
        }
        char upper_buf[MAX_LINE_LEN];
        size_t k = 0;
        for (; arg[k] != '\0' && k < sizeof(upper_buf) - 1; k++) {
            upper_buf[k] = (char)toupper((unsigned char)arg[k]);
        }
        upper_buf[k] = '\0';
        snprintf(resp, resp_size, "OK %s\n", upper_buf);
        return false;
    }

    if (strcmp(cmd, "QUIT") == 0) {
        snprintf(resp, resp_size, "OK Goodbye\n");
        return true;
    }

    snprintf(resp, resp_size,
             "ERR Unsupported command '%s'. Supported: ECHO, TIME, COUNT, UPPER, QUIT\n",
             cmd);
    return false;
}

static void *client_worker(void *arg) {
    client_info_t *client = (client_info_t *)arg;
    char recv_buf[MAX_LINE_LEN];
    size_t buf_len = 0;

    pthread_mutex_lock(&state_mutex);
    active_clients++;
    printf("[CONNECT]    Client %s:%u connected (active clients: %d)\n",
           client->ip, client->port, active_clients);
    fflush(stdout);
    pthread_mutex_unlock(&state_mutex);

    bool should_close = false;
    while (!should_close && keep_running) {
        ssize_t n = recv(client->client_fd, recv_buf + buf_len,
                         sizeof(recv_buf) - 1 - buf_len, 0);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("[ERROR] recv");
            break;
        }
        if (n == 0) {
            /* Peer closed connection cleanly */
            break;
        }

        buf_len += (size_t)n;
        recv_buf[buf_len] = '\0';

        /* Process all complete newline-terminated lines in buffer */
        char *line_start = recv_buf;
        char *newline_pos = NULL;
        while ((newline_pos = strchr(line_start, '\n')) != NULL) {
            *newline_pos = '\0';
            trim_trailing_newline(line_start);

            pthread_mutex_lock(&state_mutex);
            printf("[REQUEST]    From %s:%u -> \"%s\"\n",
                   client->ip, client->port, line_start);
            fflush(stdout);
            pthread_mutex_unlock(&state_mutex);

            char resp[MAX_LINE_LEN + 64];
            should_close = process_request(line_start, resp, sizeof(resp));

            if (send_all(client->client_fd, resp, strlen(resp)) < 0) {
                should_close = true;
                break;
            }

            line_start = newline_pos + 1;
            if (should_close) {
                break;
            }
        }

        size_t remaining = strlen(line_start);
        if (!should_close && remaining == sizeof(recv_buf) - 1) {
            /* Line exceeded MAX_LINE_LEN without newline; reject & reset buffer */
            const char *err_msg = "ERR Request too long (max 2047 bytes)\n";
            if (send_all(client->client_fd, err_msg, strlen(err_msg)) < 0) {
                break;
            }
            buf_len = 0;
        } else if (line_start != recv_buf) {
            memmove(recv_buf, line_start, remaining + 1);
            buf_len = remaining;
        }
    }

    close(client->client_fd);

    pthread_mutex_lock(&state_mutex);
    active_clients--;
    printf("[DISCONNECT] Client %s:%u disconnected (active clients: %d)\n",
           client->ip, client->port, active_clients);
    fflush(stdout);
    pthread_mutex_unlock(&state_mutex);

    free(client);
    return NULL;
}

int main(int argc, char *argv[]) {
    uint16_t port = DEFAULT_PORT;
    if (argc >= 2) {
        char *endptr = NULL;
        long parsed = strtol(argv[1], &endptr, 10);
        if (*endptr != '\0' || parsed <= 0 || parsed > 65535) {
            fprintf(stderr, "Usage: %s [port]\n", argv[0]);
            return EXIT_FAILURE;
        }
        port = (uint16_t)parsed;
    }

    signal(SIGPIPE, SIG_IGN);

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = handle_sigint;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) {
        perror("socket");
        return EXIT_FAILURE;
    }
    server_fd_global = server_fd;

    int opt = 1;
    if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
        perror("setsockopt(SO_REUSEADDR)");
        close(server_fd);
        return EXIT_FAILURE;
    }

    struct sockaddr_in server_addr;
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = htonl(INADDR_ANY);
    server_addr.sin_port = htons(port);

    if (bind(server_fd, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) {
        perror("bind");
        close(server_fd);
        return EXIT_FAILURE;
    }

    if (listen(server_fd, BACKLOG) < 0) {
        perror("listen");
        close(server_fd);
        return EXIT_FAILURE;
    }

    printf("============================================================\n");
    printf(" Meridian College TCP Server listening on 0.0.0.0:%u\n", port);
    printf(" Supported operations: ECHO, TIME, COUNT, UPPER, QUIT\n");
    printf("============================================================\n");
    fflush(stdout);

    while (keep_running) {
        struct sockaddr_in client_addr;
        socklen_t addr_len = sizeof(client_addr);
        int client_fd = accept(server_fd, (struct sockaddr *)&client_addr, &addr_len);
        if (client_fd < 0) {
            if (errno == EINTR || !keep_running) {
                break;
            }
            perror("accept");
            continue;
        }

        client_info_t *client = malloc(sizeof(client_info_t));
        if (client == NULL) {
            perror("malloc");
            close(client_fd);
            continue;
        }

        client->client_fd = client_fd;
        if (inet_ntop(AF_INET, &client_addr.sin_addr, client->ip, sizeof(client->ip)) == NULL) {
            snprintf(client->ip, sizeof(client->ip), "unknown");
        }
        client->port = ntohs(client_addr.sin_port);

        pthread_t tid;
        if (pthread_create(&tid, NULL, client_worker, client) != 0) {
            perror("pthread_create");
            close(client_fd);
            free(client);
            continue;
        }
        pthread_detach(tid);
    }

    if (server_fd_global >= 0) {
        close(server_fd_global);
    }
    printf("\n[SHUTDOWN] TCP server stopped.\n");
    return EXIT_SUCCESS;
}
