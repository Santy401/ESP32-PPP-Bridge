#include <Arduino.h>
#include <WiFi.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include "soc/uart_reg.h"
#include "esp_netif.h"
#include "lwip/netif.h"
#include "lwip/tcpip.h"
#include "lwip/sockets.h"
#include "netif/ppp/ppp.h"
#include "netif/ppp/pppos.h"
#include "netif/ppp/pppapi.h"

#define AP_SSID "ESP32-Bridge"
#define AP_PASS "espbridge"
#define PROXY_PORT 2222
#define LED_GPIO GPIO_NUM_2

static ppp_pcb *g_ppp = NULL;
static esp_netif_t *g_ppp_netif = NULL;
static volatile bool g_ppp_up = false;
static volatile int g_active_sessions = 0;
static LiquidCrystal_I2C lcd(0x27, 16, 2);

static void proxy_session(void *arg) {
    int in_fd = (int)(long)arg;
    int out_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (out_fd < 0) { close(in_fd); vTaskDelete(NULL); return; }

    g_active_sessions++;

    struct sockaddr_in src;
    src.sin_family = AF_INET;
    src.sin_port = 0;
    src.sin_addr.s_addr = inet_addr("192.168.2.1");
    bind(out_fd, (struct sockaddr *)&src, sizeof(src));

    struct sockaddr_in dst;
    dst.sin_family = AF_INET;
    dst.sin_port = htons(22);
    dst.sin_addr.s_addr = inet_addr("192.168.2.2");
    if (connect(out_fd, (struct sockaddr *)&dst, sizeof(dst)) < 0) {
        g_active_sessions--;
        close(in_fd); close(out_fd); vTaskDelete(NULL); return;
    }
    digitalWrite(LED_GPIO, !digitalRead(LED_GPIO));
    while (1) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(in_fd, &rfds);
        FD_SET(out_fd, &rfds);
        struct timeval tv = {1, 0};
        int nfds = (in_fd > out_fd ? in_fd : out_fd) + 1;
        if (select(nfds, &rfds, NULL, NULL, &tv) < 0) break;
        uint8_t buf[1024];
        int n;
        if (FD_ISSET(in_fd, &rfds)) {
            n = read(in_fd, buf, sizeof(buf));
            if (n <= 0) break;
            write(out_fd, buf, n);
        }
        if (FD_ISSET(out_fd, &rfds)) {
            n = read(out_fd, buf, sizeof(buf));
            if (n <= 0) break;
            write(in_fd, buf, n);
        }
    }
    g_active_sessions--;
    digitalWrite(LED_GPIO, !digitalRead(LED_GPIO));
    close(in_fd); close(out_fd);
    vTaskDelete(NULL);
}

static void proxy_acceptor(void *arg) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) { vTaskDelete(NULL); return; }
    struct sockaddr_in addr;
    addr.sin_family = AF_INET;
    addr.sin_port = htons(PROXY_PORT);
    addr.sin_addr.s_addr = INADDR_ANY;
    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(fd); vTaskDelete(NULL); return;
    }
    listen(fd, 5);
    while (1) {
        int client = accept(fd, NULL, NULL);
        if (client >= 0) {
            xTaskCreate(proxy_session, "proxy", 8192, (void *)(long)client, 10, NULL);
        }
        vTaskDelay(10 / portTICK_PERIOD_MS);
    }
}

typedef struct {
    ppp_pcb *ppp;
    uint8_t data[256];
    int len;
} ppp_rx_msg_t;

static void ppp_rx_callback(void *arg) {
    ppp_rx_msg_t *msg = (ppp_rx_msg_t *)arg;
    pppos_input(msg->ppp, msg->data, msg->len);
    free(msg);
}

static void ppp_start_callback(void *arg) {
    ppp_pcb *pcb = (ppp_pcb *)arg;
    ppp_connect(pcb, 0);
}

static ppp_pcb *ppp_from_esp_netif(esp_netif_t *netif) {
    void *ppp_obj;
    memcpy(&ppp_obj, (uint8_t *)netif + 32, sizeof(void *));
    if (!ppp_obj) return NULL;
    void *ppp_pcb_ptr;
    memcpy(&ppp_pcb_ptr, (uint8_t *)ppp_obj + 12, sizeof(void *));
    return (ppp_pcb *)ppp_pcb_ptr;
}

static void set_ppp_output(ppp_pcb *pcb, pppos_output_cb_fn cb) {
    void *pppos = pcb->link_ctx_cb;
    if (pppos) {
        *(pppos_output_cb_fn *)((uint8_t *)pppos + 4) = cb;
    }
}

static uint32_t uart_tx(const uint8_t *data, uint32_t len) {
    uint32_t i = 0;
    while (i < len) {
        uint32_t status = READ_PERI_REG(UART_STATUS_REG(0));
        uint32_t tx_space = 128 - ((status >> 16) & 0xFF);
        if (tx_space == 0) {
            taskYIELD();
            continue;
        }
        uint32_t chunk = (len - i) < tx_space ? (len - i) : tx_space;
        for (uint32_t j = 0; j < chunk; j++) {
            WRITE_PERI_REG(UART_FIFO_REG(0), data[i++]);
        }
    }
    return len;
}

static uint32_t uart_output_cb(ppp_pcb *pcb, const void *data, uint32_t len, void *ctx) {
    return uart_tx((const uint8_t *)data, len);
}

static void ppp_status_cb(ppp_pcb *pcb, int err_code, void *ctx) {
    if (err_code == PPPERR_NONE) {
        g_ppp_up = true;
        digitalWrite(LED_GPIO, HIGH);
    } else {
        g_ppp_up = false;
        digitalWrite(LED_GPIO, LOW);
    }
}

static void ppp_rx_task(void *arg) {
    while (1) {
        uint32_t status = READ_PERI_REG(UART_STATUS_REG(0));
        uint32_t rx_count = status & 0xFF;
        if (rx_count == 0) {
            vTaskDelay(1);
            continue;
        }
        uint32_t to_read = rx_count > 256 ? 256 : rx_count;
        ppp_rx_msg_t *msg = (ppp_rx_msg_t *)malloc(sizeof(ppp_rx_msg_t));
        if (!msg) {
            vTaskDelay(1);
            continue;
        }
        msg->ppp = g_ppp;
        msg->len = to_read;
        for (int i = 0; i < to_read; i++) {
            msg->data[i] = READ_PERI_REG(UART_FIFO_REG(0)) & 0xFF;
        }
        tcpip_callback(ppp_rx_callback, msg);
    }
}

static void lcd_update_task(void *arg) {
    while (1) {
        int clients = WiFi.softAPgetStationNum();

        lcd.clear();
        lcd.setCursor(0, 0);
        lcd.print("WiFi:192.168.4.1");

        lcd.setCursor(0, 1);
        lcd.print("PPP:");
        lcd.print(g_ppp_up ? "OK " : "DOWN");

        if (clients > 0) {
            lcd.setCursor(9, 1);
            lcd.print("U:");
            lcd.print(clients);
        } else {
            lcd.setCursor(9, 1);
            lcd.print("No devs");
        }

        vTaskDelay(pdMS_TO_TICKS(3000));
    }
}

void setup() {
    pinMode(LED_GPIO, OUTPUT);
    digitalWrite(LED_GPIO, LOW);

    WiFi.mode(WIFI_AP);
    WiFi.softAPConfig(IPAddress(192, 168, 4, 1), IPAddress(192, 168, 4, 1), IPAddress(255, 255, 255, 0));
    WiFi.softAP(AP_SSID, AP_PASS);

    esp_netif_config_t cfg = ESP_NETIF_DEFAULT_PPP();
    g_ppp_netif = esp_netif_new(&cfg);
    g_ppp = ppp_from_esp_netif(g_ppp_netif);

    set_ppp_output(g_ppp, uart_output_cb);
    g_ppp->link_status_cb = ppp_status_cb;

    {
        ip4_addr_t our_ip, his_ip;
        IP4_ADDR(&our_ip, 192, 168, 2, 1);
        IP4_ADDR(&his_ip, 192, 168, 2, 2);
        ppp_set_ipcp_ouraddr(g_ppp, &our_ip);
        ppp_set_ipcp_hisaddr(g_ppp, &his_ip);
    }

    xTaskCreate(ppp_rx_task, "ppp_rx", 4096, NULL, 10, NULL);
    xTaskCreate(proxy_acceptor, "proxy_acceptor", 4096, NULL, 10, NULL);

    tcpip_callback(ppp_start_callback, g_ppp);

    Wire.begin(21, 22);
    lcd.init();
    lcd.backlight();
    lcd.setCursor(0, 0);
    lcd.print("PPP Bridge v2");

    xTaskCreate(lcd_update_task, "lcd_update", 4096, NULL, 1, NULL);

    while (1) delay(1000);
}

void loop() {}
