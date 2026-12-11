#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "state.h"
bool s3_bluetooth_route(const char *line,size_t length,s3_emit_fn emit,void *ctx);
bool s3_bluetooth_key(unsigned gesture);
bool s3_bluetooth_connected(void);
bool s3_bluetooth_enabled(void);
void s3_bluetooth_init(void);
void s3_bluetooth_tick(uint64_t now,bool usb_healthy);
bool s3_bluetooth_advertising_allowed(void);
int32_t s3_bluetooth_pairing_code(void);
void s3_bluetooth_pairing_complete(void);
