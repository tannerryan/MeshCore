#include "Dispatcher.h"
#ifdef WITH_MQTT_OBSERVER
#include <helpers/observer/Observer.h>
#endif

#if MESH_PACKET_LOGGING || defined(ARDUINO)
  #include <Arduino.h>
#endif

#include <math.h>

namespace mesh {

#define MAX_RX_DELAY_MILLIS        32000  // 32 seconds
#define MIN_TX_BUDGET_RESERVE_MS   100    // min budget (ms) required before allowing next TX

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
  onTxPermissionChanged();
  while (_mgr->getOutboundTotal()) releasePacket(_mgr->removeOutboundByIdx(_mgr->getOutboundTotal() - 1));
  // Bridge frames may also have queued while transmission was disabled.
  _mgr->inhibitDelayedReplies();
  cad_busy = false;
}

void Dispatcher::begin() {
  _radio->dispatcher = this;
  n_sent_flood = n_sent_direct = 0;
  n_recv_flood = n_recv_direct = 0;
  _err_flags = 0;
  if (!_mgr->getFreeCount()) {
    _err_flags |= ERR_EVENT_FULL;
#if defined(ARDUINO) && !defined(ENABLE_USB_INTERFACE)
    Serial.println("No packet buffers available at startup");
#endif
  }

  budget_factor = getAirtimeBudgetFactor();
  tx_budget_ms = maxTxBudget();
  tx_budget_carry = 0;
  last_budget_update = _ms->getMillis();

  _radio->begin();
  // Start timing a missing receiver on first service, after board setup.
  prev_isrecv_mode = true;
}

float Dispatcher::getAirtimeBudgetFactor() const {
  return 1.0;
}

unsigned long Dispatcher::maxTxBudget() const {
  return static_cast<unsigned long>(getDutyCycleWindowMs() * (1.0f / (1.0f + budget_factor)));
}

void Dispatcher::updateTxBudget() {
  const uint32_t now = _ms->getMillis();
  const uint32_t elapsed = now - last_budget_update;
  last_budget_update = now;

  const float duty_cycle = 1.0f / (1.0f + budget_factor);
  const auto max_budget = maxTxBudget();
  const float refill = elapsed * duty_cycle + tx_budget_carry;
  if (tx_budget_ms >= max_budget || refill >= max_budget - tx_budget_ms) {
    tx_budget_ms = max_budget;
    tx_budget_carry = 0;
  } else {
    const auto whole_ms = static_cast<unsigned long>(refill);
    tx_budget_ms += whole_ms;
    tx_budget_carry = refill - whole_ms;
  }
}

void Dispatcher::accountTxAirtime(uint32_t airtime) {
  total_air_time += airtime;
  updateTxBudget();
  if (airtime > tx_budget_ms) {
    tx_budget_ms = 0;
    tx_budget_carry = 0;
  } else {
    tx_budget_ms -= airtime;
  }

  scheduleTxReserve();
}

void Dispatcher::scheduleTxReserve() {
  waitingForReserve = tx_budget_ms < MIN_TX_BUDGET_RESERVE_MS;
  if (waitingForReserve) {
    const float duty_cycle = 1.0f / (1.0f + budget_factor);
    const unsigned long needed = MIN_TX_BUDGET_RESERVE_MS - tx_budget_ms;
    next_tx_time = futureMillis(static_cast<unsigned long>(needed / duty_cycle));
  } else {
    next_tx_time = _ms->getMillis();
  }
  tx_waiting = true;
}

int Dispatcher::rxDelayMillis(float base, float score, uint32_t air_time) {
  if (base <= 0.0f) return 0;
  const double delay = (pow(base, 0.85f - score) - 1.0) * air_time;
  if (!(delay > 0)) return 0;
  return delay >= MAX_RX_DELAY_MILLIS ? MAX_RX_DELAY_MILLIS : static_cast<int>(delay);
}

int Dispatcher::calcRxDelay(float score, uint32_t air_time) const {
  return rxDelayMillis(10, score, air_time);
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
  if (!is_recv && !outbound && static_cast<uint32_t>(_ms->getMillis() - radio_nonrx_start) > 8000) {
    _err_flags |= ERR_EVENT_STARTRX_TIMEOUT;
  }

  if (outbound) {  // waiting for outbound send to be completed
    if (_radio->isSendComplete()) {
      accountTxAirtime(_ms->getMillis() - outbound_start);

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
      MESH_DEBUG_PRINTLN("%s Dispatcher::loop(): WARNING: outbound packet send timed out!", getLogDateTime());

      // The frame may have gone out even though the completion was never observed.
      accountTxAirtime(outbound_airtime);
      _radio->onSendFinished();
      logTxFail(outbound, outbound->getRawLength());

      releasePacket(outbound);  // return to pool
      outbound = NULL;
    } else {
      return;  // can't do any more radio activity until send is complete or timed out
    }

    // going back into receive mode now...
    radio_nonrx_start = _ms->getMillis();
    next_agc_reset_time = futureMillis(getAGCResetInterval());
    if (!next_agc_reset_time) next_agc_reset_time = 1;
  }

  const int agcInterval = getAGCResetInterval();
  if (agcInterval <= 0) next_agc_reset_time = 0;
  else if (!next_agc_reset_time || millisHasNowPassed(next_agc_reset_time)) {
    _radio->resetAGC();
    next_agc_reset_time = futureMillis(agcInterval);
    if (!next_agc_reset_time) next_agc_reset_time = 1;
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
  Packet received;
  if (!pkt) {
    if (!tryParsePacket(&received, raw, len) || !received.hasValidRelayLayout()) return;
    received._snr = snr * 4.0f;
    received._localOnly = _radio->rxLocalOnly || !_radio->txAllowed();
    _radio->handlingLocalRx = received._localOnly;
    if (handleDuplicateAck(&received)) pkt = &received;
    _radio->handlingLocalRx = false;
  }
  if (!pkt) {
    const bool reserveWait = waitingForReserve && tx_waiting && !millisHasNowPassed(next_tx_time);
    auto deferred = _mgr->removeAirtimeWait(_ms->getMillis(), reserveWait);
    if (deferred) {
      _err_flags |= ERR_EVENT_FULL;
      onTxRejected(deferred, deferred->getRawLength());
      releasePacket(deferred);
      pkt = _mgr->allocNew();
    }
    if (!pkt) {
      _err_flags |= ERR_EVENT_FULL;
      MESH_DEBUG_PRINTLN("%s Dispatcher::checkRecv(): no unused packets available", getLogDateTime());
      return;
    }
  }
  if (!tryParsePacket(pkt, raw, len)) {
    if (pkt != &received) _mgr->free(pkt);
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
  if (pkt != &received) _mgr->free(pkt);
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
  if (pkt == &received) return;  // Already handled. Only pool packets can be queued or released.
  if (!pkt->_localOnly && pkt->isRouteFlood()) {
    int _delay = calcRxDelay(score, air_time);
    if (_delay < 50) {
      MESH_DEBUG_PRINTLN("%s Dispatcher::checkRecv(), score delay below threshold (%d)", getLogDateTime(), _delay);
      processRecvPacket(pkt);   // is below the score delay threshold, so process immediately
    } else {
      MESH_DEBUG_PRINTLN("%s Dispatcher::checkRecv(), score delay is: %d millis", getLogDateTime(), _delay);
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
  const float factor = getAirtimeBudgetFactor();
  if (factor != budget_factor) {
    updateTxBudget();  // Credit elapsed time at the previous rate.
    budget_factor = factor;
    _mgr->retryAirtimeWaits(_ms->getMillis());
    if (tx_waiting && waitingForReserve) scheduleTxReserve();
  }
  // Refill at least once per budget window, even with an empty queue.
  if (static_cast<uint32_t>(_ms->getMillis() - last_budget_update) >= getDutyCycleWindowMs()) {
    updateTxBudget();
  }
  if (!_radio->txAllowed() || _mgr->getOutboundCount(_ms->getMillis()) == 0) {
    cad_busy = false;
    // Expire a scheduled holdoff even while the outbound queue is empty.
    if (tx_waiting && millisHasNowPassed(next_tx_time)) tx_waiting = false;
    return;
  }
  
  if (tx_waiting && !millisHasNowPassed(next_tx_time)) {
    if (cad_busy) updateTxBudget();
    return;
  }
  waitingForReserve = false;
  updateTxBudget();

  tx_waiting = false;
  if (_radio->isReceiving()) {
    if (!cad_busy) {
      cad_busy = true;
      cad_busy_start = _ms->getMillis();   // record when CAD busy state started
    }

    if (static_cast<uint32_t>(_ms->getMillis() - cad_busy_start) > getCADFailMaxDuration() &&
        !_radio->isReceivingFrame() && !_radio->hasPendingReceive()) {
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
    uint8_t raw[MAX_TRANS_UNIT];
    const uint8_t len = outbound->writeTo(raw);
    if (!len) {
      MESH_DEBUG_PRINTLN("%s Dispatcher::checkSend(): Invalid packet queued", getLogDateTime());
      onTxRejected(outbound, 0);
      releasePacket(outbound);
      outbound = NULL;
    } else {
      const uint32_t estimate = _radio->getEstAirtimeFor(len);
      const uint32_t airtime = estimate || len == MAX_TRANS_UNIT ? estimate : _radio->getEstAirtimeFor(MAX_TRANS_UNIT);
      if (!airtime) {
        _mgr->queueOutbound(outbound, outbound_priority, _ms->getMillis());
        outbound = NULL;
        next_tx_time = futureMillis(100);
        tx_waiting = true;
        return;
      }
      if (airtime > tx_budget_ms) {
        const float duty_cycle = 1.0f / (1.0f + budget_factor);
        if (airtime > maxTxBudget()) {
          MESH_DEBUG_PRINTLN("%s Dispatcher::checkSend(): Packet exceeds airtime budget", getLogDateTime());
          // A maximum-frame fallback cannot prove this packet will never fit.
          onTxRejected(outbound, len, estimate);
          releasePacket(outbound);
        } else {
          const float needed = (airtime - tx_budget_ms) - tx_budget_carry;
          _mgr->queueOutbound(outbound, outbound_priority, futureMillis(static_cast<int>(ceilf(needed / duty_cycle))), true);
        }
        outbound = NULL;
        return;
      }
      outbound_start = _ms->getMillis();
      bool success = _radio->startSendRaw(raw, len);
      if (!success) {
        if (_radio->txAllowed() && _radio->hasPendingReceive()) {
          _mgr->queueOutbound(outbound, outbound_priority, futureMillis(getCADFailRetryDelay()));
          outbound = NULL;
          return;
        }
        MESH_DEBUG_PRINTLN("%s Dispatcher::loop(): ERROR: send start failed!", getLogDateTime());

        onTxRejected(outbound, len);
  
        releasePacket(outbound);  // return to pool
        outbound = NULL;
        return;
      }
      outbound_airtime = airtime;
      outbound_expiry = futureMillis(airtime * 3 / 2);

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
