/**
 * @file server_main.c
 * @brief PIKO PARK 多人合作遊戲 - Authoritative Multi-Room Server 主程式與連線處理
 */

#define _POSIX_C_SOURCE 200809L

#include "server_state.h"
#include "protocol.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <signal.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <sys/time.h>

#define DEFAULT_SERVER_PORT 8888
#define LISTEN_BACKLOG      64

/* =========================================================================
 * 參考計數與執行緒安全 Socket 傳送工具
 * ========================================================================= */
void server_client_retain(ServerClient *c) {
    if (!c) return;
    __atomic_add_fetch(&c->ref_count, 1, __ATOMIC_SEQ_CST);
}

void server_client_release(ServerClient *c) {
    if (!c) return;
    if (__atomic_sub_fetch(&c->ref_count, 1, __ATOMIC_SEQ_CST) == 0) {
        pthread_mutex_destroy(&c->send_mutex);
        free(c);
    }
}

void server_client_close_socket(ServerClient *c) {
    if (!c) return;
    pthread_mutex_lock(&c->send_mutex);
    if (c->sockfd >= 0) {
        shutdown(c->sockfd, SHUT_RDWR);
        close(c->sockfd);
        c->sockfd = -1;
    }
    pthread_mutex_unlock(&c->send_mutex);
}

bool server_send_raw(ServerClient *c, const uint8_t *buf, size_t len) {
    if (!c || !buf || len == 0) return false;
    bool ok = false;
    pthread_mutex_lock(&c->send_mutex);
    if (c->sockfd >= 0) {
        if (proto_writen(c->sockfd, buf, len) == (ssize_t)len) {
            ok = true;
        }
    }
    pthread_mutex_unlock(&c->send_mutex);
    return ok;
}

bool server_send_packet(ServerClient *c, uint16_t type, const void *payload, uint32_t payload_len) {
    if (!c || payload_len > PROTO_MAX_PAYLOAD_SIZE) return false;

    uint8_t packet_buf[PROTO_HEADER_SIZE + PROTO_MAX_PAYLOAD_SIZE];
    proto_pack_header(packet_buf, type, payload_len);
    if (payload_len > 0 && payload != NULL) {
        memcpy(packet_buf + PROTO_HEADER_SIZE, payload, payload_len);
    }
    return server_send_raw(c, packet_buf, PROTO_HEADER_SIZE + payload_len);
}

void server_send_error(ServerClient *c, uint16_t err_code, const char *msg) {
    if (!c) return;
    PktErrorMsg pkt;
    memset(&pkt, 0, sizeof(pkt));
    pkt.err_code = err_code;
    if (msg) {
        strncpy(pkt.msg, msg, MAX_ERROR_MSG_LEN - 1);
        pkt.msg[MAX_ERROR_MSG_LEN - 1] = '\0';
    }

    uint8_t payload[PROTO_MAX_PAYLOAD_SIZE];
    uint32_t len = proto_pack_error_msg(payload, &pkt);
    server_send_packet(c, S2C_ERROR_MSG, payload, len);
}

/* =========================================================================
 * 大廳登入處理與封包分派
 * ========================================================================= */
static bool is_blank_string(const char *s) {
    if (!s || s[0] == '\0') return true;
    for (size_t i = 0; s[i] != '\0'; i++) {
        if (!isspace((unsigned char)s[i])) return false;
    }
    return true;
}

static void handle_join_lobby(ServerClient *c, const PktJoinLobby *pkt) {
    if (is_blank_string(pkt->nickname)) {
        server_send_error(c, 400, "Nickname cannot be empty.");
        return;
    }

    uint32_t assigned_conn_id = 0;
    bool already_logged_in = false;
    bool duplicate_nick = false;

    pthread_mutex_lock(&g_lobby.mutex);
    if (c->state != CLIENT_STATE_CONNECTED) {
        already_logged_in = true;
    } else {
        for (ServerClient *it = g_lobby.clients_head; it != NULL; it = it->next) {
            if (it != c && it->state != CLIENT_STATE_CONNECTED &&
                strncmp(it->nickname, pkt->nickname, MAX_NICKNAME_LEN) == 0) {
                duplicate_nick = true;
                break;
            }
        }
        if (!duplicate_nick) {
            assigned_conn_id = g_lobby.next_conn_id++;
            c->conn_id = assigned_conn_id;
            strncpy(c->nickname, pkt->nickname, MAX_NICKNAME_LEN - 1);
            c->nickname[MAX_NICKNAME_LEN - 1] = '\0';
            c->state = CLIENT_STATE_LOBBY;
        }
    }
    pthread_mutex_unlock(&g_lobby.mutex);

    if (already_logged_in) {
        server_send_error(c, 400, "Already logged into lobby.");
        return;
    }
    if (duplicate_nick) {
        server_send_error(c, 409, "Nickname is already in use.");
        return;
    }

    printf("[Server] Client conn_id=%u logged in as '%s'\n", assigned_conn_id, c->nickname);

    /* 大廳階段尚未分配房內 slot_id (0~9)，先回傳佔位 0，並立即下發房間列表 */
    PktLoginOk ok_pkt;
    ok_pkt.my_player_id = 0;
    uint8_t payload[PROTO_MAX_PAYLOAD_SIZE];
    uint32_t len = proto_pack_login_ok(payload, &ok_pkt);
    server_send_packet(c, S2C_LOGIN_OK, payload, len);

    server_send_room_list_to_client(c);
}

static bool dispatch_c2s_packet(ServerClient *c, uint16_t type, const uint8_t *body, uint32_t len) {
    switch (type) {
        case C2S_JOIN_LOBBY: {
            PktJoinLobby pkt;
            if (!proto_unpack_join_lobby(body, len, &pkt)) {
                return false;
            }
            handle_join_lobby(c, &pkt);
            return true;
        }
        case C2S_LIST_ROOMS: {
            pthread_mutex_lock(&g_lobby.mutex);
            ClientConnState st = c->state;
            pthread_mutex_unlock(&g_lobby.mutex);
            if (st == CLIENT_STATE_CONNECTED) {
                server_send_error(c, 401, "Please join lobby first.");
                return true;
            }
            server_send_room_list_to_client(c);
            return true;
        }
        case C2S_CREATE_ROOM: {
            server_handle_create_room(c);
            return true;
        }
        case C2S_JOIN_ROOM: {
            PktJoinRoom pkt;
            if (!proto_unpack_join_room(body, len, &pkt)) {
                return false;
            }
            server_handle_join_room(c, pkt.room_id);
            return true;
        }
        case C2S_LEAVE_ROOM: {
            server_handle_leave_room(c, false);
            return true;
        }
        case C2S_START_GAME: {
            server_handle_start_game(c);
            return true;
        }
        case C2S_SELECT_LEVEL: {
            PktSelectLevel pkt;
            if (!proto_unpack_select_level(body, len, &pkt)) {
                return false;
            }
            server_handle_select_level(c, pkt.level_id);
            return true;
        }
        case C2S_EXIT_LEVEL: {
            server_handle_exit_level(c);
            return true;
        }
        case C2S_INPUT_STATE: {
            PktInputState pkt;
            if (!proto_unpack_input_state(body, len, &pkt)) {
                return false;
            }
            server_handle_input_state(c, &pkt);
            return true;
        }
        default:
            fprintf(stderr, "[Server] Unknown packet type 0x%04X from conn_id=%u\n", type, c->conn_id);
            return false;
    }
}

/* =========================================================================
 * 一對一 Client Reader Thread
 * ========================================================================= */
static void remove_client_from_lobby(ServerClient *c) {
    pthread_mutex_lock(&g_lobby.mutex);
    ServerClient **pp = &g_lobby.clients_head;
    while (*pp != NULL) {
        if (*pp == c) {
            *pp = c->next;
            c->next = NULL;
            break;
        }
        pp = &(*pp)->next;
    }
    pthread_mutex_unlock(&g_lobby.mutex);
}

static void *client_reader_thread(void *arg) {
    ServerClient *c = (ServerClient *)arg;
    uint8_t hdr_buf[PROTO_HEADER_SIZE];
    uint8_t body_buf[PROTO_MAX_PAYLOAD_SIZE];

    while (1) {
        ssize_t n_hdr = proto_readn(c->sockfd, hdr_buf, PROTO_HEADER_SIZE);
        if (n_hdr <= 0 || n_hdr != PROTO_HEADER_SIZE) {
            break;
        }

        PacketHeader hdr;
        if (!proto_unpack_header(hdr_buf, &hdr)) {
            fprintf(stderr, "[Server] Invalid header/magic from fd=%d\n", c->sockfd);
            break;
        }

        if (hdr.length > 0) {
            ssize_t n_body = proto_readn(c->sockfd, body_buf, hdr.length);
            if (n_body != (ssize_t)hdr.length) {
                break;
            }
        }

        if (!dispatch_c2s_packet(c, hdr.type, body_buf, hdr.length)) {
            fprintf(stderr, "[Server] Protocol error on type 0x%04X from conn_id=%u\n",
                    hdr.type, c->conn_id);
            break;
        }
    }

    printf("[Server] Client disconnected (conn_id=%u, nick='%s')\n",
           c->conn_id, c->nickname[0] ? c->nickname : "(none)");

    /* 若在房內斷線：立即強制關閉房間並保留其餘成員連線退回大廳 */
    server_handle_leave_room(c, true);
    remove_client_from_lobby(c);
    server_client_close_socket(c);
    server_client_release(c);
    return NULL;
}

/* =========================================================================
 * 主程式：TCP Listen 與 Accept 迴圈
 * ========================================================================= */
static void configure_client_socket(int fd) {
    int nodelay = 1;
    if (setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay)) < 0) {
        perror("[Server] setsockopt TCP_NODELAY");
    }

    struct timeval snd_timeout = { .tv_sec = 2, .tv_usec = 0 };
    if (setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &snd_timeout, sizeof(snd_timeout)) < 0) {
        perror("[Server] setsockopt SO_SNDTIMEO");
    }
}

int main(int argc, char *argv[]) {
    int port = DEFAULT_SERVER_PORT;
    if (argc >= 2) {
        char *endptr = NULL;
        long parsed = strtol(argv[1], &endptr, 10);
        if (endptr == argv[1] || *endptr != '\0' || parsed <= 0 || parsed > 65535) {
            fprintf(stderr, "Usage: %s [port (1-65535)]\n", argv[0]);
            return EXIT_FAILURE;
        }
        port = (int)parsed;
    }

    /* 忽略 SIGPIPE，避免寫入已斷線 Client Socket 時觸發行程終止 */
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = SIG_IGN;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGPIPE, &sa, NULL);

    server_lobby_init();

    int listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd < 0) {
        perror("[Server] socket");
        return EXIT_FAILURE;
    }

    int reuse = 1;
    if (setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0) {
        perror("[Server] setsockopt SO_REUSEADDR");
        close(listen_fd);
        return EXIT_FAILURE;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port        = htons((uint16_t)port);

    if (bind(listen_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("[Server] bind");
        close(listen_fd);
        return EXIT_FAILURE;
    }

    if (listen(listen_fd, LISTEN_BACKLOG) < 0) {
        perror("[Server] listen");
        close(listen_fd);
        return EXIT_FAILURE;
    }

    printf("[Server] Authoritative Multi-Room Server listening on port %d...\n", port);
    fflush(stdout);

    while (1) {
        struct sockaddr_in cli_addr;
        socklen_t cli_len = sizeof(cli_addr);
        int cli_fd = accept(listen_fd, (struct sockaddr *)&cli_addr, &cli_len);
        if (cli_fd < 0) {
            if (errno == EINTR) continue;
            perror("[Server] accept");
            continue;
        }

        configure_client_socket(cli_fd);

        ServerClient *c = (ServerClient *)calloc(1, sizeof(ServerClient));
        if (!c) {
            close(cli_fd);
            continue;
        }

        c->sockfd = cli_fd;
        c->state  = CLIENT_STATE_CONNECTED;
        c->ref_count = 1; /* 由 client_reader_thread 持有基礎參考 */
        pthread_mutex_init(&c->send_mutex, NULL);

        pthread_mutex_lock(&g_lobby.mutex);
        c->next = g_lobby.clients_head;
        g_lobby.clients_head = c;
        pthread_mutex_unlock(&g_lobby.mutex);

        pthread_t tid;
        if (pthread_create(&tid, NULL, client_reader_thread, c) != 0) {
            perror("[Server] pthread_create client_reader_thread");
            remove_client_from_lobby(c);
            server_client_close_socket(c);
            server_client_release(c);
            continue;
        }
        pthread_detach(tid);
    }

    close(listen_fd);
    return 0;
}
