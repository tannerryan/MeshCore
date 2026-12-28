#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>


#define DEC 10
#define HEX 16
#define OCT 8
#define BIN 2

/// Minimal Arduino print sink for host tests.
class Print
{
public:
    virtual size_t write(uint8_t b) { return 1; }
    size_t write(const char *str)
    {
        if(str == NULL) {
            return 0;
        }
        return write((const uint8_t *) str, strlen(str));
    }
    virtual size_t write(const uint8_t *buffer, size_t size) { 
        size_t t = 0;
        for (int i = 0; i < size; i++) { t += write(buffer[i]); }
        return t;
    }
    size_t write(const char *buffer, size_t size)
    {
        return write((const uint8_t *) buffer, size);
    }

    // Host serializers use decimal integers. Let write() report partial output.
    size_t print(unsigned char v, int = DEC) { return print(static_cast<unsigned long long>(v)); }
    size_t print(int v, int = DEC) { return print(static_cast<long long>(v)); }
    size_t print(unsigned int v, int = DEC) { return print(static_cast<unsigned long long>(v)); }
    size_t print(long v, int = DEC) { return print(static_cast<long long>(v)); }
    size_t print(unsigned long v, int = DEC) { return print(static_cast<unsigned long long>(v)); }
    size_t print(long long v, int = DEC) {
        char text[24];
        snprintf(text, sizeof(text), "%lld", v);
        return write(text);
    }
    size_t print(unsigned long long v, int = DEC) {
        char text[24];
        snprintf(text, sizeof(text), "%llu", v);
        return write(text);
    }
    size_t print(double v, int precision = 2) {
        char text[64];
        const int length = snprintf(text, sizeof(text), "%.*f", precision, v);
        if (length < 0 || static_cast<size_t>(length) >= sizeof(text)) return 0;
        return write(text, length);
    }

    size_t print(char c) { return write(c); }
    size_t print(const char* str) { return write(str); }

    size_t println() { return write("\r\n"); }
    size_t println(const char* text) {
        const size_t written = print(text);
        return written + println();
    }
    
    /// Ignore flush requests in the host stub.
    virtual void flush() { /* Empty implementation for backward compatibility */ }    
};

/// Minimal byte stream contract for host tests.
class Stream: public Print
{
public:
    /// Release stream host fixture resources.
    virtual ~Stream() = default;
    /// Report no input unless a test stream overrides this method.
    virtual int available() { return 0; }
    /// Report no output capacity unless a test stream overrides this method.
    virtual int availableForWrite() { return 0; }
    /// Report end of input unless a test stream overrides this method.
    virtual int read() { return -1; }
    /// Return the default peek value unless a test stream overrides this method.
    virtual int peek() { return 0; }

    /// Copy available bytes from the simulated input stream.
    virtual size_t readBytes(char *buffer, size_t length) { 
        size_t i = 0;
        while (i < length && available()) {
            buffer[i++] = read();
        }
        return i;
    }
    /// Copy available bytes from the simulated input stream.
    virtual size_t readBytes(uint8_t *buffer, size_t length)
    {
        return readBytes((char *) buffer, length);
    }
};
