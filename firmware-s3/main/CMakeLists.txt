idf_component_register(
  SRCS "font_cn_24.c" "font_cn_28.c" "agent_logos.c" "dashboard.c" "main.c" "board.c" "touch_state.c" "state.c" "audio.c" "adpcm.c" "ble_transport.c" "bluetooth.c" "network.c" "widgets.c" "lv_memory.c" "../../firmware/main/pet_p4_font_cn.c"
    "../../firmware/main/pet_p4_audio_frontend.c"
  INCLUDE_DIRS "." "../../firmware/main"
  REQUIRES esp_driver_spi esp_driver_gpio esp_driver_i2c esp_driver_usb_serial_jtag
    esp_lcd esp_timer esp_psram esp_hw_support esp_app_format spi_flash spiffs nvs_flash
    esp_driver_i2s mbedtls espressif__esp_codec_dev espressif__esp-sr
    s3_hid_gap esp_hid bt hachi_wamr pthread
    esp_wifi esp_event esp_netif lwip esp-tls
    espressif__cjson lvgl__lvgl espressif__esp_lcd_co5300
    espressif__esp_lcd_touch waveshare__esp_lcd_touch_cst9217)
# Use the upstream full-duplex low-cost AEC profile on S3. The VOIP profile's
# sustained CPU load fell behind the shared I2S clock and overflowed reference.
target_compile_definitions(${COMPONENT_LIB} PRIVATE PET_P4_AEC_BENCH_FD=1)
