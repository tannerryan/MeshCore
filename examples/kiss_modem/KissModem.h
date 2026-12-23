#pragma once

#include <Arduino.h>
#include <Identity.h>
#include <Utils.h>
#include <Mesh.h>
#include <helpers/SensorManager.h>

#define KISS_FEND  0xC0
#define KISS_FESC  0xDB
#define KISS_TFEND 0xDC
#define KISS_TFESC 0xDD

#define KISS_MAX_FRAME_SIZE  512
#define KISS_MAX_PACKET_SIZE 255
#define KISS_FRAME_BOUNDARY_BYTES 2
#define KISS_TYPE_BYTES 1
#define KISS_HW_SUBCMD_BYTES 1
#define KISS_MAX_ESCAPABLE_BYTES (KISS_MAX_FRAME_SIZE + KISS_TYPE_BYTES + KISS_HW_SUBCMD_BYTES)
#define KISS_MAX_ESCAPED_PAYLOAD_SIZE (2 * KISS_MAX_ESCAPABLE_BYTES)
#define KISS_MAX_ENCODED_FRAME_SIZE (KISS_FRAME_BOUNDARY_BYTES + KISS_MAX_ESCAPED_PAYLOAD_SIZE)
#define KISS_TX_FRAME_QUEUE_DEPTH 2
#define KISS_HW_MAX_PAYLOAD_SIZE (KISS_MAX_FRAME_SIZE + KISS_HW_SUBCMD_BYTES)

#define KISS_CMD_DATA        0x00
#define KISS_CMD_TXDELAY     0x01
#define KISS_CMD_PERSISTENCE 0x02
#define KISS_CMD_SLOTTIME    0x03
#define KISS_CMD_TXTAIL      0x04
#define KISS_CMD_FULLDUPLEX  0x05
#define KISS_CMD_SETHARDWARE 0x06
#define KISS_CMD_RETURN      0xFF

#define KISS_DEFAULT_TXDELAY     50
#define KISS_DEFAULT_PERSISTENCE 63
#define KISS_DEFAULT_SLOTTIME    10
#define KISS_TX_TIMEOUT_FACTOR   3/2   // 1.5x estimated airtime

#define HW_CMD_GET_IDENTITY      0x01
#define HW_CMD_GET_RANDOM        0x02
#define HW_CMD_VERIFY_SIGNATURE  0x03
#define HW_CMD_SIGN_DATA         0x04
#define HW_CMD_ENCRYPT_DATA      0x05
#define HW_CMD_DECRYPT_DATA      0x06
#define HW_CMD_KEY_EXCHANGE      0x07
#define HW_CMD_HASH              0x08
#define HW_CMD_SET_RADIO         0x09
#define HW_CMD_SET_TX_POWER      0x0A
#define HW_CMD_GET_RADIO         0x0B
#define HW_CMD_GET_TX_POWER      0x0C
#define HW_CMD_GET_CURRENT_RSSI  0x0D
#define HW_CMD_IS_CHANNEL_BUSY   0x0E
#define HW_CMD_GET_AIRTIME       0x0F
#define HW_CMD_GET_NOISE_FLOOR   0x10
#define HW_CMD_GET_VERSION       0x11
#define HW_CMD_GET_STATS         0x12
#define HW_CMD_GET_BATTERY       0x13
#define HW_CMD_GET_MCU_TEMP      0x14
#define HW_CMD_GET_SENSORS       0x15
#define HW_CMD_GET_DEVICE_NAME   0x16
#define HW_CMD_PING              0x17
#define HW_CMD_REBOOT            0x18
#define HW_CMD_SET_SIGNAL_REPORT 0x19
#define HW_CMD_GET_SIGNAL_REPORT 0x1A
#define HW_CMD_GET_CAPABILITIES  0x1B
#define HW_CMD_SET_AGC_RESET_INTERVAL 0x1C
#define HW_CMD_GET_AGC_RESET_INTERVAL 0x1D
#define HW_CMD_SET_FEM_STATE     0x1E
#define HW_CMD_GET_FEM_STATE     0x1F
#define HW_CMD_SET_RX_BOOSTED_GAIN 0x20
#define HW_CMD_GET_RX_BOOSTED_GAIN 0x21
#define HW_CMD_LORA_TX          0x22

/* Response code = command code | 0x80.  Generic / unsolicited use 0xF0+. */
#define HW_RESP(cmd)             ((cmd) | 0x80)

/* Generic responses (shared by multiple commands) */
#define HW_RESP_OK               0xF0
#define HW_RESP_ERROR            0xF1

/* Unsolicited notifications (no corresponding request) */
#define HW_RESP_TX_DONE          0xF8
#define HW_RESP_RX_META          0xF9

#define HW_ERR_INVALID_LENGTH    0x01
#define HW_ERR_INVALID_PARAM     0x02
#define HW_ERR_NO_CALLBACK       0x03
#define HW_ERR_MAC_FAILED        0x04
#define HW_ERR_UNKNOWN_CMD       0x05
#define HW_ERR_ENCRYPT_FAILED    0x06
#define HW_ERR_TX_BUSY           0x07
#define HW_ERR_UNSUPPORTED       0x08
#define HW_ERR_STORAGE           0x09

/* GetCapabilities feature bits */
#define HW_CAP_AGC_RESET         (1UL << 0)
#define HW_CAP_FEM_RX_GAIN       (1UL << 1)
#define HW_CAP_FEM_TX_GAIN       (1UL << 2)
#define HW_CAP_RX_BOOSTED_GAIN   (1UL << 3)

/* SetFemState / GetFemState mask bits */
#define HW_FEM_RX_GAIN           (1 << 0)
#define HW_FEM_TX_GAIN           (1 << 1)

/* Matches the CLI reply buffer boards write into from handleCommand() */
#define KISS_BOARD_REPLY_SIZE    160

/* FEM requests are answered strictly in arrival order; this many may wait (e.g. during a TX) */
#define KISS_FEM_OP_QUEUE_DEPTH  4

#define KISS_AGC_RESET_DEFAULT_SEC 32  // a multiple of the 4 s step, so hosts can set it back
#define KISS_AGC_RESET_MAX_SEC     1020
#define KISS_AGC_RESET_STEP_SEC    4

#define KISS_FIRMWARE_VERSION 2

/// Apply a new frequency in MHz, bandwidth in kHz, SF and CR.
typedef void (*SetRadioCallback)(float freq, float bw, uint8_t sf, uint8_t cr);
/// Apply requested LoRa transmit power in dBm.
typedef void (*SetTxPowerCallback)(uint8_t power);
/// Read current RSSI in dBm.
typedef float (*GetCurrentRssiCallback)();
/// Read received, sent and error packet counters.
typedef void (*GetStatsCallback)(uint32_t* rx, uint32_t* tx, uint32_t* errors);
/// Apply a boosted RX gain request and report support.
typedef bool (*SetRxBoostedGainCallback)(bool enable);
/// Read the applied boosted RX gain request.
typedef bool (*GetRxBoostedGainCallback)();
/// Deliver completed radio reception before a receiver restart.
typedef void (*PollRxCallback)();

/// Saved KISS radio parameters, with frequency and bandwidth in hertz.
struct RadioConfig {
  uint32_t freq_hz;
  uint32_t bw_hz;
  uint8_t sf;
  uint8_t cr;
  uint8_t tx_power;
};

/// Kind of queued front-end module request.
enum FemOpKind : uint8_t {
  FEM_OP_SET,
  FEM_OP_GET,
  FEM_OP_ERROR
};

/// One ordered front-end module operation or deferred reply.
struct FemOp {
  FemOpKind kind;
  uint8_t apply_mask;  // FEM_OP_SET
  uint8_t value_mask;  // FEM_OP_SET value or FEM_OP_ERROR code.
  bool applied;        // FEM_OP_SET: hardware changed, reply still to be queued
};

/// KISS transmit scheduling and completion states.
enum TxState {
  TX_IDLE,
  TX_WAIT_CLEAR,
  TX_SLOT_WAIT,
  TX_DELAY,
  TX_SENDING,
  TX_DONE_PENDING
};

/// KISS framing, host commands and permission-gated raw radio service.
class KissModem {
  Stream& _serial;
  mesh::LocalIdentity& _identity;
  mesh::RNG& _rng;
  mesh::Radio& _radio;
  mesh::MainBoard& _board;
  SensorManager& _sensors;

  uint8_t _rx_buf[KISS_MAX_FRAME_SIZE];
  uint16_t _rx_len;
  bool _rx_escaped;
  bool _rx_active;

  uint8_t _pending_tx[KISS_MAX_PACKET_SIZE];
  uint16_t _pending_tx_len;
  bool _has_pending_tx;

  uint8_t _txdelay;
  uint8_t _persistence;
  uint8_t _slottime;
  uint8_t _txtail;
  uint8_t _fullduplex;

  TxState _tx_state;
  uint32_t _tx_timer;
  uint32_t _tx_timeout = 0;

  SetRadioCallback _setRadioCallback;
  SetTxPowerCallback _setTxPowerCallback;
  GetCurrentRssiCallback _getCurrentRssiCallback;
  GetStatsCallback _getStatsCallback;
  SetRxBoostedGainCallback _setRxBoostedGainCallback;
  GetRxBoostedGainCallback _getRxBoostedGainCallback;
  PollRxCallback _pollRxCallback;

  RadioConfig _config;
  bool _grantMayPersist = false;
  bool _offReplyPending = false;
  uint8_t _offError = 0;
  /// Queue a completed Off result or retain it until output space returns.
  void sendOffResult();
  uint8_t (*_permission)(const RadioConfig&, bool) = nullptr;
  /// Revoke any old profile grant before changing radio settings.
  bool revokeForChange();
  /// Fail a queued transmission that has not reached the radio.
  void cancelWaitingTx();
  bool _signal_report_enabled;
  uint16_t _agc_reset_interval_sec;
  uint32_t _next_agc_reset_ms;
  FemOp _fem_ops[KISS_FEM_OP_QUEUE_DEPTH];
  uint8_t _fem_op_head;
  uint8_t _fem_op_count;
  uint8_t _tx_frame_buf[KISS_TX_FRAME_QUEUE_DEPTH][KISS_MAX_ENCODED_FRAME_SIZE];
  uint16_t _tx_frame_len[KISS_TX_FRAME_QUEUE_DEPTH];
  uint16_t _tx_frame_written[KISS_TX_FRAME_QUEUE_DEPTH];
  uint8_t _tx_frame_head;
  uint8_t _tx_frame_tail;
  uint8_t _tx_frame_count;
  bool _tx_busy_error_pending;
  bool _tx_done_pending;
  uint8_t _tx_done_result;
  uint8_t _tx_hw_payload[KISS_HW_MAX_PAYLOAD_SIZE];

  /// Append one KISS-escaped byte. Returns zero if dest is full.
  static uint16_t appendEscapedByte(uint8_t* dest, uint16_t idx, uint16_t max_len, uint8_t b);
  /// Encode a complete bounded KISS frame. Returns zero on overflow.
  static uint16_t encodeFrame(uint8_t type, const uint8_t* data, uint16_t len, uint8_t* dest, uint16_t max_len);
  /// Discard all queued host output and pending completion notices.
  void resetOutputQueue();
  /// Remove the fully sent output frame at the queue head.
  void popTxFrame();
  /// Write queued output until the stream reports backpressure.
  bool tryFlushFrames();
  /// Queue an encoded host frame. Returns false when full or invalid.
  bool queueFrame(uint8_t type, const uint8_t* data, uint16_t len, bool mark_busy_error = true);
  /// Emit one deferred busy error when queue space returns.
  bool queuePendingBusyError();
  /// Queue a SetHardware response with its subcommand prefix.
  bool queueHardwareFrame(uint8_t sub_cmd, const uint8_t* data, uint16_t len, bool mark_busy_error);
  /// Emit a deferred transmit-complete notice.
  bool queuePendingTxDone();
  /// Store transmit result until a host notice can be queued.
  void setTxDonePending(uint8_t result);
  /// Queue a hardware response and mark output congestion.
  bool writeHardwareFrame(uint8_t sub_cmd, const uint8_t* data, uint16_t len);
  /// Queue a hardware error response code.
  void writeHardwareError(uint8_t error_code);
  /// Dispatch one fully decoded host frame.
  void processFrame();
  /// Dispatch a SetHardware subcommand and its payload.
  void handleHardwareCommand(uint8_t sub_cmd, const uint8_t* data, uint16_t len);
  /// Advance CSMA, delay, radio send and completion states.
  void processTx();
  /// Perform a scheduled AGC reset when the receiver is idle.
  void maybeResetAgc();
  /// Read one supported front-end gain bit into enabled.
  bool queryFemGain(uint8_t bit, bool* enabled);
  /// Apply one supported front-end gain bit.
  bool setFemGain(uint8_t bit, bool enable);
  /// Read supported and enabled front-end gain masks.
  void readFemState(uint8_t* caps, uint8_t* values);
  /// Queue the oldest front-end operation response.
  bool queueFemReply();
  /// Apply the selected front-end gain mask.
  void applyFemState(uint8_t apply_mask, uint8_t value_mask);
  /// Append one ordered front-end operation if space remains.
  void enqueueFemOp(FemOpKind kind, uint8_t apply_mask, uint8_t value_mask);
  /// Apply and acknowledge queued front-end operations.
  void processFemOps();

  /// Reply with the device public identity.
  void handleGetIdentity();
  /// Reply with requested random bytes within the protocol limit.
  void handleGetRandom(const uint8_t* data, uint16_t len);
  /// Verify a host-supplied signature and reply with the result.
  void handleVerifySignature(const uint8_t* data, uint16_t len);
  /// Sign host data with the local identity and reply.
  void handleSignData(const uint8_t* data, uint16_t len);
  /// Encrypt host data using a derived shared secret.
  void handleEncryptData(const uint8_t* data, uint16_t len);
  /// Authenticate and decrypt host data.
  void handleDecryptData(const uint8_t* data, uint16_t len);
  /// Derive a shared secret for a host-supplied peer key.
  void handleKeyExchange(const uint8_t* data, uint16_t len);
  /// Hash host data and reply with the digest.
  void handleHash(const uint8_t* data, uint16_t len);
  /// Validate and apply a requested radio profile.
  void handleSetRadio(const uint8_t* data, uint16_t len);
  /// Apply a requested transmit power.
  void handleSetTxPower(const uint8_t* data, uint16_t len);
  /// Reply with the current radio profile.
  void handleGetRadio();
  /// Reply with requested transmit power.
  void handleGetTxPower();
  /// Reply with the KISS protocol version.
  void handleGetVersion();
  /// Reply with the current receive signal strength.
  void handleGetCurrentRssi();
  /// Reply with channel activity state.
  void handleIsChannelBusy();
  /// Reply with estimated airtime for a proposed frame.
  void handleGetAirtime(const uint8_t* data, uint16_t len);
  /// Reply with current radio noise-floor estimate.
  void handleGetNoiseFloor();
  /// Reply with radio packet counters.
  void handleGetStats();
  /// Reply with board battery voltage.
  void handleGetBattery();
  /// Echo a ping response.
  void handlePing();
  /// Reply with requested sensor data.
  void handleGetSensors(const uint8_t* data, uint16_t len);
  /// Reply with MCU temperature when available.
  void handleGetMCUTemp();
  /// Request a board reboot after the host command.
  void handleReboot();
  /// Reply with the configured device name.
  void handleGetDeviceName();
  /// Enable or disable per-packet receive metadata.
  void handleSetSignalReport(const uint8_t* data, uint16_t len);
  /// Reply with the receive-metadata setting.
  void handleGetSignalReport();
  /// Reply with supported hardware capability bits.
  void handleGetCapabilities();
  /// Set the AGC reset interval in seconds.
  void handleSetAgcResetInterval(const uint8_t* data, uint16_t len);
  /// Reply with the AGC reset interval in seconds.
  void handleGetAgcResetInterval();
  /// Queue a front-end gain change.
  void handleSetFemState(const uint8_t* data, uint16_t len);
  /// Queue a front-end gain readback.
  void handleGetFemState();
  /// Apply receiver boosted-gain request if supported.
  void handleSetRxBoostedGain(const uint8_t* data, uint16_t len);
  /// Reply with receiver boosted-gain state.
  void handleGetRxBoostedGain();

public:
  /// Borrow the stream, identity, radio, board, sensors and random source.
  KissModem(Stream& serial, mesh::LocalIdentity& identity, mesh::RNG& rng,
            mesh::Radio& radio, mesh::MainBoard& board, SensorManager& sensors);

  /// Reset host framing, output and transmit state after setup.
  void begin();
  /// Process bounded host input, output and scheduled transmit work.
  void loop();

  /// Bind current radio configuration to the permission callback.
  void setProvisioning(const RadioConfig& initial, uint8_t (*callback)(const RadioConfig&, bool), bool storedGrant) {
    _grantMayPersist = storedGrant;
    _config = initial;
    _permission = callback;
  }
  /// Register an applied-radio callback.
  void setRadioCallback(SetRadioCallback cb) { _setRadioCallback = cb; }
  /// Register an applied-power callback.
  void setTxPowerCallback(SetTxPowerCallback cb) { _setTxPowerCallback = cb; }
  /// Register a current-RSSI callback.
  void setGetCurrentRssiCallback(GetCurrentRssiCallback cb) { _getCurrentRssiCallback = cb; }
  /// Register a radio-counter callback.
  void setGetStatsCallback(GetStatsCallback cb) { _getStatsCallback = cb; }
  /// Register RX draining before receiver-affecting settings.
  void setPollRxCallback(PollRxCallback cb) { _pollRxCallback = cb; }
  /// Register boosted-gain callbacks only on supporting radios.
  void setRxBoostedGainCallbacks(SetRxBoostedGainCallback set_cb, GetRxBoostedGainCallback get_cb) {
    _setRxBoostedGainCallback = set_cb;
    _getRxBoostedGainCallback = get_cb;
  }

  /// Queue received RF bytes and optional signal metadata for the host.
  void onPacketReceived(int8_t snr, int8_t rssi, const uint8_t* packet, uint16_t len);
  /// Return whether a transmit operation is scheduled or completing.
  bool isTxBusy() const { return _tx_state != TX_IDLE; }
  /// Return whether the driver is sending. The main loop avoids RX polling.
  bool isActuallyTransmitting() const { return _tx_state == TX_SENDING; }
  /// Return whether host responses or notices await output space.
  bool isHostOutputBackedUp() const { return _offReplyPending || _tx_frame_count > 0 || _tx_busy_error_pending || _tx_done_pending; }
};
