#pragma once
#include <cstdint>

namespace openosc::generator {
// Unquoted hex, two digits per byte. Scratch only: never commit this bank as an AWG.
inline unsigned uartOnce(const char *hex, uint16_t high, uint16_t (&samples)[1024]) {
    if (!high || high > 4095 || !*hex) return 0;
    unsigned n = 0;
    for (unsigned i = 0; i < 4; ++i) samples[n++] = high;
    for (unsigned count = 0; *hex; ++count) {
        if (count == 64) return 0;
        unsigned byte = 0;
        for (unsigned digit = 0; digit < 2; ++digit) {
            const char c = *hex++;
            byte <<= 4;
            if (c >= '0' && c <= '9') byte |= c - '0';
            else if (c >= 'a' && c <= 'f') byte |= c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') byte |= c - 'A' + 10;
            else return 0;
        }
        samples[n++] = 0;
        for (unsigned bit = 0; bit < 8; ++bit)
            samples[n++] = byte & (1U << bit) ? high : 0;
        samples[n++] = high;
    }
    // TC means the final DHR write, not the final analog conversion. The last
    // stop bit must already have spent a full tick at the pin before TC.
    for (unsigned i = 0; i < 4; ++i) samples[n++] = high;
    return n;
}
}
