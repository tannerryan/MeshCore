#pragma once

#include <MeshCore.h>
#include <Identity.h>
#include <Packet.h>
#include <Utils.h>
#include <string.h>

namespace mesh {

/// Supplies a monotonic millisecond clock for radio scheduling.
class MillisecondClock {
public:
  /// Returns elapsed milliseconds, including the platform clock's wrap behavior.
  virtual unsigned long getMillis() = 0;
};

/// Coordinates packet radio access with the dispatcher.
class Dispatcher;

/// Provides raw radio operations while enforcing local transmit permission.
class Radio {
  friend class Dispatcher;
  Dispatcher* dispatcher = nullptr;
  bool permitted = false;
  bool handlingLocalRx = false;

protected:
  /// Changes the local transmit grant and clears pending sends when revoked.
  void setTxAllowed(bool enabled);
  bool rxLocalOnly = false;

public:
  /// Reports the stored session grant, except on the permanently silent observer.
  bool txGranted() const {
#ifdef OBSERVER_ONLY
    return false;
#else
    return permitted;
#endif
  }
  /// Reports whether a new send is permitted outside local receive handling.
  bool txAllowed() const { return txGranted() && !handlingLocalRx; }
  /// Initializes radio state before dispatcher service begins.
  virtual void begin() { }

  /// Copies up to sz received bytes and returns the copied length or zero on read failure.
  virtual int recvRaw(uint8_t* bytes, int sz) = 0;

  /// Estimates transmit airtime in milliseconds for len_bytes of radio data.
  virtual uint32_t getEstAirtimeFor(int len_bytes) = 0;
  /// Returns airtime in milliseconds for a received frame of len bytes.
  virtual uint32_t receivedAirtime(int len) { return getEstAirtimeFor(len); }

  /// Scores a received frame using its SNR and byte length.
  virtual float packetScore(float snr, int packet_len) = 0;

  /// Starts sending len raw bytes without waiting and reports whether startup succeeded.
  virtual bool startSendRaw(const uint8_t* bytes, int len) = 0;

  /// Reports whether the current raw transmission has completed.
  virtual bool isSendComplete() = 0;

  /// Releases radio state after a transmission ends.
  virtual void onSendFinished() = 0;

  /// Services radio work once per application loop.
  virtual void loop() { }

  /// Returns the measured receive noise floor in dBm when available.
  virtual int getNoiseFloor() const { return 0; }

  /// Requests a new noise floor measurement above the supplied threshold.
  virtual void triggerNoiseFloorCalibrate(int threshold) { }

  /// Enables or disables hardware channel activity detection.
  virtual void setCADEnabled(bool enable) { }
  /// Reports whether channel settings still need the next calibration pass.
  virtual bool channelSettingsPending(bool cad, int threshold) const { return false; }

  /// Reapplies receiver gain after the configured AGC interval.
  virtual void resetAGC() { }

  /// Reports whether the radio is armed for reception.
  virtual bool isInRecvMode() const = 0;

  /// Reports an incomplete receive operation in progress.
  virtual bool isReceiving() { return false; }
  /// Distinguish a bounded packet reception from channel interference.
  virtual bool isReceivingFrame() { return false; }

  /// Reports a completed receive that prevented the last send attempt.
  virtual bool hasPendingReceive() const { return false; }

  /// Returns RSSI in dBm for the last completed frame.
  virtual float getLastRSSI() const { return 0; }
  /// Returns SNR in dB for the last completed frame.
  virtual float getLastSNR() const { return 0; }
};

/// Owns packet allocation and the inbound and outbound scheduling queues.
class PacketManager {
public:
  /// Allocates a packet from the pool, or returns null when exhausted.
  virtual Packet* allocNew() = 0;
  /// Releases a packet previously obtained from this manager.
  virtual void free(Packet* packet) = 0;

  /// Schedule a packet, marking deadlines that depend only on airtime credit.
  virtual void queueOutbound(Packet* packet, uint8_t priority, uint32_t scheduled_for, bool airtime = false) = 0;
  /// Bring a pending transmission forward without changing priority or airtime holds.
  virtual void advanceOutbound(int i, uint32_t now, uint32_t delay) = 0;
  /// Make airtime-deferred packets eligible for a new budget check.
  virtual void retryAirtimeWaits(uint32_t now) = 0;
  /// Removes the highest-priority due packet and optionally returns its priority.
  virtual Packet* getNextOutbound(uint32_t now, uint8_t* priority = nullptr) = 0;
  /// Counts outbound packets due at now.
  virtual int getOutboundCount(uint32_t now) const = 0;
  /// Counts all queued outbound packets, including delayed packets.
  virtual int getOutboundTotal() const = 0;
  /// Counts unused packet slots.
  virtual int getFreeCount() const = 0;
  /// Remove an airtime-deferred transmission to make room for reception.
  virtual Packet* removeAirtimeWait(uint32_t now, bool reserveWait) { return nullptr; }
  /// Returns an outbound packet by queue index without removing it.
  virtual Packet* getOutboundByIdx(int i) = 0;
  /// Removes and returns an outbound packet by queue index.
  virtual Packet* removeOutboundByIdx(int i) = 0;
  /// Cancels delayed replies after local transmission permission is revoked.
  virtual void inhibitDelayedReplies() = 0;
  /// Takes ownership of a received packet until its millisecond deadline.
  virtual void queueInbound(Packet* packet, uint32_t scheduled_for) = 0;
  /// Removes and returns the next inbound packet due at now.
  virtual Packet* getNextInbound(uint32_t now) = 0;
  /// Reports delayed receives awaiting dispatch.
  virtual bool hasInbound() const = 0;
};

typedef uint32_t  DispatcherAction;

#define ACTION_RELEASE           (0)
#define ACTION_MANUAL_HOLD       (1)
#define ACTION_RETRANSMIT(pri)   (((uint32_t)1 + (pri))<<24)
#define ACTION_RETRANSMIT_DELAYED(pri, _delay)  ((((uint32_t)1 + (pri))<<24) | (_delay))

#define ERR_EVENT_FULL              (1 << 0)
#define ERR_EVENT_CAD_TIMEOUT       (1 << 1)
#define ERR_EVENT_STARTRX_TIMEOUT   (1 << 2)
#define ERR_EVENT_DIAG1             (1 << 8)    // role-specific error flag

/// Polls the radio, dispatches received packets and schedules permitted sends.
class Dispatcher {
  friend class Radio;
  /// Cancels pending transmissions when the radio's local permission changes.
  void permissionChanged();
  Packet* outbound;  // current outbound packet
  unsigned long outbound_expiry, outbound_start;
  uint32_t outbound_airtime;
  uint64_t total_air_time, rx_air_time;
  unsigned long next_tx_time;
  bool tx_waiting;
  bool waitingForReserve = false;
  bool cad_busy = false;
  unsigned long cad_busy_start;
  unsigned long radio_nonrx_start;
  unsigned long next_floor_calib_time, next_agc_reset_time;
  bool  prev_isrecv_mode;
  uint32_t n_sent_flood, n_sent_direct;
  uint32_t n_recv_flood, n_recv_direct;
  unsigned long tx_budget_ms;
  float budget_factor = 1.0f;
  float tx_budget_carry = 0;
  uint32_t last_budget_update;

  /// Delivers a parsed frame to the role after receive-side scheduling.
  void processRecvPacket(Packet* pkt);
  /// Refills the transmit airtime budget from elapsed time.
  void updateTxBudget();
  /// Schedule the post-send reserve using the current refill rate.
  void scheduleTxReserve();
  /// Charges airtime and schedules the minimum transmit holdoff.
  void accountTxAirtime(uint32_t airtime);

protected:
  PacketManager* _mgr;
  Radio* _radio;
  MillisecondClock* _ms;
  uint16_t _err_flags;

  /// Shorten a proposed sleep to a 32-bit clock deadline, including across wrap.
  static void capSleep(uint32_t& limit, uint32_t now, uint32_t deadline) {
    const int32_t remaining = static_cast<int32_t>(deadline - now);
    if (remaining <= 0) limit = 0;
    else if (static_cast<uint32_t>(remaining) < limit) limit = remaining;
  }

  /// Binds the radio, clock and packet pool for this dispatcher.
  Dispatcher(Radio& radio, MillisecondClock& ms, PacketManager& mgr)
    : _radio(&radio), _ms(&ms), _mgr(&mgr)
  {
    outbound = NULL;
    total_air_time = rx_air_time = 0;
    next_tx_time = ms.getMillis();
    tx_waiting = true;
    cad_busy_start = 0;
    next_floor_calib_time = next_agc_reset_time = 0;
    _err_flags = 0;
    radio_nonrx_start = 0;
    prev_isrecv_mode = true;
    tx_budget_ms = 0;
    last_budget_update = 0;
  }

  /// Handle a duplicate ACK without taking ownership of the scratch packet.
  virtual bool handleDuplicateAck(Packet* packet) { return false; }
  /// Lets the role release, hold or retransmit a received packet.
  virtual DispatcherAction onRecvPacket(Packet* pkt) = 0;

  /// Notifies the role after transmit permission changes.
  virtual void onTxPermissionChanged() {}
  /// Reports whether the role needs raw receive callbacks.
  virtual bool wantsRawRx() const {
#if MESH_PACKET_LOGGING
    return true;
#else
    return false;
#endif
  }
  /// Reports a raw frame and its SNR and RSSI to the role.
  virtual void logRxRaw(float snr, float rssi, const uint8_t raw[], int len) { }

  /// Reports a decoded received packet and reception score.
  virtual void logRx(Packet* packet, int len, float score) { }
  /// Reports a completed transmitted packet.
  virtual void logTx(Packet* packet, int len) { }
  /// Report an unconfirmed TX completion or a forwarded local refusal.
  virtual void logTxFail(Packet* packet, int len) { }
  /// Report a pre-RF refusal, including the airtime if it exceeds a full budget.
  virtual void onTxRejected(Packet* packet, int len, uint32_t overBudget = 0) {
    if (len) logTxFail(packet, len);
  }
  /// Returns a timestamp string for role logging.
  virtual const char* getLogDateTime() { return ""; }

  /// Returns the ratio of idle to allowed airtime.
  virtual float getAirtimeBudgetFactor() const;
  /// Maximum airtime in a full duty cycle window.
  unsigned long maxTxBudget() const;
  /// Bound the score-based delay before converting it to milliseconds.
  static int rxDelayMillis(float base, float score, uint32_t air_time);
  /// Returns the receive holdoff in milliseconds for a score and airtime.
  virtual int calcRxDelay(float score, uint32_t air_time) const;
  /// Returns the delay in milliseconds before retrying a busy CAD check.
  virtual uint32_t getCADFailRetryDelay() const;
  /// Returns the maximum CAD wait in milliseconds before proceeding.
  virtual uint32_t getCADFailMaxDuration() const;
  /// Returns the interference threshold above the measured noise floor.
  virtual int getInterferenceThreshold() const { return 0; }    // disabled by default
  /// Reports whether hardware CAD should run before sending.
  virtual bool getCADEnabled() const { return false; }    // hardware CAD disabled by default
  /// Returns the interval in milliseconds between receiver gain resets, or zero.
  virtual int getAGCResetInterval() const { return 0; }    // disabled by default
  /// Returns the airtime accounting window in milliseconds.
  virtual unsigned long getDutyCycleWindowMs() const { return 3600000; }

public:
  /// Starts radio reception and initializes the airtime budget.
  void begin();
  /// Services receive, scheduled send, CAD and radio maintenance once.
  void loop();
  /// Limits timed sleep to the next radio deadline, or zero while work is pending.
  uint32_t maxSleepMillis(uint32_t limit) const;

  /// Allocates a packet for a locally originated frame.
  Packet* obtainNewPacket();
  /// Returns an owned packet to the pool.
  void releasePacket(Packet* packet);
  /// Transfers a packet to the outbound queue for its millisecond delay.
  void sendPacket(Packet* packet, uint8_t priority, uint32_t delay_millis=0);

  /// Returns total radio transmit airtime in milliseconds since boot.
  uint64_t getTotalAirTime() const { return total_air_time; }
  /// Returns total radio receive airtime in milliseconds since boot.
  uint64_t getReceiveAirTime() const { return rx_air_time; }
  /// Returns the currently available transmit budget in milliseconds.
  unsigned long getRemainingTxBudget() const { return tx_budget_ms; }
  /// Returns the number of completed flood transmissions.
  uint32_t getNumSentFlood() const { return n_sent_flood; }
  /// Returns the number of completed direct transmissions.
  uint32_t getNumSentDirect() const { return n_sent_direct; }
  /// Returns the number of received flood frames.
  uint32_t getNumRecvFlood() const { return n_recv_flood; }
  /// Returns the number of received direct frames.
  uint32_t getNumRecvDirect() const { return n_recv_direct; }
  /// Clear packet counts and error flags. Airtime totals and TX permission persist.
  void resetStats() {
    n_sent_flood = n_sent_direct = n_recv_flood = n_recv_direct = 0;
    _err_flags = 0;
  }

  /// Reports a due deadline within one half-cycle of the 32-bit millisecond clock.
  bool millisHasNowPassed(unsigned long timestamp) const;
  /// Returns a 32-bit millisecond deadline relative to the current clock.
  unsigned long futureMillis(int millis_from_now) const;

  /// Decodes raw bytes into pkt and reports whether the frame is valid.
  bool tryParsePacket(Packet* pkt, const uint8_t* raw, int len);

private:
  /// Reads and queues available radio frames.
  void checkRecv();
  /// Advances one queued transmission through CAD, send and completion.
  void checkSend();
};

}
