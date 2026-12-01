# ESP32-S3, 8 MB flash, no PSRAM (ESP32-S3FN8; Heltec Wireless Paper class).
# No BOARD_HAS_PSRAM, so no OPENDISPLAY_ENABLE_WIFI (WiFi only with PSRAM, as on c3-n4 and
# c6-n4) and no FastEPD (PSRAM-mandatory).
set(OD_IDF_TARGET esp32s3)
set(OD_PARTITION_CSV partitions/default_8MB.csv)
set(OD_SDKCONFIG_FRAGMENTS sdkconfig.defaults.esp32s3 boards/s3-n8.sdkconfig)

set(OD_BOARD_DEFINES)
