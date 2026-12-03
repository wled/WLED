// Traces G35Arduino set_color() on the host via stub/Arduino.h and prints each frame as 26 bits.
#include <cstdio>
#include "G35String.h"
std::vector<Seg> g_trace; int g_level = 0; bool g_irqOff = false;
int main(int argc, char** argv) {
  G35String s(13, 50);
  unsigned bulb, inten, r, g, b;
  while (scanf("%u %u %u %u %u", &bulb, &inten, &r, &g, &b) == 5) {
    g_trace.clear(); g_level = 0;
    s.set_color((uint8_t)bulb, (uint8_t)inten, COLOR(r, g, b));
    // expected: HIGH(short) then 26 x [LOW(a) HIGH(b)] then LOW(end)
    if (g_trace.size() != 1 + 52 + 1) { printf("BADLEN %zu\n", g_trace.size()); continue; }
    if (g_trace[0].level != 1 || g_trace[0].us != 7 || g_trace.back().level != 0 || g_trace.back().us != 40) { printf("BADFRAME\n"); continue; }
    char bits[27] = {0};
    bool ok = true;
    for (int i = 0; i < 26; i++) {
      Seg lo = g_trace[1 + 2*i], hi = g_trace[2 + 2*i];
      if (lo.level != 0 || hi.level != 1) ok = false;
      if (lo.us == 7 && hi.us == 17) bits[i] = '0';
      else if (lo.us == 17 && hi.us == 7) bits[i] = '1';
      else ok = false;
    }
    printf("%s\n", ok ? bits : "BADBITS");
  }
}
