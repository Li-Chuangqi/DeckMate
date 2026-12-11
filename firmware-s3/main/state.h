#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "cJSON.h"

#define S3_LINE_MAX 32768
#define S3_SESSIONS_MAX 40
#include "agent_catalog.h"
typedef struct { char id[128], title[192], text[512], state[32], agent[24]; } s3_session_t;
typedef struct {
    char name[24], source[48];
    int remaining[2], manual_resets;
    int64_t reset_at[2], observed_at;
    uint64_t tokens_today;
    bool app_known,app_running;
} s3_quota_t;
typedef struct {
    char agent[64], lifecycle[32], title[192], text[512], session_id[128];
    s3_session_t sessions[S3_SESSIONS_MAX];
    unsigned count, selected;
    uint64_t last_host_ms;
    bool online;
    char transport[16];
    bool input_voice_mode,input_voice_active,input_voice_available;
    int64_t clock_epoch;
    uint64_t clock_sync_ms;
    s3_quota_t quotas[S3_AGENTS_MAX];
    unsigned quota_count;
    bool presence_enabled,presence_known;
    char notice_id[128], notice[192], voice_text[512];
    uint64_t notice_ms;
} s3_state_t;
typedef void (*s3_emit_fn)(const char *topic, const cJSON *payload, void *ctx);
void s3_state_init(s3_state_t *state);
const char *s3_lifecycle(const char *value);
bool s3_receive(s3_state_t *state, const char *line, size_t len,
                uint64_t now_ms, s3_emit_fn emit, void *ctx);
void s3_state_tick(s3_state_t *state, uint64_t now_ms);
void s3_select(s3_state_t *state, int direction);
unsigned s3_visible_agents(const s3_state_t *state,unsigned order[S3_AGENTS_MAX]);
