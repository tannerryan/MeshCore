#pragma once

#include <Dispatcher.h>

namespace mesh {

/// Holds a group channel hash and its shared secret.
class GroupChannel {
public:
  uint8_t hash[PATH_HASH_SIZE];
  uint8_t secret[PUB_KEY_SIZE];
};

/// Records duplicate packets for routing decisions.
class MeshTables {
public:
  /// Reports whether this packet was seen before.
  virtual bool wasSeen(const Packet* packet) = 0;
  /// Records this packet as seen.
  virtual void markSeen(const Packet* packet) = 0;
  /// Reports a duplicate and otherwise records the packet once.
  virtual bool checkAndMark(const Packet* packet) {
    if (wasSeen(packet)) return true;
    markSeen(packet);
    return false;
  }
  /// Removes this packet hash from the duplicate table.
  virtual void clear(const Packet* packet) = 0;
};

/** Parses mesh payloads and routes them through role-specific receive hooks.
 * Created packets belong to the caller until a send method takes ownership.
 */
class Mesh : public Dispatcher {
  RTCClock* _rtc;
  RNG* _rng;
  MeshTables* _tables;

  /// Removes this node's hop from a received return path.
  void removeSelfFromPath(Packet* packet);
  /// Pass the leading four ACK bytes to the local recipient.
  void deliverAck(Packet* packet);
  /// Suppress a repeated direct ACK before displacing a deferred send.
  bool handleDuplicateAck(Packet* packet) override;
  /// Allow the other encoding to shorten a pending relay delay.
  void advanceRelayAck(const Packet* packet, uint8_t type, uint32_t delay_millis);
  /// Routes direct receive acknowledgments after the configured delay.
  DispatcherAction routeDirectRecvAcks(Packet* packet, uint32_t delay_millis);

protected:
  /// Dispatches one received packet to the mesh routing layer.
  DispatcherAction onRecvPacket(Packet* pkt) override;

  /// Returns the retry delay in milliseconds after a failed CAD check.
  virtual uint32_t getCADFailRetryDelay() const override;

  /// Selects release, forwarding or local handling for a received packet.
  DispatcherAction routeRecvPacket(Packet* packet);

  /// Returns true to discard a flood before role-specific receive callbacks.
  virtual bool filterRecvFloodPacket(Packet* packet) { return false; }

  /// Reports whether the role permits this packet to be forwarded once.
  virtual bool allowPacketForward(const Packet* packet);

  /// Returns the flood retransmission delay in milliseconds.
  virtual uint32_t getRetransmitDelay(const Packet* packet);

  /// Returns the direct retransmission delay in milliseconds.
  virtual uint32_t getDirectRetransmitDelay(const Packet* packet);

  /// Returns the number of additional direct ACK sends.
  virtual uint8_t getExtraAckTransmitCount() const;

  /// Returns the number of local peers matching the supplied hash prefix.
  virtual int searchPeersByHash(const uint8_t* hash);

  /// Copies the indexed peer's ECDH secret into a PUB_KEY_SIZE-byte destination.
  virtual void getPeerSharedSecret(uint8_t* dest_secret, int peer_idx) { }

  /// Handles decrypted data from a known peer. Alternate routes can repeat a message.
  virtual void onPeerDataRecv(Packet* packet, uint8_t type, int sender_idx, const uint8_t* secret, uint8_t* data, size_t len) { }

  /// Allow the endpoint to authenticate locally addressed duplicate text packets.
  virtual bool retryDuplicatePeerText() const { return false; }

  /// Handle authenticated duplicate text without forwarding or normal delivery.
  virtual void onPeerTextRetry(Packet*, int, const uint8_t*, uint8_t*, size_t) { }

  /// Handles a completed trace. The path_snrs array stores each hop's SNR in quarter dB.
  virtual void onTraceRecv(Packet* packet, uint32_t tag, uint32_t auth_code, uint8_t flags, const uint8_t* path_snrs, const uint8_t* path_hashes, uint8_t path_len) { }

  /// Accepts a peer route and returns whether a reciprocal path should be sent.
  virtual bool onPeerPathRecv(Packet* packet, int sender_idx, const uint8_t* secret, uint8_t* path, uint8_t path_len, uint8_t extra_type, uint8_t* extra, uint8_t extra_len) { return false; }

  /// Handles an advert that may arrive again through another route.
  virtual void onAdvertRecv(Packet* packet, const Identity& id, uint32_t timestamp, const uint8_t* app_data, size_t app_data_len) { }

  /// Handles decrypted anonymous data with its sender identity and shared secret.
  virtual void onAnonDataRecv(Packet* packet, const uint8_t* secret, const Identity& sender, uint8_t* data, size_t len) { }

  /// Handles an encoded route to a sender and its optional data.
  virtual void onPathRecv(Packet* packet, Identity& sender, uint8_t* path, uint8_t path_len, uint8_t extra_type, uint8_t* extra, uint8_t extra_len) { }

  /// Handles a received mesh control packet.
  virtual void onControlDataRecv(Packet* packet) { }

  /// Handles a received custom raw payload.
  virtual void onRawDataRecv(Packet* packet) { }

  /// Fills up to max_matches channels with matching hashes and returns the match count.
  virtual int searchChannelsByHash(const uint8_t* hash, GroupChannel channels[], int max_matches);

  /// Handles decrypted group data, which can arrive again by another route.
  virtual void onGroupDataRecv(Packet* packet, uint8_t type, const GroupChannel& channel, uint8_t* data, size_t len) { }

  /// Handles an ACK that may arrive through multiple routes.
  virtual void onAckRecv(Packet* packet, uint32_t ack_crc) { }

  /// Binds the radio, timing sources, packet pool and routing tables.
  Mesh(Radio& radio, MillisecondClock& ms, RNG& rng, RTCClock& rtc, PacketManager& mgr, MeshTables& tables)
    : Dispatcher(radio, ms, mgr), _rng(&rng), _rtc(&rtc), _tables(&tables)
  {
  }

  /// Returns the routing tables borrowed by this mesh instance.
  MeshTables* getTables() const { return _tables; }

public:
  /// Starts packet routing and radio service.
  void begin();
  /// Services packet routing and radio work once.
  void loop();

  LocalIdentity self_id;

  /// Returns the borrowed random source.
  RNG* getRNG() const { return _rng; }
  /// Returns the borrowed mesh clock.
  RTCClock* getRTCClock() const { return _rtc; }

  /// Allocates an advert with optional application bytes, or returns null when the pool is full.
  Packet* createAdvert(const LocalIdentity& id, const uint8_t* app_data=NULL, size_t app_data_len=0);
  /// Allocates an encrypted peer packet with the selected response format.
  Packet* createDatagram(uint8_t type, const Identity& dest, const uint8_t* secret, const uint8_t* data,
                         size_t len, bool fullResponse = false);
  /// Allocate an encrypted request with the sender's public key and a MAC.
  Packet* createAnonDatagram(uint8_t type, const LocalIdentity& sender, const Identity& dest, const uint8_t* secret, const uint8_t* data, size_t data_len);
  /// Allocates an encrypted packet for the given group channel.
  Packet* createGroupDatagram(uint8_t type, const GroupChannel& channel, const uint8_t* data, size_t data_len);
  /// Allocates an ACK from len bytes of acknowledgment data.
  Packet* createAck(const uint8_t* ack, uint8_t len);
  /// Allocates an ACK from a four-byte acknowledgment code.
  Packet* createAck(uint32_t ack_crc) { return createAck((uint8_t *) &ack_crc, 4); }
  /// Allocates a repeated ACK with a remaining-send count.
  Packet* createMultiAck(const uint8_t* ack, uint8_t len, uint8_t remaining);
  /// Allocates a repeated four-byte ACK with a remaining-send count.
  Packet* createMultiAck(uint32_t ack_crc, uint8_t remaining) { return createMultiAck((uint8_t *)&ack_crc, 4, remaining); }
  /// Allocates a path return to a peer hash with optional embedded data.
  Packet* createPathReturn(const uint8_t* dest_hash, const uint8_t* secret, const uint8_t* path, uint8_t path_len, uint8_t extra_type, const uint8_t*extra, size_t extra_len);
  /// Allocates a path return to a full peer identity.
  Packet* createPathReturn(const Identity& dest, const uint8_t* secret, const uint8_t* path, uint8_t path_len, uint8_t extra_type, const uint8_t*extra, size_t extra_len);
  /// Allocates a custom raw payload without mesh encryption.
  Packet* createRawData(const uint8_t* data, size_t len);
  /// Allocates a trace packet with its tag, authentication code and flags.
  Packet* createTrace(uint32_t tag, uint32_t auth_code, uint8_t flags = 0);
  /// Allocates a mesh control payload.
  Packet* createControlData(const uint8_t* data, size_t len);

  /// Queues a flood using the requested bytes per hop, or releases the rejected packet.
  void sendFlood(Packet* packet, uint32_t delay_millis=0, uint8_t path_hash_size=1);

  /// Queues a flood with two transport codes, or releases the rejected packet.
  void sendFlood(Packet* packet, uint16_t* transport_codes, uint32_t delay_millis=0, uint8_t path_hash_size=1);

  /// Sends a packet along an encoded direct path after a millisecond delay.
  void sendDirect(Packet* packet, const uint8_t* path, uint8_t path_len, uint32_t delay_millis=0);

  /// Sends a zero-hop packet to reachable neighbors only.
  void sendZeroHop(Packet* packet, uint32_t delay_millis=0);

  /// Sends a zero-hop packet with two caller-supplied transport codes.
  void sendZeroHop(Packet* packet, uint16_t* transport_codes, uint32_t delay_millis=0);

};

}
