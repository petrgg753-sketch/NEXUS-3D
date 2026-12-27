#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "esp_http_server.h"
#include "nvs_flash.h"
#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "esp_timer.h"
#include "esp_rom_sys.h"

static const char *TAG = "NEXUS";
static const char *WIFI_SSID = "";       // Set your Wi-Fi SSID here
static const char *WIFI_PASSWORD = "";   // Set your Wi-Fi password here
static const char *AP_SSID = "NEXUS-3D";
static const char *AP_PASSWORD = "nexus3d-demo";

#define PIN_CE   GPIO_NUM_4
#define PIN_CSN  GPIO_NUM_5
#define PIN_SCK  GPIO_NUM_18
#define PIN_MISO GPIO_NUM_19
#define PIN_MOSI GPIO_NUM_23

static spi_device_handle_t nrf = NULL;
static bool radio_ready = false;
static bool wifi_connected = false;
static bool ap_mode = false;
static int64_t boot_us = 0;

extern const uint8_t index_html_start[] asm("_binary_index_html_start");
extern const uint8_t index_html_end[]   asm("_binary_index_html_end");

static esp_err_t nrf_cmd(uint8_t cmd, uint8_t *rx, size_t rx_len) {
    if (!nrf) return ESP_FAIL;
    uint8_t tx[130] = {0};
    uint8_t rxb[130] = {0};
    if (rx_len > 129) return ESP_ERR_INVALID_SIZE;
    tx[0] = cmd;
    spi_transaction_t t = {};
    t.length = (rx_len + 1) * 8;
    t.tx_buffer = tx;
    t.rx_buffer = rxb;
    gpio_set_level(PIN_CSN, 0);
    esp_err_t e = spi_device_transmit(nrf, &t);
    gpio_set_level(PIN_CSN, 1);
    if (e == ESP_OK && rx && rx_len) memcpy(rx, rxb + 1, rx_len);
    return e;
}
static void nrf_write_reg(uint8_t reg, uint8_t val) {
    uint8_t tx[2] = {(uint8_t)(0x20 | (reg & 0x1F)), val};
    spi_transaction_t t = {};
    t.length = 16; t.tx_buffer = tx;
    gpio_set_level(PIN_CSN, 0); spi_device_transmit(nrf, &t); gpio_set_level(PIN_CSN, 1);
}
static uint8_t nrf_read_reg(uint8_t reg) {
    uint8_t rx[1] = {0};
    nrf_cmd(reg & 0x1F, rx, 1);
    return rx[0];
}
static void nrf_init() {
    gpio_config_t io = {};
    io.pin_bit_mask = (1ULL << PIN_CE) | (1ULL << PIN_CSN);
    io.mode = GPIO_MODE_OUTPUT;
    gpio_config(&io);
    gpio_set_level(PIN_CE, 0); gpio_set_level(PIN_CSN, 1);

    spi_bus_config_t bus = {};
    bus.mosi_io_num = PIN_MOSI; bus.miso_io_num = PIN_MISO;
    bus.sclk_io_num = PIN_SCK; bus.quadwp_io_num = -1; bus.quadhd_io_num = -1;
    if (spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_DISABLED) != ESP_OK) {
        ESP_LOGE(TAG, "SPI bus init failed"); return;
    }
    spi_device_interface_config_t dev = {};
    dev.clock_speed_hz = 1000000; dev.mode = 0; dev.spics_io_num = -1;
    dev.queue_size = 1;
    if (spi_bus_add_device(SPI2_HOST, &dev, &nrf) != ESP_OK) {
        ESP_LOGE(TAG, "SPI device init failed"); return;
    }
    vTaskDelay(pdMS_TO_TICKS(100));
    uint8_t config = nrf_read_reg(0x00);
    if (config == 0x00 || config == 0xFF) { ESP_LOGE(TAG, "nRF24 not responding"); return; }
    nrf_write_reg(0x00, 0x0C); // powered up, CRC disabled, PTX baseline
    nrf_write_reg(0x01, 0x00); // auto-ack off
    nrf_write_reg(0x02, 0x00); // RX pipes disabled
    nrf_write_reg(0x03, 0x03); // 5-byte address
    nrf_write_reg(0x04, 0x00); // retransmit disabled
    nrf_write_reg(0x05, 76);
    nrf_write_reg(0x06, 0x06); // 1 Mbps, minimum PA
    nrf_write_reg(0x07, 0x70); // clear IRQ flags
    nrf_write_reg(0x00, 0x0F); // PWR_UP + PRIM_RX
    gpio_set_level(PIN_CE, 1);
    vTaskDelay(pdMS_TO_TICKS(5));
    radio_ready = true;
    ESP_LOGI(TAG, "nRF24 initialized; RPD threshold scan enabled");
}

static void wifi_event(void *arg, esp_event_base_t base, int32_t id, void *data) {
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        wifi_connected = false;
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        wifi_connected = true;
        ip_event_got_ip_t *ev = (ip_event_got_ip_t *)data;
        ESP_LOGI(TAG, "Wi-Fi IP: " IPSTR, IP2STR(&ev->ip_info.ip));
    }
}
static void wifi_init() {
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    esp_netif_create_default_wifi_ap();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event, NULL));

    bool station_started = false;
    if (strlen(WIFI_SSID) > 0) {
        wifi_config_t sta = {};
        strncpy((char*)sta.sta.ssid, WIFI_SSID, sizeof(sta.sta.ssid)-1);
        strncpy((char*)sta.sta.password, WIFI_PASSWORD, sizeof(sta.sta.password)-1);
        sta.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta));
        ESP_ERROR_CHECK(esp_wifi_start());
        station_started = true;
        ESP_ERROR_CHECK(esp_wifi_connect());
        for (int i=0; i<30 && !wifi_connected; i++) vTaskDelay(pdMS_TO_TICKS(500));
    }

    if (!wifi_connected) {
        ap_mode = true;
        // Stop STA before switching to AP mode, if it was started.
        if (station_started) ESP_ERROR_CHECK(esp_wifi_stop());
        wifi_config_t ap = {};
        strncpy((char*)ap.ap.ssid, AP_SSID, sizeof(ap.ap.ssid)-1);
        strncpy((char*)ap.ap.password, AP_PASSWORD, sizeof(ap.ap.password)-1);
        ap.ap.ssid_len = strlen(AP_SSID);
        ap.ap.channel = 6;
        ap.ap.max_connection = 4;
        ap.ap.authmode = WIFI_AUTH_WPA2_PSK;
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap));
        ESP_ERROR_CHECK(esp_wifi_start());
        ESP_LOGW(TAG, "Fallback AP: %s / %s at 192.168.4.1", AP_SSID, AP_PASSWORD);
    }
}
static esp_err_t root_get(httpd_req_t *req) {
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, (const char*)index_html_start, index_html_end-index_html_start);
}
static esp_err_t status_get(httpd_req_t *req) {
    char ip[24] = "192.168.4.1";
    if (wifi_connected) {
        esp_netif_ip_info_t info;
        esp_netif_t *netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
        if (netif && esp_netif_get_ip_info(netif, &info)==ESP_OK)
            snprintf(ip,sizeof(ip), IPSTR, IP2STR(&info.ip));
    }
    char body[256];
    snprintf(body,sizeof(body),
      "{\"device\":\"NEXUS 3D\",\"firmware\":\"ESP-IDF 1.0.0\",\"uptime_s\":%lld,\"wifi_mode\":\"%s\",\"ip\":\"%s\",\"radio_ready\":%s}",
      (esp_timer_get_time()-boot_us)/1000000, wifi_connected?"station":(ap_mode?"access_point":"offline"), ip, radio_ready?"true":"false");
    httpd_resp_set_type(req,"application/json"); httpd_resp_set_hdr(req,"Access-Control-Allow-Origin","*");
    return httpd_resp_sendstr(req,body);
}
static esp_err_t rf_get(httpd_req_t *req) {
    if (!radio_ready) { httpd_resp_set_status(req,"503 Service Unavailable"); return httpd_resp_sendstr(req,"{\"ok\":false,\"error\":\"nRF24 not initialized\"}"); }
    char *body=(char*)calloc(1,9000); if(!body) return httpd_resp_send_500(req);
    strcpy(body,"{\"ok\":true,\"threshold_dbm\":-64,\"channels\":[");
    for(int ch=0; ch<126; ch++) {
        gpio_set_level(PIN_CE,0);
        nrf_write_reg(0x05,(uint8_t)ch);
        nrf_write_reg(0x00,0x0F);
        gpio_set_level(PIN_CE,1);
        esp_rom_delay_us(150);
        uint8_t energy=nrf_read_reg(0x09)&1; // RPD register
        gpio_set_level(PIN_CE,0);
        char item[96]; snprintf(item,sizeof(item),"%s{\"channel\":%d,\"mhz\":%d,\"energy\":%s}",ch?",":"",ch,2400+ch,energy?"true":"false");
        strcat(body,item);
    }
    strcat(body,"]}");
    httpd_resp_set_type(req,"application/json"); httpd_resp_set_hdr(req,"Cache-Control","no-store");
    esp_err_t e=httpd_resp_sendstr(req,body); free(body); return e;
}
static void http_start() {
    httpd_config_t cfg=HTTPD_DEFAULT_CONFIG(); cfg.server_port=80; cfg.max_uri_handlers=8;
    httpd_handle_t server=NULL;
    if(httpd_start(&server,&cfg)==ESP_OK) {
        httpd_uri_t root={.uri="/",.method=HTTP_GET,.handler=root_get,.user_ctx=NULL};
        httpd_uri_t status={.uri="/api/status",.method=HTTP_GET,.handler=status_get,.user_ctx=NULL};
        httpd_uri_t rf={.uri="/api/rf-scan",.method=HTTP_GET,.handler=rf_get,.user_ctx=NULL};
        httpd_register_uri_handler(server,&root); httpd_register_uri_handler(server,&status); httpd_register_uri_handler(server,&rf);
    }
}
extern "C" void app_main(void) {
    boot_us=esp_timer_get_time();
    esp_err_t ret=nvs_flash_init();
    if(ret==ESP_ERR_NVS_NO_FREE_PAGES || ret==ESP_ERR_NVS_NEW_VERSION_FOUND){ESP_ERROR_CHECK(nvs_flash_erase());ret=nvs_flash_init();}
    ESP_ERROR_CHECK(ret);
    wifi_init();
    nrf_init();
    http_start();
    ESP_LOGI(TAG,"NEXUS 3D ready. Open http://192.168.4.1 in AP mode or the printed station IP.");
}
