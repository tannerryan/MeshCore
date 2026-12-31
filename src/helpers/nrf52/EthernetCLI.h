#pragma once

#ifdef ETHERNET_ENABLED
#include <Arduino.h>
#include <SPI.h>
#include "EthernetListener.h"
#include <helpers/LocalListener.h>
#include <atomic>
#include <helpers/SerialCommandReader.h>
#include <helpers/nrf52/EthernetMac.h>

#ifndef ETHERNET_TCP_PORT
#define ETHERNET_TCP_PORT 23
#endif

#ifndef ETHERNET_CLI_BANNER
#define ETHERNET_CLI_BANNER "MeshCore CLI"
#endif

namespace {
constexpr uint32_t EthernetRetryIntervalMs = 30000;
constexpr uint32_t EthernetCheckIntervalMs = 1000;
constexpr uint32_t EthernetAuthTimeoutMs = 15000;
constexpr size_t EthernetTextSize = 160;

/// Tag queued command or reply text with the console session that owns it.
struct EthernetMessage {
  uint32_t session;
  char text[EthernetTextSize];
  bool lineLost;
};

std::atomic<bool> ethernetEnabled{false};
std::atomic<uint32_t> ethernetAddress{0};
std::atomic<uint32_t> ethernetSession{0};
QueueHandle_t ethernetCommands;
QueueHandle_t ethernetReplies;
TaskHandle_t ethernetWorker;
uint32_t ethernetReplySession;
char ethernetAdminPassword[16];
uint32_t ethernetPasswordGeneration;
SPIClass ethernetSpi(NRF_SPIM1, 29, 3, 30);

/// Update the console password and invalidate the current session if it changes.
void ethernet_set_password(const char* password) {
  taskENTER_CRITICAL();
  if (strncmp(ethernetAdminPassword, password, sizeof(ethernetAdminPassword) - 1) != 0) {
    strncpy(ethernetAdminPassword, password, sizeof(ethernetAdminPassword) - 1);
    ++ethernetPasswordGeneration;
    ethernetSession.store(0);
  }
  taskEXIT_CRITICAL();
}

/// Set the runtime console state and invalidate earlier sessions.
void ethernet_enable(bool on) {
  taskENTER_CRITICAL();
  ethernetEnabled.store(on);
  ++ethernetPasswordGeneration;
  ethernetSession.store(0);
  taskEXIT_CRITICAL();
  if (on && ethernetWorker) xTaskNotifyGive(ethernetWorker);
}

/// Handle local console queries and persist listener changes for the selected role.
bool ethernet_local(const char* command, char* reply, const char* role) {
  if (!strcmp(command, "get eth.console")) {
    strcpy(reply, ethernetEnabled.load() ? "> on" : "> off");
    return true;
  }
  if (strcmp(command, "set eth.console on") && strcmp(command, "set eth.console off")) return false;
  const bool on = !strcmp(command, "set eth.console on");
  ethernet_enable(false);
  const bool saved = LocalListener("/admin", role).set(&InternalFS, on);
  if (saved && on && ethernetCommands && ethernetReplies) ethernet_enable(true);
  if (!saved) strcpy(reply, "Error: console off locally, save failed. Check after reboot");
  else if (on && (!ethernetCommands || !ethernetReplies)) {
    strcpy(reply, "Error: console saved, task unavailable. Reboot to retry");
  }
  else strcpy(reply, "OK");
  return true;
}

/// Maintain DHCP, accept a console client and exchange commands and replies with the mesh loop.
void ethernet_task(void*) {
  // Leave W5100S reset deasserted. The board's early setup maintains PoE slot power.
  pinMode(21, OUTPUT);
  digitalWrite(21, HIGH);
  ethernetSpi.begin();
  Ethernet.init(ethernetSpi, 26);
  uint8_t mac[6];
  generateEthernetMac(mac);

  EthernetServer server(ETHERNET_TCP_PORT);
  uint32_t session = 0;
  for (;;) {
    if (Ethernet.begin(mac, 10000, 2000) == 0) {
      vTaskDelay(pdMS_TO_TICKS(EthernetRetryIntervalMs));
      continue;
    }

    ethernetAddress.store(static_cast<uint32_t>(Ethernet.localIP()));
    bool listening = false;
    EthernetClient client;
    SerialCommandReader reader;
    EthernetMessage command{};
    static bool lineLost;  // Written only by the Ethernet task.
    bool authenticated = false;
    uint32_t acceptedPasswordGeneration = 0;
    uint32_t lastCheck = millis();
    uint32_t acceptedAt = lastCheck;
    for (;;) {
      const uint32_t now = millis();
      if (now - lastCheck >= EthernetCheckIntervalMs) {
        lastCheck = now;
        const int lease = Ethernet.maintain();
        if (Ethernet.linkStatus() == LinkOFF || lease == 1 || lease == 3) break;
        ethernetAddress.store(static_cast<uint32_t>(Ethernet.localIP()));
      }

      if (!ethernetEnabled.load()) {
        if (client) client.stop();
        if (listening) closeEthernetPort(ETHERNET_TCP_PORT);
        listening = false;
        const uint32_t elapsed = millis() - lastCheck;
        if (elapsed < EthernetCheckIntervalMs) {
          ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(EthernetCheckIntervalMs - elapsed));
        }
        continue;
      }
      listening = true;
      taskENTER_CRITICAL();
      const uint32_t passwordGeneration = ethernetPasswordGeneration;
      const bool passwordSet = ethernetAdminPassword[0] != 0;
      taskEXIT_CRITICAL();

      if (client && (passwordGeneration != acceptedPasswordGeneration ||
                     (!authenticated && now - acceptedAt >= EthernetAuthTimeoutMs))) {
        client.stop();
      }
      if (!client || !client.connected()) {
        ethernetSession.store(0);
        if (client) client.stop();
        client = server.accept();
        if (client) {
          if (++session == 0) ++session;
          reader = SerialCommandReader{};
          command = EthernetMessage{};
          lineLost = false;
          authenticated = false;
          acceptedAt = now;
          acceptedPasswordGeneration = passwordGeneration;
          if (passwordSet) client.println(ETHERNET_CLI_BANNER " | auth <password>");
          else client.stop();
        }
      }

      EthernetMessage reply;
      if (xQueueReceive(ethernetReplies, &reply, 0) == pdTRUE &&
          client && authenticated && reply.session == ethernetSession.load()) {
        client.println(reply.text);
      }

      if (client && reader.read(client, command.text, authenticated, [] { lineLost = true; })) {
        if (!authenticated) {
          taskENTER_CRITICAL();
          authenticated = ethernetEnabled.load() && acceptedPasswordGeneration == ethernetPasswordGeneration &&
                          ethernetAdminPassword[0] && strncmp(command.text, "auth ", 5) == 0 &&
                          strcmp(command.text + 5, ethernetAdminPassword) == 0;
          if (authenticated) ethernetSession.store(session);
          taskEXIT_CRITICAL();
          memset(command.text, 0, sizeof(command.text));
          if (authenticated) {
            client.println("OK");
          } else {
            client.stop();
          }
        } else {
          command.session = session;
          command.lineLost = lineLost;
          lineLost = xQueueSend(ethernetCommands, &command, 0) != pdTRUE;
          if (lineLost) client.println("Busy");
        }
      }

      vTaskDelay(pdMS_TO_TICKS(25));
    }
    client.stop();
    if (listening) closeEthernetPort(ETHERNET_TCP_PORT);
    ethernetSession.store(0);
    ethernetAddress.store(0);
    vTaskDelay(pdMS_TO_TICKS(EthernetRetryIntervalMs));
  }
}

/// Load the role listener setting and allocate the console queues and network task.
void ethernet_start_task(const char* password, const char* role) {
  ethernet_enable(LocalListener("/admin", role).enabled(&InternalFS));
  ethernet_set_password(password);
  ethernetCommands = xQueueCreate(2, sizeof(EthernetMessage));
  ethernetReplies = xQueueCreate(2, sizeof(EthernetMessage));
  if (ethernetCommands && ethernetReplies &&
      xTaskCreate(ethernet_task, "eth_cli", 1024, nullptr, 1, &ethernetWorker) == pdPASS) return;

  if (ethernetCommands) vQueueDelete(ethernetCommands);
  if (ethernetReplies) vQueueDelete(ethernetReplies);
  ethernetCommands = nullptr;
  ethernetReplies = nullptr;
  ethernet_enable(false);
  Serial.println("Ethernet CLI task allocation failed");
}

/// Handle eth.status using the last reported IPv4 address and configured port.
bool ethernet_handle_command(const char* command, char* reply) {
  if (strcmp(command, "eth.status") != 0) return false;
  const uint32_t address = ethernetAddress.load();
  if (address) {
    const IPAddress ip(address);
    snprintf(reply, 160, "ETH: %u.%u.%u.%u:%u", ip[0], ip[1], ip[2], ip[3], ETHERNET_TCP_PORT);
  } else {
    strcpy(reply, "ETH: not connected");
  }
  return true;
}

/// Copy one command from the current session if it fits the destination, including the terminator.
template<class Mesh>
bool ethernet_read_line(char* text, size_t capacity, Mesh& mesh) {
  const uint32_t session = ethernetEnabled.load() ? ethernetSession.load() : 0;
  mesh.checkRegionsSession(session);
  if (!ethernetCommands) return false;
  EthernetMessage command;
  if (xQueueReceive(ethernetCommands, &command, 0) != pdTRUE) return false;
  if (!session || command.session != session || session != ethernetSession.load()) return false;
  const size_t length = strlen(command.text);
  if (command.lineLost || length >= capacity) mesh.invalidateRegionsLoad(session);
  if (length >= capacity) return false;
  memcpy(text, command.text, length + 1);
  ethernetReplySession = command.session;
  return true;
}

/// Queue a nonempty reply for the session that supplied the command without blocking.
void ethernet_send_reply(const char* text) {
  if (!ethernetReplies || !text[0]) return;
  EthernetMessage reply{};
  reply.session = ethernetReplySession;
  snprintf(reply.text, sizeof(reply.text), "%s", text);
  xQueueSend(ethernetReplies, &reply, 0);
}

}
#endif
