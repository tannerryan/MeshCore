#include "Dispatcher.h"
#ifdef WITH_MQTT_OBSERVER
#include <helpers/observer/Observer.h>
#endif

#if MESH_PACKET_LOGGING
  #include <Arduino.h>
#endif

#include <math.h>

namespace mesh {

#define MAX_RX_DELAY_MILLIS        32000  // 32 seconds
#define MIN_TX_BUDGET_RESERVE_MS   100    // min budget (ms) required before allowing next TX
#define MIN_TX_BUDGET_AIRTIME_DIV  2      // require at least 1/N of estimated airtime as budget before TX

#ifndef NOISE_FLOOR_CALIB_INTERVAL
  #define NOISE_FLOOR_CALIB_INTERVAL   2000     // 2 seconds
#endif

void Radio::setTxAllowed(bool enabled) {
#ifdef OBSERVER_ONLY
  enabled = false;
#endif
  if (permitted == enabled) return;
  permitted = enabled;
  if (dispatcher) dispatcher->permissionChanged();
}

void Dispatcher::permissionChanged() {
  // Leave a frame already on air to complete normally.
  while (_mgr->getOutboundTotal()) releasePacket(_mgr->removeOutboundByIdx(_mgr->getOutboundTotal() - 1));
  // Bridge frames may also have queued while transmission was disabled.
  _mgr->inhibitDelayedReplies();
  cad_busy = false;
  onTxPermissionChanged();
}

void Dispatcher::begin() {
  _radio->dispatcher = this;
  n_sent_flood = n_sent_direct = 0;
  n_recv_flood = n_recv_direct = 0;
  _err_flags = 0;
  radio_nonrx_start = _ms->getMillis();

  duty_cycle_window_ms = getDutyCycleWindowMs();
  float duty_cycle = 1.0f / (1.0f + getAirtimeBudgetFactor());
  tx_budget_ms = (unsigned long)(duty_cycle_window_ms * duty_cycle);
  last_budget_update = _ms->getMillis();

  _radio->begin();
  prev_isrecv_mode = _radio->isInRecvMode();
}

float Dispatcher::getAirtimeBudgetFactor() const {
  return 1.0;
}

void Dispatcher::updateTxBudget() {
  unsigned long now = _ms->getMillis();
  unsigned long elapsed = now - last_budget_update;
  if (elapsed == 0) return;

  float duty_cycle = 1.0f / (1.0f + getAirtimeBudgetFactor());
  unsigned long max_budget = (unsigned long)(getDutyCycleWindowMs() * duty_cycle);
  unsigned long refill = (unsigned long)(elapsed * duty_cycle);
  
  if (refill > 0) {
    tx_budget_ms += refill;
    if (tx_budget_ms > max_budget) {
      tx_budget_ms = max_budget;
    }
    last_budget_update = now;
  }
}

int Dispatcher::calcRxDelay(float score, uint32_t air_time) const {
  return (int) ((pow(10, 0.85f - score) - 1.0) * air_time);
}

uint32_t Dispatcher::getCADFailRetryDelay() const {
  return 200;
}
uint32_t Dispatcher::getCADFailMaxDuration() const {
  return 4000;   // 4 seconds
}

uint32_t Dispatcher::maxSleepMillis(uint32_t limit) const {
  if (outbound || _mgr->getOutboundTotal() || _mgr->hasInbound() ||
      !_radio->isInRecvMode() || _radio->hasPendingReceive()) return 0;

  const uint32_t now = _ms->getMillis();
  if (getAGCResetInterval() > 0) {
    if (!next_agc_reset_time) return 0;
    capSleep(limit, now, next_agc_reset_time);
  }
  if (_radio->channelSettingsPending(getCADEnabled(), getInterferenceThreshold())) {
    capSleep(limit, now, next_floor_calib_time);
  }
  return limit;
}

void Dispatcher::loop() {
  if (millisHasNowPassed(next_floor_calib_time)) {
    _radio->triggerNoiseFloorCalibrate(getInterferenceThreshold());
    _radio->setCADEnabled(getCADEnabled());
    next_floor_calib_time = futureMillis(NOISE_FLOOR_CALIB_INTERVAL);
  }
  _radio->loop();

  // check for radio 'stuck' in mode other than Rx
  bool is_recv = _radio->isInRecvMode();
  if (is_recv != prev_isrecv_mode) {
    prev_isrecv_mode = is_recv;
    if (!is_recv) {
      radio_nonrx_start = _ms->getMillis();
    }
  }
  if (!is_recv && _ms->getMillis() - radio_nonrx_start > 8000) {   // radio has not been in Rx mode for 8 seconds!
    _err_flags |= ERR_EVENT_STARTRX_TIMEOUT;
  }

  if (outbound) {  // waiting for outbound send to be completed
    if (_radio->isSendComplete()) {
      const uint32_t t = _ms->getMillis() - outbound_start;
      total_air_time += t;

      updateTxBudget();

      if (t > tx_budget_ms) {
        tx_budget_ms = 0;
      } else {
        tx_budget_ms -= t;
      }

      if (tx_budget_ms < MIN_TX_BUDGET_RESERVE_MS) {
        float duty_cycle = 1.0f / (1.0f + getAirtimeBudgetFactor());
        unsigned long needed = MIN_TX_BUDGET_RESERVE_MS - tx_budget_ms;
        next_tx_time = futureMillis((unsigned long)(needed / duty_cycle));
      } else {
        next_tx_time = _ms->getMillis();
      }
      tx_waiting = true;

      _radio->onSendFinished();
      logTx(outbound, outbound->getRawLength());
#ifdef WITH_MQTT_OBSERVER
      if (observer::active()) {
        uint8_t raw[MAX_TRANS_UNIT];
        const uint8_t length = outbound->writeTo(raw);
        observer::capture(raw, length, 0, 0, 0, true);
      }
#endif
      if (outbound->isRouteFlood()) {
        n_sent_flood++;
      } else {
        n_sent_direct++;
      }
      releasePacket(outbound);  // return to pool
      outbound = NULL;
    } else if (millisHasNowPassed(outbound_expiry)) {
      MESH_DEBUG_PRINTLN("%s Dispatcher::loop(): WARNING: outbound packed send timed out!", getLogDateTime());

      _radio->onSendFinished();
      logTxFail(outbound, 2 + outbound->getPathByteLen() + outbound->payload_len);

      releasePacket(outbound);  // return to pool
      outbound = NULL;
    } else {
      return;  // can't do any more radio activity until send is complete or timed out
    }

    // going back into receive mode now...
    next_agc_reset_time = futureMillis(getAGCResetInterval());
  }

  const int agcInterval = getAGCResetInterval();
  if (agcInterval <= 0) next_agc_reset_time = 0;
  else if (!next_agc_reset_time || millisHasNowPassed(next_agc_reset_time)) {
    _radio->resetAGC();
    next_agc_reset_time = futureMillis(agcInterval);
  }

  // check inbound (delayed) queue
  {
    Packet* pkt = _mgr->getNextInbound(_ms->getMillis());
    if (pkt) {
      processRecvPacket(pkt);
    }
  }
  checkRecv();
#ifndef OBSERVER_ONLY
  checkSend();
#endif
}

bool Dispatcher::tryParsePacket(Packet* pkt, const uint8_t* raw, int len) {
  return len > 0 && pkt->readFromRadio(raw, static_cast<size_t>(len));
}

void Dispatcher::checkRecv() {
  uint8_t raw[MAX_TRANS_UNIT];
  const int len = _radio->recvRaw(raw, sizeof(raw));
  if (len <= 0 || len > static_cast<int>(sizeof(raw))) return;

  const float snr = _radio->getLastSNR();
  const bool raw_output = wantsRawRx();
  bool needs_rssi = raw_output;
#if MESH_PACKET_LOGGING
  needs_rssi = true;
#endif
#ifdef WITH_MQTT_OBSERVER
  const bool observing = observer::active();
  needs_rssi = needs_rssi || observing;
#endif
  const float rssi = needs_rssi ? _radio->getLastRSSI() : 0;
  if (raw_output) logRxRaw(snr, rssi, raw, len);

  Packet* pkt = _mgr->allocNew();
  if (!pkt) {
    MESH_DEBUG_PRINTLN("%s Dispatcher::checkRecv(): no unused packets available", getLogDateTime());
    return;
  }
  if (!tryParsePacket(pkt, raw, len)) {
    _mgr->free(pkt);
    return;
  }

  pkt->_snr = snr * 4.0f;
  pkt->_localOnly = _radio->rxLocalOnly || !_radio->txAllowed();
  const float score = _radio->packetScore(snr, len);
  const uint32_t air_time = _radio->receivedAirtime(len);
  rx_air_time += air_time;
  if (pkt->isRouteFlood()) ++n_recv_flood;
  else ++n_recv_direct;
#ifdef WITH_MQTT_OBSERVER
  if (observing) observer::capture(raw, len, snr, rssi, score, false);
#endif

#if OBSERVER_ONLY
  _mgr->free(pkt);
#else
  #if MESH_PACKET_LOGGING
  Serial.print(getLogDateTime());
  Serial.printf(": RX, len=%d (type=%d, route=%s, payload_len=%d) SNR=%d RSSI=%d score=%d time=%d",
          pkt->getRawLength(), pkt->getPayloadType(), pkt->isRouteDirect() ? "D" : "F", pkt->payload_len,
          (int)pkt->getSNR(), (int)rssi, (int)(score*1000), air_time);

  static uint8_t packet_hash[MAX_HASH_SIZE];
  pkt->calculatePacketHash(packet_hash);
  Serial.print(" hash=");
  mesh::Utils::printHex(Serial, packet_hash, MAX_HASH_SIZE);

  if (pkt->payload_len >= 2 && (pkt->getPayloadType() == PAYLOAD_TYPE_PATH || pkt->getPayloadType() == PAYLOAD_TYPE_REQ
      || pkt->getPayloadType() == PAYLOAD_TYPE_RESPONSE || pkt->getPayloadType() == PAYLOAD_TYPE_TXT_MSG)) {
    Serial.printf(" [%02X -> %02X]\n", (uint32_t)pkt->payload[1], (uint32_t)pkt->payload[0]);
  } else {
    Serial.printf("\n");
  }
  #endif
  _radio->handlingLocalRx = pkt->_localOnly;
  logRx(pkt, pkt->getRawLength(), score);   // hook for custom logging

  _radio->handlingLocalRx = false;
  if (!pkt->_localOnly && pkt->isRouteFlood()) {
    int _delay = calcRxDelay(score, air_time);
    if (_delay < 50) {
      MESH_DEBUG_PRINTLN("%s Dispatcher::checkRecv(), score delay below threshold (%d)", getLogDateTime(), _delay);
      processRecvPacket(pkt);   // is below the score delay threshold, so process immediately
    } else {
      MESH_DEBUG_PRINTLN("%s Dispatcher::checkRecv(), score delay is: %d millis", getLogDateTime(), _delay);
      if (_delay > MAX_RX_DELAY_MILLIS) {
        _delay = MAX_RX_DELAY_MILLIS;
      }
      _mgr->queueInbound(pkt, futureMillis(_delay)); // add to delayed inbound queue
    }
  } else {
    processRecvPacket(pkt);
  }
#endif
}

void Dispatcher::processRecvPacket(Packet* pkt) {
  _radio->handlingLocalRx = pkt->_localOnly;
  DispatcherAction action = onRecvPacket(pkt);
  _radio->handlingLocalRx = false;
  if (action == ACTION_RELEASE || (action != ACTION_MANUAL_HOLD && (pkt->_localOnly || !_radio->txAllowed()))) {
    _mgr->free(pkt);
  } else if (action == ACTION_MANUAL_HOLD) {
    // sub-class is wanting to manually hold Packet instance, and call releasePacket() at appropriate time
  } else {   // ACTION_RETRANSMIT*
    uint8_t priority = (action >> 24) - 1;
    uint32_t _delay = action & 0xFFFFFF;

    _mgr->queueOutbound(pkt, priority, futureMillis(_delay));
  }
}

void Dispatcher::checkSend() {
  if (!_radio->txAllowed() || _mgr->getOutboundCount(_ms->getMillis()) == 0) {
    // Expire a scheduled holdoff even while the outbound queue is empty.
    if (tx_waiting && millisHasNowPassed(next_tx_time)) tx_waiting = false;
    return;
  }
  
  if (estimateFailed && tx_waiting && !millisHasNowPassed(next_tx_time)) return;
  updateTxBudget();

  uint32_t est_airtime = _radio->getEstAirtimeFor(MAX_TRANS_UNIT);
  estimateFailed = !est_airtime;
  if (estimateFailed) {
    if (!tx_waiting || millisHasNowPassed(next_tx_time)) {
      next_tx_time = futureMillis(100);
      tx_waiting = true;
    }
    return;
  }
  if (tx_budget_ms < est_airtime / MIN_TX_BUDGET_AIRTIME_DIV) {
    float duty_cycle = 1.0f / (1.0f + getAirtimeBudgetFactor());
    unsigned long needed = est_airtime / MIN_TX_BUDGET_AIRTIME_DIV - tx_budget_ms;
    next_tx_time = futureMillis((unsigned long)(needed / duty_cycle));
    tx_waiting = true;
    return;
  }
  
  if (tx_waiting && !millisHasNowPassed(next_tx_time)) return;
  tx_waiting = false;
  if (_radio->isReceiving()) {
    if (!cad_busy) {
      cad_busy = true;
      cad_busy_start = _ms->getMillis();   // record when CAD busy state started
    }

    if (_ms->getMillis() - cad_busy_start > getCADFailMaxDuration()) {
      _err_flags |= ERR_EVENT_CAD_TIMEOUT;

      MESH_DEBUG_PRINTLN("%s Dispatcher::checkSend(): CAD busy max duration reached!", getLogDateTime());
      // channel activity has gone on too long... (Radio might be in a bad state)
      // force the pending transmit below...
    } else {
      next_tx_time = futureMillis(getCADFailRetryDelay());
      tx_waiting = true;
      return;
    }
  }
  cad_busy = false;  // reset busy state

  uint8_t outbound_priority = 0;
  outbound = _mgr->getNextOutbound(_ms->getMillis(), &outbound_priority);
  if (outbound) {
    int len = 0;
    uint8_t raw[MAX_TRANS_UNIT];

    raw[len++] = outbound->header;
    if (outbound->hasTransportCodes()) {
      memcpy(&raw[len], &outbound->transport_codes[0], 2); len += 2;
      memcpy(&raw[len], &outbound->transport_codes[1], 2); len += 2;
    }
    raw[len++] = outbound->path_len;
    len += Packet::writePath(&raw[len], outbound->path, outbound->path_len);

    if (len + outbound->payload_len > MAX_TRANS_UNIT) {
      MESH_DEBUG_PRINTLN("%s Dispatcher::checkSend(): FATAL: Invalid packet queued... too long, len=%d", getLogDateTime(), len + outbound->payload_len);
      _mgr->free(outbound);
      outbound = NULL;
    } else {
      memcpy(&raw[len], outbound->payload, outbound->payload_len); len += outbound->payload_len;

      const uint32_t estimate = _radio->getEstAirtimeFor(len);
      const uint32_t max_airtime = (estimate ? estimate : est_airtime) * 3 / 2;
      outbound_start = _ms->getMillis();
      bool success = _radio->startSendRaw(raw, len);
      if (!success) {
        if (_radio->txAllowed() && _radio->hasPendingReceive()) {
          _mgr->queueOutbound(outbound, outbound_priority, futureMillis(getCADFailRetryDelay()));
          outbound = NULL;
          return;
        }
        MESH_DEBUG_PRINTLN("%s Dispatcher::loop(): ERROR: send start failed!", getLogDateTime());

        logTxFail(outbound, outbound->getRawLength());
  
        releasePacket(outbound);  // return to pool
        outbound = NULL;
        return;
      }
      outbound_expiry = futureMillis(max_airtime);

    #if MESH_PACKET_LOGGING
      Serial.print(getLogDateTime());
      Serial.printf(": TX, len=%d (type=%d, route=%s, payload_len=%d)", 
            len, outbound->getPayloadType(), outbound->isRouteDirect() ? "D" : "F", outbound->payload_len);
      if (outbound->getPayloadType() == PAYLOAD_TYPE_PATH || outbound->getPayloadType() == PAYLOAD_TYPE_REQ
        || outbound->getPayloadType() == PAYLOAD_TYPE_RESPONSE || outbound->getPayloadType() == PAYLOAD_TYPE_TXT_MSG) {
        Serial.printf(" [%02X -> %02X]\n", (uint32_t)outbound->payload[1], (uint32_t)outbound->payload[0]);
      } else {
        Serial.printf("\n");
      }
    #endif
    }
  }
}

Packet* Dispatcher::obtainNewPacket() {
  auto pkt = _mgr->allocNew();  // Packet fields can retain values from the previous use.
  if (pkt == NULL) {
    _err_flags |= ERR_EVENT_FULL;
  } else {
    pkt->payload_len = pkt->path_len = 0;
    pkt->_snr = 0;
  }
  return pkt;
}

void Dispatcher::releasePacket(Packet* packet) {
  _mgr->free(packet);
}

void Dispatcher::sendPacket(Packet* packet, uint8_t priority, uint32_t delay_millis) {
  if (!_radio->txAllowed()) {
    _mgr->free(packet);
    return;
  }
  if (!Packet::isValidPathLen(packet->path_len) || packet->payload_len > MAX_PACKET_PAYLOAD) {
    MESH_DEBUG_PRINTLN("%s Dispatcher::sendPacket(): ERROR: invalid packet... path_len=%d, payload_len=%d", getLogDateTime(), (uint32_t) packet->path_len, (uint32_t) packet->payload_len);
    _mgr->free(packet);
  } else {
    _mgr->queueOutbound(packet, priority, futureMillis(delay_millis));
  }
}

// Utility function -- handles the case where millis() wraps around back to zero
//   2's complement arithmetic will handle any unsigned subtraction up to HALF the word size (32-bits in this case)
bool Dispatcher::millisHasNowPassed(unsigned long timestamp) const {
  return static_cast<int32_t>(_ms->getMillis() - timestamp) > 0;
}

unsigned long Dispatcher::futureMillis(int millis_from_now) const {
  return _ms->getMillis() + millis_from_now;
}

}
