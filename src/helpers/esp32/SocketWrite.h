#pragma once

#include <errno.h>
#include <lwip/sockets.h>
#include <stddef.h>
#include <stdint.h>

/// Try one nonblocking send. Returns bytes sent, zero for retryable errors or a negative result on failure.
inline int sendSocketBytes(int fd, const uint8_t* data, size_t length) {
  const int result = send(fd, data, length, MSG_DONTWAIT);
  if (result < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) return 0;
  return result;
}
