# Another ESPHome image to install: idf.py -B build-x -DPAYLOAD=payload-x build
if(NOT DEFINED PAYLOAD)
    set(PAYLOAD payload)
endif()
idf_component_register(SRCS "main.c"
    PRIV_REQUIRES spi_flash esp_partition app_update bootloader_support efuse nvs_flash esp_driver_gpio
    EMBED_FILES ${PAYLOAD}/bootloader.bin ${PAYLOAD}/partition-table.bin ${PAYLOAD}/app.bin)

# Test builds only: idf.py -B build-fail1 -DFORCE_FAIL=1 build
if(NOT DEFINED FORCE_FAIL)
    set(FORCE_FAIL 0)
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE FORCE_FAIL=${FORCE_FAIL})
