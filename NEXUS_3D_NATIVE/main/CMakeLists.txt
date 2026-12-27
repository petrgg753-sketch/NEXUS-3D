
idf_component_register(
    SRCS "main.cpp"
    INCLUDE_DIRS "."
    EMBED_TXTFILES "index.html"
    REQUIRES
        esp_wifi
        esp_event
        esp_netif
        nvs_flash
        esp_http_server
        esp_timer
        esp_rom
        driver
)
