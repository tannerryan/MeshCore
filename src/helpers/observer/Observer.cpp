#include "Observer.h"
#include "ObserverConfig.h"
#include "ObserverTlsTime.h"
#include "ObserverWire.h"

#include <Arduino.h>
#include <Identity.h>
#include <helpers/CommonCLI.h>
#include <target.h>
#include <Packet.h>
#include <ThinkNodeM7Ethernet.h>
#include <WiFi.h>
#include <atomic>
#include <esp_event.h>
#include <esp_heap_caps.h>
#include <esp_netif.h>
#include <esp_netif_sntp.h>
#include <esp_timer.h>
#include <mqtt_client.h>
#include <mbedtls/platform_util.h>
#include <mbedtls/ssl.h>
#include <esp_transport_ws.h>
#include <freertos/semphr.h>
#include <lwip/dns.h>
#include <new>
#include <strings.h>
#include <sys/time.h>

// Arduino's WiFiClientSecure header shadows the ESP-IDF bundle header.
// ESP-MQTT uses the default SDK bundle embedded by the pinned framework.
extern "C" esp_err_t esp_crt_bundle_attach(void* config);
extern "C" int esp_crt_verify_callback(void* ctx, mbedtls_x509_crt* cert, int depth, uint32_t* flags);

// The pinned MQTT API does not expose the WebSocket handshake User-Agent.
extern "C" esp_transport_handle_t __real_esp_transport_ws_init(esp_transport_handle_t parent);
/// Set the project user agent on ESP WebSocket transports.
extern "C" esp_transport_handle_t __wrap_esp_transport_ws_init(esp_transport_handle_t parent) {
  esp_transport_handle_t transport = __real_esp_transport_ws_init(parent);
  if (transport) esp_transport_ws_set_user_agent(transport, "tannerryan/MeshCore");
  return transport;
}

namespace observer {
namespace {

constexpr size_t QueueDepth = 8;
constexpr size_t OutboxLimit = 8192;
constexpr uint32_t MaxCaptureAgeMs = 45000;
constexpr uint32_t StatusIntervalMs = 300000;
constexpr uint32_t ConnectTimeoutMs = 16000;
constexpr uint32_t StableConnectionMs = 120000;
constexpr uint32_t EthernetWaitMs = 15000;
constexpr uint32_t EthernetRetryMs = 30000;
constexpr uint32_t TimeSyncIntervalMs = 3600000;
constexpr uint32_t TimeSyncTimeoutMs = 30000;
constexpr uint32_t TimeSyncRetryMs = 300000;
constexpr uint32_t MinTlsHeap = 48000;
constexpr uint64_t EarliestTime = 1704067200;

/// Use one SNTP server at a time so lwIP cannot retain a selected secondary across rounds.
enum class TimeSync : uint8_t { Waiting, Primary, Fallback };

/// Require both the ESP trust bundle result and certificate validity at current UTC.
int verifyCertificate(void* ctx, mbedtls_x509_crt* cert, int depth, uint32_t* flags) {
  const int result = esp_crt_verify_callback(ctx, cert, depth, flags);
  if (result != 0) return result;
  // The pinned Arduino-ESP32 SDK does not enable mbedTLS certificate date checks.
  switch (certificateTime(time(nullptr), cert->valid_from, cert->valid_to)) {
    case CertificateTime::Valid: return 0;
    case CertificateTime::Future: *flags |= MBEDTLS_X509_BADCERT_FUTURE; return 0;
    case CertificateTime::Expired: *flags |= MBEDTLS_X509_BADCERT_EXPIRED; return 0;
    case CertificateTime::NoClock: return MBEDTLS_ERR_X509_FATAL_ERROR;
  }
  return MBEDTLS_ERR_X509_FATAL_ERROR;
}

/// Install the ESP trust bundle and the additional date verifier.
esp_err_t attachVerifiedBundle(void* config) {
  const esp_err_t result = esp_crt_bundle_attach(config);
  if (result == ESP_OK) mbedtls_ssl_conf_verify(static_cast<mbedtls_ssl_config*>(config), verifyCertificate, nullptr);
  return result;
}

/// Currently selected broker uplink.
enum Transport : uint8_t { NoLink, Ethernet, Wifi };
/// One broker worker connection state.
enum Connection : uint8_t { Idle, Connecting, Connected, Failed };

/// Per-slot queue, worker, connection and diagnostic counters.
struct Broker {
  QueueHandle_t queue = nullptr;
  TaskHandle_t task = nullptr;
  StaticSemaphore_t wakeStorage;
  SemaphoreHandle_t wake = nullptr;
  std::atomic<uint32_t> revision{0};
  std::atomic<uint32_t> captureRevision{0};
  std::atomic<uint32_t> outboxRevision{0};
  std::atomic<uint32_t> retiredOutboxRevision{0};
  std::atomic<Connection> connection{Idle};
  std::atomic<uint32_t> attempts{0};
  std::atomic<uint32_t> failures{0};
  std::atomic<uint32_t> outageStart{0};
  std::atomic<uint32_t> dropped{0};
  std::atomic<uint32_t> published{0};
  std::atomic<int> error{0};
};

/// Consistent per-slot copy of shared and broker configuration.
struct BrokerSettings {
  uint32_t captureRevision;
  uint32_t outboxRevision;
  BrokerConfig config;
  BrokerOptions options;
  char owner[sizeof(Config::owner)];
  char email[sizeof(Config::email)];
  char origin[sizeof(Options::origin)];
  uint16_t neighborHours;
  uint8_t statusMinutes;
  bool statusDisabled;
  uint8_t neighbors;
};

/// Consistent copy of optional Wi-Fi credentials and NTP host.
struct LinkSettings {
  char ssid[sizeof(Config::wifiSsid)];
  char password[sizeof(Config::wifiPassword)];
  char ntp[sizeof(Config::ntp)];
};

Config* settings;
Config runtime;
Broker brokers[BrokerCount];
mesh::LocalIdentity identity;
char deviceKey[PublicKeyTextSize];
char origin[32];
char radioDescription[64];
TaskHandle_t networkTask;
std::atomic<QueueHandle_t> neighborQueue{nullptr};
std::atomic<uint32_t> neighborRequest{0};
std::atomic<uint32_t> retiredSlots{0};
NeighborSnapshot neighbors{};
portMUX_TYPE neighborLock = portMUX_INITIALIZER_UNLOCKED;
uint8_t activeSlots;
bool captureNeighbors;
bool running;
uint32_t allocationDelay;
uint32_t retryAllocationAt;
std::atomic<bool> linkEnabled{false};
std::atomic<uint32_t> linkRevision{0};
std::atomic<bool> ethAddress{false};
std::atomic<bool> wifiAddress{false};
std::atomic<bool> clockReady{false};
std::atomic<bool> timeSyncCompleted{false};
std::atomic<Transport> transport{NoLink};
std::atomic<uint32_t> routeGeneration{0};
std::atomic<uint32_t> resolverRevision{0};
std::atomic<uint32_t> snapshotRequests{0};
NodeStatus radioStats{};
uint32_t configuredSlots;
std::atomic_flag handshake = ATOMIC_FLAG_INIT;
portMUX_TYPE radioLock = portMUX_INITIALIZER_UNLOCKED;
portMUX_TYPE settingsLock = portMUX_INITIALIZER_UNLOCKED;
portMUX_TYPE captureQueueLock = portMUX_INITIALIZER_UNLOCKED;
bool repeatEnabled;

/// Copy slot settings under the configuration lock for a worker.
void getBrokerSettings(size_t index, BrokerSettings& target) {
  portENTER_CRITICAL(&settingsLock);
  target.captureRevision = brokers[index].captureRevision.load();
  target.outboxRevision = brokers[index].outboxRevision.load();
  target.config = runtime.brokers[index];
  target.options = runtime.options.slots[index];
  memset(target.config.region, 0, sizeof(target.config.region));
  strlcpy(target.config.region, effectiveRegion(runtime, index), sizeof(target.config.region));
  memcpy(target.owner, runtime.owner, sizeof(target.owner));
  memcpy(target.email, runtime.email, sizeof(target.email));
  memcpy(target.origin, runtime.options.origin, sizeof(target.origin));
  target.neighborHours = runtime.options.neighborHours;
  target.statusMinutes = runtime.options.statusMinutes;
  target.statusDisabled = runtime.statusDisabled;
  target.neighbors = runtime.options.neighbors;
  portEXIT_CRITICAL(&settingsLock);
}

/// Copy network settings under the configuration lock for the link worker.
void getLinkSettings(LinkSettings& target) {
  portENTER_CRITICAL(&settingsLock);
  memcpy(target.ssid, runtime.wifiSsid, sizeof(target.ssid));
  memcpy(target.password, runtime.wifiPassword, sizeof(target.password));
  memcpy(target.ntp, runtime.ntp, sizeof(target.ntp));
  portEXIT_CRITICAL(&settingsLock);
}

/// Per-link DNS snapshot because the pinned ESP-IDF shares one resolver across interfaces.
struct ResolverList {
  ip_addr_t servers[DNS_MAX_SERVERS];
  bool valid;
};
ResolverList ethernetDns{}, wifiDns{};

/// Snapshot the shared DNS resolver for the current interface.
esp_err_t recordResolver(void* arg) {
  auto& list = *static_cast<ResolverList*>(arg);
  list.valid = false;
  for (unsigned i = 0; i < DNS_MAX_SERVERS; ++i) {
    const ip_addr_t* server = dns_getserver(i);
    list.servers[i] = server ? *server : *IP_ADDR_ANY;
    list.valid |= !ip_addr_isany_val(list.servers[i]);
  }
  return ESP_OK;
}

/// Restore the DNS resolver list for the selected interface.
esp_err_t selectResolver(void* arg) {
  const auto& list = *static_cast<ResolverList*>(arg);
  if (list.valid) {
    for (unsigned i = 0; i < DNS_MAX_SERVERS; ++i) dns_setserver(i, &list.servers[i]);
  }
  return ESP_OK;
}

/// Compare millisecond deadlines across a single tick rollover.
bool reached(uint32_t now, uint32_t deadline) {
  return static_cast<int32_t>(now - deadline) >= 0;
}

/// Wake all broker workers after a link or clock change.
void wakeBrokers() {
  for (Broker& broker : brokers) {
    xSemaphoreGive(broker.wake);
  }
}

/// Publish a link change and force broker reconnection.
void setTransport(Transport next) {
  if (transport.exchange(next) != next) {
    ++routeGeneration;
    wakeBrokers();
  }
}

/// Mark network UTC usable and wake brokers waiting for time.
void timeSynchronized(struct timeval* utc) {
  if (utc->tv_sec < static_cast<int64_t>(EarliestTime)) return;
  clockReady.store(true);
  timeSyncCompleted.store(true);
  xTaskNotifyGive(networkTask);
  wakeBrokers();
}

/// Start a single-server SNTP attempt after releasing the previous client.
void startTimeSync(const char* host) {
  esp_netif_sntp_deinit();
  esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG(host);
  config.wait_for_sync = false;
  config.sync_cb = timeSynchronized;
  const esp_err_t result = esp_netif_sntp_init(&config);
  if (result != ESP_OK) Serial.printf("Observer SNTP start failed: %d\n", result);
}

/// Read the system UTC clock in Unix milliseconds.
uint64_t wallClockMs() {
  timeval now{};
  gettimeofday(&now, nullptr);
  return static_cast<uint64_t>(now.tv_sec) * 1000 + now.tv_usec / 1000;
}

/// Record interface address and DNS changes, then wake the link worker.
void linkEvent(WiFiEvent_t event, WiFiEventInfo_t info) {
  switch (event) {
    case ARDUINO_EVENT_ETH_GOT_IP:
      esp_netif_tcpip_exec(recordResolver, &ethernetDns);
      ++resolverRevision;
      if (ethAddress.exchange(true) && info.got_ip.ip_changed && transport.load() == Ethernet) {
        ++routeGeneration;
        wakeBrokers();
      }
      break;
    case ARDUINO_EVENT_ETH_DISCONNECTED:
    case ARDUINO_EVENT_ETH_STOP: ethAddress.store(false); break;
    case ARDUINO_EVENT_WIFI_STA_GOT_IP:
      esp_netif_tcpip_exec(recordResolver, &wifiDns);
      ++resolverRevision;
      if (wifiAddress.exchange(true) && info.got_ip.ip_changed && transport.load() == Wifi) {
        ++routeGeneration;
        wakeBrokers();
      }
      break;
    case ARDUINO_EVENT_WIFI_STA_LOST_IP:
    case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
    case ARDUINO_EVENT_WIFI_STA_STOP: wifiAddress.store(false); break;
    default: return;
  }
  xTaskNotifyGive(networkTask);
}

/// Clear the Ethernet address after an ESP lost-IP event.
void ethLostAddress(void*, esp_event_base_t, int32_t, void*) {
  ethAddress.store(false);
  xTaskNotifyGive(networkTask);
}

/// Prefer Ethernet, bring up configured Wi-Fi only as fallback, and maintain NTP.
void runNetwork(void*) {
  WiFi.onEvent(linkEvent);
  WiFi.persistent(false);
  bool ethernetStarted = false;
  bool lossHandlerRegistered = false;
  uint32_t lastEthernetAttempt = millis() - EthernetRetryMs;
  bool wifiOn = false;
  uint32_t wifiWaitStart = millis();
  uint32_t wifiWaitMs = EthernetWaitMs;
  TimeSync timeSync = TimeSync::Waiting;
  uint32_t nextTimeSync = 0;
  Transport current = NoLink;
  uint32_t configuration = linkRevision.load();
  uint32_t resolver = resolverRevision.load();
  LinkSettings link;
  getLinkSettings(link);
  for (;;) {
    uint32_t now = millis();
    bool timeHostChanged = false;
    const uint32_t revision = linkRevision.load();
    if (revision != configuration) {
      LinkSettings nextLink;
      getLinkSettings(nextLink);
      if (wifiOn && (strcmp(link.ssid, nextLink.ssid) || strcmp(link.password, nextLink.password))) {
        setTransport(NoLink);
        if (!WiFi.mode(WIFI_OFF)) {
          ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(5000));
          continue;
        }
        wifiOn = false;
        wifiAddress.store(false);
        wifiWaitMs = 0;
      }
      timeHostChanged = strcmp(link.ntp, nextLink.ntp) != 0;
      if (timeHostChanged) {
        esp_netif_sntp_deinit();
        memcpy(link.ntp, nextLink.ntp, sizeof(link.ntp));
      }
      memcpy(link.ssid, nextLink.ssid, sizeof(link.ssid));
      memcpy(link.password, nextLink.password, sizeof(link.password));
      configuration = revision;
    }
    if (!linkEnabled.load()) {
      setTransport(NoLink);
      if (wifiOn) {
        if (!WiFi.mode(WIFI_OFF)) {
          ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(5000));
          continue;
        }
        wifiOn = false;
        wifiAddress.store(false);
      }
      current = NoLink;
      esp_netif_sntp_deinit();
      wifiWaitStart = now;
      wifiWaitMs = EthernetWaitMs;
      ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
      continue;
    }
    TickType_t wait = portMAX_DELAY;
    if (!lossHandlerRegistered && now - lastEthernetAttempt >= EthernetRetryMs) {
      if (!ethernetStarted) ethernetStarted = beginThinkNodeM7Ethernet();
      if (ethernetStarted) {
        lossHandlerRegistered = esp_event_handler_register(
            IP_EVENT, IP_EVENT_ETH_LOST_IP, ethLostAddress, nullptr) == ESP_OK;
      }
      now = millis();
      if (!lossHandlerRegistered) {
        Serial.println("Observer Ethernet startup incomplete, retrying in 30s");
        lastEthernetAttempt = now;
      }
    }
    Transport next = NoLink;
    if (ethAddress.load()) {
      if (wifiOn) {
        setTransport(NoLink);
        if (!WiFi.mode(WIFI_OFF)) {
          esp_netif_sntp_deinit();
          current = NoLink;
          ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(5000));
          continue;
        }
        wifiOn = false;
        wifiAddress.store(false);
      }
      next = Ethernet;
    } else if (link.ssid[0]) {
      if (current == Ethernet) {
        wifiWaitStart = now;
        wifiWaitMs = EthernetWaitMs;
      }
      if (current == Wifi && !wifiAddress.load()) wifiWaitMs = 0;
      if (wifiAddress.load()) {
        next = Wifi;
      } else {
        if (now - wifiWaitStart >= wifiWaitMs) {
          if (!wifiOn) {
            WiFi.mode(WIFI_STA);
            WiFi.setAutoReconnect(false);
            wifiOn = true;
          }
          WiFi.begin(link.ssid, link.password);
          wifiWaitStart = now;
          wifiWaitMs = 60000;
        }
        wait = pdMS_TO_TICKS(wifiWaitMs - (now - wifiWaitStart));
      }
    }
    if (!lossHandlerRegistered) {
      const TickType_t retry = pdMS_TO_TICKS(EthernetRetryMs - (now - lastEthernetAttempt));
      if (retry < wait) wait = retry;
    }
    const uint32_t latestResolver = resolverRevision.load();
    if (next != NoLink && (next != current || resolver != latestResolver)) {
      esp_netif_tcpip_exec(selectResolver, next == Ethernet ? &ethernetDns : &wifiDns);
    }
    resolver = latestResolver;
    if (next != current || timeHostChanged) {
      esp_netif_sntp_deinit();
      timeSyncCompleted.store(false);
      timeSync = TimeSync::Waiting;
      nextTimeSync = now;
      current = next;
      setTransport(next);
    }
    if (current != NoLink) {
      if (timeSyncCompleted.exchange(false)) {
        esp_netif_sntp_deinit();
        timeSync = TimeSync::Waiting;
        nextTimeSync = now + TimeSyncIntervalMs;
      }
      if (reached(now, nextTimeSync)) {
        switch (timeSync) {
          case TimeSync::Waiting:
            startTimeSync(link.ntp);
            timeSync = TimeSync::Primary;
            nextTimeSync = now + TimeSyncTimeoutMs;
            break;
          case TimeSync::Primary: {
            constexpr size_t length = sizeof(FallbackNtpHost) - 1;
            const bool googleIsPrimary = !strncasecmp(link.ntp, FallbackNtpHost, length) &&
                (!link.ntp[length] || !strcmp(link.ntp + length, "."));
            startTimeSync(googleIsPrimary ? DefaultNtpHost : FallbackNtpHost);
            timeSync = TimeSync::Fallback;
            nextTimeSync = now + TimeSyncTimeoutMs;
            break;
          }
          case TimeSync::Fallback:
            esp_netif_sntp_deinit();
            timeSync = TimeSync::Waiting;
            nextTimeSync = now + TimeSyncRetryMs;
            break;
        }
      }
      wait = min(wait, pdMS_TO_TICKS(nextTimeSync - now));
    }
    if (const QueueHandle_t queue = neighborQueue.load()) {
      Capture capture;
      for (size_t i = 0; i < 4 && xQueueReceive(queue, &capture, 0) == pdTRUE; ++i) {
        Neighbor neighbor;
        if (readNeighbor(capture, identity.pub_key, neighbor)) {
          portENTER_CRITICAL(&neighborLock);
          recordNeighbor(neighbors, neighbor);
          portEXIT_CRITICAL(&neighborLock);
        }
      }
      if (uxQueueMessagesWaiting(queue)) continue;
    }
    ulTaskNotifyTake(pdTRUE, wait);
  }
}

/// Update broker state and count a failed attempt once per connection.
void brokerEvent(void* arg, esp_event_base_t, int32_t eventId, void* data) {
  auto& broker = *static_cast<Broker*>(arg);
  const auto event = static_cast<esp_mqtt_event_handle_t>(data);
  switch (eventId) {
    case MQTT_EVENT_CONNECTED: {
      Connection expected = Connecting;
      if (!broker.connection.compare_exchange_strong(expected, Connected)) return;
      broker.outageStart.store(0);
      broker.error.store(0);
      break;
    }
    case MQTT_EVENT_DISCONNECTED:
    case MQTT_EVENT_ERROR: {
      Connection state = broker.connection.load();
      do {
        if (state == Idle || state == Failed) return;
      } while (!broker.connection.compare_exchange_weak(state, Failed));
      if (eventId == MQTT_EVENT_ERROR && event->error_handle) {
        const auto& error = *event->error_handle;
        const int code = error.error_type == MQTT_ERROR_TYPE_CONNECTION_REFUSED
                           ? error.connect_return_code : error.esp_tls_last_esp_err;
        broker.error.store(code);
      }
      if (state == Connecting) ++broker.failures;
      if (!broker.outageStart.load()) broker.outageStart.store(1 + esp_timer_get_time() / 1000000);
      break;
    }
    default:
      return;
  }
  xSemaphoreGive(broker.wake);
}

/// Build a bounded topic for the slot, preset and record type.
bool makeTopic(const BrokerSettings& settings, const BrokerEndpoint& endpoint,
               const char* type, char (&topic)[TopicSize]) {
  const char* region = settings.config.region;
  if (settings.options.topic[0]) {
    return expandTopic(settings.options.topic, region, deviceKey, settings.config.token, type, topic);
  }
  if (endpoint.meshRank) {
    snprintf(topic, sizeof(topic), "meshrank/uplink/%s/%s/%s", settings.config.token, deviceKey, type);
  } else {
    snprintf(topic, sizeof(topic), "meshcore/%s/%s/%s", region, deviceKey, type);
  }
  return true;
}

/// Use the shared origin override or the boot-time device name.
const char* originFor(const BrokerSettings& settings) {
  return settings.origin[0] ? settings.origin : origin;
}

/// Map the ESP reset code to a short status string.
const char* resetReason() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "poweron";
    case ESP_RST_EXT: return "ext";
    case ESP_RST_SW: return "sw";
    case ESP_RST_PANIC: return "panic";
    case ESP_RST_INT_WDT: return "int_wdt";
    case ESP_RST_TASK_WDT: return "task_wdt";
    case ESP_RST_WDT: return "wdt";
    case ESP_RST_DEEPSLEEP: return "deepsleep";
    case ESP_RST_BROWNOUT: return "brownout";
    case ESP_RST_SDIO: return "sdio";
    default: return "unknown";
  }
}

/// Only the mesh task reads the dispatcher, radio driver and neighbor scopes.
bool requestSnapshot(const Broker& broker) {
  ulTaskNotifyTake(pdTRUE, 0);  // Discard a late response to an earlier request.
  snapshotRequests.fetch_or(1U << (&broker - brokers));
  return ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(250)) != 0;
}

/// Serialize online status or the offline will.
int makeStatus(const Broker& broker, const BrokerSettings& settings, bool online, char* json, size_t capacity) {
  if (online && !requestSnapshot(broker)) return 0;
  char radio[sizeof(radioDescription)];
  portENTER_CRITICAL(&radioLock);
  memcpy(radio, radioDescription, sizeof(radio));
  const bool repeating = repeatEnabled;
  NodeStatus status = radioStats;
  const uint32_t configured = configuredSlots;
  portEXIT_CRITICAL(&radioLock);
  if (online) {
    status.uptime = esp_timer_get_time() / 1000000;
    status.heap = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    status.minHeap = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
    status.largest = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
    status.queued = uxQueueMessagesWaiting(broker.queue);
    status.resetReason = resetReason();
    status.outageSecs = -1;
    uint64_t failures = 0;
    for (size_t i = 0; i < BrokerCount; ++i) {
      failures += brokers[i].failures.load();
      if (!(configured & (1U << i))) continue;
      ++status.slotsTotal;
      const uint32_t start = brokers[i].outageStart.load();
      if (brokers[i].connection.load() == Connected) ++status.slotsUp;
      else if (start && start <= status.uptime + 1) {
        status.outageSecs = max(status.outageSecs, static_cast<int32_t>(status.uptime + 1 - start));
      }
    }
    status.failures = min<uint64_t>(failures, INT32_MAX);
  }
  return statusJson(originFor(settings), deviceKey, radio, wallClockMs(),
                    online, repeating, status, json, capacity);
}

/// Create one MQTT client with TLS verification, authentication and offline will.
esp_mqtt_client_handle_t connectBroker(Broker& broker, const BrokerSettings& settings,
                                       const BrokerEndpoint& endpoint, uint64_t& renewAt) {
  renewAt = 0;
  char clientId[24];
  char username[UsernameSize];
  char token[TokenSize];
  char topic[TopicSize];
  char offline[768];
  snprintf(clientId, sizeof(clientId), "mc%.18s-%u", deviceKey,
           static_cast<unsigned>(&broker - brokers + 1));

  esp_mqtt_client_config_t config{};
  config.broker.address.uri = endpoint.uri;
  config.credentials.client_id = clientId;
  if (!endpoint.plaintext) config.broker.verification.crt_bundle_attach = attachVerifiedBundle;
  config.session.protocol_ver = MQTT_PROTOCOL_V_3_1_1;
  config.network.disable_auto_reconnect = true;
  config.network.timeout_ms = 4500;
  config.session.message_retransmit_timeout = 15000;
  config.session.keepalive = endpoint.keepAlive;
  config.task.priority = 1;
  config.buffer.size = 1024;
  config.buffer.out_size = 2048;
  if (!settings.statusDisabled) {
    if (!makeTopic(settings, endpoint, "status", topic)) return nullptr;
    const int offlineLength = makeStatus(broker, settings, false, offline, sizeof(offline));
    if (offlineLength <= 0) return nullptr;
    config.session.last_will.topic = topic;
    config.session.last_will.msg = offline;
    config.session.last_will.msg_len = offlineLength;
    config.session.last_will.retain = endpoint.retain;
    config.session.last_will.qos = 1;
  }

  if (endpoint.audience[0]) {
    snprintf(username, sizeof(username), "v1_%s", deviceKey);
    const uint64_t issued = time(nullptr);
    const uint32_t lifetime = tokenLifetime(endpoint.lifetime, &broker - brokers);
    renewAt = renewalTime(settings.config.preset, issued, lifetime);
    if (!authToken(identity, endpoint.audience, settings.owner, settings.email,
                   issued, lifetime, token)) {
      mbedtls_platform_zeroize(token, sizeof(token));
      broker.error.store(ESP_ERR_INVALID_ARG);
      return nullptr;
    }
    config.credentials.username = username;
    config.credentials.authentication.password = token;
  } else if (endpoint.passwordAuth) {
    config.credentials.username = endpoint.publicKeyUsername ? deviceKey : settings.config.username;
    if (settings.config.password[0]) config.credentials.authentication.password = settings.config.password;
  }

  auto client = esp_mqtt_client_init(&config);
  mbedtls_platform_zeroize(token, sizeof(token));
  if (!client) return nullptr;
  broker.connection.store(Connecting);
  if (esp_mqtt_client_register_event(client, MQTT_EVENT_ANY, brokerEvent, &broker) != ESP_OK ||
      esp_mqtt_client_start(client) != ESP_OK) {
    esp_mqtt_client_destroy(client);
    return nullptr;
  }
  return client;
}

/// Queue one MQTT record if the bounded outbox has space.
bool publish(esp_mqtt_client_handle_t client, const char* topic,
             const char* json, int length, int qos, bool retain) {
  if (length <= 0) return false;
  const int pending = esp_mqtt_client_get_outbox_size(client);
  if (pending < 0 || static_cast<size_t>(pending) + strlen(topic) + length + 16 > OutboxLimit) {
    return false;
  }
  return esp_mqtt_client_enqueue(client, topic, json, length, qos, retain, true) >= 0;
}

/// Discard expired captures and enqueue the selected reports for fresh ones.
void publishCapture(Broker& broker, esp_mqtt_client_handle_t client, const Capture& event,
                    const BrokerSettings& settings, const BrokerEndpoint& endpoint) {
  const uint64_t age = static_cast<uint64_t>(esp_timer_get_time() / 1000) - event.receivedAt;
  if (age > MaxCaptureAgeMs) {
    ++broker.dropped;
    return;
  }

  char topic[TopicSize];
  char json[JsonSize];
  const uint64_t timestamp = wallClockMs() - age;
  bool published = false;
  if (!settings.options.packetsDisabled && makeTopic(settings, endpoint, "packets", topic)) {
    const int length = packetJson(event, originFor(settings), deviceKey, timestamp, false, json, sizeof(json));
    published = settings.captureRevision == broker.captureRevision.load() &&
                publish(client, topic, json, length, 0, false);
    if (!published) ++broker.dropped;
  }
  if (settings.config.raw && !endpoint.meshRank && makeTopic(settings, endpoint, "raw", topic)) {
    const int rawLength = packetJson(event, originFor(settings), deviceKey, timestamp, true, json, sizeof(json));
    if (settings.captureRevision == broker.captureRevision.load() &&
        publish(client, topic, json, rawLength, 0, false)) published = true;
    else ++broker.dropped;
  }
  if (published) ++broker.published;
}

/// Recheck the policy after formatting. The worker retires the outbox if enqueue overlaps opt-out.
bool publishNeighbors(Broker& broker, esp_mqtt_client_handle_t client, const BrokerSettings& settings,
                      const BrokerEndpoint& endpoint, uint64_t now, bool& replaceRetained) {
  NeighborSnapshot snapshot;
  portENTER_CRITICAL(&neighborLock);
  snapshot = neighbors;
  portEXIT_CRITICAL(&neighborLock);
  expireNeighbors(snapshot, now);
  if (!snapshot.count && (!endpoint.retain || !replaceRetained)) return true;

  char topic[TopicSize];
  if (!makeTopic(settings, endpoint, "neighbors", topic)) return false;
  // Keep the large, infrequent payload off the socket worker's steady-state stack.
  constexpr size_t Capacity = NeighborJsonSize;
  auto* json = new (std::nothrow) char[Capacity];
  if (!json) return false;
  const int length = neighborsJson(snapshot, originFor(settings), deviceKey, wallClockMs(), now, json, Capacity);
  const bool queued = settings.outboxRevision == broker.outboxRevision.load() &&
                      publish(client, topic, json, length, 0, endpoint.retain);
  if (queued) replaceRetained = snapshot.count != 0;
  delete[] json;
  return queued;
}

/// Manage one slot connection, backoff, publication and retirement.
void runBroker(void* arg) {
  auto& broker = *static_cast<Broker*>(arg);
  const size_t index = &broker - brokers;
  uint32_t configuration = broker.revision.load();
  BrokerSettings settings;
  getBrokerSettings(index, settings);
  BrokerEndpoint target{};
  bool enabled = endpoint(settings.config, target);
  esp_mqtt_client_handle_t client = nullptr;
  uint32_t generation = routeGeneration.load();
  uint32_t retryAt = millis();
  uint32_t delayMs = 2500;
  uint32_t startedAt = 0;
  int64_t connectedAt = 0;
  uint32_t nextStatus = 0;
  uint64_t renewAt = 0;
  uint64_t nextNeighbors = esp_timer_get_time() / 1000 + 60000;
  uint32_t snapshotRequest = neighborRequest.load();
  bool establish = false;
  bool statusDue = true;
  bool previouslyReady = false;
  bool replaceRetainedNeighbors = true;

  for (;;) {
    const uint32_t now = millis();
    const uint32_t revision = broker.revision.load();
    bool reconnect = settings.outboxRevision != broker.retiredOutboxRevision.load();
    if (revision != configuration) {
      BrokerSettings updated;
      getBrokerSettings(index, updated);
      reconnect = reconnect || updated.outboxRevision != settings.outboxRevision ||
                  memcmp(&updated.config, &settings.config, offsetof(BrokerConfig, filter)) ||
                  updated.statusDisabled != settings.statusDisabled ||  // Will is set at CONNECT.
                  strcmp(updated.options.topic, settings.options.topic) ||
                  strcmp(updated.owner, settings.owner) || strcmp(updated.email, settings.email) ||
                  strcmp(updated.origin, settings.origin);
      settings = updated;
      enabled = endpoint(settings.config, target);
      configuration = revision;
      if (reconnect) broker.error.store(0);
      statusDue = true;
      nextNeighbors = esp_timer_get_time() / 1000 + 60000;
    }
    const uint32_t nextGeneration = routeGeneration.load();
    const bool moved = generation != nextGeneration;
    const bool ready = enabled && linkEnabled.load() && transport.load() != NoLink && clockReady.load() &&
                       static_cast<int64_t>(time(nullptr)) >= static_cast<int64_t>(EarliestTime);
    if (moved || reconnect || (ready && !previouslyReady)) {
      retryAt = now;
      delayMs = 2500;
    }
    previouslyReady = ready;
    Connection state = broker.connection.load();
    if (ready && !moved && !reconnect && state == Connecting && now - startedAt >= ConnectTimeoutMs &&
        broker.connection.compare_exchange_strong(state, Failed)) {
      state = Failed;
      broker.error.store(ESP_ERR_TIMEOUT);
      ++broker.failures;
      if (!broker.outageStart.load()) broker.outageStart.store(1 + esp_timer_get_time() / 1000000);
    }
    const uint64_t utc = time(nullptr);
    const bool renew = renewAt && state == Connected && utc >= renewAt;
    if (client && (!ready || moved || reconnect || renew || state == Failed)) {
      if (state != Failed) broker.connection.store(Idle);
      esp_mqtt_client_destroy(client);
      if (moved || reconnect || renew) broker.outageStart.store(0);
      client = nullptr;
      broker.connection.store(Idle);
      if (ready && !moved && !reconnect && !renew) {
        // A brief connection must not restart a tight handshake loop.
        if (connectedAt && esp_timer_get_time() / 1000 - connectedAt >= StableConnectionMs) delayMs = 2500;
        retryAt = now + delayMs + esp_random() % 900;
        delayMs = min<uint32_t>(delayMs * 2, 300000);
      } else {
        retryAt = now;
        delayMs = 2500;
      }
    }
    // Old ESP-MQTT outbox data is gone only after the worker destroys the client.
    if (!client) broker.retiredOutboxRevision.store(settings.outboxRevision);
    if (establish && (state != Connecting || !client)) {
      handshake.clear();
      establish = false;
    }
    if (!enabled && !client) {
      // Publish retirement while holding the same lock as configuration changes.
      portENTER_CRITICAL(&settingsLock);
      const bool retire = configuration == broker.revision.load();
      if (retire) {
        mbedtls_platform_zeroize(&settings, sizeof(settings));
        retiredSlots.fetch_or(1U << index);
      }
      portEXIT_CRITICAL(&settingsLock);
      if (retire) vTaskSuspend(nullptr);
      continue;
    }
    generation = nextGeneration;

    TickType_t wait = portMAX_DELAY;
    if (ready && !client) {
      if (reached(now, retryAt)) {
        if (!target.plaintext && heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) < MinTlsHeap) {
          broker.error.store(ESP_ERR_NO_MEM);
          retryAt = now + 15000;
        } else if (!target.plaintext && handshake.test_and_set()) {
          retryAt = now + 1000;
        } else {
          establish = !target.plaintext;
          statusDue = true;
          startedAt = now;
          connectedAt = 0;
          ++broker.attempts;
          client = connectBroker(broker, settings, target, renewAt);
          if (client) replaceRetainedNeighbors = true;
          if (!client) {
            ++broker.failures;
            broker.connection.store(Idle);
            if (establish) handshake.clear();
            establish = false;
            retryAt = now + delayMs + esp_random() % 900;
            delayMs = min<uint32_t>(delayMs * 2, 300000);
          }
        }
      }
      wait = client ? pdMS_TO_TICKS(ConnectTimeoutMs) : pdMS_TO_TICKS(retryAt - now);
    } else if (client && state == Connecting) {
      wait = pdMS_TO_TICKS(ConnectTimeoutMs - (now - startedAt));
    } else if (client && state == Connected) {
      if (!connectedAt) connectedAt = esp_timer_get_time() / 1000;
      const bool sendStatus = !settings.statusDisabled && (statusDue || reached(now, nextStatus));
      bool snapshotReady = false;
      if (sendStatus) {
        char topic[TopicSize];
        char json[StatusJsonSize];
        const int length = makeStatus(broker, settings, true, json, sizeof(json));
        snapshotReady = length > 0;
        const bool queued = configuration == broker.revision.load() && makeTopic(settings, target, "status", topic) &&
                            publish(client, topic, json, length, 1, target.retain);
        const uint32_t interval = settings.statusMinutes ? settings.statusMinutes * 60000U : StatusIntervalMs;
        nextStatus = now + (queued ? interval : 15000);
        statusDue = false;
      }

      if (wantsNeighbors(settings.config, settings.neighbors, settings.options.neighbors)) {
        const uint64_t monotonicNow = esp_timer_get_time() / 1000;
        const uint32_t request = neighborRequest.load();
        if (monotonicNow >= nextNeighbors || request != snapshotRequest) {
          const bool queued = neighborQueue.load() &&
                              (sendStatus ? snapshotReady : requestSnapshot(broker)) &&
                              configuration == broker.revision.load() &&
                              publishNeighbors(broker, client, settings, target, esp_timer_get_time() / 1000,
                                               replaceRetainedNeighbors);
          const uint64_t interval = (settings.neighborHours ? settings.neighborHours : 24) * 3600000ULL;
          nextNeighbors = monotonicNow + (queued ? interval : 60000);
          snapshotRequest = request;
        }
      }

      // Leave allowed captures queued for the replacement client.
      if (settings.outboxRevision != broker.outboxRevision.load()) continue;
      Capture event;
      portENTER_CRITICAL(&captureQueueLock);
      const bool captured = xQueueReceive(broker.queue, &event, 0) == pdTRUE;
      portEXIT_CRITICAL(&captureQueueLock);
      if (captured) {
        if (settings.captureRevision == broker.captureRevision.load()) {
          publishCapture(broker, client, event, settings, target);
        } else {
          ++broker.dropped;
        }
        taskYIELD();
        continue;
      }
      uint32_t waitMs = settings.statusDisabled ? UINT32_MAX : nextStatus - now;
      if (renewAt) waitMs = min<uint64_t>(waitMs, (renewAt - utc) * 1000);
      if (wantsNeighbors(settings.config, settings.neighbors, settings.options.neighbors)) {
        const uint64_t monotonicNow = esp_timer_get_time() / 1000;
        const uint64_t until = nextNeighbors > monotonicNow ? nextNeighbors - monotonicNow : 0;
        if (until < waitMs) waitMs = static_cast<uint32_t>(until);
      }
      // Without periodic status the next deadline can exceed the SDK's 32-bit tick conversion.
      if (waitMs != UINT32_MAX) wait = pdMS_TO_TICKS(min<uint32_t>(waitMs, 3600000U));
    }
    xSemaphoreTake(broker.wake, max<TickType_t>(wait, 1));
  }
}

}

/// Delete suspended workers and their queues after they signal retirement.
static void retireBrokers() {
  if (!retiredSlots.load(std::memory_order_relaxed)) return;
  const uint32_t retired = retiredSlots.exchange(0);
  for (size_t i = 0; i < BrokerCount; ++i) {
    if (!(retired & (1U << i))) continue;
    Broker& broker = brokers[i];
    vTaskDelete(broker.task);
    vQueueDelete(broker.queue);
    broker.task = nullptr;
    broker.queue = nullptr;
  }
}

static void startConfiguredBrokers();

void poll(const mesh::Dispatcher& mesh, uint16_t errors, RegionMap& regions, const NodePrefs& prefs) {
  retireBrokers();
  if (allocationDelay && reached(millis(), retryAllocationAt)) {
    startConfiguredBrokers();
    board.setInhibitSleep(active());
  }
  if (!snapshotRequests.load(std::memory_order_relaxed)) return;
  const uint32_t requests = snapshotRequests.exchange(0);
  NodeStatus status{};
  status.received = mesh.getNumRecvFlood() + mesh.getNumRecvDirect();
  status.sent = mesh.getNumSentFlood() + mesh.getNumSentDirect();
  status.txAirSecs = mesh.getTotalAirTime() / 1000;
  status.rxAirSecs = mesh.getReceiveAirTime() / 1000;
  status.errors = errors;
  status.noiseFloor = radio_driver.getNoiseFloor();
  status.receiveErrors = radio_driver.getPacketsRecvErrors();
  status.battery = board.getBattMilliVolts();
  portENTER_CRITICAL(&radioLock);
  radioStats = status;
  portEXIT_CRITICAL(&radioLock);
#ifdef OBSERVER_ONLY
  const bool repeating = false;
#else
  const bool repeating = !prefs.disable_fwd;
#endif
  reportRadio(repeating);
  if (captureNeighbors) {
    char scopes[sizeof(neighbors.scopes)]{};
    regions.exportNamesTo(scopes, sizeof(scopes), REGION_DENY_FLOOD);
    auto region = regions.getDefaultRegion();
    const char* name = region ? region->name : "*";
    if (*name == '#') ++name;
    portENTER_CRITICAL(&neighborLock);
    memcpy(neighbors.scopes, scopes, sizeof(scopes));
    strlcpy(neighbors.defaultScope, name, sizeof(neighbors.defaultScope));
    portEXIT_CRITICAL(&neighborLock);
  }
  for (size_t i = 0; i < BrokerCount; ++i) {
    if ((requests & (1U << i)) && brokers[i].task) xTaskNotifyGive(brokers[i].task);
  }
}

/// Create workers only for configured slots and wake the network task.
static void startConfiguredBrokers() {
  retireBrokers();
  activeSlots = 0;
  uint32_t configured = 0;
  captureNeighbors = false;
  for (size_t i = 0; i < BrokerCount; ++i) {
    Broker& broker = brokers[i];
    BrokerEndpoint target;
    if (!endpoint(runtime.brokers[i], target)) continue;
    if (!configured && !networkTask) {
      if (xTaskCreatePinnedToCore(runNetwork, "observer-link", 4096, nullptr, 1, &networkTask, 0) != pdPASS) {
        networkTask = nullptr;
      }
    }
    configured |= 1U << i;
    if (!networkTask) continue;
    if (!broker.task) {
      broker.error.store(0);
      broker.queue = xQueueCreate(QueueDepth, sizeof(Capture));
      TaskHandle_t task = nullptr;
      if (!broker.queue ||
          xTaskCreatePinnedToCore(runBroker, "mqtt-uplink", 10500, &broker, 1, &task, 0) != pdPASS) {
        if (broker.queue) vQueueDelete(broker.queue);
        broker.queue = nullptr;
        broker.error.store(ESP_ERR_NO_MEM);
        continue;
      }
      broker.task = task;
    }
    activeSlots |= 1U << i;
    captureNeighbors |= wantsNeighbors(runtime.brokers[i], runtime.options.neighbors, runtime.options.slots[i].neighbors);
  }
  portENTER_CRITICAL(&radioLock);
  configuredSlots = configured;
  portEXIT_CRITICAL(&radioLock);
  running = activeSlots != 0;
  if (captureNeighbors && !neighborQueue.load()) {
    neighborQueue.store(xQueueCreate(4, sizeof(Capture)));
  }
  linkEnabled.store(running);
  if (activeSlots != configured || (captureNeighbors && !neighborQueue.load())) {
    allocationDelay = allocationDelay ? min<uint32_t>(allocationDelay * 2, 60000) : 5000;
    retryAllocationAt = millis() + allocationDelay;
  } else {
    allocationDelay = 0;
  }
  if (networkTask) xTaskNotifyGive(networkTask);
}

void stop() {
  allocationDelay = 0;
  running = false;
  linkEnabled.store(false);
  setTransport(NoLink);
  if (networkTask) xTaskNotifyGive(networkTask);
}

bool start(const mesh::LocalIdentity& localIdentity, const char* name, bool repeater) {
  identity = localIdentity;
  if (!load(runtime, identity.pub_key, repeater ? TxAdvert : TxOff)) {
    Serial.println("MQTT settings rejected. Configure reporting for this identity before saving.");
  }
  mesh::Utils::toHex(deviceKey, identity.pub_key, PUB_KEY_SIZE);
  snprintf(origin, sizeof(origin), "%s", name);
  for (Broker& broker : brokers) broker.wake = xSemaphoreCreateBinaryStatic(&broker.wakeStorage);
  startConfiguredBrokers();
  return active();
}

bool active() {
  return running || allocationDelay;
}

void reportRadio(bool repeating) {
  char current[sizeof(radioDescription)]{};
  const auto& p = radio_driver.appliedProfile();
  snprintf(current, sizeof(current), "%.6f,%.1f,%u,%u", p.freq, p.bw, p.sf, p.cr);
  portENTER_CRITICAL(&radioLock);
  memcpy(radioDescription, current, sizeof(current));
  repeatEnabled = repeating;
  portEXIT_CRITICAL(&radioLock);
}

void capture(const uint8_t* raw, uint8_t length, float snr, float rssi, float score,
             bool transmitted) {
#ifdef OBSERVER_ONLY
  if (transmitted) return;
#endif
  if (!running || length < 2) return;
  const unsigned type = (raw[0] >> PH_TYPE_SHIFT) & PH_TYPE_MASK;

  Capture event{};
  event.receivedAt = esp_timer_get_time() / 1000;
  event.length = length;
  event.transmitted = transmitted;
  event.snr = snr;
  event.rssi = rssi;
  event.profile = radio_driver.completedProfile();
  event.score = transmitted ? score : radio_driver.receptionScore(snr, length);
  memcpy(event.bytes, raw, length);
  const bool selfAdvert = transmitted && type == PAYLOAD_TYPE_ADVERT && isSelfAdvert(event, identity.pub_key);
  if (captureNeighbors && !transmitted && type == PAYLOAD_TYPE_ADVERT) {
    const unsigned route = raw[0] & PH_ROUTE_MASK;
    const size_t path = route == ROUTE_TYPE_TRANSPORT_FLOOD || route == ROUTE_TYPE_TRANSPORT_DIRECT ? 5 : 1;
    const QueueHandle_t queue = neighborQueue.load();
    if (queue && length > path && !(raw[path] & 0x3f) && xQueueSend(queue, &event, 0) == pdTRUE) {
      xTaskNotifyGive(networkTask);
    }
  }
  for (size_t i = 0; i < BrokerCount; ++i) {
    Broker& broker = brokers[i];
    const auto& config = runtime.brokers[i];
    const auto& options = runtime.options.slots[i];
    const bool report = transmitted ? (config.tx == TxOn || (config.tx == TxAdvert && selfAdvert))
                                    : !options.rxDisabled;
    if (!(activeSlots & (1U << i)) || !(config.filter & (1U << type)) || !report ||
        (options.packetsDisabled && !config.raw)) continue;
    // Keep overflow eviction and replacement together while the worker drains the queue.
    portENTER_CRITICAL(&captureQueueLock);
    if (xQueueSend(broker.queue, &event, 0) != pdTRUE) {
      Capture oldest;
      if (xQueueReceive(broker.queue, &oldest, 0) == pdTRUE) ++broker.dropped;
      if (xQueueSend(broker.queue, &event, 0) != pdTRUE) ++broker.dropped;
    }
    portEXIT_CRITICAL(&captureQueueLock);
    xSemaphoreGive(broker.wake);
  }
}

/// Print one slot diagnostic without exposing broker credentials.
static void printBroker(size_t index) {
  const Broker& broker = brokers[index];
  const BrokerConfig& config = runtime.brokers[index];
  const char* states[] = {"waiting", "connecting", "connected", "retrying"};
  BrokerEndpoint target;
  const bool enabled = endpoint(config, target);
  const TaskHandle_t task = broker.task;
  const char* status = enabled ? (broker.queue ? states[broker.connection.load()] : "unavailable") : "off";
  Serial.printf("mqtt%u preset=%s state=%s attempts=%lu queued=%u published=%lu dropped=%lu error=%d stack_low=%u\n",
                static_cast<unsigned>(index + 1), config.preset[0] ? config.preset : "none", status,
                static_cast<unsigned long>(broker.attempts.load()),
                broker.queue ? uxQueueMessagesWaiting(broker.queue) : 0,
                static_cast<unsigned long>(broker.published.load()),
                static_cast<unsigned long>(broker.dropped.load()), broker.error.load(),
                task ? uxTaskGetStackHighWaterMark(task) : 0);
}

/// Keep changes pending until affected workers retire their old outboxes.
static bool capturePolicyPending() {
  for (const auto& broker : brokers) {
    if (broker.task && broker.retiredOutboxRevision.load() != broker.outboxRevision.load()) return true;
  }
  return false;
}

bool handleCommand(const char* command) {
  if (strcmp(command, "get mqtt.presets") == 0) {
    printPresets();
    return true;
  }
  if (strcmp(command, "mqtt discard") == 0) {
    if (settings) {
      mbedtls_platform_zeroize(settings, sizeof(*settings));
      delete settings;
      settings = nullptr;
    }
    Serial.println("Observer changes discarded");
    return true;
  }
  if (strcmp(command, "get mqtt.status") == 0 || strcmp(command, "get mqtt.stats") == 0) {
    const char* linkNames[] = {"down", "ethernet", "wifi"};
    Serial.printf("link=%s time=%s free_heap=%u min_heap=%u largest_internal=%u status=%s%s\n",
                  linkNames[transport.load()], clockReady.load() ? "synced" : "waiting",
                  ESP.getFreeHeap(), ESP.getMinFreeHeap(),
                  static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
                  runtime.statusDisabled ? "off" : "on", settings ? " unsaved" : "");
    if (capturePolicyPending()) Serial.println("Capture policy applying. Old outbox retirement pending.");
    if (allocationDelay) {
      Serial.printf("allocation=retrying link_worker=%s neighbors=%s\n", networkTask ? "ready" : "unavailable",
                    !captureNeighbors ? "off" : (neighborQueue.load() ? "ready" : "unavailable"));
    }
    for (size_t i = 0; i < BrokerCount; ++i) printBroker(i);
    return true;
  }
  if (strcmp(command, "get mqtt.neighbors") == 0) {
    const uint64_t now = esp_timer_get_time() / 1000;
    portENTER_CRITICAL(&neighborLock);
    expireNeighbors(neighbors, now);
    const unsigned count = neighbors.count;
    const bool truncated = neighbors.truncated;
    portEXIT_CRITICAL(&neighborLock);
    const char* state = !captureNeighbors ? "off" : (neighborQueue.load() ? "on" : "unavailable");
    Serial.printf("passive=%s neighbors=%u%s\n", state, count, truncated ? " truncated" : "");
    return true;
  }
  if (strcmp(command, "mqtt neighbors") == 0) {
    if (captureNeighbors && !neighborQueue.load()) {
      Serial.println("Neighbor snapshots unavailable. Retrying allocation.");
    } else if (captureNeighbors) {
      ++neighborRequest;
      wakeBrokers();
      Serial.println("Neighbor snapshot requested");
    } else {
      Serial.println("Neighbor snapshots disabled");
    }
    return true;
  }
  if (strncmp(command, "get mqtt", 8) == 0 && command[8] >= '1' &&
      command[8] <= '0' + BrokerCount && strcmp(command + 9, ".diag") == 0) {
    printBroker(command[8] - '1');
    return true;
  }
  if (strcmp(command, "mqtt save") == 0) {
    if (!settings) Serial.println("No pending observer settings");
    else if (!save(*settings)) Serial.println("Save failed. Check the selected brokers and regional settings.");
    else {
      bool changed[BrokerCount], discard[BrokerCount], retire[BrokerCount];
      const bool commonChanged = settings->options.neighbors != runtime.options.neighbors ||
                                 settings->options.neighborHours != runtime.options.neighborHours ||
                                 settings->statusDisabled != runtime.statusDisabled ||
                                 settings->options.statusMinutes != runtime.options.statusMinutes;
      const bool linkChanged = strcmp(settings->wifiSsid, runtime.wifiSsid) ||
                               strcmp(settings->wifiPassword, runtime.wifiPassword) || strcmp(settings->ntp, runtime.ntp);
      for (size_t i = 0; i < BrokerCount; ++i) {
        // Capture and configuration run on the mesh task. A worker may be draining in parallel.
        discard[i] = invalidatesCaptures(runtime, *settings, i);
        // An enqueue already in progress can finish after this save. Acknowledge
        // opt-out only after the worker has destroyed that slot's old outbox.
        retire[i] = discard[i] || disablesReports(runtime, *settings, i);
        changed[i] = retire[i] || commonChanged ||
                     settings->options.slots[i].neighbors != runtime.options.slots[i].neighbors;
        if (discard[i] && brokers[i].queue) {
          Capture pending;
          while (xQueueReceive(brokers[i].queue, &pending, 0) == pdTRUE) ++brokers[i].dropped;
        }
      }
      portENTER_CRITICAL(&settingsLock);
      runtime = *settings;
      for (size_t i = 0; i < BrokerCount; ++i) {
        if (discard[i]) ++brokers[i].captureRevision;
        if (retire[i]) ++brokers[i].outboxRevision;
        if (changed[i]) ++brokers[i].revision;
      }
      if (linkChanged) ++linkRevision;
      portEXIT_CRITICAL(&settingsLock);
      mbedtls_platform_zeroize(settings, sizeof(*settings));
      delete settings;
      settings = nullptr;
      startConfiguredBrokers();
      wakeBrokers();
      if (capturePolicyPending()) Serial.println("Saved. Capture policy applying. Check get mqtt.status.");
      else Serial.println(allocationDelay ? "Saved. Retrying unavailable observer resources." : "Saved and applied");
    }
    return true;
  }
  if (strncmp(command, "set mqtt", 8) != 0) return false;
  const char* field = command + 4;
  const char* value = strchr(field, ' ');
  const size_t len = value ? static_cast<size_t>(value - field) : strlen(field);
  char setting[32];
  if (len >= sizeof(setting)) {
    Serial.println("Unknown observer setting");
    return true;
  }
  memcpy(setting, field, len);
  setting[len] = 0;
  Config* draft = settings ? settings : new (std::nothrow) Config(runtime);
  if (draft && configure(*draft, setting, value ? value + 1 : "")) {
    settings = draft;
    Serial.println("OK");
  } else {
    if (draft && !settings) {
      mbedtls_platform_zeroize(draft, sizeof(*draft));
      delete draft;
    }
    Serial.println("Invalid observer setting or value");
  }
  return true;
}

}
