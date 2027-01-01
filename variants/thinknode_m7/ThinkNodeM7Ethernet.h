#pragma once

#include <Arduino.h>
#include <driver/spi_master.h>
#include <esp_eth.h>
#include <esp_eth_netif_glue.h>
#include <esp_eth_mac_ch390_arduino.h>
#include <esp_eth_phy_ch390_arduino.h>
#include <esp_netif.h>

#include <Network.h>

/// Release the patched CH390 receive task after the Ethernet driver starts.
void meshcore_start_ch390_rx(esp_eth_mac_t* mac);

/// Own one CH390 interface and retain partially released resources for cleanup on retry.
class ThinkNodeM7Ethernet {
  bool ownsBus = false;
  esp_eth_mac_t* mac = nullptr;
  esp_eth_phy_t* phy = nullptr;
  esp_eth_handle_t driver = nullptr;
  esp_eth_netif_glue_handle_t glue = nullptr;
  esp_netif_t* netif = nullptr;
  bool startAttempted = false;  ///< Whether rollback needs to stop the driver before uninstalling it.
  bool ready = false;  ///< Startup completed, independent of link and address status.

  /// Forward link and address events for the ESP-IDF interface to Arduino listeners.
  static void bridge(void*, esp_event_base_t base, int32_t id, void* data) {
    arduino_event_t event{};
    if (base == IP_EVENT) {
      event.event_id = ARDUINO_EVENT_ETH_GOT_IP;
      event.event_info.got_ip = *static_cast<ip_event_got_ip_t*>(data);
    } else {
      switch (id) {
        case ETHERNET_EVENT_START: event.event_id = ARDUINO_EVENT_ETH_START; break;
        case ETHERNET_EVENT_STOP: event.event_id = ARDUINO_EVENT_ETH_STOP; break;
        case ETHERNET_EVENT_CONNECTED: event.event_id = ARDUINO_EVENT_ETH_CONNECTED; break;
        case ETHERNET_EVENT_DISCONNECTED: event.event_id = ARDUINO_EVENT_ETH_DISCONNECTED; break;
        default: return;
      }
    }
    Network.postEvent(&event);
  }

  /// Release driver resources in reverse order and stop at the first cleanup failure.
  bool rollback() {
    if (startAttempted) {
      const esp_err_t result = esp_eth_stop(driver);
      if (result != ESP_OK && result != ESP_ERR_INVALID_STATE) return false;
      startAttempted = false;
    }
    if (glue && esp_eth_del_netif_glue(glue) != ESP_OK) return false;
    glue = nullptr;
    if (netif) esp_netif_destroy(netif);
    netif = nullptr;
    if (driver && esp_eth_driver_uninstall(driver) != ESP_OK) return false;
    driver = nullptr;
    if (phy && phy->del(phy) != ESP_OK) return false;
    phy = nullptr;
    if (mac && mac->del(mac) != ESP_OK) return false;
    mac = nullptr;
    if (ownsBus && spi_bus_free(SPI2_HOST) != ESP_OK) return false;
    ownsBus = false;
    return true;
  }

  /// Attach the CH390 on SPI2, apply any static IPv4 settings and start reception.
  bool start() {
    // Arduino HSPI uses SPI3 on ESP32-S3. Keep SPI2 dedicated to Ethernet.
    spi_bus_config_t bus{};
    bus.miso_io_num = ETH_MISO_PIN;
    bus.mosi_io_num = ETH_MOSI_PIN;
    bus.sclk_io_num = ETH_SCLK_PIN;
    bus.quadwp_io_num = bus.quadhd_io_num = -1;
    if (spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO) != ESP_OK) return false;
    ownsBus = true;

    spi_device_interface_config_t device{};
    device.command_bits = 1;
    device.address_bits = 7;
    device.clock_speed_hz = 20000000;
    device.spics_io_num = ETH_CS_PIN;
    device.queue_size = 20;
    eth_ch390_config_t chip{};
    chip.int_gpio_num = ETH_INT_PIN;
    chip.spi_host = SPI2_HOST;
    chip.spi_devcfg = &device;
    eth_mac_config_t macConfig = ETH_MAC_DEFAULT_CONFIG();
    mac = esp_eth_mac_new_ch390_arduino(&chip, &macConfig);
    if (!mac) return false;
    eth_phy_config_t phyConfig = ETH_PHY_DEFAULT_CONFIG();
    phyConfig.phy_addr = 1;
    phyConfig.reset_gpio_num = -1;
    phy = esp_eth_phy_new_ch390_arduino(&phyConfig);
    if (!phy) return false;
    esp_eth_config_t config = ETH_DEFAULT_CONFIG(mac, phy);
    if (esp_eth_driver_install(&config, &driver) != ESP_OK) return false;

    esp_netif_config_t network = ESP_NETIF_DEFAULT_ETH();
    netif = esp_netif_new(&network);
    if (!netif) return false;
    glue = esp_eth_new_netif_glue(driver);
    if (!glue || esp_netif_attach(netif, glue) != ESP_OK) return false;
#if defined(ETHERNET_STATIC_IP) && defined(ETHERNET_STATIC_GATEWAY) && defined(ETHERNET_STATIC_SUBNET)
    const esp_err_t dhcp = esp_netif_dhcpc_stop(netif);
    if (dhcp != ESP_OK && dhcp != ESP_ERR_ESP_NETIF_DHCP_ALREADY_STOPPED) return false;
    esp_netif_ip_info_t address{};
    address.ip.addr = IPAddress(ETHERNET_STATIC_IP);
    address.gw.addr = IPAddress(ETHERNET_STATIC_GATEWAY);
    address.netmask.addr = IPAddress(ETHERNET_STATIC_SUBNET);
    if (esp_netif_set_ip_info(netif, &address) != ESP_OK) return false;
#ifdef ETHERNET_STATIC_DNS
    esp_netif_dns_info_t dns{};
    dns.ip.type = ESP_IPADDR_TYPE_V4;
    dns.ip.u_addr.ip4.addr = IPAddress(ETHERNET_STATIC_DNS);
    if (esp_netif_set_dns_info(netif, ESP_NETIF_DNS_MAIN, &dns) != ESP_OK) return false;
#elif defined(WITH_MQTT_OBSERVER)
#error "Static Ethernet for MQTT requires ETHERNET_STATIC_DNS"
#endif
#endif
    startAttempted = true;
    if (esp_eth_start(driver) != ESP_OK) return false;
    meshcore_start_ch390_rx(mac);
    return true;
  }

public:
  /// Retry unfinished cleanup before startup. Success means the driver has started.
  bool begin() {
    if (ready) return true;
    if (!rollback() || !Network.begin()) return false;
    static bool ethEvents = false, ipEvents = false;
    if (!ethEvents) ethEvents = esp_event_handler_register(ETH_EVENT, ESP_EVENT_ANY_ID, bridge, nullptr) == ESP_OK;
    if (!ethEvents) return false;
    if (!ipEvents) ipEvents = esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, bridge, nullptr) == ESP_OK;
    if (!ipEvents) return false;
    ready = start();
    if (!ready) rollback();
    return ready;
  }
};

/// Start or reuse the single Ethernet interface shared by the firmware.
inline bool beginThinkNodeM7Ethernet() {
  static ThinkNodeM7Ethernet ethernet;
  return ethernet.begin();
}
