#include <gtest/gtest.h>
#include <helpers/StaticPoolPacketManager.h>

/// Verify packet pool reuses slots without increasing capacity.
TEST(PacketPool, ReusesSlotsWithoutIncreasingCapacity) {
  StaticPoolPacketManager pool(3);
  auto first = pool.allocNew();
  auto second = pool.allocNew();
  auto third = pool.allocNew();
  ASSERT_NE(first, nullptr);
  ASSERT_NE(second, nullptr);
  ASSERT_NE(third, nullptr);
  EXPECT_EQ(second, first + 1);
  EXPECT_EQ(third, first + 2);
  EXPECT_EQ(pool.getFreeCount(), 0);
  EXPECT_EQ(pool.allocNew(), nullptr);

  pool.free(second);
  pool.free(second);
  mesh::Packet unrelated;
  pool.free(&unrelated);
  EXPECT_EQ(pool.getFreeCount(), 1);
  EXPECT_EQ(pool.allocNew(), second);
  EXPECT_EQ(pool.allocNew(), nullptr);

  pool.free(first);
  pool.free(second);
  pool.free(third);
  EXPECT_EQ(pool.getFreeCount(), 3);
}

/// Verify packet pool schedules across rollover with stable priority.
TEST(PacketPool, SchedulesAcrossRolloverWithStablePriority) {
  StaticPoolPacketManager pool(4);
  auto equal_first = pool.allocNew();
  auto equal_second = pool.allocNew();
  auto lowest = pool.allocNew();
  auto later = pool.allocNew();
  pool.queueOutbound(equal_first, 4, UINT32_MAX);
  pool.queueOutbound(lowest, UINT8_MAX, UINT32_MAX - 10);
  pool.queueOutbound(equal_second, 4, UINT32_MAX - 1);
  pool.queueOutbound(later, 2, 2);
  EXPECT_EQ(pool.getOutboundTotal(), 4);
  EXPECT_EQ(pool.getOutboundCount(UINT32_MAX), 3);
  uint8_t priority = 0;
  EXPECT_EQ(pool.getNextOutbound(UINT32_MAX, &priority), equal_first);
  EXPECT_EQ(priority, 4);
  EXPECT_EQ(pool.getNextOutbound(UINT32_MAX, &priority), equal_second);
  EXPECT_EQ(priority, 4);
  EXPECT_EQ(pool.getNextOutbound(0, &priority), lowest);
  EXPECT_EQ(priority, UINT8_MAX);
  EXPECT_EQ(pool.getNextOutbound(1), nullptr);
  EXPECT_EQ(pool.getNextOutbound(2, &priority), later);
  EXPECT_EQ(priority, 2);
}

/// Verify packet pool schedules inbound and supports outbound cancellation.
TEST(PacketPool, SchedulesInboundAndSupportsOutboundCancellation) {
  StaticPoolPacketManager pool(2);
  auto inbound = pool.allocNew();
  auto outbound = pool.allocNew();
  pool.queueInbound(inbound, 100);
  pool.queueOutbound(outbound, 1, 50);
  EXPECT_EQ(pool.getNextInbound(99), nullptr);
  EXPECT_EQ(pool.getOutboundByIdx(0), outbound);
  EXPECT_EQ(pool.removeOutboundByIdx(0), outbound);
  EXPECT_EQ(pool.getNextInbound(100), inbound);
  pool.free(inbound);
  pool.free(outbound);
  EXPECT_EQ(pool.getFreeCount(), 2);
}

/// Run packet pool allocation and scheduling checks.
int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
