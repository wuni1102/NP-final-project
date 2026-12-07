/**
 * @file protocol.c
 * @brief 網路程式設計期末專題 - Client/Server 統一通訊協定實作檔 (v1.0)
 */

#include "protocol.h"
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <arpa/inet.h>

/* =========================================================================
 * 內部輔助工具：安全位元組讀寫與字串拷貝
 * ========================================================================= */
static inline void write_u8(uint8_t *buf, size_t *offset, uint8_t val) {
    buf[*offset] = val;
    *offset += 1;
}

static inline void write_i8(uint8_t *buf, size_t *offset, int8_t val) {
    buf[*offset] = (uint8_t)val;
    *offset += 1;
}

static inline void write_u16(uint8_t *buf, size_t *offset, uint16_t val) {
    uint16_t net_val = htons(val);
    memcpy(buf + *offset, &net_val, sizeof(uint16_t));
    *offset += sizeof(uint16_t);
}

static inline void write_i16(uint8_t *buf, size_t *offset, int16_t val) {
    uint16_t net_val = htons((uint16_t)val);
    memcpy(buf + *offset, &net_val, sizeof(uint16_t));
    *offset += sizeof(uint16_t);
}

static inline void write_u32(uint8_t *buf, size_t *offset, uint32_t val) {
    uint32_t net_val = htonl(val);
    memcpy(buf + *offset, &net_val, sizeof(uint32_t));
    *offset += sizeof(uint32_t);
}

static inline uint8_t read_u8(const uint8_t *buf, size_t *offset) {
    uint8_t val = buf[*offset];
    *offset += 1;
    return val;
}

static inline int8_t read_i8(const uint8_t *buf, size_t *offset) {
    int8_t val = (int8_t)buf[*offset];
    *offset += 1;
    return val;
}

static inline uint16_t read_u16(const uint8_t *buf, size_t *offset) {
    uint16_t net_val;
    memcpy(&net_val, buf + *offset, sizeof(uint16_t));
    *offset += sizeof(uint16_t);
    return ntohs(net_val);
}

static inline int16_t read_i16(const uint8_t *buf, size_t *offset) {
    uint16_t net_val;
    memcpy(&net_val, buf + *offset, sizeof(uint16_t));
    *offset += sizeof(uint16_t);
    return (int16_t)ntohs(net_val);
}

static inline uint32_t read_u32(const uint8_t *buf, size_t *offset) {
    uint32_t net_val;
    memcpy(&net_val, buf + *offset, sizeof(uint32_t));
    *offset += sizeof(uint32_t);
    return ntohl(net_val);
}

static void write_fixed_str(uint8_t *buf, size_t *offset, const char *str, size_t fixed_len) {
    memset(buf + *offset, 0, fixed_len);
    if (str != NULL) {
        strncpy((char *)(buf + *offset), str, fixed_len - 1);
    }
    *offset += fixed_len;
}

static void read_fixed_str(const uint8_t *buf, size_t *offset, char *dst, size_t fixed_len) {
    memcpy(dst, buf + *offset, fixed_len);
    dst[fixed_len - 1] = '\0'; /* 強制保證 null-terminated */
    *offset += fixed_len;
}

/* =========================================================================
 * 5. 底層 Socket 完整讀寫保證函式 (UNP 標準 readn / writen)
 * ========================================================================= */
ssize_t proto_writen(int fd, const void *buf, size_t n) {
    size_t nleft = n;
    ssize_t nwritten;
    const uint8_t *ptr = (const uint8_t *)buf;

    while (nleft > 0) {
        if ((nwritten = write(fd, ptr, nleft)) <= 0) {
            if (nwritten < 0 && errno == EINTR) {
                nwritten = 0; /* 被訊號中斷，重新呼叫 write() */
            } else {
                return -1;    /* 發生錯誤或對方關閉連線 */
            }
        }
        nleft -= (size_t)nwritten;
        ptr   += nwritten;
    }
    return (ssize_t)n;
}

ssize_t proto_readn(int fd, void *buf, size_t n) {
    size_t nleft = n;
    ssize_t nread;
    uint8_t *ptr = (uint8_t *)buf;

    while (nleft > 0) {
        if ((nread = read(fd, ptr, nleft)) < 0) {
            if (errno == EINTR) {
                nread = 0;    /* 被訊號中斷，重新呼叫 read() */
            } else {
                return -1;
            }
        } else if (nread == 0) {
            break;            /* EOF：對方已關閉連線 */
        }
        nleft -= (size_t)nread;
        ptr   += nread;
    }
    return (ssize_t)(n - nleft);
}

int proto_send_packet(int sockfd, uint16_t type, const void *payload_buf, uint32_t payload_len) {
    if (payload_len > PROTO_MAX_PAYLOAD_SIZE) {
        return -1;
    }

    uint8_t header_buf[PROTO_HEADER_SIZE];
    proto_pack_header(header_buf, type, payload_len);

    if (proto_writen(sockfd, header_buf, PROTO_HEADER_SIZE) != PROTO_HEADER_SIZE) {
        return -1;
    }

    if (payload_len > 0 && payload_buf != NULL) {
        if (proto_writen(sockfd, payload_buf, payload_len) != (ssize_t)payload_len) {
            return -1;
        }
    }
    return 0;
}

/* =========================================================================
 * 6. Header 編解碼
 * ========================================================================= */
void proto_pack_header(uint8_t *dst, uint16_t type, uint32_t payload_len) {
    size_t offset = 0;
    write_u32(dst, &offset, PROTO_MAGIC);
    write_u16(dst, &offset, type);
    write_u32(dst, &offset, payload_len);
}

bool proto_unpack_header(const uint8_t *src, PacketHeader *out_hdr) {
    if (!src || !out_hdr) return false;
    size_t offset = 0;
    out_hdr->magic  = read_u32(src, &offset);
    out_hdr->type   = read_u16(src, &offset);
    out_hdr->length = read_u32(src, &offset);

    if (out_hdr->magic != PROTO_MAGIC) {
        return false; /* 魔術數字不符，可能是封包邊界錯位 */
    }
    if (out_hdr->length > PROTO_MAX_PAYLOAD_SIZE) {
        return false; /* 異常超大封包 */
    }
    return true;
}

/* =========================================================================
 * C2S (Client -> Server) 編解碼實作
 * ========================================================================= */
uint32_t proto_pack_join_lobby(uint8_t *dst, const PktJoinLobby *pkt) {
    size_t offset = 0;
    write_fixed_str(dst, &offset, pkt->nickname, MAX_NICKNAME_LEN);
    return (uint32_t)offset;
}

bool proto_unpack_join_lobby(const uint8_t *src, uint32_t len, PktJoinLobby *out) {
    if (len < MAX_NICKNAME_LEN || !src || !out) return false;
    size_t offset = 0;
    read_fixed_str(src, &offset, out->nickname, MAX_NICKNAME_LEN);
    return true;
}

uint32_t proto_pack_join_room(uint8_t *dst, const PktJoinRoom *pkt) {
    size_t offset = 0;
    write_u32(dst, &offset, pkt->room_id);
    return (uint32_t)offset;
}

bool proto_unpack_join_room(const uint8_t *src, uint32_t len, PktJoinRoom *out) {
    if (len < 4 || !src || !out) return false;
    size_t offset = 0;
    out->room_id = read_u32(src, &offset);
    return true;
}

uint32_t proto_pack_select_level(uint8_t *dst, const PktSelectLevel *pkt) {
    size_t offset = 0;
    write_u8(dst, &offset, pkt->level_id);
    return (uint32_t)offset;
}

bool proto_unpack_select_level(const uint8_t *src, uint32_t len, PktSelectLevel *out) {
    if (len < 1 || !src || !out) return false;
    size_t offset = 0;
    out->level_id = read_u8(src, &offset);
    return true;
}

uint32_t proto_pack_input_state(uint8_t *dst, const PktInputState *pkt) {
    size_t offset = 0;
    write_u8(dst, &offset, pkt->key_mask);
    write_u8(dst, &offset, pkt->ping_active);
    write_i16(dst, &offset, pkt->ping_x);
    write_i16(dst, &offset, pkt->ping_y);
    write_u8(dst, &offset, pkt->quick_chat_id);
    return (uint32_t)offset; /* 固定 7 Bytes */
}

bool proto_unpack_input_state(const uint8_t *src, uint32_t len, PktInputState *out) {
    if (len < 7 || !src || !out) return false;
    size_t offset = 0;
    out->key_mask      = read_u8(src, &offset);
    out->ping_active   = read_u8(src, &offset);
    out->ping_x        = read_i16(src, &offset);
    out->ping_y        = read_i16(src, &offset);
    out->quick_chat_id = read_u8(src, &offset);
    return true;
}

/* =========================================================================
 * S2C (Server -> Client) 編解碼實作
 * ========================================================================= */
uint32_t proto_pack_login_ok(uint8_t *dst, const PktLoginOk *pkt) {
    size_t offset = 0;
    write_u8(dst, &offset, pkt->my_player_id);
    return (uint32_t)offset;
}

bool proto_unpack_login_ok(const uint8_t *src, uint32_t len, PktLoginOk *out) {
    if (len < 1 || !src || !out) return false;
    size_t offset = 0;
    out->my_player_id = read_u8(src, &offset);
    return true;
}

uint32_t proto_pack_error_msg(uint8_t *dst, const PktErrorMsg *pkt) {
    size_t offset = 0;
    write_u16(dst, &offset, pkt->err_code);
    write_fixed_str(dst, &offset, pkt->msg, MAX_ERROR_MSG_LEN);
    return (uint32_t)offset;
}

bool proto_unpack_error_msg(const uint8_t *src, uint32_t len, PktErrorMsg *out) {
    if (len < (2 + MAX_ERROR_MSG_LEN) || !src || !out) return false;
    size_t offset = 0;
    out->err_code = read_u16(src, &offset);
    read_fixed_str(src, &offset, out->msg, MAX_ERROR_MSG_LEN);
    return true;
}

uint32_t proto_pack_room_list(uint8_t *dst, const PktRoomList *pkt) {
    size_t offset = 0;
    uint8_t count = (pkt->room_count > MAX_ROOMS_LIST) ? MAX_ROOMS_LIST : pkt->room_count;
    write_u8(dst, &offset, count);

    for (uint8_t i = 0; i < count; i++) {
        write_u32(dst, &offset, pkt->rooms[i].room_id);
        write_u8(dst, &offset, pkt->rooms[i].current_players);
        write_u8(dst, &offset, pkt->rooms[i].max_players);
        write_u8(dst, &offset, pkt->rooms[i].is_playing);
        write_fixed_str(dst, &offset, pkt->rooms[i].host_name, MAX_NICKNAME_LEN);
    }
    return (uint32_t)offset;
}

bool proto_unpack_room_list(const uint8_t *src, uint32_t len, PktRoomList *out) {
    if (len < 1 || !src || !out) return false;
    size_t offset = 0;
    uint8_t count = read_u8(src, &offset);
    if (count > MAX_ROOMS_LIST) return false;

    const size_t entry_size = 4 + 1 + 1 + 1 + MAX_NICKNAME_LEN;
    if (len < 1 + (size_t)count * entry_size) return false;

    out->room_count = count;
    for (uint8_t i = 0; i < count; i++) {
        out->rooms[i].room_id         = read_u32(src, &offset);
        out->rooms[i].current_players = read_u8(src, &offset);
        out->rooms[i].max_players     = read_u8(src, &offset);
        out->rooms[i].is_playing      = read_u8(src, &offset);
        read_fixed_str(src, &offset, out->rooms[i].host_name, MAX_NICKNAME_LEN);
    }
    return true;
}

uint32_t proto_pack_room_update(uint8_t *dst, const PktRoomUpdate *pkt) {
    size_t offset = 0;
    uint8_t count = (pkt->member_count > MAX_PLAYERS_PER_ROOM) ? MAX_PLAYERS_PER_ROOM : pkt->member_count;
    write_u32(dst, &offset, pkt->room_id);
    write_u8(dst, &offset, pkt->host_id);
    write_u8(dst, &offset, count);

    for (uint8_t i = 0; i < count; i++) {
        write_u8(dst, &offset, pkt->members[i].player_id);
        write_fixed_str(dst, &offset, pkt->members[i].nickname, MAX_NICKNAME_LEN);
    }
    return (uint32_t)offset;
}

bool proto_unpack_room_update(const uint8_t *src, uint32_t len, PktRoomUpdate *out) {
    if (len < 6 || !src || !out) return false;
    size_t offset = 0;
    out->room_id      = read_u32(src, &offset);
    out->host_id      = read_u8(src, &offset);
    uint8_t count     = read_u8(src, &offset);
    if (count > MAX_PLAYERS_PER_ROOM) return false;

    const size_t entry_size = 1 + MAX_NICKNAME_LEN;
    if (len < 6 + (size_t)count * entry_size) return false;

    out->member_count = count;
    for (uint8_t i = 0; i < count; i++) {
        out->members[i].player_id = read_u8(src, &offset);
        read_fixed_str(src, &offset, out->members[i].nickname, MAX_NICKNAME_LEN);
    }
    return true;
}

uint32_t proto_pack_level_menu(uint8_t *dst, const PktLevelMenu *pkt) {
    size_t offset = 0;
    for (int i = 0; i < TOTAL_LEVELS; i++) {
        write_u8(dst, &offset, pkt->cleared_levels[i]);
    }
    return (uint32_t)offset;
}

bool proto_unpack_level_menu(const uint8_t *src, uint32_t len, PktLevelMenu *out) {
    if (len < TOTAL_LEVELS || !src || !out) return false;
    size_t offset = 0;
    for (int i = 0; i < TOTAL_LEVELS; i++) {
        out->cleared_levels[i] = read_u8(src, &offset);
    }
    return true;
}

uint32_t proto_pack_game_start(uint8_t *dst, const PktGameStart *pkt) {
    size_t offset = 0;
    write_u8(dst, &offset, pkt->level_id);
    return (uint32_t)offset;
}

bool proto_unpack_game_start(const uint8_t *src, uint32_t len, PktGameStart *out) {
    if (len < 1 || !src || !out) return false;
    size_t offset = 0;
    out->level_id = read_u8(src, &offset);
    return true;
}

uint32_t proto_pack_state_sync(uint8_t *dst, const PktStateSync *pkt) {
    size_t offset = 0;
    uint8_t p_count = (pkt->player_count > MAX_PLAYERS_PER_ROOM) ? MAX_PLAYERS_PER_ROOM : pkt->player_count;
    uint8_t m_count = (pkt->mechanism_count > MAX_MECHANISMS) ? MAX_MECHANISMS : pkt->mechanism_count;

    write_u32(dst, &offset, pkt->server_tick);
    write_u8(dst, &offset, p_count);

    for (uint8_t i = 0; i < p_count; i++) {
        const PlayerNetState *p = &pkt->players[i];
        write_u8(dst, &offset, p->player_id);
        write_i16(dst, &offset, p->x);
        write_i16(dst, &offset, p->y);
        write_i8(dst, &offset, p->facing);
        write_u8(dst, &offset, p->state_flags);
        write_u8(dst, &offset, p->active_chat_id);
        write_i16(dst, &offset, p->active_ping_x);
        write_i16(dst, &offset, p->active_ping_y);
        write_u8(dst, &offset, p->has_active_ping);
        write_u8(dst, &offset, p->input_mask);
    }

    write_i16(dst, &offset, pkt->key_x);
    write_i16(dst, &offset, pkt->key_y);
    write_u8(dst, &offset, pkt->door_open);
    write_u8(dst, &offset, m_count);

    for (uint8_t i = 0; i < m_count; i++) {
        const MechanismNetState *m = &pkt->mechanisms[i];
        write_u8(dst, &offset, m->id);
        write_u8(dst, &offset, m->mech_type);
        write_i16(dst, &offset, m->x);
        write_i16(dst, &offset, m->y);
        write_i16(dst, &offset, m->w);
        write_i16(dst, &offset, m->h);
        write_u8(dst, &offset, m->required_players);
        write_u8(dst, &offset, m->active_players);
        write_i16(dst, &offset, m->value);
    }

    return (uint32_t)offset;
}

bool proto_unpack_state_sync(const uint8_t *src, uint32_t len, PktStateSync *out) {
    /* 基礎長度：tick(4) + p_count(1) + key_x(2) + key_y(2) + door_open(1) + m_count(1) = 11 Bytes */
    if (len < 11 || !src || !out) return false;
    size_t offset = 0;

    out->server_tick = read_u32(src, &offset);
    uint8_t p_count  = read_u8(src, &offset);
    if (p_count > MAX_PLAYERS_PER_ROOM) return false;

    const size_t player_entry_size = 14; /* 1+2+2+1+1+1+2+2+1+1 */
    if (len < 11 + (size_t)p_count * player_entry_size) return false;

    out->player_count = p_count;
    for (uint8_t i = 0; i < p_count; i++) {
        PlayerNetState *p  = &out->players[i];
        p->player_id       = read_u8(src, &offset);
        p->x               = read_i16(src, &offset);
        p->y               = read_i16(src, &offset);
        p->facing          = read_i8(src, &offset);
        p->state_flags     = read_u8(src, &offset);
        p->active_chat_id  = read_u8(src, &offset);
        p->active_ping_x   = read_i16(src, &offset);
        p->active_ping_y   = read_i16(src, &offset);
        p->has_active_ping = read_u8(src, &offset);
        p->input_mask      = read_u8(src, &offset);
    }

    out->key_x      = read_i16(src, &offset);
    out->key_y      = read_i16(src, &offset);
    out->door_open  = read_u8(src, &offset);
    uint8_t m_count = read_u8(src, &offset);
    if (m_count > MAX_MECHANISMS) return false;

    const size_t mech_entry_size = 14; /* 1+1+2+2+2+2+1+1+2 */
    if (len < offset + (size_t)m_count * mech_entry_size) return false;

    out->mechanism_count = m_count;
    for (uint8_t i = 0; i < m_count; i++) {
        MechanismNetState *m = &out->mechanisms[i];
        m->id        = read_u8(src, &offset);
        m->mech_type = read_u8(src, &offset);
        m->x         = read_i16(src, &offset);
        m->y         = read_i16(src, &offset);
        m->w         = read_i16(src, &offset);
        m->h         = read_i16(src, &offset);
        m->required_players = read_u8(src, &offset);
        m->active_players   = read_u8(src, &offset);
        m->value     = read_i16(src, &offset);
    }

    return true;
}

uint32_t proto_pack_level_clear(uint8_t *dst, const PktLevelClear *pkt) {
    size_t offset = 0;
    write_u8(dst, &offset, pkt->level_id);
    write_u32(dst, &offset, pkt->clear_time_ms);
    return (uint32_t)offset;
}

bool proto_unpack_level_clear(const uint8_t *src, uint32_t len, PktLevelClear *out) {
    if (len < 5 || !src || !out) return false;
    size_t offset = 0;
    out->level_id      = read_u8(src, &offset);
    out->clear_time_ms = read_u32(src, &offset);
    return true;
}

uint32_t proto_pack_room_force_closed(uint8_t *dst, const PktRoomForceClosed *pkt) {
    size_t offset = 0;
    write_fixed_str(dst, &offset, pkt->reason, MAX_ERROR_MSG_LEN);
    return (uint32_t)offset;
}

bool proto_unpack_room_force_closed(const uint8_t *src, uint32_t len, PktRoomForceClosed *out) {
    if (len < MAX_ERROR_MSG_LEN || !src || !out) return false;
    size_t offset = 0;
    read_fixed_str(src, &offset, out->reason, MAX_ERROR_MSG_LEN);
    return true;
}