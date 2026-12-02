#pragma once

// Arduino core macros that clash with sendspin-cpp identifiers:
// - DISPLAY (Arduino.h) vs. SendspinPairingCodeChannel::DISPLAY
// - bit(b) (Arduino.h) vs. EnumSet::bit() in src/enum_set.h
// Include Arduino.h first so its include guard keeps the macros from coming back, then remove them.
#ifdef ARDUINO
  #include <Arduino.h>
#endif
#ifdef DISPLAY
  #undef DISPLAY
#endif
#ifdef bit
  #undef bit
#endif
