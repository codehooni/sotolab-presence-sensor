#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_err.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/inet.h"
#include "lwip/sockets.h"
#include "lwip/tcp.h"
#include "nvs_flash.h"

#include "secrets.h"

#define RADAR_UART                  UART_NUM_2
#define PIN_RADAR_TX                17
#define PIN_RADAR_RX                16
#define PIN_RADAR_OUT               27
#define TCP_PORT                    5000
#define UART_READ_BUFFER_SIZE       64
#define MAX_RADAR_FRAME_BYTES       256
#define FRAME_OVERHEAD_BYTES        10   // header 4 + length 2 + footer 4
#define LINE_BUFFER_SIZE            (MAX_RADAR_FRAME_BYTES * 3 + 48)
#define SEND_TIMEOUT_SECONDS        2

static const char *TAG = "presence_sensor";
static const uint8_t FRAME_HEADER[] = {0xF4, 0xF3, 0xF2, 0xF1};
static const uint8_t FRAME_FOOTER[] = {0xF8, 0xF7, 0xF6, 0xF5};

typedef struct {
    uint8_t data[MAX_RADAR_FRAME_BYTES];
    size_t length;
} radar_frame_t;

// Adds one byte; returns true when frame->data holds a complete, valid frame.
// Uses the length field, so F5 bytes inside the payload cannot split a frame.
static bool radar_frame_push(radar_frame_t *frame, uint8_t byte)
{
    frame->data[frame->length++] = byte;

    if (frame->length <= sizeof(FRAME_HEADER)) {
        if (byte != FRAME_HEADER[frame->length - 1]) {
            frame->data[0] = byte;
            frame->length = byte == FRAME_HEADER[0] ? 1 : 0;
        }
        return false;
    }
    if (frame->length < 6) {
        return false;
    }

    const size_t total = FRAME_OVERHEAD_BYTES + (frame->data[4] | (frame->data[5] << 8));
    if (total > sizeof(frame->data)) {
        frame->length = 0;
        return false;
    }
    if (frame->length < total) {
        return false;
    }
    if (memcmp(frame->data + total - sizeof(FRAME_FOOTER), FRAME_FOOTER, sizeof(FRAME_FOOTER)) != 0) {
        frame->length = 0;
        return false;
    }
    return true;
}

static void on_network_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        const wifi_event_sta_disconnected_t *event = data;
        ESP_LOGW(TAG, "Wi-Fi disconnected (reason=%d); reconnecting", event->reason);
        esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *event = data;
        ESP_LOGI(TAG, "Wi-Fi connected. Run the logger with: --host " IPSTR, IP2STR(&event->ip_info.ip));
    }
}

static void start_wifi_station(void)
{
    const size_t ssid_length = strlen(WIFI_STA_SSID);
    const size_t password_length = strlen(WIFI_STA_PASSWORD);
    if (strcmp(WIFI_STA_SSID, "CHANGE_ME") == 0 || ssid_length == 0 || ssid_length > 32 || password_length < 8 || password_length > 63) {
        ESP_LOGE(TAG, "Check WIFI_STA_SSID (1-32 chars) and WIFI_STA_PASSWORD (8-63 chars) in secrets.h");
        abort();
    }

    esp_err_t nvs_result = nvs_flash_init();
    if (nvs_result == ESP_ERR_NVS_NO_FREE_PAGES || nvs_result == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        nvs_result = nvs_flash_init();
    }
    ESP_ERROR_CHECK(nvs_result);
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_t *netif = esp_netif_create_default_wifi_sta();
    ESP_ERROR_CHECK(netif == NULL ? ESP_FAIL : ESP_OK);
    ESP_ERROR_CHECK(esp_netif_set_hostname(netif, "sotolab-radar"));

    wifi_init_config_t init_config = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init_config));

    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_network_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_network_event, NULL));

    wifi_config_t sta_config = {0};
    memcpy(sta_config.sta.ssid, WIFI_STA_SSID, ssid_length);
    memcpy(sta_config.sta.password, WIFI_STA_PASSWORD, password_length);

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta_config));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));

    ESP_LOGI(TAG, "Connecting to Wi-Fi: %s", WIFI_STA_SSID);
}

static int start_tcp_listener(void)
{
    const int listen_fd = socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
    if (listen_fd < 0) {
        ESP_LOGE(TAG, "socket() failed: errno=%d", errno);
        return -1;
    }

    int reuse_address = 1;
    setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &reuse_address, sizeof(reuse_address));

    struct sockaddr_in address = {
        .sin_family = AF_INET,
        .sin_port = htons(TCP_PORT),
        .sin_addr.s_addr = htonl(INADDR_ANY),
    };
    if (bind(listen_fd, (struct sockaddr *)&address, sizeof(address)) != 0) {
        ESP_LOGE(TAG, "bind() failed: errno=%d", errno);
        close(listen_fd);
        return -1;
    }
    if (listen(listen_fd, 1) != 0) {
        ESP_LOGE(TAG, "listen() failed: errno=%d", errno);
        close(listen_fd);
        return -1;
    }

    const int flags = fcntl(listen_fd, F_GETFL, 0);
    if (flags < 0 || fcntl(listen_fd, F_SETFL, flags | O_NONBLOCK) < 0) {
        ESP_LOGE(TAG, "Could not make TCP listener non-blocking: errno=%d", errno);
        close(listen_fd);
        return -1;
    }

    ESP_LOGI(TAG, "TCP server listening on port %d", TCP_PORT);
    return listen_fd;
}

static bool send_all(int sock, const char *data, size_t length)
{
    size_t sent = 0;
    while (sent < length) {
        const int result = send(sock, data + sent, length - sent, 0);
        if (result < 0 && errno == EINTR) {
            continue;
        }
        if (result <= 0) {
            return false;
        }
        sent += result;
    }
    return true;
}

static bool client_closed(int sock)
{
    char byte;
    const int result = recv(sock, &byte, 1, MSG_DONTWAIT);
    return result == 0 || (result < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR);
}

static void configure_radar_uart(void)
{
    const uart_config_t config = {
        .baud_rate = 256000,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_ERROR_CHECK(uart_driver_install(RADAR_UART, 4096, 0, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(RADAR_UART, &config));
    ESP_ERROR_CHECK(uart_set_pin(RADAR_UART, PIN_RADAR_TX, PIN_RADAR_RX,
                                 UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));

    const gpio_config_t out_config = {
        .pin_bit_mask = 1ULL << PIN_RADAR_OUT,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&out_config));
}

void app_main(void)
{
    start_wifi_station();
    configure_radar_uart();
    const int listen_fd = start_tcp_listener();
    if (listen_fd < 0) {
        abort();
    }

    int client_fd = -1;
    int last_out = -1;
    bool warned_no_client = false;
    uint8_t uart_bytes[UART_READ_BUFFER_SIZE];
    static radar_frame_t frame;
    static char line[LINE_BUFFER_SIZE];
    uint32_t sequence = 0;

    while (true) {
        if (client_fd >= 0 && client_closed(client_fd)) {
            ESP_LOGW(TAG, "TCP logger disconnected");
            close(client_fd);
            client_fd = -1;
        }
        if (client_fd < 0) {
            const int accepted_fd = accept(listen_fd, NULL, NULL);
            if (accepted_fd >= 0) {
                client_fd = accepted_fd;
                int no_delay = 1;
                setsockopt(client_fd, IPPROTO_TCP, TCP_NODELAY, &no_delay, sizeof(no_delay));
                const struct timeval send_timeout = {.tv_sec = SEND_TIMEOUT_SECONDS};
                setsockopt(client_fd, SOL_SOCKET, SO_SNDTIMEO, &send_timeout, sizeof(send_timeout));
                warned_no_client = false;
                ESP_LOGI(TAG, "TCP logger connected");
            } else if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
                ESP_LOGW(TAG, "accept() failed: errno=%d", errno);
            }
        }

        const int out = gpio_get_level(PIN_RADAR_OUT);
        if (out != last_out) {
            ESP_LOGI(TAG, "OUT = %d (%s)", out, out ? "target detected" : "no target");
            last_out = out;
        }

        const int received = uart_read_bytes(RADAR_UART, uart_bytes, sizeof(uart_bytes), pdMS_TO_TICKS(100));
        for (int i = 0; i < received; ++i) {
            if (!radar_frame_push(&frame, uart_bytes[i])) {
                continue;
            }

            // TCP line: sequence,esp_ms,out,HEX. USB console: HEX only.
            const int prefix = snprintf(line, sizeof(line), "%" PRIu32 ",%" PRId64 ",%d,",
                                        sequence++, esp_timer_get_time() / 1000, gpio_get_level(PIN_RADAR_OUT));
            size_t length = (size_t)prefix;
            for (size_t j = 0; j < frame.length; ++j) {
                length += (size_t)snprintf(line + length, sizeof(line) - length, "%02X ", frame.data[j]);
            }
            line[length - 1] = '\n';
            frame.length = 0;
            fputs(line + prefix, stdout);

            if (client_fd >= 0) {
                if (!send_all(client_fd, line, length)) {
                    ESP_LOGW(TAG, "TCP send failed; closing connection (errno=%d)", errno);
                    close(client_fd);
                    client_fd = -1;
                }
            } else if (!warned_no_client) {
                ESP_LOGW(TAG, "No TCP logger connected; incoming frames are not being saved");
                warned_no_client = true;
            }
        }
    }
}
