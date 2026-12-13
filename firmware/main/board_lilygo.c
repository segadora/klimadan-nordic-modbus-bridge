/* The bridge firmware on a LilyGO T-CAN485 (one MAX13487E, no relays), built with
 * -DKL_BOARD=lilygo instead of board.c (README.md "Boards", "LilyGO"). The MAX13487E
 * has no DE pin and drives whenever DI (GPIO22) is
 * low, so GPIO22 stays a high GPIO and is connected to the UART's TX only while a
 * frame is sent. Only the display-bus port (KL_PORT_TFT = bypass) exists; bridge mode
 * is refused in web.c, the SG relays are no-ops. */
#include "board.h"

#include "freertos/FreeRTOS.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_rom_gpio.h"
#include "soc/gpio_sig_map.h"

#define U UART_NUM_1

#define LG_RX   21   /* MAX13487E RO */
#define LG_TX   22   /* MAX13487E DI: high = driver off */
#define LG_RE   17   /* /RE high = AutoDirection (receiver off while we drive) */
#define LG_SHDN 19   /* high = on */
#define LG_BOOST 16  /* ME2107 boost supply of the transceivers */

static void tx_release(void)
{
    gpio_set_level(LG_TX, 1);
    esp_rom_gpio_connect_out_signal(LG_TX, SIG_GPIO_OUT_IDX, false, false);
}

void board_init(void)
{
    const gpio_config_t out = {
        .pin_bit_mask = (1ull << LG_TX) | (1ull << LG_RE) | (1ull << LG_SHDN) |
                        (1ull << LG_BOOST),
        .mode = GPIO_MODE_OUTPUT,
    };
    const uart_config_t cfg = {
        .baud_rate = 115200, /* 8N1, docs/rs485_protocol.md §1 */
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    /* DI high before the transceiver gets power or leaves shutdown */
    gpio_set_level(LG_TX, 1);
    gpio_set_level(LG_RE, 1);
    gpio_set_level(LG_SHDN, 0);
    gpio_set_level(LG_BOOST, 0);
    ESP_ERROR_CHECK(gpio_config(&out));
    gpio_set_level(LG_BOOST, 1);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(LG_SHDN, 1);

    ESP_ERROR_CHECK(uart_driver_install(U, 2048, 0, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(U, &cfg));
    ESP_ERROR_CHECK(uart_set_pin(U, UART_PIN_NO_CHANGE, LG_RX, UART_PIN_NO_CHANGE,
                                 UART_PIN_NO_CHANGE));
    tx_release();
    ESP_ERROR_CHECK(uart_set_rx_timeout(U, 3));
    ESP_ERROR_CHECK(uart_set_rx_full_threshold(U, 4));
}

void board_send(enum kl_port port, const uint8_t *d, size_t n)
{
    if (port != KL_PORT_TFT) {
        return; /* no second transceiver; bridge mode is refused */
    }
    ESP_ERROR_CHECK(uart_set_pin(U, LG_TX, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE,
                                 UART_PIN_NO_CHANGE));
    /* no TX ring buffer (driver installed with 0): the bytes go straight into the
     * FIFO, so uart_wait_tx_done really waits for the last bit. With a ring buffer it
     * can return before the ISR has moved them, and tx_release() cuts the frame off. */
    uart_write_bytes(U, d, n);
    uart_wait_tx_done(U, pdMS_TO_TICKS(200));
    tx_release();
}

int board_read(enum kl_port port, uint8_t *buf, size_t cap, uint32_t wait_ms)
{
    int n;

    if (port != KL_PORT_TFT) {
        return 0;
    }
    n = uart_read_bytes(U, buf, (uint32_t)cap, pdMS_TO_TICKS(wait_ms));
    return n < 0 ? 0 : n;
}

void board_relay(int pin, bool on)
{
    (void)pin;
    (void)on;
}
