# Target board (README.md "Boards"): -DKL_BOARD=pcb (default) is the bridge PCB with the
# ESP32-DevKitC, -DKL_BOARD=lilygo the LilyGO T-CAN485. Same firmware, other pin layer.
if(NOT KL_BOARD)
    set(KL_BOARD "pcb")
endif()
if(KL_BOARD STREQUAL "pcb")
    set(BOARD_SRC "board.c")
elseif(KL_BOARD STREQUAL "lilygo")
    set(BOARD_SRC "board_lilygo.c")
else()
    message(FATAL_ERROR "KL_BOARD must be pcb or lilygo, not '${KL_BOARD}'")
endif()
idf_component_register(
    SRCS "main.c" "${BOARD_SRC}" "web.c" "wifi.c" "discovery.c" "auth.c" "ota.c"
         "../core/kl_frame.c" "../core/kl_model.c" "../core/kl_bus.c" "../core/kl_json.c"
         "../core/kl_logring.c" "../core/kl_jparse.c"
    INCLUDE_DIRS "." "../core"
    PRIV_REQUIRES esp_driver_uart esp_driver_gpio esp_http_server esp_wifi esp_netif
                  esp_event nvs_flash esp_timer app_update mdns mbedtls
    EMBED_FILES "../web/index.html" "../data/settings.csv" "../data/alarm_codes.csv")
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
target_compile_definitions(${COMPONENT_LIB} PRIVATE KL_BOARD_NAME="${KL_BOARD}")
if(KL_BOARD STREQUAL "lilygo")
    # one transceiver, no relays: web.c refuses bridge mode and the SG relays
    target_compile_definitions(${COMPONENT_LIB} PRIVATE KL_BOARD_LILYGO)
endif()
