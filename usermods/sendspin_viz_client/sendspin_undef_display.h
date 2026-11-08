#pragma once

// Arduino core defines DISPLAY, which clashes with sendspin-cpp (SendspinPairingCodeChannel::DISPLAY).
// Include Arduino.h first so its include guard keeps the macro from coming back, then remove it.
#ifdef ARDUINO
  #include <Arduino.h>
#endif
#ifdef DISPLAY
  #undef DISPLAY
#endif