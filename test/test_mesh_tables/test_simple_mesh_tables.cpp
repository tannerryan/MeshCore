#include <gtest/gtest.h>
#include "helpers/SimpleMeshTables.h"

using namespace mesh;

/// Construct a flood packet with a deterministic payload.
static Packet makeFloodPacket(uint8_t seed) {
    Packet p;
    p.header = ROUTE_TYPE_FLOOD | (PAYLOAD_TYPE_ACK << PH_TYPE_SHIFT);
    p.payload[0] = seed;
    p.payload_len = 1;
    p.path_len = 0;
    return p;
}

/// Construct a direct packet with a deterministic payload.
static Packet makeDirectPacket(uint8_t seed) {
    Packet p;
    p.header = ROUTE_TYPE_DIRECT | (PAYLOAD_TYPE_ACK << PH_TYPE_SHIFT);
    p.payload[0] = seed;
    p.payload_len = 1;
    p.path_len = 0;
    return p;
}

/// Keep a packet unseen until it is explicitly marked.
TEST(SimpleMeshTables, WasSeenDoesNotInsert) {
    SimpleMeshTables t;
    Packet p = makeFloodPacket(0x01);
    EXPECT_FALSE(t.wasSeen(&p));
    EXPECT_FALSE(t.wasSeen(&p));
    t.markSeen(&p);
    EXPECT_TRUE(t.wasSeen(&p));
}

/// Mark only the packet with the matching payload.
TEST(SimpleMeshTables, MarkSeen_DoesNotAffectOtherPackets) {
    SimpleMeshTables t;
    Packet p1 = makeFloodPacket(0x01);
    Packet p2 = makeFloodPacket(0x02);
    t.markSeen(&p1);
    EXPECT_FALSE(t.wasSeen(&p2));
}

/// Count a repeated flood packet only in the flood duplicate counter.
TEST(SimpleMeshTables, WasSeen_IncrementsFloodDupStat) {
    SimpleMeshTables t;
    Packet p = makeFloodPacket(0x01);
    t.markSeen(&p);
    t.wasSeen(&p);
    EXPECT_EQ(1u, t.getNumFloodDups());
    EXPECT_EQ(0u, t.getNumDirectDups());
}

/// Count a repeated direct packet only in the direct duplicate counter.
TEST(SimpleMeshTables, WasSeen_IncrementsDirectDupStat) {
    SimpleMeshTables t;
    Packet p = makeDirectPacket(0x01);
    t.markSeen(&p);
    t.wasSeen(&p);
    EXPECT_EQ(0u, t.getNumFloodDups());
    EXPECT_EQ(1u, t.getNumDirectDups());
}

/// Allow a cleared packet to be received again.
TEST(SimpleMeshTables, Clear_RemovesSeenPacket) {
    SimpleMeshTables t;
    Packet p = makeFloodPacket(0x01);
    t.markSeen(&p);
    ASSERT_TRUE(t.wasSeen(&p));
    t.clear(&p);
    EXPECT_FALSE(t.wasSeen(&p));
}

/// Clear both copies of an advert for re-import while retaining unrelated packets.
TEST(SimpleMeshTables, Clear_RemovesReceivedAndSharedAdvert) {
    SimpleMeshTables t;
    Packet advert = makeFloodPacket(0x01);
    advert.header = ROUTE_TYPE_FLOOD | (PAYLOAD_TYPE_ADVERT << PH_TYPE_SHIFT);
    EXPECT_FALSE(t.checkAndMark(&advert));
    Packet other = makeFloodPacket(0x02);
    t.markSeen(&other);
    Packet shared = makeDirectPacket(0x01);
    shared.header = ROUTE_TYPE_TRANSPORT_DIRECT | (PAYLOAD_TYPE_ADVERT << PH_TYPE_SHIFT);
    t.markSeen(&shared);
    t.clear(&advert);
    EXPECT_FALSE(t.checkAndMark(&advert));
    EXPECT_TRUE(t.wasSeen(&other));
}

/// Run duplicate tracking and routing table checks.
int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}

/// Verify simple mesh tables check and mark counts only repeated receives.
TEST(SimpleMeshTables, CheckAndMarkCountsOnlyRepeatedReceives) {
  SimpleMeshTables tables;
  Packet packet = makeFloodPacket(91);
  EXPECT_FALSE(tables.checkAndMark(&packet));
  EXPECT_TRUE(tables.checkAndMark(&packet));
  packet.header = ROUTE_TYPE_DIRECT | (PAYLOAD_TYPE_ACK << PH_TYPE_SHIFT);
  EXPECT_TRUE(tables.checkAndMark(&packet));
  EXPECT_EQ(1u, tables.getNumFloodDups());
  EXPECT_EQ(1u, tables.getNumDirectDups());
}
