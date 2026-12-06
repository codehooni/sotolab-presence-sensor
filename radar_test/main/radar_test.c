#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/uart.h"
#include "driver/gpio.h"

#define RADAR_UART  UART_NUM_2
#define PIN_TX      17   // ESP32 TX → 레이더 RX
#define PIN_RX      16   // 레이더 TX → ESP32 RX
#define PIN_OUT     27   // 레이더 OUT

void app_main(void)
{
    uart_config_t cfg = {
        .baud_rate = 256000,
        .data_bits = UART_DATA_8_BITS,
        .parity    = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    uart_driver_install(RADAR_UART, 2048, 0, 0, NULL, 0);
    uart_param_config(RADAR_UART, &cfg);
    uart_set_pin(RADAR_UART, PIN_TX, PIN_RX, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);

    gpio_config_t io = {
        .pin_bit_mask = 1ULL << PIN_OUT,
        .mode = GPIO_MODE_INPUT,
    };
    gpio_config(&io);

    uint8_t buf[64];
    int last_out = -1;

    while (1) {
        int out = gpio_get_level(PIN_OUT);
        if (out != last_out) {
            printf("\nOUT = %d (%s)\n", out, out ? "사람 있음" : "사람 없음");
            last_out = out;
        }

        int n = uart_read_bytes(RADAR_UART, buf, sizeof(buf), pdMS_TO_TICKS(100));
        for (int i = 0; i < n; i++) {
            printf("%02X ", buf[i]);
            if (buf[i] == 0xF5) printf("\n");   // 프레임 끝(F8 F7 F6 F5)마다 줄바꿈
        }
    }
}