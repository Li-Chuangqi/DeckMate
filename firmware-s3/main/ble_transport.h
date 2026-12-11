#pragma once
#include "state.h"
#include "esp_err.h"
struct ble_gap_event;
typedef void (*s3_ble_dispatch_fn)(const char *,size_t,s3_emit_fn,void *,bool);
typedef void (*s3_ble_hello_fn)(s3_emit_fn,void *);
void s3_ble_prepare(s3_ble_dispatch_fn dispatch,s3_ble_hello_fn hello,const char *id);
esp_err_t s3_ble_register(void);
void s3_ble_gap_event(struct ble_gap_event *event);
void s3_ble_send(const char *topic,const cJSON *payload,void *context);
bool s3_ble_stream_ready(void);
unsigned s3_ble_mtu(void);
unsigned s3_ble_interval_us(void);
unsigned s3_ble_failures(void);
unsigned s3_ble_max_send_ms(void);
unsigned s3_ble_retries(void);
unsigned s3_ble_tx_octets(void);
unsigned s3_ble_tx_phy(void);
