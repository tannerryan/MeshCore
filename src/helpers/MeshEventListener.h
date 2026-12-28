#pragma once

#include <MeshCore.h>
#include <helpers/ContactInfo.h>
#include <helpers/ChannelDetails.h>

/// Receives decoded mesh messages and contact events from a chat node.
class MeshEventListener {
public:
    /// Handles a direct text message from a known contact.
    virtual void onMessageRecv(mesh::Packet *pkt, const ContactInfo &from, uint8_t txt_type, uint32_t sender_timestamp, const char* text) = 0;
    /// Handles a decoded channel text message.
    virtual void onChannelMessageRecv(mesh::Packet *pkt, ChannelDetails& channel_details, const char* text) = 0;
    /// Reports the number of received messages waiting for the companion client.
    virtual void onQueueSizeChanged(int msgcount) = 0;
    /// Reports a new or updated contact and the received route.
    virtual void onDiscoveredContact(ContactInfo &contact, bool is_new, uint8_t path_len, const uint8_t* path) { }
    /// Handles an addressed control packet.
    virtual void onControlDataRecv(const mesh::Packet* pkt) { }
    /// Handles decoded channel binary data.
    virtual void onChannelDataRecv(mesh::Packet *pkt, const mesh::GroupChannel &channel, uint16_t data_type,
                                    const uint8_t *data, size_t data_len) { }
    /// Reports an acknowledgement for a sent packet.
    virtual void onACKRecv(uint32_t ack_crc) { }
    /// Returns the reply byte count for an application-specific request.
    virtual uint8_t onUnhandledRequest(const ContactInfo &contact, uint32_t sender_timestamp, const uint8_t *data,
                                        uint8_t len, uint8_t *reply) { return 0; /* unknown request type */ }
    /// Returns whether an application-specific response was consumed.
    virtual bool onUnhandledResponse(const ContactInfo &from, uint32_t tag, const uint8_t* data, uint8_t len) { return false; /* not handled */ }
    /// Reports a trace response with per-hop signal and hash data.
    virtual void onTraceRecv(mesh::Packet *pkt, uint32_t tag, uint32_t auth_code, uint8_t flags,
                            const uint8_t *path_snrs, const uint8_t *path_hashes, uint8_t path_len) { }
    /// Reports a received packet before application decoding.
    virtual void onRawDataRecv(mesh::Packet *pkt) { }
    /// Releases an event listener through its base interface.
    virtual ~MeshEventListener() { }
};
