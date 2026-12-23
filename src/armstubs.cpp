// Weak syscall stubs satisfy ARM toolchain references when no C library I/O is used.
/// Reports that closing a file is unavailable.
extern "C" __attribute__((weak)) int _close(int fd)  { return -1; }
/// Returns a neutral offset for an unavailable seek operation.
extern "C" __attribute__((weak)) int _lseek(int fd, int offset, int whence) { return 0; }
/// Returns zero bytes for an unavailable read operation.
extern "C" __attribute__((weak)) int _read(int fd, char *buf, int len)  { return 0; }
/// Returns a neutral status for an unavailable file-stat operation.
extern "C" __attribute__((weak)) int _fstat(int fd, struct stat *st) { return 0; }
/// Reports that the stub descriptor is interactive.
extern "C" __attribute__((weak)) int _isatty(int fd) { return 1; }
/// Returns the stub process identifier.
extern "C" __attribute__((weak)) int _getpid(void) { return 1; }
/// Reports that process signalling is unavailable.
extern "C" __attribute__((weak)) int _kill(int pid, int sig) { return -1; }
