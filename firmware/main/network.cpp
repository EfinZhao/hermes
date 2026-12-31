#include "network.h"

#include <cstring>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "sdkconfig.h"

#if CONFIG_HERMES_NETWORK_WIFI
#include "esp_wifi.h"
#include "nvs_flash.h"
#elif CONFIG_HERMES_NETWORK_QEMU_ETH
#include "esp_eth.h"
#include "esp_eth_mac_openeth.h"
#endif

namespace hermes::network {
namespace {

const char* TAG = "network";
StateFn g_on_change = nullptr;

void report(bool up) {
  if (g_on_change) g_on_change(up);
}

void on_got_ip(void*, esp_event_base_t, int32_t, void* data) {
  auto* event = static_cast<ip_event_got_ip_t*>(data);
  ESP_LOGI(TAG, "up: address " IPSTR, IP2STR(&event->ip_info.ip));
  report(true);
}

#if CONFIG_HERMES_NETWORK_WIFI
void on_wifi(void*, esp_event_base_t, int32_t id, void*) {
  if (id == WIFI_EVENT_STA_START) {
    esp_wifi_connect();
  } else if (id == WIFI_EVENT_STA_DISCONNECTED) {
    ESP_LOGW(TAG, "Wi-Fi disconnected; reconnecting");
    report(false);
    esp_wifi_connect();  // keep trying for as long as the car runs
  }
}

bool start_wifi() {
  if (std::strlen(CONFIG_HERMES_WIFI_SSID) == 0) {
    ESP_LOGE(TAG, "no Wi-Fi network set: idf.py menuconfig > hermes > Wi-Fi network name");
    return false;
  }
  esp_err_t err = nvs_flash_init();  // Wi-Fi keeps calibration data in NVS
  if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    ESP_ERROR_CHECK(nvs_flash_erase());
    err = nvs_flash_init();
  }
  ESP_ERROR_CHECK(err);
  esp_netif_create_default_wifi_sta();
  wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
  ESP_ERROR_CHECK(esp_wifi_init(&init));
  ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi, nullptr));
  ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_got_ip, nullptr));
  wifi_config_t sta{};
  std::strncpy(reinterpret_cast<char*>(sta.sta.ssid), CONFIG_HERMES_WIFI_SSID, sizeof sta.sta.ssid);
  std::strncpy(reinterpret_cast<char*>(sta.sta.password), CONFIG_HERMES_WIFI_PASSWORD, sizeof sta.sta.password);
  sta.sta.threshold.authmode = std::strlen(CONFIG_HERMES_WIFI_PASSWORD) ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
  ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
  ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta));
  ESP_ERROR_CHECK(esp_wifi_start());
  // Power saving makes the radio sleep between beacons, adding up to ~100 ms to each packet.
  esp_wifi_set_ps(WIFI_PS_NONE);
  ESP_LOGI(TAG, "joining Wi-Fi \"%s\"", CONFIG_HERMES_WIFI_SSID);
  return true;
}
#endif

#if CONFIG_HERMES_NETWORK_QEMU_ETH
void on_eth(void*, esp_event_base_t, int32_t id, void*) {
  if (id == ETHERNET_EVENT_DISCONNECTED) report(false);
}

bool start_qemu_eth() {
  esp_netif_config_t netif_config = ESP_NETIF_DEFAULT_ETH();
  esp_netif_t* netif = esp_netif_new(&netif_config);
  eth_mac_config_t mac_config = ETH_MAC_DEFAULT_CONFIG();
  eth_phy_config_t phy_config = ETH_PHY_DEFAULT_CONFIG();
  phy_config.autonego_timeout_ms = 100;  // the emulated PHY answers at once
  esp_eth_mac_t* mac = esp_eth_mac_new_openeth(&mac_config);
  esp_eth_phy_t* phy = esp_eth_phy_new_generic(&phy_config);
  esp_eth_config_t config = ETH_DEFAULT_CONFIG(mac, phy);
  esp_eth_handle_t eth = nullptr;
  ESP_ERROR_CHECK(esp_eth_driver_install(&config, &eth));
  ESP_ERROR_CHECK(esp_netif_attach(netif, esp_eth_new_netif_glue(eth)));
  ESP_ERROR_CHECK(esp_event_handler_register(ETH_EVENT, ESP_EVENT_ANY_ID, on_eth, nullptr));
  ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, on_got_ip, nullptr));
  ESP_ERROR_CHECK(esp_eth_start(eth));
  ESP_LOGI(TAG, "starting QEMU Ethernet");
  return true;
}
#endif

}  // namespace

bool start(StateFn on_change) {
  g_on_change = on_change;
#if CONFIG_HERMES_NETWORK_NONE
  ESP_LOGW(TAG, "network: none (menuconfig > hermes); packets are built and counted, not sent");
  return false;
#else
  ESP_ERROR_CHECK(esp_netif_init());
  ESP_ERROR_CHECK(esp_event_loop_create_default());
#if CONFIG_HERMES_NETWORK_WIFI
  return start_wifi();
#else
  return start_qemu_eth();
#endif
#endif
}

}  // namespace hermes::network
