#pragma once
#include "state.h"
#include "esp_err.h"
typedef void (*s3_dispatch_fn)(const char *,size_t,s3_emit_fn,void *,bool);
typedef void (*s3_hello_fn)(s3_emit_fn,void *);
esp_err_t s3_network_init(s3_dispatch_fn dispatch,s3_hello_fn hello);
bool s3_network_route(const char *line,size_t length,s3_emit_fn emit,void *ctx,bool wired);
void s3_network_send(const char *topic,const cJSON *payload,void *ctx);
bool s3_network_online(void);
bool s3_network_ready(void);
void s3_network_bluetooth_priority(bool active);
