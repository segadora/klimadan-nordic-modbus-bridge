#include "board.h"

#include "freertos/FreeRTOS.h"
#include "driver/gpio.h"
#include "driver/uart.h"

#define U1 UART_NUM_1
#define U2 UART_NUM_2

static void uart_setup(uart_port_t port, int tx, int rx, int de)
{
    const uart_config_t cfg = {
        .baud_rate = 115200, /* 8N1, docs/rs485_protocol.md §1 */
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    ESP_ERROR_CHECK(uart_driver_install(port, 1024, 1024, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(port, &cfg));
    /* RTS drives DE: the driver raises it for each transmission (half duplex) */
    ESP_ERROR_CHECK(uart_set_pin(port, tx, rx, de, UART_PIN_NO_CHANGE));
    ESP_ERROR_CHECK(uart_set_mode(port, UART_MODE_RS485_HALF_DUPLEX));
    /* hand bytes over quickly: after 3 idle symbols or 8 bytes */
    ESP_ERROR_CHECK(uart_set_rx_timeout(port, 3));
    ESP_ERROR_CHECK(uart_set_rx_full_threshold(port, 8));
}

void board_init(void)
{
    const gpio_config_t out = {
        .pin_bit_mask = (1ull << PIN_BYPASS) | (1ull << PIN_SG1) | (1ull << PIN_SG2),
        .mode = GPIO_MODE_OUTPUT,
    };

    /* relays off first: bypass and SG "normal" are the safe states */
    gpio_set_level(PIN_BYPASS, 0);
    gpio_set_level(PIN_SG1, 0);
    gpio_set_level(PIN_SG2, 0);
    ESP_ERROR_CHECK(gpio_config(&out));
    uart_setup(U1, PIN_U1_TX, PIN_U1_RX, PIN_U1_DE);
    uart_setup(U2, PIN_U2_TX, PIN_U2_RX, PIN_U2_DE);
}

void board_send(enum kl_port port, const uint8_t *d, size_t n)
{
    uart_write_bytes(port == KL_PORT_TFT ? U1 : U2, d, n);
}

int board_read(enum kl_port port, uint8_t *buf, size_t cap, uint32_t wait_ms)
{
    int n = uart_read_bytes(port == KL_PORT_TFT ? U1 : U2, buf, (uint32_t)cap,
                            pdMS_TO_TICKS(wait_ms));
    return n < 0 ? 0 : n;
}

void board_relay(int pin, bool on)
{
    gpio_set_level((gpio_num_t)pin, on ? 1 : 0);
}
