#pragma once

#include "Mesh.h"
#include <helpers/MonotonicMillis.h>

/// Format CLI statistics as JSON in a caller-supplied reply buffer.
class StatsFormatHelper {
public:
  /// Write battery millivolts, uptime in seconds, error flags and the outbound queue length.
  static void formatCoreStats(char* reply, 
                             mesh::MainBoard& board, 
                             uint16_t err_flags,
                             mesh::PacketManager* mgr) {
    sprintf(reply, 
      "{\"battery_mv\":%u,\"uptime_secs\":%lu,\"errors\":%u,\"queue_len\":%u}",
      board.getBattMilliVolts(),
      static_cast<unsigned long>(arduinoUptimeMillis() / 1000),
      err_flags,
      mgr->getOutboundTotal()
    );
  }

  /// Write signal measurements and convert transmit and receive airtime to whole seconds.
  template<typename RadioDriverType>
  static void formatRadioStats(char* reply,
                              mesh::Radio* radio,
                              RadioDriverType& driver,
                              uint64_t total_air_time_ms,
                              uint64_t total_rx_air_time_ms) {
    sprintf(reply, 
      "{\"noise_floor\":%d,\"last_rssi\":%d,\"last_snr\":%.2f,\"tx_air_secs\":%u,\"rx_air_secs\":%u}",
      (int16_t)radio->getNoiseFloor(),
      (int16_t)driver.getLastRSSI(),
      driver.getLastSNR(),
      static_cast<unsigned>(total_air_time_ms / 1000),
      static_cast<unsigned>(total_rx_air_time_ms / 1000)
    );
  }

  /// Write radio packet totals, route counters and receive errors.
  template<typename RadioDriverType>
  static void formatPacketStats(char* reply,
                               RadioDriverType& driver,
                               uint32_t n_sent_flood,
                               uint32_t n_sent_direct,
                               uint32_t n_recv_flood,
                               uint32_t n_recv_direct) {
    sprintf(reply, 
      "{\"recv\":%u,\"sent\":%u,\"flood_tx\":%u,\"direct_tx\":%u,\"flood_rx\":%u,\"direct_rx\":%u,\"recv_errors\":%u}",
      driver.getPacketsRecv(),
      driver.getPacketsSent(),
      n_sent_flood,
      n_sent_direct,
      n_recv_flood,
      n_recv_direct,
      driver.getPacketsRecvErrors()
    );
  }
};
