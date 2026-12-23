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
    /// Accept bytes through the host Print contract.
    virtual size_t write(uint8_t b) { return 1; }
    /// Accept bytes through the host Print contract.
    size_t write(const char *str)
    {
        if(str == NULL) {
            return 0;
        }
        return write((const uint8_t *) str, strlen(str));
    }
    /// Accept bytes through the host Print contract.
    virtual size_t write(const uint8_t *buffer, size_t size) { 
        size_t t = 0;
        for (int i = 0; i < size; i++) { t += write(buffer[i]); }
        return t;
    }
    /// Accept bytes through the host Print contract.
    size_t write(const char *buffer, size_t size)
    {
        return write((const uint8_t *) buffer, size);
    }

    /// Format a supported value or return zero for unused overloads.
    virtual size_t print(unsigned char b, int r = DEC) { return 0; }
    /// Format a supported value or return zero for unused overloads.
    virtual size_t print(int v, int r = DEC) {
        char text[48];
        snprintf(text, sizeof(text), "%d", v);
        return write(text);
    }
    /// Format a supported value or return zero for unused overloads.
    virtual size_t print(unsigned int v, int r = DEC) {
        char text[48];
        snprintf(text, sizeof(text), "%u", v);
        return write(text);
    }
    /// Format a supported value or return zero for unused overloads.
    virtual size_t print(long v, int r = DEC) { return 0; }
    /// Format a supported value or return zero for unused overloads.
    virtual size_t print(unsigned long v, int r = DEC) { return 0; }
    /// Format a supported value or return zero for unused overloads.
    virtual size_t print(long long v, int r = DEC) { return 0; }
    /// Format a supported value or return zero for unused overloads.
    virtual size_t print(unsigned long long v, int r = DEC) { return 0; }
    /// Format a supported value or return zero for unused overloads.
    virtual size_t print(double v, int p = 2) {
        char text[48];
        snprintf(text, sizeof(text), "%.*f", p, v);
        return write(text);
    }

    /// Format a supported value or return zero for unused overloads.
    size_t print(char c) { return write(c); }
    /// Format a supported value or return zero for unused overloads.
    size_t print(const char* str) { return write(str); }

    /// Pass a line break through the host Print contract.
    size_t println() { return write("\r\n"); }
    /// Pass a line break through the host Print contract.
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
