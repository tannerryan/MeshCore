#pragma once

#include <Arduino.h>
#include <Mesh.h>

/// Pair a mesh group channel with its local display name.
struct ChannelDetails {
  mesh::GroupChannel channel;
  char name[32];
};
