#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <vector>
#include <utility>
#define HIGH 1
#define LOW 0
#define OUTPUT 1
typedef uint8_t byte;
struct Seg { int level; unsigned us; };
extern std::vector<Seg> g_trace; extern int g_level; extern bool g_irqOff;
inline void pinMode(uint8_t, uint8_t) {}
inline void digitalWrite(uint8_t, uint8_t v) { g_level = v; }
inline void delayMicroseconds(unsigned us) {
  if (!g_trace.empty() && g_trace.back().level == g_level) g_trace.back().us += us; else g_trace.push_back({g_level, us});
}
inline void noInterrupts() { g_irqOff = true; }
inline void interrupts() { g_irqOff = false; }
inline void delay(unsigned long) {}
inline unsigned long millis() { return 0; }
inline long random(long a) { return rand() % a; }
inline long random(long a, long b) { return a + rand() % (b - a); }
