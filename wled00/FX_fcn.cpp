/*
  WS2812FX_fcn.cpp contains all utility functions
  Harm Aldick - 2016
  www.aldick.org

  Copyright (c) 2016  Harm Aldick
  Licensed under the EUPL v. 1.2 or later
  Adapted from code originally licensed under the MIT license

  Modified heavily for WLED
*/
#include "wled.h"
#include "FXparticleSystem.h"  // TODO: better define the required function (mem service) in FX.h?
#include "colors.h"

/*
  Custom per-LED mapping has moved!

  Create a file "ledmap.json" using the edit page.

  this is just an example (30 LEDs). It will first set all even, then all uneven LEDs.
  {"map":[
  0, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24, 26, 28,
  1, 3, 5, 7, 9, 11, 13, 15, 17, 19, 21, 23, 25, 27, 29]}

  another example. Switches direction every 5 LEDs.
  {"map":[
  0, 1, 2, 3, 4, 9, 8, 7, 6, 5, 10, 11, 12, 13, 14,
  19, 18, 17, 16, 15, 20, 21, 22, 23, 24, 29, 28, 27, 26, 25]}
*/

static_assert(MAX_NUM_SEGMENTS >= WLED_MAX_BUSSES, "Max segments must be at least max number of busses!");


///////////////////////////////////////////////////////////////////////////////
// Segment class implementation
///////////////////////////////////////////////////////////////////////////////
unsigned      Segment::_usedSegmentData   = 0U; // amount of RAM all segments use for their data[]
uint16_t      Segment::maxWidth           = DEFAULT_LED_COUNT;
uint16_t      Segment::maxHeight          = 1;
unsigned      Segment::_vLength           = 0;
unsigned      Segment::_vWidth            = 0;
unsigned      Segment::_vHeight           = 0;
uint32_t      Segment::_currentColors[NUM_COLORS] = {0,0,0};
CRGBPalette16 Segment::_currentPalette    = CRGBPalette16();
CRGBPalette16 Segment::_randomPalette     = generateRandomPalette();  // was CRGBPalette16(DEFAULT_COLOR);
CRGBPalette16 Segment::_newRandomPalette  = generateRandomPalette();  // was CRGBPalette16(DEFAULT_COLOR);
uint16_t      Segment::_lastPaletteChange = 0; // in seconds; perhaps it should be per segment
uint16_t      Segment::_lastPaletteBlend  = 0; // in millis

bool     Segment::_modeBlend = false;
uint16_t Segment::_clipStart = 0;
uint16_t Segment::_clipStop = 0;
uint8_t  Segment::_clipStartY = 0;
uint8_t  Segment::_clipStopY = 1;

// copy constructor
Segment::Segment(const Segment &orig) {
  //DEBUG_PRINTF_P(PSTR("-- Copy segment constructor: %p -> %p\n"), &orig, this);
  memcpy((void*)this, (void*)&orig, sizeof(Segment));
  _t   = nullptr; // copied segment cannot be in transition
  name = nullptr;
  data = nullptr;
  _dataLen = 0;
  pixels = nullptr;
#ifndef WLED_DISABLE_MODIFIERS
  mods = nullptr;
  modCnt = 0;
#endif
  if (!stop) return;  // nothing to do if segment is inactive/invalid
  if (orig.pixels) {
    // allocate pixel buffer: prefer IRAM/PSRAM
    pixels = static_cast<uint32_t*>(allocate_buffer(orig.length() * sizeof(uint32_t), BFRALLOC_PREFER_PSRAM | BFRALLOC_NOBYTEACCESS));
    if (pixels) {
      memcpy(pixels, orig.pixels, sizeof(uint32_t) * orig.length());
      if (orig.name) { name = static_cast<char*>(allocate_buffer(strlen(orig.name)+1, BFRALLOC_PREFER_PSRAM)); if (name) strcpy(name, orig.name); }
      if (orig.data) { if (allocateData(orig._dataLen)) memcpy(data, orig.data, orig._dataLen); }
#ifndef WLED_DISABLE_MODIFIERS
      copyMods(orig);
#endif
    } else {
      DEBUGFX_PRINTLN("!!! Not enough RAM for pixel buffer !!!");
      errorFlag = ERR_NORAM_PX;
      stop = 0; // mark segment as inactive/invalid
    }
  } else stop = 0; // mark segment as inactive/invalid
}

// move constructor
Segment::Segment(Segment &&orig) noexcept {
  //DEBUG_PRINTF_P(PSTR("-- Move segment constructor: %p -> %p\n"), &orig, this);
  memcpy((void*)this, (void*)&orig, sizeof(Segment));
  orig._t   = nullptr; // old segment cannot be in transition any more
  orig.name = nullptr;
  orig.data = nullptr;
  orig._dataLen = 0;
  orig.pixels = nullptr;
#ifndef WLED_DISABLE_MODIFIERS
  orig.mods = nullptr;
  orig.modCnt = 0;
#endif
}

// copy assignment
Segment& Segment::operator= (const Segment &orig) {
  //DEBUG_PRINTF_P(PSTR("-- Copying segment: %p -> %p\n"), &orig, this);
  if (this != &orig) {
    // clean destination
    if (name) { p_free(name); name = nullptr; }
    stopTransition(); // delete _t
    clearMods();
    deallocateData();
    p_free(pixels);
    pixels = nullptr;
    // copy source
    memcpy((void*)this, (void*)&orig, sizeof(Segment));
    // erase pointers to allocated data
    data = nullptr;
    _dataLen = 0;
#ifndef WLED_DISABLE_MODIFIERS
    mods = nullptr;
    modCnt = 0;
#endif
    if (!stop) return *this;  // nothing to do if segment is inactive/invalid
    // copy source data
    if (orig.pixels) {
      // allocate pixel buffer: prefer IRAM/PSRAM
      pixels = static_cast<uint32_t*>(allocate_buffer(orig.length() * sizeof(uint32_t), BFRALLOC_PREFER_PSRAM | BFRALLOC_NOBYTEACCESS));
      if (pixels) {
        memcpy(pixels, orig.pixels, sizeof(uint32_t) * orig.length());
        if (orig.name) { name = static_cast<char*>(allocate_buffer(strlen(orig.name)+1, BFRALLOC_PREFER_PSRAM)); if (name) strcpy(name, orig.name); }
        if (orig.data) { if (allocateData(orig._dataLen)) memcpy(data, orig.data, orig._dataLen); }
#ifndef WLED_DISABLE_MODIFIERS
        copyMods(orig);
#endif
      } else {
        DEBUG_PRINTLN("!!! Not enough RAM for pixel buffer !!!");
        errorFlag = ERR_NORAM_PX;
        stop = 0; // mark segment as inactive/invalid
      }
    } else stop = 0; // mark segment as inactive/invalid
  }
  return *this;
}

// move assignment
Segment& Segment::operator= (Segment &&orig) noexcept {
  //DEBUG_PRINTF_P(PSTR("-- Moving segment: %p -> %p\n"), &orig, this);
  if (this != &orig) {
    if (name) { p_free(name); name = nullptr; } // free old name
    stopTransition(); // delete _t
    clearMods();
    deallocateData(); // free old runtime data
    p_free(pixels);   // free old pixel buffer
    // move source data
    memcpy((void*)this, (void*)&orig, sizeof(Segment));
    orig.name = nullptr;
    orig.data = nullptr;
    orig._dataLen = 0;
    orig.pixels = nullptr;
    orig._t = nullptr; // old segment cannot be in transition
#ifndef WLED_DISABLE_MODIFIERS
    orig.mods = nullptr;
    orig.modCnt = 0;
#endif
  }
  return *this;
}

// allocates effect data buffer on heap and initialises (erases) it
bool Segment::allocateData(size_t len) {
  if (len == 0) return false;    // nothing to do
  if (data && _dataLen >= len) { // already allocated enough (reduce fragmentation)
    if (call == 0) {
        //DEBUG_PRINTF_P(PSTR("--   Clearing data (%d): %p\n"), len, this);
        memset(data, 0, len);  // erase buffer if called during effect initialisation
        return true; // no need to reallocate
    }
    else
      return true;
  }
  //DEBUG_PRINTF_P(PSTR("--   Allocating data (%d): %p\n"), len, this);
  // limit to MAX_SEGMENT_DATA if there is no PSRAM, otherwise prefer functionality over speed
  #ifndef BOARD_HAS_PSRAM
  if (Segment::getUsedSegmentData() + len - _dataLen > MAX_SEGMENT_DATA) {
    // not enough memory
    DEBUG_PRINTF_P("SegmentData limit reached: %d/%d\n", len, Segment::getUsedSegmentData());
    errorFlag = ERR_NORAM;
    return false;
  }
  #endif

  if (data) {
    d_free(data); // free data and try to allocate again (segment buffer may be blocking contiguous heap)
    Segment::addUsedSegmentData(-_dataLen); // subtract buffer size
  }

  data = static_cast<byte*>(allocate_buffer(len, BFRALLOC_PREFER_DRAM | BFRALLOC_CLEAR)); // prefer DRAM over PSRAM for speed

  if (data) {
    Segment::addUsedSegmentData(len);
    _dataLen = len;
    //DEBUG_PRINTF_P(PSTR("---  Allocated data (%p): %d/%d -> %p\n"), this, len, Segment::getUsedSegmentData(), data);
    return true;
  }
  // allocation failed
  DEBUG_PRINTLN("!!! Allocation failed. !!!");
  errorFlag = ERR_NORAM;
  return false;
}

void Segment::deallocateData() {
  if (!data) { _dataLen = 0; return; }
  if ((Segment::getUsedSegmentData() > 0) && (_dataLen > 0)) { // check that we don't have a dangling / inconsistent data pointer
    //DEBUG_PRINTF_P(PSTR("---  Released data (%p): %d/%d -> %p\n"), this, _dataLen, Segment::getUsedSegmentData(), data);
    d_free(data);
  } else {
    DEBUG_PRINTF_P("---- Released data (%p): inconsistent UsedSegmentData (%d/%d), cowardly refusing to free nothing.\n", this, _dataLen, Segment::getUsedSegmentData());
  }
  data = nullptr;
  Segment::addUsedSegmentData(-_dataLen); // addUsedSegmentData guards agains negative and sets zero if underrun so this is safe
  _dataLen = 0;
}

/**
  * If reset of this segment was requested, clears runtime
  * settings of this segment.
  * Must not be called while an effect mode function is running
  * because it could access the data buffer and this method
  * may free that data buffer.
  */
void Segment::resetIfRequired() {
  if (!reset || !isActive()) return;
  //DEBUG_PRINTF_P(PSTR("-- Segment reset: %p\n"), this);
  if (data && _dataLen > 0) {
    if (_dataLen > FAIR_DATA_PER_SEG) deallocateData(); // do not keep large allocations
    else memset(data, 0, _dataLen);  // can prevent heap fragmentation
    DEBUG_PRINTF_P("-- Segment %p reset, data cleared\n", this);
  }
  if (pixels) for (size_t i = 0; i < length(); i++) pixels[i] = BLACK; // clear pixel buffer
  freeModBufs();
  step = 0; call = 0; aux0 = 0; aux1 = 0;
  reset = false;
  #ifdef WLED_ENABLE_GIF
  endImagePlayback(this);
  #endif
}

void Segment::loadPalette(CRGBPalette16 &targetPalette, uint8_t pal) {
  // there is one randomly generated palette (1) followed by 4 palettes created from segment colors (2-5)
  // those are followed by 7 fastled palettes (6-12) and GRADIENT_PALETTE_COUNT built in gradient palettes
  // then come user custom palettes (IDs <=200) and usermod palettes (IDs 201-255), both growing downward from their respective base IDs
  // palette 0 is a varying palette depending on effect and may be replaced by segment's color if so
  // instructed in color_from_palette()
  if (pal == 0) pal = _default_palette; // _default_palette is set in setMode(), differs depending on effect
  const int umCount   = usermodPalettes.size();
  const int custCount = customPalettes.size();
  if (pal >= FIXED_PALETTE_COUNT) {
    if (pal > WLED_CUSTOM_PALETTE_ID_BASE) { // usermod range (IDs 201-255)
      if ((WLED_USERMOD_PALETTE_ID_BASE - pal) >= umCount) pal = 0;
    } else { // custom range
      if ((WLED_CUSTOM_PALETTE_ID_BASE - pal) >= custCount) pal = 0;
    }
  }
  switch (pal) {
    case 0: //default palette. Exceptions for specific effects above
      targetPalette = PartyColors_gc22;
      break;
    case 1: //randomly generated palette
      targetPalette = _randomPalette; //random palette is generated at intervals in handleRandomPalette()
      break;
    case 2: {//primary color only
      CRGB prim = colors[0];
      targetPalette = CRGBPalette16(prim);
      break;}
    case 3: {//primary + secondary
      CRGB prim = colors[0];
      CRGB sec  = colors[1];
      targetPalette = CRGBPalette16(prim,prim,sec,sec);
      break;}
    case 4: {//primary + secondary + tertiary
      CRGB prim = colors[0];
      CRGB sec  = colors[1];
      CRGB ter  = colors[2];
      targetPalette = CRGBPalette16(ter,sec,prim);
      break;}
    case 5: {//primary + secondary (+tertiary if not off), more distinct
      CRGB prim = colors[0];
      CRGB sec  = colors[1];
      if (colors[2]) {
        CRGB ter = colors[2];
        targetPalette = CRGBPalette16(prim,prim,prim,prim,prim,sec,sec,sec,sec,sec,ter,ter,ter,ter,ter,prim);
      } else {
        targetPalette = CRGBPalette16(prim,prim,prim,prim,prim,prim,prim,prim,sec,sec,sec,sec,sec,sec,sec,sec);
      }
      break;}
    default: //progmem palettes
      if (pal > WLED_CUSTOM_PALETTE_ID_BASE) { // usermod palette
        targetPalette = usermodPalettes[WLED_USERMOD_PALETTE_ID_BASE - pal].palette;
      } else if (pal >= FIXED_PALETTE_COUNT) { // user custom palette
        targetPalette = customPalettes[WLED_CUSTOM_PALETTE_ID_BASE - pal];
      } else if (pal < DYNAMIC_PALETTE_COUNT + FASTLED_PALETTE_COUNT) { // palette 6 - 12, fastled palettes
        targetPalette = *fastledPalettes[pal - DYNAMIC_PALETTE_COUNT];
      } else {
        byte tcp[72];
        memcpy_P(tcp, (byte*)pgm_read_dword(&(gGradientPalettes[pal - (DYNAMIC_PALETTE_COUNT + FASTLED_PALETTE_COUNT)])), sizeof(tcp));
        targetPalette.loadDynamicGradientPalette(tcp);
      }
      break;
  }
}

void Segment::handleTransition() {
  updateTransitionProgress();
  if (isInTransition() && !strip.isPoweringOff()) {
    // end transitions if completed but wait for a global power-off transition to complete to avoid revealing pixels (see blendSegment() blanking)
    const bool spatialDone = spatialProgress() == (_t->_flags & TRANSITION_FLAG_REVERSED ? 0 : 0xFFFFU);    
    if (_t->_oldSegment && spatialDone) {
      delete _t->_oldSegment; _t->_oldSegment = nullptr;
    }
    if (spatialDone && fadeProgress() == 0xFFFFU) {
      stopTransition(); // Transition frees a kept copy
    }
  }
}

/* Note on how transitions work:
  There are three transition channels: global on strip level that handles global brightness fading and triggering of segment spatial transitions (see led.cpp)
  on segment level there are two independent channels: a fade channel (_fadeProgress) that handles opacity/brightness & CCT (and colors/palette if FADE or as a fallback)
  and a spatial channel (_progress) that handles FX blending and swipe/push/etc. using a copy of the previous segment (aka oldSegment).
  FX transitions always need the oldSegment but can be spatial or fade and always use the spatial channel.
  There are many "special rules" that apply to handle transition updates i.e. calling startTransition() while a transition is already running.
  In general the transition logic was chosen to avoid glitches or flashing while allowing segments to act as individual "lights".
  Here is a short summary of the rules:
  - Segment opacity or global brightness always uses fade, they can run in parallel to any other transition (and even parallel to each other)
  - Off transition takes priority, in general no other transitions are allowed to simplify the logic, "offMode" is set once the global off finishes
    since this would require careful sync to spatial transition, the segment is held in transition until global finishes (see handleTransition() & blendSegment())
  - On strip level, there are flags to check for global on/off transitions which are set in toggleOnOff()
  - A global transition is started in stateUpdated() and triggers segment transitions if needed for spatial transitions
  - When a spatial on/off transition is triggered during an ongoing on/off transition, it is reversed by inverting the transition style (e.g. swipe-right becomes swipe-left)
  - Fade transitions continue from the current blend state if issued during a running transition
  - If a spatial transition is running it is never restarted. A subsequent change is deferred to the fade channel instead
  - For more details, see the comments throughout the code
*/

// startTransition() is called before changing a sement parameter, it captures the current state into _t and/or _t->_oldSegment and starts/updates transition timers.
// note: _t has the temporary "from" segment value(s) and the current segment holds the "to" values which are set after the transition starts.
//       the transition has two independent channels:
//       the fade channel (_fadeStart/_fadeDur/_fadeProgress) crossfades colors, palette, CCT and opacity and never needs a segment copy
//       the spatial channel (_spatialStart/_spatialDur/_progress and _oldSegment) renders wipe/push/etc. using a copy of the current state (oldSegment)
// kind: low nibble = TRANSITION_KIND_x identifying which change triggered the transition (determines whether a segment copy is needed)
//       high nibble = TRANSITION_POWER_x flags: POWER_ON/POWER_OFF = global on/off, POWER_TOGGLE = segment on/off (both flags are set)

void Segment::startTransition(uint16_t dur, uint8_t kind) {
  const uint8_t power = kind & TRANSITION_POWER_MASK;       // power flags (TRANSITION_POWER_*)
  kind &= TRANSITION_KIND_MASK;                             // strip the power flags
  const bool targetOn = power == TRANSITION_POWER_TOGGLE ? !on : power == TRANSITION_POWER_ON; // target on-state for power transitions
  // check if we even need to start a transition: abort if transitions disabled, not an active segment or not in an on state (unless this is a power-on request)
  if (dur == 0 || !isActive() || ((power != TRANSITION_POWER_TOGGLE) && !on)) {
    return;
  }
  // check if we need a copy of current segment: only effect transitions and transitions using a spatial (non-FADE) style
  const bool segmentCopy = kind == TRANSITION_KIND_EFFECT || (kind != TRANSITION_KIND_FADE && blendingStyle != TRANSITION_FADE);
  // helper lambda function to capture current _bri/_cct and optionally _colors to the segments transitions (_t) state  TDODO: needs refinement
  const auto captureBlend = [&](unsigned long fadeStart) {
    for (unsigned i = 0; i < NUM_COLORS; i++) _t->_colors[i] = color_blend16(_t->_colors[i], colors[i], _t->_fadeProgress);
    _t->_bri       = currentBri();
    _t->_cct       = currentCCT();
    _t->_prevPaletteBlends = 0;
    _t->_fadeDur   = dur;
    _t->_fadeStart = fadeStart;
  };

  // create a copy of the current segment to be used for spatial transitions (FX, palette, color, opacity, CCT)
  const auto createOldSegment = [&](uint16_t colorProgress) {
    if (_t->_oldSegment) { delete _t->_oldSegment; _t->_oldSegment = nullptr; }
    _t->_oldSegment = new(std::nothrow) Segment(*this); // store/copy current segment settings
    if (_t->_oldSegment) {
      for (unsigned i = 0; i < NUM_COLORS; i++) _t->_oldSegment->colors[i] = color_blend16(_t->_colors[i], colors[i], colorProgress);
      _t->_oldSegment->opacity = currentBri(); // capture current opacity in case it was being faded
      _t->_oldSegment->cct     = currentCCT(); // capture current CCT in case it was being faded
      if (!_t->_oldSegment->isActive()) { delete _t->_oldSegment; _t->_oldSegment = nullptr; } // pixel buffer allocation failed, use fallback
    }
    return _t->_oldSegment != nullptr;
  };

  if (isInTransition()) {
    // re-targeting a running transition: fade restarts, starting from current blend; a running spatial transition continues to completion
    if (!power) {
      // opacity/CCT/color/palette/FX change: rebase fades to the current visual blend and restart it (no jump). A running spatial transition continues
      if (segmentCopy && _t->_oldSegment == nullptr) {
        // no old segment means a fade transition is going on (color, palette, opacity, cct), capture current state into the old segment
        if (createOldSegment(_t->_fadeProgress)) {
          _t->_spatialStart = millis(); // start spatial transition (fading continues on current segment)
          _t->_spatialDur   = dur;
          DEBUGFX_PRINTF_P("-- Updated transition with segment copy: S=%p T(%p) O[%p] OP[%p]\n", this, _t, _t->_oldSegment, _t->_oldSegment->pixels);
        } else {
          // not enough RAM for segment copy: degrade to pure fade instead of dropping the transition
          captureBlend(millis()); // rebase fade channel to the current visual blend and restart it
        }
      }
      else if (_t->_spatialProgress > 0 || _t->_oldSegment == nullptr) {
        // note: if spatialProgress == 0, do not capture captureBlend(): for example an FX change also changes palette, we do not want that to fade in prallel
        if (!fadeTransitionActive() && _t->_oldSegment != nullptr) {
          // spatial transition with no fade running: enable fade and let the spatial transition continue. Need to capture the current "revealed" state i.e. copy segment colors to _t
          for (unsigned i = 0; i < NUM_COLORS; i++) _t->_colors[i] = colors[i]; // rebase transition colors&palette from current final state
          loadPalette(_t->_palT, palette);
        }
        captureBlend(millis()); // restart fade channel from the current visual state
        if (segmentCopy) {
          // if this is a deferred spatial request align fade duration with ongoing spatial channel
          const unsigned remainingProgress = (_t->_flags & TRANSITION_FLAG_REVERSED) ? _t->_spatialProgress : invertProgress(_t->_spatialProgress);
          _t->_fadeDur = ((uint32_t)_t->_spatialDur * remainingProgress) / 0xFFFFU;
        }
      }
      return;
    }
    // power transition (on or off) request
    if (_t->_flags & TRANSITION_FLAG_POWER) {
      // power transition request (per segment or global) during an ongoing power transition
      if (targetOn == ((_t->_flags & TRANSITION_FLAG_POWER_ON) != 0)) return; // same target re-issued, let the running transition finish
      if (blendingStyle != TRANSITION_FADE) {
        // already in a power transition reverse the animation: setting the REVERSED flag inverts the transition style
        // the timeline is flipped so it continues smoothly: e.g. 20%-on swipe-right becomes a 80% off swipe-left
        _t->_flags ^= TRANSITION_FLAG_REVERSED;
        unsigned prog  = (_t->_flags & TRANSITION_FLAG_REVERSED) ? invertProgress(_t->_spatialProgress) : _t->_spatialProgress; // "used time"
         _t->_spatialDur = dur;
        _t->_spatialStart = millis() - ((prog * dur) / 0xFFFFU);
        _t->_fadeDur = 0; // disable fading (any ongoing fade completes immediately)
        createOldSegment(0xFFFFU); // create a fresh copy from the final state which is currently displayed
      } else captureBlend(millis()); // capture current fade status and restart fade when toggling
      if (power == TRANSITION_POWER_TOGGLE) {
        // segment-level on/off
        if (_t->_oldSegment) {
          if (strip.isPoweringOff()) _t->_flags ^= TRANSITION_FLAG_POWER_ON; // flip POWER_ON flag, it is flipped back below, we need it to stay off if a segment is turned on during global off
          _t->_oldSegment->opacity = opacity;
          _t->_oldSegment->cct = cct;
        }
      }
      _t->_flags ^= TRANSITION_FLAG_POWER_ON; // flip POWER_ON flag
    } else {
      // global or segment on/off initiated: stop ongoing segment transition immediately, we do need the spatial channel and want to start a new transition
      if (_t->_oldSegment) { delete _t->_oldSegment; _t->_oldSegment = nullptr; }
      captureBlend(millis()); // rebase transition values to current visual blend before starting the new power transition
      if (segmentCopy) {
        if (createOldSegment(0xFFFFU)) { // spatial transition, need a fresh copy (colors as-is, old side captures the current transition brightness)
          _t->_spatialStart = millis();
          _t->_spatialDur   = dur;
          _t->_fadeDur = 0; // non-fade power transition, do not fade anything but reveal the final state (same as a fresh power start)
          DEBUGFX_PRINTF_P("-- Restarted power transition: S=%p T(%p) O[%p] OP[%p]\n", this, _t, _t->_oldSegment, _t->_oldSegment->pixels);
        } else {
          // not enough RAM for segment copy: degrade to pure fade (restarted above) instead of dropping the transition
          _t->_spatialStart = 0; // disables the spatial channel and uses fade instead
        }
      } else {
        // FADE blending: the fade channel (restarted above) carries the power transition
        _t->_spatialStart = 0; // FADE blending: disables the spatial channel and uses fade instead
      }
      _t->_flags = TRANSITION_FLAG_POWER | (targetOn ? TRANSITION_FLAG_POWER_ON : 0);
    }
    return;
  }
  // no previous transition running, start by allocating memory for transition values
  _t = new(std::nothrow) Transition(dur);
  if (_t) {
    if (on) _t->_bri = opacity; // if segment is on, start from current opacity instead of the default 0 for proper opacity fade
    if (blendingStyle != TRANSITION_FADE && power) {
      _t->_fadeDur = 0; // if non-fade power transition, do not fade anything but reveal the final state
    }
    _t->_cct = cct;
    _t->_palette = palette;
    _t->_flags = power ? TRANSITION_FLAG_POWER | (targetOn ? TRANSITION_FLAG_POWER_ON : 0) : 0;
    loadPalette(_t->_palT, palette); // load target palette, will be blended in beginDraw() if FADE is used
    for (int i=0; i<NUM_COLORS; i++) _t->_colors[i] = colors[i];
    if (segmentCopy) createOldSegment(0xFFFFU); // spatial transition, create copy of current segment (falls back to fade if this fails)
    if (_t->_oldSegment) {
      DEBUGFX_PRINTF_P("-- Started transition: S=%p T(%p) O[%p] OP[%p]\n", this, _t, _t->_oldSegment, _t->_oldSegment->pixels);
    } else {
      _t->_spatialStart = 0; // disables the spatial channel and use fade i.e. enable fadeTransitionActive()
      DEBUGFX_PRINTF_P("-- Started transition without old segment: S=%p T(%p)\n", this, _t);
    }
  }
}

void Segment::stopTransition() {
  if (_t == nullptr) return; // no ongoing transition
  DEBUG_PRINTF_P("-- Stopping transition: S=%p T(%p) O[%p]\n", this, _t, _t->_oldSegment);
  delete _t;
  _t = nullptr;
}

// sets transition progress variables (0-65535) based on time passed since transition start
void Segment::updateTransitionProgress() const {
  if (isInTransition()) {
    _t->_spatialProgress = _t->_fadeProgress = 0xFFFFU;
    unsigned diff = millis() - _t->_spatialStart;
    if (_t->_spatialDur > 0 && diff < _t->_spatialDur) _t->_spatialProgress = diff * 0xFFFFU / _t->_spatialDur;
    if (_t->_flags & TRANSITION_FLAG_REVERSED) _t->_spatialProgress = invertProgress(_t->_spatialProgress);
    diff = millis() - _t->_fadeStart;
    if (_t->_fadeDur > 0 && diff < _t->_fadeDur) _t->_fadeProgress = diff * 0xFFFFU / _t->_fadeDur;
    // Fade transitions are never calculated reversed: instead we adjust the target and timing in startTranstion(.)
  }
}

// will return segment's CCT during a transition
// isPreviousMode() is actually not implemented for CCT in strip.service() as WLED does not support per-pixel CCT
uint8_t Segment::currentCCT() const {
  unsigned prog = fadeProgress();
  if (prog < 0xFFFFU) {
    // fade channel always crossfades CCT (never needs a segment copy)
    return (cct * prog + (_t->_cct * (0xFFFFU - prog))) / 0xFFFFU;
  }
  return cct;
}

// will return segment's opacity during a transition (blending it with old in case of FADE transition)
uint8_t Segment::currentBri() const {
  unsigned prog = fadeProgress();
  unsigned curBri = on ? opacity : 0;
  if (prog < 0xFFFFU) {
    curBri = (prog * curBri + _t->_bri * (0xFFFFU - prog)) / 0xFFFFU;
  }
  return curBri;
}

// pre-calculate drawing parameters for faster access (based on the idea from @softhack007 from MM fork)
// and blends colors and palettes if necessary
// prog is the progress of the fade channel (0-65535) and is passed to the function as it may be called in the context of old segment
// which does not have transition structure
void Segment::beginDraw(uint16_t prog) {
  setDrawDimensions();
  // load colors into _currentColors
  for (unsigned i = 0; i < NUM_COLORS; i++) _currentColors[i] = colors[i];
  // load palette into _currentPalette
  loadPalette(Segment::_currentPalette, palette);

  // color&palette fade blending: if using FADE or if changed during an ongoing spatial (swipe etc.) transition i.e. fadeTransitionActive()
  if (isInTransition() && prog < 0xFFFFU && fadeTransitionActive()) {
    // blend colors
    for (unsigned i = 0; i < NUM_COLORS; i++) _currentColors[i] = color_blend16(_t->_colors[i], colors[i], prog);
    // blend palettes
    // there are about 255 blend passes of 48 "blends" to completely blend two palettes (in _dur time)
    // minimum blend time is 100ms maximum is 65535ms
    unsigned noOfBlends = ((255U * prog) / 0xFFFFU) - _t->_prevPaletteBlends;
    if (noOfBlends > 255) noOfBlends = 255; // safety check
    for (unsigned i = 0; i < noOfBlends; i++, _t->_prevPaletteBlends++) nblendPaletteTowardPalette(_t->_palT, Segment::_currentPalette, 48);
    Segment::_currentPalette = _t->_palT; // copy transitioning/temporary palette
  }
}

// relies on WS2812FX::service() to call it for each frame
void Segment::handleRandomPalette() {
  constexpr uint32_t PALETTE_BLEND_DONE_MS = 5000; // gap since last blend that marks "blending finished" (must be larger than potential stalls)
  uint32_t now    = millis();
  uint16_t now_s  = now / 1000U;    // 16 bit seconds (wraps after ~18h 12min)
  uint16_t now_ms = (uint16_t)now;  // 16 bit millis (wraps every ~65s)

  // is it time to generate a new palette? (16 bit unsigned subtraction is wrap-safe)
  if ((uint16_t)(now_s - Segment::_lastPaletteChange) > randomPaletteChangeTime) {
    Segment::_newRandomPalette  = useHarmonicRandomPalette ? generateHarmonicRandomPalette(Segment::_randomPalette) : generateRandomPalette();
    Segment::_lastPaletteChange = now_s;
    Segment::_lastPaletteBlend  = now_ms; // blend clock starts now, blending starts if "passes" > 0 (not on this call)
  }

  uint16_t elapsed = now_ms - Segment::_lastPaletteBlend;  // wrap-safe
  if (elapsed >= PALETTE_BLEND_DONE_MS) return; // a large gap means blending is finished (we set the gap below)

  // Worst case two palettes need 255 passes of nblendPaletteTowardPalette(.., 48), on average its much less
  // we try to respect the transition time by spreading 255 passes over it (very inaccurate on average)
  uint32_t transitionTime = strip.getTransition() + 1;  // +1ms to avoid division by zero
  unsigned passes = ((uint32_t)elapsed * 255U) / transitionTime; // note: at max transition time, passes = 1 if elapsed > ~256ms
  if (passes == 0) return; // not yet time to blend
  else if (passes > 255) passes = 255; // more passes can't change anything

  Segment::_lastPaletteBlend = now_ms; // this drops any fractional remainder: we ignore that to compensate for the "255 passes" blunder

  // blend the palette: use 48 steps so all palette entries converge evenly
  for (unsigned i = 0; i < passes; i++) nblendPaletteTowardPalette(Segment::_randomPalette, Segment::_newRandomPalette, 48);
  // check if done, mark blending as finished by moving the blend clock "far" into the past
  if (memcmp(&Segment::_randomPalette, &Segment::_newRandomPalette, sizeof(CRGBPalette16)) == 0)
    Segment::_lastPaletteBlend = now_ms - PALETTE_BLEND_DONE_MS;
}

// sets Segment geometry (length or width/height and grouping, spacing and offset as well as 2D mapping)
// strip must be suspended (strip.suspend()) before calling this function
// this function may call fill() to clear pixels if spacing or mapping changed (which requires setting _vWidth, _vHeight, _vLength or beginDraw())
void Segment::setGeometry(uint16_t i1, uint16_t i2, uint8_t grp, uint8_t spc, uint16_t ofs, uint16_t i1Y, uint16_t i2Y, uint8_t m12) {
  // Sanitise inputs
  if (i2 <= i1) { // For any values, this means deactivate the segment; we check i2 before i1 for this case
    i2 = 0;
  } 

  // If i1 is invalid, use old value
  // Valid range is inside maxWidth, or in trailing segment range
  if ((i1 >= Segment::maxWidth) && (i1 < Segment::maxWidth*Segment::maxHeight || i1 >= strip.getLengthTotal())) {
    i1 = start;
  }

  // Check i2 validity
  if (i2 > 0) {
    // Clamp i2 to maximum length
    if ((i1 >= Segment::maxWidth*Segment::maxHeight) && (i2 >= Segment::maxWidth*Segment::maxHeight)) {
      // Trailing strip after 2D
      i2 = MIN(i2,strip.getLengthTotal());
      i1Y = 0;  // 2D Y values are not used for trailing strip
      i2Y = 1;
    } else if (i2 > Segment::maxWidth) {
      i2 = Segment::maxWidth;
    }
  }

  #ifndef WLED_DISABLE_2D
  if (Segment::maxHeight>1) { // 2D
    if (i1Y >= Segment::maxHeight) {
      // Unlike i1 (X), Y values don't inherit old values if invalid
      // This behaviour preserved for backwards compatibility
      i1Y = 0;   
    }
    if (i2Y > Segment::maxHeight) {
      i2Y = Segment::maxHeight;
    } else if (i2Y < 1) {
      i2Y = 1;
    }
  } else
  #endif
  { 
    i1Y = 0;
    i2Y = 1;
  }

  if (grp == 0) { grp = 1; spc = 0; }  // prevent assignment of 0
  if (ofs == UINT16_MAX) ofs = offset; // keep current setting if passed illegal value
  m12 = constrain(m12, 0, 7);

  // Final safety check after all bounds adjustments
  if ((i1 >= i2) || (i1Y >= i2Y)) { 
    i2 = 0;  // disable segment
  }

  // Inputs are ok, check if anything has changed
  bool boundsUnchanged = (start == i1 && stop == i2)
  #ifndef WLED_DISABLE_2D
                       && ((Segment::maxHeight <= 1) || (startY == i1Y && stopY == i2Y))
  #endif
                       && (grouping == grp)
                       && (spacing == spc)
                       && (offset == ofs)
                       && (m12 == map1D2D);

  if (boundsUnchanged) return;

  DEBUG_PRINTF_P("Segment geometry: (%d,%d),(%d,%d) -> (%d,%d),(%d,%d) [%d,%d]\n", start, stop, startY, stopY, (int)i1, (int)i2, (int)i1Y, (int)i2Y, (int) grp, (int)spc);
  
  unsigned oldLength = length();

  markForReset();
  stopTransition(); // we can't use transition if segment dimensions changed
  stateChanged = true;      // send UDP/WS broadcast

  // apply change
  start = i1;
  stop = i2;
  startY = i1Y;
  stopY = i2Y;
  grouping = grp;
  spacing = spc;
  offset = ofs;
  map1D2D = m12;

  // Cleanup check
  auto newLength = length();
  freeModBufs();
  if ((newLength > 0) && (newLength != oldLength)) {
    // allocate render buffer (always entire segment), prefer IRAM/PSRAM. Note: impact on FPS with PSRAM buffer is low (<2% with QSPI PSRAM) on S2/S3
    // Note we don't pass BFRALLOC_CLEAR as resetIfRequired() will initialize the buffer later
    p_free(pixels);
    pixels = static_cast<uint32_t*>(allocate_buffer(length() * sizeof(uint32_t), BFRALLOC_PREFER_PSRAM | BFRALLOC_NOBYTEACCESS));
    if (!pixels) {
      DEBUGFX_PRINTLN("!!! Not enough RAM for pixel buffer !!!");
      errorFlag = ERR_NORAM_PX;
      stop = 0; // will fall through into disable check below
    }
  }

  if (length() == 0) {
    #ifdef WLED_ENABLE_GIF
    endImagePlayback(this);
    #endif
    deallocateData();
    p_free(pixels);
    pixels = nullptr;
  } else {
    refreshLightCapabilities();
  }
}


Segment &Segment::setColor(uint8_t slot, uint32_t c) {
  if (slot >= NUM_COLORS || c == colors[slot]) return *this;
  if (!_isRGB && !_hasW) {
    if (slot == 0 && c == BLACK) return *this; // on/off segment cannot have primary color black
    if (slot == 1 && c != BLACK) return *this; // on/off segment cannot have secondary color non black
  }
  //DEBUG_PRINTF_P(PSTR("- Starting color transition: %d [0x%X]\n"), slot, c);
  startTransition(strip.getTransition(), TRANSITION_KIND_DEFAULT); // start transition prior to change
  colors[slot] = c;
  stateChanged = true; // send UDP/WS broadcast
  return *this;
}

Segment &Segment::setCCT(uint16_t k) {
  if (k > 255) { //kelvin value, convert to 0-255
    if (k < 1900)  k = 1900;
    if (k > 10091) k = 10091;
    k = (k - 1900) >> 5;
  }
  if (cct != k) {
    //DEBUG_PRINTF_P(PSTR("- Starting CCT transition: %d\n"), k);
    startTransition(strip.getTransition(), TRANSITION_KIND_FADE); // start transition prior to change (no need to copy segment)
    cct = k;
    stateChanged = true; // send UDP/WS broadcast
  }
  return *this;
}

Segment &Segment::setOpacity(uint8_t o) {
  if (opacity != o) {
    DEBUG_PRINTF_P("- Starting opacity transition: %d\n", o);
    startTransition(strip.getTransition(), TRANSITION_KIND_FADE); // opacity change always fades (no segment copy needed)
    opacity = o;
    stateChanged = true; // send UDP/WS broadcast
  }
  return *this;
}

Segment &Segment::setOption(uint8_t n, bool val) {
  bool prev = (options >> n) & 0x01;
  if (val == prev) return *this;
  //DEBUG_PRINTF_P(PSTR("- Starting option transition: %d\n"), n);
  if (n == SEG_OPTION_ON) startTransition(strip.getTransition(), TRANSITION_KIND_DEFAULT | TRANSITION_POWER_TOGGLE); // on/off toggled, start transition
  if (val) options |=   0x01 << n;
  else     options &= ~(0x01 << n);
  stateChanged = true; // send UDP/WS broadcast
  return *this;
}

Segment &Segment::setMode(uint8_t fx, bool loadDefaults) {
  // skip reserved
  while (fx < strip.getModeCount() && strncmp_P("RSVD", strip.getModeData(fx), 4) == 0) fx++;
  if (fx >= strip.getModeCount()) fx = 0; // set solid mode
  // if we have a valid mode & is not reserved
  if (fx != mode) {
    startTransition(strip.getTransition(), TRANSITION_KIND_EFFECT); // set effect transitions (always needs a segment copy for blending)
    mode = fx;
    int sOpt;
    // load default values from effect string
    if (loadDefaults) {
      sOpt = extractModeDefaults(fx, "sx");  speed     = (sOpt >= 0) ? sOpt : DEFAULT_SPEED;
      sOpt = extractModeDefaults(fx, "ix");  intensity = (sOpt >= 0) ? sOpt : DEFAULT_INTENSITY;
      sOpt = extractModeDefaults(fx, "c1");  custom1   = (sOpt >= 0) ? sOpt : DEFAULT_C1;
      sOpt = extractModeDefaults(fx, "c2");  custom2   = (sOpt >= 0) ? sOpt : DEFAULT_C2;
      sOpt = extractModeDefaults(fx, "c3");  custom3   = (sOpt >= 0) ? sOpt : DEFAULT_C3;
      sOpt = extractModeDefaults(fx, "o1");  check1    = (sOpt >= 0) ? (bool)sOpt : false;
      sOpt = extractModeDefaults(fx, "o2");  check2    = (sOpt >= 0) ? (bool)sOpt : false;
      sOpt = extractModeDefaults(fx, "o3");  check3    = (sOpt >= 0) ? (bool)sOpt : false;
      sOpt = extractModeDefaults(fx, "m12"); if (sOpt >= 0) map1D2D   = constrain(sOpt, 0, 7); else map1D2D = M12_Pixels;  // reset mapping if not defined (2D FX may not work)
      sOpt = extractModeDefaults(fx, "si");  if (sOpt >= 0) soundSim  = constrain(sOpt, 0, 3);
      sOpt = extractModeDefaults(fx, "rev"); if (sOpt >= 0) reverse   = (bool)sOpt;
      sOpt = extractModeDefaults(fx, "mi");  if (sOpt >= 0) mirror    = (bool)sOpt; // NOTE: setting this option is a risky business
      sOpt = extractModeDefaults(fx, "rY");  if (sOpt >= 0) reverse_y = (bool)sOpt;
      sOpt = extractModeDefaults(fx, "mY");  if (sOpt >= 0) mirror_y  = (bool)sOpt; // NOTE: setting this option is a risky business
    }
    sOpt = extractModeDefaults(fx, "pal"); // always extract 'pal' to set _default_palette
    if (sOpt >= 0 && loadDefaults) setPalette(sOpt);
    if (sOpt <= 0) sOpt = 6; // partycolors if zero or not set
    _default_palette = sOpt; // _default_palette is loaded into pal0 in loadPalette() (if selected)
    markForReset();
    stateChanged = true; // send UDP/WS broadcast
  }
  return *this;
}

Segment &Segment::setPalette(uint8_t pal) {
  if (pal >= FIXED_PALETTE_COUNT) {
    if (pal > WLED_CUSTOM_PALETTE_ID_BASE) { // usermod range
      if ((WLED_USERMOD_PALETTE_ID_BASE - pal) >= (int)usermodPalettes.size()) pal = 0;
    } else { // custom range
      if ((WLED_CUSTOM_PALETTE_ID_BASE - pal) >= (int)customPalettes.size()) pal = 0;
    }
  }
  if (pal != palette) {
    //DEBUG_PRINTF_P(PSTR("- Starting palette transition: %d\n"), pal);
    startTransition(strip.getTransition(), TRANSITION_KIND_DEFAULT); // start transition prior to change
    palette = pal;
    stateChanged = true; // send UDP/WS broadcast
  }
  return *this;
}

Segment &Segment::setName(const char *newName) {
  if (newName) {
    const int newLen = min(strlen(newName), (size_t)WLED_MAX_SEGNAME_LEN);
    if (newLen) {
      char *newBuf = static_cast<char*>(allocate_buffer(newLen+1, BFRALLOC_PREFER_PSRAM));
      if (newBuf) {
        strlcpy(newBuf, newName, newLen+1);
        if (mode == FX_MODE_2DSCROLLTEXT) startTransition(strip.getTransition(), TRANSITION_KIND_EFFECT); // if the name changes in scrolling text mode, we need to copy the segment for blending
        char *oldName = name;
        name = newBuf;
        if (oldName) p_free(oldName);
      }
      return *this;
    }
  }
  return clearName();
}

// 2D matrix
unsigned Segment::virtualWidth() const {
  unsigned groupLen = groupLength();
  unsigned vWidth = ((transpose ? height() : width()) + groupLen - 1) / groupLen;
  if (mirror) vWidth = (vWidth + 1) /2;  // divide by 2 if mirror, leave at least a single LED
  return vWidth;
}

unsigned Segment::virtualHeight() const {
  unsigned groupLen = groupLength();
  unsigned vHeight = ((transpose ? width() : height()) + groupLen - 1) / groupLen;
  if (mirror_y) vHeight = (vHeight + 1) /2;  // divide by 2 if mirror, leave at least a single LED
  return vHeight;
}

// Constants for mapping mode "Pinwheel"
#ifndef WLED_DISABLE_2D
constexpr int Fixed_Scale = 16384; // fixpoint scaling factor (14bit for fraction)
// Pinwheel helper function: matrix dimensions to number of rays
static int getPinwheelLength(int vW, int vH) {
  // Returns multiple of 8, prevents over drawing
  return (max(vW, vH) + 15) & ~7;
}
static void setPinwheelParameters(int i, int vW, int vH, int& startx, int& starty, int* cosVal, int* sinVal, bool getPixel = false) {
  int steps = getPinwheelLength(vW, vH);
  int baseAngle = ((0xFFFF + steps / 2) / steps);  // 360° / steps, in 16 bit scale round to nearest integer
  int rotate = 0;
  if (getPixel) rotate = baseAngle / 2; // rotate by half a ray width when reading pixel color
  for (int k = 0; k < 2; k++) // angular steps for two consecutive rays
  {
    int angle = (i + k) * baseAngle + rotate;
    cosVal[k] = (cos16_t(angle) * Fixed_Scale) >> 15; // step per pixel in fixed point, cos16 output is -0x7FFF to +0x7FFF
    sinVal[k] = (sin16_t(angle) * Fixed_Scale) >> 15; // using explicit bit shifts as dividing negative numbers is not equivalent (rounding error is acceptable)
  }
  startx = (vW * Fixed_Scale) / 2; // + cosVal[0] / 4; // starting position = center + 1/4 pixel (in fixed point)
  starty = (vH * Fixed_Scale) / 2; // + sinVal[0] / 4;
}
#endif

// 1D strip
uint16_t Segment::virtualLength() const {
#ifndef WLED_DISABLE_2D
  if (is2D()) {
    unsigned vW = virtualWidth();
    unsigned vH = virtualHeight();
    unsigned vLen;
    switch (map1D2D) {
      case M12_pBar:
        vLen = vH;
        break;
      case M12_pCorner:
        vLen = max(vW,vH); // get the longest dimension
        break;
      case M12_pArc:
        vLen = (sqrt32_bw((vH*vH + vW*vW) << 2) + 1) >> 1; // diagonal rounded
        break;
      case M12_sPinwheel:
        vLen = getPinwheelLength(vW, vH);
        break;
      default:
        vLen = vW * vH; // use all pixels from segment
        break;
    }
    return vLen;
  }
#endif
  unsigned groupLen = groupLength(); // is always >= 1
  unsigned vLength = (length() + groupLen - 1) / groupLen;
  if (mirror) vLength = (vLength + 1) /2;  // divide by 2 if mirror, leave at least a single LED
  return vLength;
}

#ifndef WLED_DISABLE_2D
// maximum length of a mapped 1D segment, used in PS for buffer allocation
uint16_t Segment::maxMappingLength() const {
  uint32_t vW = virtualWidth();
  uint32_t vH = virtualHeight();
  return max(sqrt32_bw(vH*vH + vW*vW), (uint32_t)getPinwheelLength(vW, vH)); // use diagonal
}
#endif
// pixel is clipped if it falls outside clipping range
// if clipping start > stop the clipping range is inverted
bool Segment::isPixelClipped(int i, uint8_t style) const {
  if (style != TRANSITION_FADE && isInTransition() && _clipStart != _clipStop) {
    bool invert = _clipStart > _clipStop;  // ineverted start & stop
    int start = invert ? _clipStop : _clipStart;
    int stop  = invert ? _clipStart : _clipStop;
    if (style == TRANSITION_FAIRY_DUST) {
      unsigned len = stop - start;
      if (len < 2) return false;
      unsigned shuffled = hashInt(i) % len;
      unsigned pos = (shuffled * 0xFFFFU) / len;
      return (spatialProgress() <= pos);
    }
    const bool iInside = (i >= start && i < stop);
    bool isClipped = !iInside ^ invert; // thanks @willmmiles (https://github.com/wled/WLED/pull/3877#discussion_r1554633876)
    return isClipped;
  }
  return false;
}

void WLED_O2_ATTR Segment::setPixelColor(int i, uint32_t col) const
{
  if (!isActive() || i < 0) return; // not active or invalid index
#ifndef WLED_DISABLE_2D
  int vStrip = 0;
#endif
  const int vL = vLength();
  // if the 1D effect is using virtual strips "i" will have virtual strip id stored in upper 16 bits
  // in such case "i" will be > virtualLength()
  if (i >= vL) {
    // check if this is a virtual strip
    #ifndef WLED_DISABLE_2D
    vStrip = i>>16; // hack to allow running on virtual strips (2D segment columns/rows)
    #endif
    i &= 0xFFFF;          // truncate vstrip index. note: vStrip index is 1 even in 1D, still need to truncate
    if (i >= vL) return;  // if pixel would still fall out of segment just exit
  }

#ifndef WLED_DISABLE_2D
  if (is2D()) {
    const int vW = vWidth();   // segment width in logical pixels (can be 0 if segment is inactive)
    const int vH = vHeight();  // segment height in logical pixels (is always >= 1)
    const auto XY = [&](unsigned x, unsigned y){ return x + y*vW;};
    switch (map1D2D) {
      case M12_Pixels:
        // use all available pixels as a long strip
        setPixelColorRaw(XY(i % vW, i / vW), col);
        break;
      case M12_pBar:
        // expand 1D effect vertically or have it play on virtual strips
        if (vStrip > 0)                   setPixelColorRaw(XY(vStrip - 1, vH - i - 1), col);
        else for (int x = 0; x < vW; x++) setPixelColorRaw(XY(x, vH - i - 1), col);
        break;
      case M12_pArc: {
        // expand in circular fashion from top left corner
        // Tony Barrera's circle algorithm
        // https://softwareengineering.stackexchange.com/questions/287478/drawing-concentric-circles-without-gaps/357445#357445 
        
        if      (i == 0)           setPixelColorXYRaw(0, 0, col); // 0 and 2 special cases to prevent square
        else if (i == 2)           setPixelColorXYRaw(1, 1, col);
        else if (i == vLength()-1) setPixelColorXYRaw(vW-1, vH-1, col); // last i always draws bottom right corner

        int x = 0, y = i;  // i is the radius
        int d = -(i >> 1); // Initial decision parameter

        while (x <= y) {
          if (i != x || i != y) { // prevent early square
            if (y < vH && x < vW) setPixelColorXYRaw(x, y, col);
            if (y < vW && x < vH) setPixelColorXYRaw(y, x, col);
          }
          if (d <= 0) d += ++x;
          else d -= --y;
        }
        break;
      }
      case M12_pCorner:
        for (int x = 0; x <= i; x++) setPixelColorXY(x, i, col); // note: <= to include i=0. Relies on overflow check in sPC()
        for (int y = 0; y <  i; y++) setPixelColorXY(i, y, col);
        break;
      case M12_sPinwheel: {
        // Uses Bresenham's algorithm to place coordinates of two lines in arrays then draws between them
        int startX, startY, cosVal[2], sinVal[2]; // in fixed point scale
        setPinwheelParameters(i, vW, vH, startX, startY, cosVal, sinVal);

        unsigned maxLineLength = max(vW, vH) + 2; // pixels drawn is always smaller than dx or dy, +1 pair for rounding errors
        uint16_t lineCoords[2][maxLineLength];    // uint16_t to save ram
        int lineLength[2] = {0};

        static int prevRays[2] = {INT_MAX, INT_MAX}; // previous two ray numbers
        int closestEdgeIdx = INT_MAX; // index of the closest edge pixel

        for (int lineNr = 0; lineNr < 2; lineNr++) {
          int x0 = startX; // x, y coordinates in fixed scale
          int y0 = startY;
          int x1 = (startX + (cosVal[lineNr] << 9)); // outside of grid
          int y1 = (startY + (sinVal[lineNr] << 9)); // outside of grid
          const int dx =  abs(x1-x0), sx = x0<x1 ? 1 : -1; // x distance & step
          const int dy = -abs(y1-y0), sy = y0<y1 ? 1 : -1; // y distance & step
          uint16_t* coordinates = lineCoords[lineNr]; // 1D access is faster
          int* length = &lineLength[lineNr];          // faster access
          x0 /= Fixed_Scale; // convert to pixel coordinates
          y0 /= Fixed_Scale;

          // Bresenham's algorithm
          int idx = 0;
          int err = dx + dy;
          while (true) {
            if ((unsigned)x0 >= (unsigned)vW || (unsigned)y0 >= (unsigned)vH) {
              closestEdgeIdx = min(closestEdgeIdx, idx-2);
              break; // stop if outside of grid (exploit unsigned int overflow)
            }
            coordinates[idx++] = x0;
            coordinates[idx++] = y0;
            (*length)++;
            // note: since endpoint is out of grid, no need to check if endpoint is reached
            int e2 = 2 * err;
            if (e2 >= dy) { err += dy; x0 += sx; }
            if (e2 <= dx) { err += dx; y0 += sy; }
          }
        }

        // fill up the shorter line with missing coordinates, so block filling works correctly and efficiently
        int diff = lineLength[0] - lineLength[1];
        int longLineIdx = (diff > 0) ? 0 : 1;
        int shortLineIdx = longLineIdx ? 0 : 1;
        if (diff != 0) {
          int idx = (lineLength[shortLineIdx] - 1) * 2; // last valid coordinate index
          int lastX = lineCoords[shortLineIdx][idx++];
          int lastY = lineCoords[shortLineIdx][idx++];
          bool keepX = lastX == 0 || lastX == vW - 1;
          for (int d = 0; d < abs(diff); d++) {
            lineCoords[shortLineIdx][idx] = keepX ? lastX :lineCoords[longLineIdx][idx];
            idx++;
            lineCoords[shortLineIdx][idx] =  keepX ? lineCoords[longLineIdx][idx] : lastY;
            idx++;
          }
        }

        // draw and block-fill the line coordinates. Note: block filling only efficient if angle between lines is small
        closestEdgeIdx += 2;
        int max_i = getPinwheelLength(vW, vH) - 1;
        bool drawFirst = !(prevRays[0] == i - 1 || (i == 0 && prevRays[0] == max_i)); // draw first line if previous ray was not adjacent including wrap
        bool drawLast  = !(prevRays[0] == i + 1 || (i == max_i && prevRays[0] == 0)); // same as above for last line
        for (int idx = 0; idx < lineLength[longLineIdx] * 2;) { //!! should be long line idx!
          int x1 = lineCoords[0][idx];
          int x2 = lineCoords[1][idx++];
          int y1 = lineCoords[0][idx];
          int y2 = lineCoords[1][idx++];
          int minX, maxX, minY, maxY;
          (x1 < x2) ? (minX = x1, maxX = x2) : (minX = x2, maxX = x1);
          (y1 < y2) ? (minY = y1, maxY = y2) : (minY = y2, maxY = y1);

          // fill the block between the two x,y points
          bool alwaysDraw = (drawFirst && drawLast) || // No adjacent rays, draw all pixels
                            (idx > closestEdgeIdx)  || // Edge pixels on uneven lines are always drawn
                            (i == 0 && idx == 2)    || // Center pixel special case
                            (i == prevRays[1]);        // Effect drawing twice in 1 frame
          for (int x = minX; x <= maxX; x++) {
            for (int y = minY; y <= maxY; y++) {
              bool onLine1 = x == x1 && y == y1;
              bool onLine2 = x == x2 && y == y2;
              if ((alwaysDraw) ||
                  (!onLine1 && (!onLine2 || drawLast))  || // Middle pixels and line2 if drawLast
                  (!onLine2 && (!onLine1 || drawFirst))    // Middle pixels and line1 if drawFirst
                ) {
                setPixelColorXY(x, y, col);
              }
            }
          }
        }
        prevRays[1] = prevRays[0];
        prevRays[0] = i;
        break;
      }
    }
    return;
  } else if (Segment::maxHeight != 1 && (width() == 1 || height() == 1)) {
    if (start < Segment::maxWidth*Segment::maxHeight) {
      // we have a vertical or horizontal 1D segment (WARNING: virtual...() may be transposed)
      int x = 0, y = 0;
      if (vHeight() > 1) y = i;
      if (vWidth()  > 1) x = i;
      setPixelColorXY(x, y, col);
      return;
    }
  }
#endif
  setPixelColorRaw(i, col);
}

#ifdef WLED_USE_AA_PIXELS
// anti-aliased normalized version of setPixelColor()
void Segment::setPixelColor(float i, uint32_t col, bool aa) const
{
  if (!isActive()) return; // not active
  int vStrip = int(i/10.0f); // hack to allow running on virtual strips (2D segment columns/rows)
  i -= int(i);

  if (i<0.0f || i>1.0f) return; // not normalized

  float fC = i * (virtualLength()-1);
  if (aa) {
    unsigned iL = roundf(fC-0.49f);
    unsigned iR = roundf(fC+0.49f);
    float    dL = (fC - iL)*(fC - iL);
    float    dR = (iR - fC)*(iR - fC);
    uint32_t cIL = getPixelColor(iL | (vStrip<<16));
    uint32_t cIR = getPixelColor(iR | (vStrip<<16));
    if (iR!=iL) {
      // blend L pixel
      cIL = color_blend(col, cIL, uint8_t(dL*255.0f));
      setPixelColor(iL | (vStrip<<16), cIL);
      // blend R pixel
      cIR = color_blend(col, cIR, uint8_t(dR*255.0f));
      setPixelColor(iR | (vStrip<<16), cIR);
    } else {
      // exact match (x & y land on a pixel)
      setPixelColor(iL | (vStrip<<16), col);
    }
  } else {
    setPixelColor(int(roundf(fC)) | (vStrip<<16), col);
  }
}
#endif

uint32_t WLED_O2_ATTR Segment::getPixelColor(int i) const
{
  if (!isActive() || i < 0) return 0; // not active or invalid index

#ifndef WLED_DISABLE_2D
  int vStrip = i>>16; // virtual strips are only relevant in Bar expansion mode
  i &= 0xFFFF;
#endif
  if (i >= (int)vLength()) return 0;

#ifndef WLED_DISABLE_2D
  if (is2D()) {
    const int vW = vWidth();   // segment width in logical pixels (can be 0 if segment is inactive)
    const int vH = vHeight();  // segment height in logical pixels (is always >= 1)
    int x = 0, y = 0;
    switch (map1D2D) {
      case M12_Pixels:
        x = i % vW;
        y = i / vW;
        break;
      case M12_pBar:
        if (vStrip > 0) { x = vStrip - 1; y = vH - i - 1; }
        else            { y = vH - i - 1; };
        break;
      case M12_pArc:
        if (i >= vW && i >= vH) { // Barrera's circle algorithm
          x = vW - 1; y = vH - 1; // default to bottom right if not found
          int x2 = 0, y2 = i, d = -(i >> 1);
          int validCount = 0; // return 2nd non mirrored pixel if available
          while (x2 <= y2 && validCount < 2) {
            if      (y2 < vH && x2 < vW) {x = x2, y = y2; validCount++;}
            else if (y2 < vW && x2 < vH) {x = y2, y = x2; validCount++;}

            if (d <= 0) d += ++x2; else d -= --y2;
          }
          break;
        }
        // otherwise fallthrough
      case M12_pCorner:
        // use longest dimension
        if (vW > vH) x = i;
        else         y = i;
        break;
      case M12_sPinwheel: {
        // not 100% accurate, returns pixel at outer edge
        int cosVal[2], sinVal[2];
        setPinwheelParameters(i, vW, vH, x, y, cosVal, sinVal, true);
        int maxX = (vW-1) * Fixed_Scale;
        int maxY = (vH-1) * Fixed_Scale;
        // trace ray from center until we hit any edge - to avoid rounding problems, we use fixed point coordinates
        while ((x < maxX)  && (y < maxY) && (x > Fixed_Scale) && (y > Fixed_Scale)) {
          x += cosVal[0]; // advance to next position
          y += sinVal[0];
        }
        x /= Fixed_Scale;
        y /= Fixed_Scale;
        break;
      }
    }
    return getPixelColorXY(x, y);
  }
#endif
  return getPixelColorRaw(i);
}

void Segment::refreshLightCapabilities() const {
  unsigned capabilities = 0;

  if (!isActive()) {
    _capabilities = 0;
    return;
  }

  // we must traverse each pixel in segment to determine its capabilities (as pixel may be mapped)
  for (unsigned y = startY; y < stopY; y++) for (unsigned x = start; x < stop; x++) {
    unsigned index = x + Segment::maxWidth * y;
    index = strip.getMappedPixelIndex(index); // convert logical address to physical
    if (index == 0xFFFF) continue;  // invalid/missing  pixel
    for (unsigned b = 0; b < BusManager::getNumBusses(); b++) {
      const Bus *bus = BusManager::getBus(b);
      if (!bus || !bus->isOk()) break;
      if (bus->containsPixel(index)) {
        if (bus->hasRGB() || (strip.cctFromRgb && bus->hasCCT())) capabilities |= SEG_CAPABILITY_RGB;
        if (!strip.cctFromRgb && bus->hasCCT())                   capabilities |= SEG_CAPABILITY_CCT;
        if (strip.correctWB && (bus->hasRGB() || bus->hasCCT()))  capabilities |= SEG_CAPABILITY_CCT; //white balance correction (CCT slider)
        if (bus->hasWhite()) {
          unsigned aWM = Bus::getGlobalAWMode() == AW_GLOBAL_DISABLED ? bus->getAutoWhiteMode() : Bus::getGlobalAWMode();
          bool whiteSlider = (aWM == RGBW_MODE_DUAL || aWM == RGBW_MODE_MANUAL_ONLY); // white slider allowed
          // if auto white calculation from RGB is active (Accurate/Brighter), force RGB controls even if there are no RGB busses
          if (!whiteSlider) capabilities |= SEG_CAPABILITY_RGB;
          // if auto white calculation from RGB is disabled/optional (None/Dual), allow white channel adjustments
          if ( whiteSlider) capabilities |= SEG_CAPABILITY_W;
        }
        break;
      }
    }
  }
  _capabilities = capabilities;
}

/*
 * Fills segment with color
 */
void Segment::fill(uint32_t c) const {
  if (!isActive()) return; // not active
  for (unsigned i = 0; i < length(); i++) setPixelColorRaw(i,c); // always fill all pixels (blending will take care of grouping, spacing and clipping)
}

// AI: below section was generated by an AI
// Nearest odd int to 256/φ (~158.2): low-discrepancy frame phase with full 256-frame period
static constexpr uint8_t PHASE_GOLDEN_STEP = 157U;
static constexpr unsigned FADE_MIN_WEIGHT = 4U; // slowest fade_out() step (out of 256), lower values leave very long tails

// Rounding phase (0..255) for a frame. The slow (frame >> 3) offset ensures all phases are used even if a fade only runs every n-th frame.
static inline uint32_t fadePhase(uint32_t frame) { return (frame * PHASE_GOLDEN_STEP + (frame >> 3)) & 0xFFU; }

// Per-channel asymmetric smooth blend with frame-phase rounding (aUp, aDown >= 1).
// Kept non-inline (shared by fade_out and MOD_SMOOTH_T) to avoid duplicating ~22 SWAR ops.
static uint32_t color_blend_smooth(uint32_t c1, uint32_t c2, uint8_t aUp, uint8_t aDown, uint32_t ph2, uint32_t phInv2) {
  constexpr uint32_t M     = 0x00FF00FFu; // 16-bit lane mask: [0, R, 0, B] or [0, W, 0, G]
  constexpr uint32_t GUARD = 0x01000100u; // bit 8 guard per lane (prevents borrow on subtract)

  uint32_t rb1 =  c1       & M, wg1 = (c1 >> 8) & M;
  uint32_t rb2 =  c2       & M, wg2 = (c2 >> 8) & M;

  // Guard bit survives (c2|0x100)-c1 iff c2 >= c1; (x - (x>>8)) turns 0x0100 -> 0x00FF mask
  uint32_t rbUp = ((rb2 | GUARD) - rb1) & GUARD;  rbUp -= rbUp >> 8;
  uint32_t wgUp = ((wg2 | GUARD) - wg1) & GUARD;  wgUp -= wgUp >> 8;
  uint32_t rbDn = M ^ rbUp; // 0x00FF where falling (c2 < c1)
  uint32_t wgDn = M ^ wgUp;

  // Split into non-negative rise/fall deltas so subtraction never borrows between lanes
  uint32_t rbRise = (rb2 & rbUp) - (rb1 & rbUp), rbFall = (rb1 & rbDn) - (rb2 & rbDn);
  uint32_t wgRise = (wg2 & wgUp) - (wg1 & wgUp), wgFall = (wg1 & wgDn) - (wg2 & wgDn);

  // Rising:  c1 + floor((d*aUp + ph)/256)   = floor((256*c1 + d*aUp + ph)/256)
  // Falling: c1 - floor((d*aDown + ph)/256) = floor((256*c1 - d*aDown + (255-ph))/256)
  uint32_t rbRnd = (ph2 & rbUp) | (phInv2 & rbDn);
  uint32_t wgRnd = (ph2 & wgUp) | (phInv2 & wgDn);

  uint32_t rb3 = (((rb1 << 8) + rbRise * aUp - rbFall * aDown + rbRnd) >> 8) &  M;
  uint32_t wg3 = (((wg1 << 8) + wgRise * aUp - wgFall * aDown + wgRnd))      & ~M;
  return rb3 | wg3;
}

// Compute sRGB thresholds where bus output drops to PWM 0 (visFloor) and <= PWM 1 (visFloor2).
// Called once per frame (cold path), so kept non-inline.
static void computeFadeVisFloors(uint8_t effBri, uint8_t &visFloor, uint8_t &visFloor2) {
  if (effBri == 0) { visFloor = 0; visFloor2 = 0; return; }
  const uint8_t minLin = (uint8_t)((255U + effBri - 1U) / effBri); // ceil(255/effBri): linear value for PWM >= 1
  visFloor  = gamma8inv(minLin);
  visFloor2 = gamma8inv((uint8_t)min<unsigned>(minLin * 2U, 255U));
}

// Snap fading-to-black RGB pixels to 0 at PWM <= 1 if a major secondary channel dropped below PWM 1
// (prevents mixed colors like cyan from turning pure green on the last 1-PWM step).
static uint32_t applyHueTailCutoff(uint32_t c, uint8_t visFloor, uint8_t visFloor2) {
  if (c && W(c) == 0) {
    const uint8_t r = R(c), g = G(c), b = B(c);
    const uint8_t maxc = max(r, max(g, b));
    if (maxc < visFloor2) {
      const uint8_t lo = max<uint8_t>(maxc >> 1, 1); // ignore tiny/zero channels (<50% of dominant)
      if ((r >= lo && r < visFloor) || (g >= lo && g < visFloor) || (b >= lo && b < visFloor)) return 0;
    }
  }
  return c;
}

/*
 * fade out function, higher rate = quicker fade
 * fading is highly dependant on frame rate (higher frame rates, faster fading)
 * each call fades by 1.6% (FADE_MIN_WEIGHT) to 100% of the difference to the background color
 */
void Segment::fade_out(uint8_t rate) const {
  if (!isActive()) return; // not active
  rate = (256-rate) >> 1;                                    // map 0..255 -> 128..0 (higher rate = smaller divisor)
  const unsigned mappedRate = max(256U / (rate + 1U), FADE_MIN_WEIGHT); // per-call blend weight: 4..256 (1.6%..100%)
  const uint32_t target = colors[1];                         // get background color
  if (mappedRate >= 256U) { fill(target); return; }          // 100% fade completes in a single frame
  const uint8_t blend = (uint8_t)mappedRate;
  const uint32_t ph = fadePhase(call);                      // evenly distributed 0..255 rounding phase per frame (avoids stuttering)
  const uint32_t ph2 = ph | (ph << 16);                      // replicate phase into both 16-bit SWAR lanes
  const uint32_t phInv2 = 0x00FF00FFu - ph2;                 // complement (255 - ph) per lane for falling-channel floor rounding
  uint8_t visFloor = 0, visFloor2 = 0;
  const bool toBlack = (target == 0);
  if (toBlack) {
    const uint8_t effBri = (uint8_t)(((unsigned)strip.getBrightness() * currentBri()) >> 8); // combined master * segment brightness
    computeFadeVisFloors(effBri, visFloor, visFloor2);       // sRGB thresholds for bus PWM 0 and PWM <= 1
  }
  const size_t rlength = rawLength();                        // calculate only once
  for (unsigned j = 0; j < rlength; j++) {
    uint32_t color = getPixelColorRaw(j);
    if (color == target) continue;                           // already at target color
    color = color_blend_smooth(color, target, blend, blend, ph2, phInv2); // proportional phase-rounded step toward target
    if (toBlack) color = applyHueTailCutoff(color, visFloor, visFloor2);  // snap distorted 1-PWM tail pixels to black
    setPixelColorRaw(j, color);
  }
}

// fades all pixels to secondary color
void Segment::fadeToSecondaryBy(uint8_t fadeBy) const {
  if (!isActive() || fadeBy == 0) return;   // optimization - no scaling to apply
  const size_t rlength = rawLength();  // calculate only once
  for (unsigned i = 0; i < rlength; i++) setPixelColorRaw(i, color_blend(getPixelColorRaw(i), colors[1], fadeBy));
}

// fades all pixels to black with proportional frame-phase rounding
void Segment::fadeToBlackBy(uint8_t fadeBy) const {
  if (!isActive() || fadeBy == 0) return;   // optimization - no scaling to apply
  if (fadeBy == 255) { fill(BLACK); return; }                // full fade clears immediately
  const uint32_t scale = 256U - fadeBy;                      // remaining brightness factor (1..255 out of 256)
  const uint32_t ph = fadePhase(call);                      // evenly distributed 0..255 rounding phase per frame (avoids stuttering)
  const uint32_t phInv2 = (255U - ph) * 0x00010001u;         // (255 - ph) in both 16-bit lanes: c - floor((c*fadeBy+ph)/256) == floor((c*scale+255-ph)/256)
  uint8_t visFloor, visFloor2;
  const uint8_t effBri = (uint8_t)(((unsigned)strip.getBrightness() * currentBri()) >> 8); // combined master * segment brightness
  computeFadeVisFloors(effBri, visFloor, visFloor2);         // sRGB thresholds for bus PWM 0 and PWM <= 1
  const size_t rlength = rawLength();                        // calculate only once
  for (unsigned i = 0; i < rlength; i++) {
    uint32_t c = getPixelColorRaw(i);
    if (!c) continue;                                        // already black
    uint32_t rb = ((( c       & 0x00FF00FFu) * scale + phInv2) >> 8) &  0x00FF00FFu; // scale R & B lanes with phase rounding
    uint32_t wg = ((((c >> 8) & 0x00FF00FFu) * scale + phInv2))      & ~0x00FF00FFu; // scale W & G lanes (kept shifted <<8)
    c = applyHueTailCutoff(rb | wg, visFloor, visFloor2);    // recombine channels and snap distorted 1-PWM tail to black
    setPixelColorRaw(i, c);
  }
}
// AI: end

#ifndef WLED_DISABLE_MODIFIERS
// Speed optimized Gaussian-like 1D blur: weighted binomial ([1,2,1]/4 max) + symmetric Neumann Fwd/Bwd IIR.
// Blurring is done in linear space to preserve light output and dim sparse effects less.
// Note: using WLED_O2_ATTR is slightly faster (about 1% gain in FPS) but uses 300bytes of flash and is not worth it
static void blurGaussian(uint32_t *px, unsigned len, unsigned stride, uint8_t alpha, uint8_t bwdInit, uint8_t binomAmt,
                         bool gammaIn, bool gammaOut) {
  auto readLin = [&](const uint32_t *p) -> uint32_t {
    uint32_t c = *p;
    return gammaIn ? gamma32(c) : c;
  };
  // [t/4, 1-t/2, t/4] == blend(cur, avg(prev,next), t/2); at 255 use bias-balanced avg2Ceil(cur, avg2Floor(prev,next))
  const uint8_t half = (binomAmt + 1) >> 1;
  const bool fullBinom = (binomAmt == 255);
  auto binom = [&](uint32_t prev, uint32_t cur, uint32_t next) -> uint32_t {
    uint32_t avg = avg2Floor(prev, next);
    return fullBinom ? avg2Ceil(cur, avg) : color_blend_inline(cur, avg, half);
  };

  uint32_t *lastPx = px + (len - 1) * stride;
  uint32_t last = readLin(lastPx);

  // forward pass
  uint32_t *p = px;
  uint32_t prev = readLin(p);
  uint32_t cur = prev;
  uint32_t s = cur;
  while (p != lastPx) {
    uint32_t next = readLin(p + stride);
    s = color_blend_inline(s, binom(prev, cur, next), alpha);
    *p = s;
    prev = cur;
    cur = next;
    p += stride;
  }
  s = color_blend_inline(s, binom(prev, cur, cur), alpha);  // last pixel, Neumann edge
  *p = s;

  // backward pass: s still holds the forward result of the last pixel, no need to reload it
  s = color_blend_inline(last, s, bwdInit);
  while (true) {
    s = color_blend_inline(s, *p, alpha);
    *p = gammaOut ? gamma32inv(s) : s;
    if (p == px) break;
    p -= stride;
  }
}
#endif

/*
 * blurs segment content, source: FastLED colorutils.cpp
 * Note: for blur_amount > 215 this function does not work properly (creates alternating pattern)
 */
void Segment::blur(uint8_t blur_amount, bool smear) const {
  if (!isActive() || blur_amount == 0) return; // optimization: 0 means "don't blur"
#ifndef WLED_DISABLE_2D
  if (is2D()) {
    // compatibility with 2D
    blur2D(blur_amount, blur_amount, smear); // symmetrical 2D blur
    //box_blur(map(blur_amount,1,255,1,3), smear);
    return;
  }
#endif
  uint8_t keep = smear ? 255 : 255 - blur_amount;
  uint8_t seep = blur_amount >> 1;
  unsigned vlength = vLength();
  // handle first pixel to avoid conditional in loop (faster)
  uint32_t cur = getPixelColorRaw(0);
  uint32_t carryover = fast_color_scale(cur, seep);
  setPixelColorRaw(0, fast_color_scale(cur, keep));
  for (unsigned i = 1; i < vlength; i++) {
    cur = getPixelColorRaw(i);
    uint32_t part = fast_color_scale(cur, seep);
    cur = fast_color_scale(cur, keep);
    cur = color_add(cur, carryover);
    setPixelColorRaw(i - 1, color_add(getPixelColorRaw(i - 1), part)); // previous pixel
    setPixelColorRaw(i, cur); // current pixel
    carryover = part;
  }
}

/*
 * Put a value 0 to 255 in to get a color value.
 * The colours are a transition r -> g -> b -> back to r
 * Rotates the color in HSV space, where pos is H. (0=0deg, 256=360deg)
 */
uint32_t Segment::color_wheel(uint8_t pos) const {
  if (palette) return color_from_palette(pos, false, true, 0); // color_wheel is a continuous (moving) wheel, so wrap end->start (restores pre-0.16 behaviour)
  CRGBW rgb;
  rgb = CHSV32(static_cast<uint16_t>(pos << 8), 255, 255);
  rgb.w = W(getCurrentColor(0)); // add white channel
  return rgb.color32;
}

/*
 * Gets a single color from the currently selected palette.
 * @param i Palette Index (if mapping is true, the full palette will be _virtualSegmentLength long, if false, 255). Will wrap around automatically.
 * @param mapping if true, LED position in segment is considered for color
 * @param moving FastLED palettes will usually wrap back to the start smoothly. Set to true if effect has moving palette and you want wrap.
 * @param mcol If the default palette 0 is selected, return the standard color 0, 1 or 2 instead. If >2, Party palette is used instead
 * @param pbri Value to scale the brightness of the returned color by. Default is 255. (no scaling)
 * @returns Single color from palette
 */
uint32_t Segment::color_from_palette(uint16_t i, bool mapping, bool moving, uint8_t mcol, uint8_t pbri) const {
  uint32_t color = getCurrentColor(mcol);
  // default palette or no RGB support on segment
  if ((palette == 0 && mcol < NUM_COLORS) || !_isRGB) {
    return color_fade(color, pbri, true);
  }

  unsigned paletteIndex = i;
  if (mapping) paletteIndex = min((i*255)/vLength(), 255U);
  // paletteBlend: 0 - wrap when moving, 1 - always wrap, 2 - never wrap, 3 - none (undefined/no interpolation of palette entries)
  // ColorFromPalette interpolations are: NOBLEND, LINEARBLEND, LINEARBLEND_NOWRAP
  TBlendType blend = NOBLEND;
  switch (paletteBlend) {
    case 0: blend = moving ? LINEARBLEND : LINEARBLEND_NOWRAP; break;
    case 1: blend = LINEARBLEND; break;
    case 2: blend = LINEARBLEND_NOWRAP; break;
  }
  CRGBW palcol = ColorFromPalette(_currentPalette, paletteIndex, pbri, blend);
  palcol.w = W(color);

  return palcol.color32;
}


///////////////////////////////////////////////////////////////////////////////
// WS2812FX class implementation
///////////////////////////////////////////////////////////////////////////////

//do not call this method from system context (network callback)
void WS2812FX::finalizeInit() {
  //reset segment runtimes
  restartRuntime();

  // for the lack of better place enumerate ledmaps here
  // if we do it in json.cpp (serializeInfo()) we are getting flashes on LEDs
  // unfortunately this means we do not get updates after uploads
  // the other option is saving UI settings which will cause enumeration
  enumerateLedmaps();

  _hasWhiteChannel = _isOffRefreshRequired = false;
  BusManager::removeAll();
  // TODO: ideally we would free everything segment related here to reduce fragmentation (pixel buffers, ledamp, segments, etc) but that somehow leads to heap corruption if touchig any of the buffers.
  // First assign driver types (RMT/I2S/... channels) for all buses before any are constructed. If hardware allocation fails
  // (no free channels, no fallback) the bus is still constructed below and might fail construction.
  // BusManager::add() replaces failed buses with a BusPlaceholder, edge cases of bad configs can slip through.
  #if defined(ARDUINO_ARCH_ESP32)
  unsigned rmtBusCount = 0;
  unsigned parHwBusCount = 0; // used for debug print only
  #endif
  for (auto &bus : busConfigs) {
    if (!Bus::isDigital(bus.type)) continue;
    if (!BusManager::allocateHardware(bus.type, bus.pins, bus.driverType)) {
      DEBUG_PRINTLN("Bus driver allocation failed.");
      continue; // TODO: avoid constructing this bus when no driver could be allocated?
    }
    #if defined(ARDUINO_ARCH_ESP32)
    // Count buses that will occupy an RMT channel (driverType is final after allocateHardware())
    if (!Bus::is2Pin(bus.type)) {
      if (bus.driverType == BUSDRV_RMT) rmtBusCount++;
      else if (bus.driverType == BUSDRV_PARHW) parHwBusCount++; // parallel bus: I2S/LCD/SPI/PARLIO depending on chip (hardware driven, not BB)
    }
    #endif
  }

  #if defined(ARDUINO_ARCH_ESP32)
  DEBUG_PRINTF_P("Digital RMT buses: %u, parallel buses: %u\n", rmtBusCount, parHwBusCount);
  // RMT channel tracking was already reset by BusManager::removeAll() -> resetChannelTracking()
  BusManager::setExpectedRmtChannelCount((uint8_t)rmtBusCount);
  #endif

  DEBUG_PRINTF_P("Heap before buses: %d\n", getFreeHeapSize());
  // Now construct each bus. BusManager::add() automatically falls back to a BusPlaceholder if it fails
  for (auto &bus : busConfigs) {
    BusManager::add(bus, false);
  }
  busConfigs.clear();
  busConfigs.shrink_to_fit();

  _length = 0;
  for (size_t i=0; i<BusManager::getNumBusses(); i++) {
    Bus *bus = BusManager::getBus(i);
    if (!bus || bus->getStart() + bus->getLength() > MAX_LEDS) break;
    if (!bus->isOk()) continue; // placeholder bus (failed init) — skip but keep initializing remaining buses
    // This must be done after all buses have been created, as parallel buses interact.
    bus->begin();
    if (!bus->isOk()) {
      DEBUG_PRINTF_P("Bus %u failed hardware initialization.\n", (unsigned)i);
      continue; // TODO: preserve the original configuration when late initialization fails?
    }
    //RGBW mode is enabled if at least one of the strips is RGBW
    _hasWhiteChannel |= bus->hasWhite();
    //refresh is required to remain off if at least one of the strips requires the refresh.
    _isOffRefreshRequired |= bus->isOffRefreshRequired() && !bus->isPWM(); // use refresh bit for phase shift with analog
    unsigned busEnd = bus->getStart() + bus->getLength();
    if (busEnd > _length) _length = busEnd;
    bus->setBrightness16(scaledBri16(bri<<8));
  }
  BusManager::initializeABL(); // init brightness limiter
  DEBUG_PRINTF_P("Heap after buses: %d\n", ESP.getFreeHeap());

  Segment::maxWidth  = _length;
  Segment::maxHeight = 1;

  //segments are created in makeAutoSegments();
  DEBUG_PRINTLN("Loading custom palettes");
  loadCustomPalettes(); // (re)load all custom palettes
  DEBUG_PRINTLN("Loading custom ledmaps");
  deserializeMap();     // (re)load default ledmap (will also setUpMatrix() if ledmap does not exist)

  // allocate frame buffer after matrix has been set up (gaps!)
  updatePixelBuffer();
  DEBUG_PRINTF_P("Heap after strip init: %uB\n", getFreeHeapSize());
}

// update global _pixels[] buffer to match getLengthTotal() note: if allocation fails, WLED will not render anything
void WS2812FX::updatePixelBuffer() {
#ifndef WLED_DISABLE_MODIFIERS
  freeAllModBufs();
#endif
  p_free(_pixels); // using realloc on large buffers can cause additional fragmentation instead of reducing it
  _pixels = nullptr;
  #ifdef WLED_DISABLE_GLOBAL_PIXELBUFFER
  // Skip the global framebuffer: blendSegment() encodes directly into bus encode buffers.
  // This saves N*4 bytes of heap (e.g. 1200B for 300 LEDs, 2000B for 500 LEDs).
  #else
  uint32_t requiredMem = getLengthTotal() * sizeof(uint32_t);
  // use PSRAM if available: there is no measurable perfomance impact between PSRAM and DRAM on S2/S3 with QSPI PSRAM for this buffer
  _pixels = static_cast<uint32_t*>(allocate_buffer(requiredMem, BFRALLOC_ENFORCE_PSRAM | BFRALLOC_NOBYTEACCESS | BFRALLOC_CLEAR));
  DEBUG_PRINTF_P("strip buffer size: %uB\n", requiredMem);
  #endif
}

void WS2812FX::service() {
  unsigned long nowUp = millis(); // Be aware, millis() rolls over every 49 days
  unsigned long elapsed = nowUp - _lastServiceShow;
  bool timeToShow = (elapsed >= _frametime);                        // all segments are running at the same speed
  if (_triggered || _targetFps == FPS_UNLIMITED) timeToShow = true; // unlimited mode = no frametime; strip.trigger() can overrule timing

  now = nowUp + timebase;                               // common time base for all effects
  if (!timeToShow) return;                              // too early for service
  if (_suspend || elapsed <= MIN_FRAME_DELAY) return;   // keep wifi alive - no matter if triggered or unlimited

  _isServicing = true;
  bool doShow = _triggered;    // true if ≥1 active segment was processed (and strip was not suspended mid-loop), or trigger received → triggers show()
  for (size_t i = 0; i < _segments.size(); i++) {
    Segment &seg = _segments[i];
    _segment_index = i;
    if (_suspend) break; // abort processing segments if suspend requested during service()

    // process transition (also pre-calculates progress value)
    seg.handleTransition();
    // reset the segment runtime data if needed
    seg.resetIfRequired();

    if (seg.isActive()) {
      // current segment is active -> re-run effect, and remember that show() call is necessary
      // if we arrive here, its always showtime (timeToShow == true)
      doShow = true;
      if (!seg.freeze) { //only run effect function if not frozen
        // Effect blending
        uint16_t prog = seg.fadeProgress(); // color blending uses fade channel progress
        seg.beginDraw(prog);                // set up parameters for get/setPixelColor() (will also blend colors and palette)
        _currentSegment = &seg;             // set current segment for effect functions (SEGMENT & SEGENV)
        // workaround for on/off transition to respect blending style
#ifndef WLED_DISABLE_MODIFIERS
        if (!seg.hasMod(MOD_COPY)) {        // no need to render anything if copy is active (done in show())
#endif
          getModeFn(seg.mode)();            // run new/current mode (needed for bri workaround)
          seg.call++;
#ifndef WLED_DISABLE_MODIFIERS
        }
#endif
        // if segment is in transition and no old segment exists we don't need to run the old mode
        // (blendSegments() takes care of On/Off transitions and clipping)
        Segment *segO = seg.getOldSegment();
        if (segO && segO->isActive() && (seg.mode != segO->mode || blendingStyle != TRANSITION_FADE ||
            (segO->name != seg.name && segO->name && seg.name && strncmp(segO->name, seg.name, WLED_MAX_SEGNAME_LEN) != 0))) {
          Segment::modeBlend(true);         // set flag for beginDraw() to blend colors and palette
          segO->beginDraw(prog);            // set up palette & colors (also sets draw dimensions)
          _currentSegment = segO;           // set current segment
          // workaround for on/off transition to respect blending style
#ifndef WLED_DISABLE_MODIFIERS
          if (!segO->hasMod(MOD_COPY)) {    // no need to render anything if copy is active (done in show())
#endif
            getModeFn(segO->mode)();          // run old mode (needed for bri workaround; semaphore!!)
            segO->call++;                     // increment old mode run counter
#ifndef WLED_DISABLE_MODIFIERS
          }
#endif
          Segment::modeBlend(false);        // unset flag
        }
      }
    }
  }
  _segment_index = 0;     // segment index is only valid while effects are serviced
  _currentSegment = &_segments[0]; // safe fallback to prevent stale pointer - SEGMENT/SEGENV should not be used outside of the service loop

  #ifdef WLED_DEBUG
  if ((_targetFps != FPS_UNLIMITED) && (millis() - nowUp > _frametime)) DEBUG_PRINTF_P("Slow effects %u/%d.\n", (unsigned)(millis()-nowUp), (int)_frametime);
  #endif
  if (doShow && !_suspend) {
    yield();
    Segment::handleRandomPalette(); // slowly transition random palette; move it into for loop when each segment has individual random palette
    _lastServiceShow = nowUp; // update timestamp, for precise FPS control
    show();
  }
  #ifdef WLED_DEBUG
  if ((_targetFps != FPS_UNLIMITED) && (millis() - nowUp > _frametime)) DEBUG_PRINTF_P("Slow strip %u/%d.\n", (unsigned)(millis()-nowUp), (int)_frametime);
  #endif

  if (!_suspend) _triggered = false; // avoid losing "trigger" events if suspend requested during effect service()
  _isServicing = false;
}

// https://en.wikipedia.org/wiki/Blend_modes but using a for top layer & b for bottom layer
static uint8_t _top       (uint8_t a, uint8_t b) { return a; } // function unused
static uint8_t _bottom    (uint8_t a, uint8_t b) { return b; } // function unused
static uint8_t _add       (uint8_t a, uint8_t b) { unsigned t = a + b; return t > 255 ? 255 : t; } // function unused
static uint8_t _subtract  (uint8_t a, uint8_t b) { return b > a ? (b - a) : 0; }
static uint8_t _difference(uint8_t a, uint8_t b) { return b > a ? (b - a) : (a - b); }
static uint8_t _average   (uint8_t a, uint8_t b) { return (a + b) >> 1; }
#if !defined(WLED_HAVE_FAST_int_DIVIDE)
static uint8_t _multiply  (uint8_t a, uint8_t b) { return ((a * b) + 255) >> 8; } // faster than division on C3/C5 but slightly less accurate
#else
static uint8_t _multiply  (uint8_t a, uint8_t b) { return (a * b) / 255; } // origianl uses a & b in range [0,1]
#endif
static uint8_t _divide    (uint8_t a, uint8_t b) { return a > b ? (b * 255) / a : 255; }
static uint8_t _lighten   (uint8_t a, uint8_t b) { return a > b ? a : b; }
static uint8_t _darken    (uint8_t a, uint8_t b) { return a < b ? a : b; }
static uint8_t _screen    (uint8_t a, uint8_t b) { return 255 - _multiply(~a,~b); } // 255 - (255-a)*(255-b)/255
static uint8_t _overlay   (uint8_t a, uint8_t b) { return b < 128 ? 2 * _multiply(a,b) : (255 - 2 * _multiply(~a,~b)); }
static uint8_t _hardlight (uint8_t a, uint8_t b) { return a < 128 ? 2 * _multiply(a,b) : (255 - 2 * _multiply(~a,~b)); }
#if !defined(WLED_HAVE_FAST_int_DIVIDE)
static uint8_t _softlight (uint8_t a, uint8_t b) { return (((b * b * (255 - 2 * a))) + ((2 * a * b + 256) << 8)) >> 16; } // Pegtop's formula (1 - 2a)b^2
#else
static uint8_t _softlight (uint8_t a, uint8_t b) { return (b * b * (255 - 2 * a) + 255 * 2 * a * b) / (255 * 255); } // Pegtop's formula (1 - 2a)b^2 + 2ab
#endif
static uint8_t _dodge     (uint8_t a, uint8_t b) { return _divide(~a,b); }
static uint8_t _burn      (uint8_t a, uint8_t b) { return ~_divide(a,~b); }
static uint8_t _stencil   (uint8_t a, uint8_t b) { return a ? a : b; } // function unused
static uint8_t _dummy     (uint8_t a, uint8_t b) { return a; } // dummy (same as _top) to fill the function list and make it safe from OOB access

#define BLENDMODES  17 // number of blend modes must match "bm" in index.js, all cases must be handled in segblend() @ blendSegment()

void WS2812FX::blendSegment(const Segment &topSegment) const {
  typedef uint8_t(*FuncType)(uint8_t, uint8_t);
  // function pointer array: fill with _dummy if using special case: avoid OOB access and always provide a valid path
  // note: making the function array static const uses more ram and comes at no significant speed gain
  FuncType funcs[] = {
    _dummy,      _dummy,     _dummy,    _subtract,
    _difference, _average,   _dummy,    _divide,
    _lighten,    _darken,    _screen,   _overlay,
    _hardlight,  _softlight, _dodge,    _burn,
    _dummy
  };

  const size_t blendMode = topSegment.blendMode < BLENDMODES ? topSegment.blendMode : 0; // default to top if unsupported mode
  const auto segblend = [&](uint32_t t, uint32_t b){
    // use direct calculations/returns for simple/frequent modes (faster)
    switch (blendMode) {
      case 0 : return t;                   // top
      case 1 : return b;                   // bottom
      case 2 : return color_add(t,b,true); // add with preserve color ratio to avoid color clipping
      case 6 : return RGBW32(_multiply(R(t),R(b)), _multiply(G(t),G(b)), _multiply(B(t),B(b)), _multiply(W(t),W(b))); // multiply (7% faster than lambda at 100bytes flash cost)
      case 16: return t ? t : b;           // stencil (use top layer if not black, else bottom)
    }
    // default: use function pointer from array
    const auto func = funcs[blendMode];
    return RGBW32(func(R(t),R(b)), func(G(t),G(b)), func(B(t),B(b)), func(W(t),W(b)));
  };

  const int     length     = topSegment.length();     // physical segment length (counts all pixels in 2D segment)
  const int     width      = topSegment.width();
  const int     height     = topSegment.height();
  //const uint32_t bgColor   = topSegment.colors[1]; // background color (unused, could add it to stencil mode if requested)
  const auto    XY         = [](int x, int y){ return x + y*Segment::maxWidth; };
  const size_t  matrixSize = Segment::maxWidth * Segment::maxHeight;
  const size_t  startIndx  = XY(topSegment.start, topSegment.startY);
  const size_t  stopIndx   = startIndx + length;
  uint8_t       opacity    = topSegment.currentBri(); // returns transitioned opacity for style FADE
  uint8_t       opacityOld = opacity;                 // we set this to opacity of old segment in non-FADE transitions below
  uint8_t       cct        = topSegment.currentCCT();
  const Segment *segO      = topSegment.getOldSegment();
  uint8_t style = blendingStyle; // need a copy as the function may modify it to FADE
  if (segO && style != TRANSITION_FADE) opacityOld = segO->currentBri();  // get old segment opacity note: can not use segO->opacity as that breaks off->on transition
  opacity = gamma8inv(opacity); // use inverse gamma on brightness for correct color scaling after gamma correction (see #5343 for details)
  opacityOld = gamma8inv(opacityOld);
  const bool hasGrouping = topSegment.groupLength() != 1;

  #ifdef WLED_DISABLE_GLOBAL_PIXELBUFFER
  // Direct-to-bus mode: read/write pixels through the bus encode buffer instead of _pixels[].
  // CCT is set per-segment (not per-pixel) — acceptable trade-off for the RAM saved.
  // Gamma is applied inline when writing; multi-segment blending occurs in gamma-compressed space.
  if (!cctFromRgb) BusManager::setSegmentCCT(cct, correctWB);
  const auto blendPixelIntoFrame = [&](size_t idx, uint32_t newC, uint8_t o) {
    unsigned physIdx = getMappedPixelIndex(idx);
    uint32_t result;
    // Fast path: fully-opaque top layer — result is just newC, no readback needed.
    // This covers the dominant case (single segment, full brightness, default blend mode)
    // and avoids an expensive bus decode call per pixel for fast effects like Palette.
    if (o == 255 && blendMode == 0) {
      result = newC;
    } else {
      uint32_t existing = BusManager::getPixelColor(physIdx);
      result = color_blend(existing, segblend(newC, existing), o);
    }
    BusManager::setPixelColor(physIdx, result);
  };
  #endif

  // fast path: handle the default case - no transitions, no grouping/spacing, no mirroring, no CCT
  if (!segO && style == TRANSITION_FADE && !hasGrouping && !topSegment.mirror && !topSegment.mirror_y) {
    if (isMatrix && stopIndx <= matrixSize && !_pixelCCT) {
#ifndef WLED_DISABLE_2D
      // Calculate pointer steps to avoid 'if' and 'XY()' inside loops
      int x_inc = 1;
      int y_inc = Segment::maxWidth;
      int start_offset = XY(topSegment.start, topSegment.startY);

      // adjust starting position and steps based on Reverse/Transpose
      // note: transpose is handled in separate loop so it is still fast and no branching is needed in default path
      if (!topSegment.transpose) {
        if (topSegment.reverse)   { start_offset += (width - 1); x_inc = -1; }
        if (topSegment.reverse_y) { start_offset += (height - 1) * Segment::maxWidth; y_inc = -Segment::maxWidth; }

        for (int y = 0; y < height; y++) {
          #ifndef WLED_DISABLE_GLOBAL_PIXELBUFFER
          uint32_t* pRow = &_pixels[start_offset + y * y_inc];
          #endif
          const int y_width = y * width;
          for (int x = 0; x < width; x++) {
            uint32_t c_a = topSegment.getPixelColorRaw(x + y_width);
            #ifdef WLED_DISABLE_GLOBAL_PIXELBUFFER
            blendPixelIntoFrame((size_t)(start_offset + y * y_inc + x * x_inc), c_a, opacity);
            #else
            uint32_t* p = pRow + x * x_inc;
            *p = color_blend(*p, segblend(c_a, *p), opacity);
            #endif
          }
        }
      } else { // transposed
        for (int y = 0; y < height; y++) {
          const int px = topSegment.reverse ? (height - y - 1) : y;  // source pixel: swap y into x, reverse if needed
          for (int x = 0; x < width; x++) {
            const int py = topSegment.reverse_y ? (width  - x - 1) : x;  // source pixel: swap x into y, reverse if needed
            const uint32_t c_a = topSegment.getPixelColorRaw(px + py * height); // height = virtual width
            const size_t idx = XY(topSegment.start + x, topSegment.startY + y); // write logical (non swapped) pixel coordinate
            #ifdef WLED_DISABLE_GLOBAL_PIXELBUFFER
            blendPixelIntoFrame(idx, c_a, opacity);
            #else
            _pixels[idx] = color_blend(_pixels[idx], segblend(c_a, _pixels[idx]), opacity);
            #endif
          }
        }
      }
      return;
#endif
    } else if (!isMatrix) {
      // 1D fast path, include CCT as it is more common on 1D setups
      #ifndef WLED_DISABLE_GLOBAL_PIXELBUFFER
      uint32_t* strip = _pixels;
      #endif
      int start = topSegment.start;
      int off   = topSegment.offset;
      for (int i = 0; i < length; i++) {
        uint32_t c_a = topSegment.getPixelColorRaw(i);
        int p = topSegment.reverse ? (length - i - 1) : i;
        int idx = start + p + off;
        if (idx >= topSegment.stop) idx -= length;
        #ifdef WLED_DISABLE_GLOBAL_PIXELBUFFER
        blendPixelIntoFrame((size_t)idx, c_a, opacity);
        #else
        strip[idx] = color_blend(strip[idx], segblend(c_a, strip[idx]), opacity);
        if (_pixelCCT) _pixelCCT[idx] = cct;
        #endif
      }
      return;
    }
  }

  // slow path: handle transitions, grouping/spacing, segments with clipping and CCT pixels
  Segment::setClippingRect(0, 0);  // disable clipping by default
  unsigned progress =  (style==TRANSITION_OUTSIDE_IN) ? Segment::invertProgress(topSegment.spatialProgress()) : topSegment.spatialProgress();
  unsigned progInv  = Segment::invertProgress(progress);
  const unsigned dw = (progress * width) / 0xFFFFU + 1;
  const unsigned dh = (progress * height) / 0xFFFFU + 1;
  const bool invertClipping = (style != TRANSITION_FADE) && topSegment.isTransitionReversed();

  // single pixel segments or transitions without a rendered old segment: use fade
  if (width*height == 1 || !segO) style = TRANSITION_FADE;
  switch (style) {
    case TRANSITION_CIRCULAR_IN: // (must set entire segment, see isPixelXYClipped())
    case TRANSITION_CIRCULAR_OUT:// (must set entire segment, see isPixelXYClipped())
    case TRANSITION_FAIRY_DUST:  // fairy dust (must set entire segment, see isPixelXYClipped())
      Segment::setClippingRect(0, width, 0, height);
      break;
    case TRANSITION_SWIPE_RIGHT: // left-to-right
    case TRANSITION_PUSH_RIGHT:  // left-to-right
      Segment::setClippingRect(0, dw, 0, height);
      break;
    case TRANSITION_SWIPE_LEFT:  // right-to-left
    case TRANSITION_PUSH_LEFT:   // right-to-left
      Segment::setClippingRect(width - dw, width, 0, height);
      break;
    case TRANSITION_OUTSIDE_IN:   // corners
      Segment::setClippingRect((width + dw)/2, (width - dw)/2, (height + dh)/2, (height - dh)/2); // inverted!
      break;
    case TRANSITION_INSIDE_OUT:  // outward
      Segment::setClippingRect((width - dw)/2, (width + dw)/2, (height - dh)/2, (height + dh)/2);
      break;
    case TRANSITION_SWIPE_DOWN:  // top-to-bottom (2D)
    case TRANSITION_PUSH_DOWN:   // top-to-bottom (2D)
      Segment::setClippingRect(0, width, 0, dh);
      break;
    case TRANSITION_SWIPE_UP:    // bottom-to-top (2D)
    case TRANSITION_PUSH_UP:     // bottom-to-top (2D)
      Segment::setClippingRect(0, width, height - dh, height);
      break;
    case TRANSITION_OPEN_H:      // horizontal-outward (2D) same look as INSIDE_OUT on 1D
      Segment::setClippingRect((width - dw)/2, (width + dw)/2, 0, height);
      break;
    case TRANSITION_OPEN_V:      // vertical-outward (2D)
      Segment::setClippingRect(0, width, (height - dh)/2, (height + dh)/2);
      break;
    case TRANSITION_SWIPE_TL:    // TL-to-BR (2D)
    case TRANSITION_PUSH_TL:     // TL-to-BR (2D)
      Segment::setClippingRect(0, dw, 0, dh);
      break;
    case TRANSITION_SWIPE_TR:    // TR-to-BL (2D)
    case TRANSITION_PUSH_TR:     // TR-to-BL (2D)
      Segment::setClippingRect(width - dw, width, 0, dh);
      break;
    case TRANSITION_SWIPE_BR:    // BR-to-TL (2D)
    case TRANSITION_PUSH_BR:     // BR-to-TL (2D)
      Segment::setClippingRect(width - dw, width, height - dh, height);
      break;
    case TRANSITION_SWIPE_BL:    // BL-to-TR (2D)
    case TRANSITION_PUSH_BL:     // BL-to-TR (2D)
      Segment::setClippingRect(0, dw, height - dh, height);
      break;
  }

  if (isMatrix && stopIndx <= matrixSize) {
#ifndef WLED_DISABLE_2D
    const int nCols = topSegment.virtualWidth();
    const int nRows = topSegment.virtualHeight();
    const int oCols = segO ? segO->virtualWidth() : nCols;
    const int oRows = segO ? segO->virtualHeight() : nRows;

    const auto setMirroredPixel = [&](int x, int y, uint32_t c, uint8_t o) {
      const int baseX = topSegment.start  + x;
      const int baseY = topSegment.startY + y;
      size_t indx = XY(baseX, baseY); // absolute address on strip
      #ifdef WLED_DISABLE_GLOBAL_PIXELBUFFER
      blendPixelIntoFrame(indx, c, o);
      #else
      _pixels[indx] = color_blend(_pixels[indx], segblend(c, _pixels[indx]), o);
      if (_pixelCCT) _pixelCCT[indx] = cct;
      #endif
      // Apply mirroring if enabled
      if (topSegment.mirror || topSegment.mirror_y) {
        const int mirrorX = topSegment.start  + width  - x - 1;
        const int mirrorY = topSegment.startY + height - y - 1;
        const size_t idxMX = XY(topSegment.transpose ? baseX : mirrorX, topSegment.transpose ? mirrorY : baseY);
        const size_t idxMY = XY(topSegment.transpose ? mirrorX : baseX, topSegment.transpose ? baseY : mirrorY);
        const size_t idxMM = XY(mirrorX, mirrorY);
        #ifdef WLED_DISABLE_GLOBAL_PIXELBUFFER
        if (topSegment.mirror)                        blendPixelIntoFrame(idxMX, c, o);
        if (topSegment.mirror_y)                      blendPixelIntoFrame(idxMY, c, o);
        if (topSegment.mirror && topSegment.mirror_y) blendPixelIntoFrame(idxMM, c, o);
        #else
        if (topSegment.mirror)                        _pixels[idxMX] = color_blend(_pixels[idxMX], segblend(c, _pixels[idxMX]), o);
        if (topSegment.mirror_y)                      _pixels[idxMY] = color_blend(_pixels[idxMY], segblend(c, _pixels[idxMY]), o);
        if (topSegment.mirror && topSegment.mirror_y) _pixels[idxMM] = color_blend(_pixels[idxMM], segblend(c, _pixels[idxMM]), o);
        if (_pixelCCT) {
          if (topSegment.mirror)                        _pixelCCT[idxMX] = cct;
          if (topSegment.mirror_y)                      _pixelCCT[idxMY] = cct;
          if (topSegment.mirror && topSegment.mirror_y) _pixelCCT[idxMM] = cct;
        }
        #endif
      }
    };

    // if we blend using "push" style we need to "shift" canvas to left/right/up/down
    unsigned offsetX = (style == TRANSITION_PUSH_UP   || style == TRANSITION_PUSH_DOWN)  ? 0 : progInv * nCols / 0xFFFFU;
    unsigned offsetY = (style == TRANSITION_PUSH_LEFT || style == TRANSITION_PUSH_RIGHT) ? 0 : progInv * nRows / 0xFFFFU;
    const unsigned groupLen = topSegment.groupLength();
    bool applyReverse = topSegment.reverse || topSegment.reverse_y || topSegment.transpose;
    int pushOffsetX = 0, pushOffsetY = 0;
    // if we blend using "push" style we need to "shift" canvas to left/right/up/down
    switch (style) {
      case TRANSITION_PUSH_RIGHT: pushOffsetX = offsetX; break;
      case TRANSITION_PUSH_LEFT:  pushOffsetX = -offsetX + nCols; break;
      case TRANSITION_PUSH_DOWN:  pushOffsetY = offsetY; break;
      case TRANSITION_PUSH_UP:    pushOffsetY = -offsetY + nRows; break;
      case TRANSITION_PUSH_TL:    pushOffsetX = offsetX;            pushOffsetY = offsetY; break;           // unused
      case TRANSITION_PUSH_TR:    pushOffsetX = -offsetX + nCols;   pushOffsetY = offsetY; break;           // unused
      case TRANSITION_PUSH_BR:    pushOffsetX = -offsetX + nCols;   pushOffsetY = -offsetY + nRows; break;  // unused
      case TRANSITION_PUSH_BL:    pushOffsetX = offsetX;            pushOffsetY = -offsetY + nRows; break;  // unused
    }
    // we only traverse new segment, not old one
    for (int r = 0; r < nRows; r++) for (int c = 0; c < nCols; c++) {
      bool clipped = topSegment.isPixelXYClipped(c, r, style) ^ invertClipping;
      uint8_t pixelOpacity = clipped ? opacityOld : opacity;
      // if segment is in transition and pixel is clipped take old segment's pixel and opacity
      const Segment *seg = clipped && segO ? segO : &topSegment;  // pixel is never clipped for FADE
      int vCols = seg == segO ? oCols : nCols;         // old segment may have different dimensions
      int vRows = seg == segO ? oRows : nRows;         // old segment may have different dimensions
      int x = c;
      int y = r;
      if (pushOffsetX != 0) x = (x + pushOffsetX) % nCols;
      if (pushOffsetY != 0) y = (y + pushOffsetY) % nRows;
      uint32_t c_a = BLACK;
      if (x < vCols && y < vRows) c_a = seg->getPixelColorRaw(x + y*vCols); // will get clipped pixel from old segment or unclipped pixel from new segment
      if (segO && style == TRANSITION_FADE
        && (topSegment.mode != segO->mode || (segO->name != topSegment.name && segO->name && topSegment.name && strncmp(segO->name, topSegment.name, WLED_MAX_SEGNAME_LEN) != 0))
        && x < oCols && y < oRows) {
        // we need to blend old segment using fade as pixels are not clipped
        c_a = color_blend16(c_a, segO->getPixelColorRaw(x + y*oCols), progInv);
      } else if (style != TRANSITION_FADE) {
        // on/off transition workaround: pixels not yet revealed by a wipe-to-off are black, pixels still covered by a wipe-to-on are black
        if ((topSegment.isPowerOffTransition() && !clipped) || (topSegment.isPowerOnTransition() && clipped)) c_a = BLACK;
      }
      // map it into frame buffer
      x = c;  // restore coordiates if we were PUSHing
      y = r;
      if (applyReverse) {
        if (topSegment.reverse  ) x = nCols - x - 1;
        if (topSegment.reverse_y) y = nRows - y - 1;
        if (topSegment.transpose) std::swap(x,y); // swap X & Y if segment transposed
      }
      // expand pixel
      if (groupLen == 1) {
        setMirroredPixel(x, y, c_a, pixelOpacity);
      } else {
        // handle grouping and spacing
        x *= groupLen; // expand to physical pixels
        y *= groupLen; // expand to physical pixels
        const int maxX = std::min(x + topSegment.grouping, width);
        const int maxY = std::min(y + topSegment.grouping, height);
        while (y < maxY) {
          int _x = x;
          while (_x < maxX) setMirroredPixel(_x++, y, c_a, pixelOpacity);
          y++;
        }
      }
    }
#endif
  } else {
    // 1D Slow Path
    const int nLen = topSegment.virtualLength();
    const int oLen = segO ? segO->virtualLength() : nLen;

    const auto setMirroredPixel = [&](int i, uint32_t c, uint8_t o) {
      int indx = topSegment.start + i;
      #ifdef WLED_DISABLE_GLOBAL_PIXELBUFFER
      // direct-to-bus: apply mirroring then encode
      if (topSegment.mirror) {
        unsigned indxM = topSegment.stop - i - 1;
        indxM += topSegment.offset; // offset/phase
        if (indxM >= topSegment.stop) indxM -= length; // wrap
        blendPixelIntoFrame(indxM, c, o);
      }
      indx += topSegment.offset; // offset/phase
      if (indx >= topSegment.stop) indx -= length; // wrap
      blendPixelIntoFrame((size_t)indx, c, o);
      #else
      // Apply mirroring
      if (topSegment.mirror) {
        unsigned indxM = topSegment.stop - i - 1;
        indxM += topSegment.offset; // offset/phase
        if (indxM >= topSegment.stop) indxM -= length; // wrap
        _pixels[indxM] = color_blend(_pixels[indxM], segblend(c, _pixels[indxM]), o);
        if (_pixelCCT) _pixelCCT[indxM] = cct;
      }
      indx += topSegment.offset; // offset/phase
      if (indx >= topSegment.stop) indx -= length; // wrap
      _pixels[indx] = color_blend(_pixels[indx], segblend(c, _pixels[indx]), o);
      if (_pixelCCT) _pixelCCT[indx] = cct;
      #endif
    };

    // if we blend using "push" style we need to "shift" canvas to left/right/
    unsigned offsetI = progInv * nLen / 0xFFFFU;

    for (int k = 0; k < nLen; k++) {
      bool clipped = topSegment.isPixelClipped(k, style) ^ invertClipping;
      uint8_t pixelOpacity = clipped ? opacityOld : opacity;
      // if segment is in transition and pixel is clipped take old segment's pixel and opacity
      const Segment *seg = clipped && segO ? segO : &topSegment;  // pixel is never clipped for FADE
      const int vLen = seg == segO ? oLen : nLen;
      int i = k;
      // if we blend using "push" style we need to "shift" canvas to left or right
      switch (style) {
        case TRANSITION_PUSH_RIGHT: i = (i + offsetI) % nLen;        break;
        case TRANSITION_PUSH_LEFT:  i = (i - offsetI + nLen) % nLen; break;
      }
      uint32_t c_a = BLACK;
      if (i < vLen) c_a = seg->getPixelColorRaw(i); // will get clipped pixel from old segment or unclipped pixel from new segment
      if (segO && style == TRANSITION_FADE && topSegment.mode != segO->mode && i < oLen) {
        // we need to blend old segment using fade as pixels are not clipped
        c_a = color_blend16(c_a, segO->getPixelColorRaw(i), progInv);
      } else if (style != TRANSITION_FADE) {
        // on/off transition workaround: pixels not yet revealed by a wipe-to-off are black, pixels still covered by a wipe-to-on are black
        if ((topSegment.isPowerOffTransition() && !clipped) || (topSegment.isPowerOnTransition() && clipped)) c_a = BLACK;
      }
      // map into frame buffer
      i = k; // restore index if we were PUSHing
      if (topSegment.reverse) i = nLen - i - 1; // is segment reversed?
      // expand pixel
      i *= topSegment.groupLength();
      // set all the pixels in the group
      const int maxI = std::min(i + topSegment.grouping, length); // make sure to not go beyond physical length
      while (i < maxI) setMirroredPixel(i++, c_a, pixelOpacity);
    }
  }

  Segment::setClippingRect(0, 0);             // disable clipping for overlays
}

#ifndef WLED_DISABLE_MODIFIERS
// AI: below section was generated by an AI
static void freeModBuf(uint32_t *&buf, uint32_t &len) {
  if (!buf) return;
  p_free(buf);
  buf = nullptr;
  len = 0;
}

static void copyRectToDense(uint32_t *dst, const uint32_t *src, unsigned stride, unsigned w, unsigned h) {
  if (stride == w) {
    memcpy(dst, src, (size_t)w * h * sizeof(uint32_t));
  } else {
    for (unsigned y = 0; y < h; y++)
      memcpy(dst + (size_t)y * w, src + (size_t)y * stride, w * sizeof(uint32_t));
  }
}

// Copy src[i + off] -> dst[i] for i in [0, dstLen), zero-filling out-of-bounds margins
static void copySpanClipped(uint32_t *dst, unsigned dstLen, const uint32_t *src, unsigned srcLen, int32_t off) {
  const unsigned i0 = (off < 0) ? min(dstLen, (unsigned)(-off)) : 0U;
  const unsigned i1 = (off < (int32_t)srcLen) ? min(dstLen, (unsigned)((int32_t)srcLen - off)) : 0U;
  if (i1 <= i0) {
    memset(dst, 0, (size_t)dstLen * sizeof(uint32_t));
    return;
  }
  if (i0 > 0) memset(dst, 0, (size_t)i0 * sizeof(uint32_t));
  memcpy(dst + i0, src + (size_t)((int32_t)i0 + off), (size_t)(i1 - i0) * sizeof(uint32_t));
  if (i1 < dstLen) memset(dst + i1, 0, (size_t)(dstLen - i1) * sizeof(uint32_t));
}

static bool allocateModBuf(uint32_t *&buf, uint32_t &bufLen, uint32_t pxCount, bool exact = false, bool *fresh = nullptr) {
  if (fresh) *fresh = false;
  if (pxCount == 0) return false;
  if (buf && (exact ? (bufLen == pxCount) : (bufLen >= pxCount))) return true;
  p_free(buf);
  buf = static_cast<uint32_t*>(allocate_buffer(pxCount * sizeof(uint32_t), BFRALLOC_PREFER_PSRAM | BFRALLOC_NOBYTEACCESS));
  if (!buf) {
    bufLen = 0;
    return false;
  }
  bufLen = pxCount;
  if (fresh) *fresh = true;
  return true;
}

void Segment::clearMods() {
  if (mods) {
    for (uint8_t i = 0; i < modCnt; i++) p_free(mods[i].history);
    p_free(mods);
    mods = nullptr;
  }
  modCnt = 0;
}

void Segment::freeModBufs() {
  if (!mods) return;
  for (uint8_t i = 0; i < modCnt; i++) freeModBuf(mods[i].history, mods[i].historyLen);
}

bool Segment::allocMods(uint8_t count) {
  SegMod *nm = static_cast<SegMod*>(allocate_buffer(count * sizeof(SegMod), BFRALLOC_PREFER_PSRAM | BFRALLOC_CLEAR));
  if (!nm) return false;
  mods = nm;
  modCnt = count;
  return true;
}

void Segment::copyMods(const Segment &orig) {
  if (!orig.mods || orig.modCnt == 0) return;
  SegMod *nm = static_cast<SegMod*>(allocate_buffer(orig.modCnt * sizeof(SegMod), BFRALLOC_PREFER_PSRAM));
  if (!nm) return;
  memcpy(nm, orig.mods, orig.modCnt * sizeof(SegMod));
  for (uint8_t i = 0; i < orig.modCnt; i++) {
    if (orig.mods[i].history && orig.mods[i].historyLen > 0) {
      const size_t bytes = orig.mods[i].historyLen * sizeof(uint32_t);
      nm[i].history = static_cast<uint32_t*>(allocate_buffer(bytes, BFRALLOC_PREFER_PSRAM | BFRALLOC_NOBYTEACCESS));
      if (nm[i].history) memcpy(nm[i].history, orig.mods[i].history, bytes);
      else nm[i].historyLen = 0;
    } else {
      nm[i].history = nullptr;
      nm[i].historyLen = 0;
    }
  }
  mods = nm;
  modCnt = orig.modCnt;
}

SegMod* Segment::findMod(uint8_t type) const {
  if (!mods) return nullptr;
  for (uint8_t i = 0; i < modCnt; i++) {
    if (mods[i].type == type && (mods[i].flags & MOD_FLAG_ON)) return &mods[i];
  }
  return nullptr;
}

static bool segHasLocalMods(const Segment &s) {
  if (!s.mods || !s.modCnt) return false;
  for (uint8_t mi = 0; mi < s.modCnt; mi++) {
    const SegMod &m = s.mods[mi];
    if ((m.flags & MOD_FLAG_ON) && !(m.flags & MOD_FLAG_STACK) && m.type != MOD_COPY) return true;
  }
  return false;
}

void WS2812FX::freeAllModBufs() {
  for (Segment &seg : _segments) seg.freeModBufs();
  freeModBuf(_modScratch, _modScratchLen);
  freeModBuf(_modTransformScratch, _modTransformScratchLen);
}

// copy segment, formerly copy Segment FX
void WS2812FX::runCopyMod(Segment &seg, size_t segIdx, const SegMod &m, bool liveStack) {
  const uint32_t sourceid = m.p[0];
  if (sourceid >= _segments.size() || (!liveStack && sourceid == segIdx) || !_segments[sourceid].isActive()) {
    seg.fadeToBlackBy(5);
    return;
  }
  Segment &src = _segments[sourceid];

  #ifndef WLED_DISABLE_2D
  if (src.is2D()) {
    const unsigned dstW = seg.virtualWidth();
    const unsigned dstH = seg.virtualHeight();
    const unsigned srcW = liveStack ? src.width() : src.virtualWidth();
    const unsigned srcH = liveStack ? src.height() : src.virtualHeight();
    const bool axis = (m.flags & MOD_COPY_AXIS) != 0;
    const unsigned reqW = axis ? dstH : dstW;                  // source footprint needed when axes are swapped
    const unsigned reqH = axis ? dstW : dstH;
    const int32_t offX = (m.flags & MOD_COPY_RIGHT)  ? ((int32_t)srcW - (int32_t)reqW) : 0; // negative if dst > src
    const int32_t offY = (m.flags & MOD_COPY_BOTTOM) ? ((int32_t)srcH - (int32_t)reqH) : 0;
    if (!liveStack && !axis) {
      for (unsigned y = 0; y < dstH; y++) {
        uint32_t *dstRow = seg.pixels + (size_t)y * dstW;
        const int32_t sy = (int32_t)y + offY;
        if (sy < 0 || sy >= (int32_t)srcH) memset(dstRow, 0, dstW * sizeof(uint32_t));
        else copySpanClipped(dstRow, dstW, src.pixels + (size_t)sy * srcW, srcW, offX);
      }
      return;
    }
    for (unsigned y = 0; y < dstH; y++) {
      uint32_t *dstRow = seg.pixels + (size_t)y * dstW;
      for (unsigned x = 0; x < dstW; x++) {
        const int32_t sx = (int32_t)(axis ? y : x) + offX;
        const int32_t sy = (int32_t)(axis ? x : y) + offY;
        uint32_t color = 0;
        if (sx >= 0 && sx < (int32_t)srcW && sy >= 0 && sy < (int32_t)srcH) {
          color = liveStack
            ? getPixelColorNoMap(((unsigned)sy + src.startY) * Segment::maxWidth + ((unsigned)sx + src.start))
            : src.pixels[(size_t)sy * srcW + (size_t)sx];
        }
        dstRow[x] = color;
      }
    }
    return;
  }
  #endif

  seg.setDrawDimensions();
  const int dstLen = Segment::_vLength;
  const int srcLen = liveStack ? (int)src.length() : (int)src.virtualLength();
  const int32_t off1 = (m.flags & MOD_COPY_RIGHT) ? ((int32_t)srcLen - (int32_t)dstLen) : 0;
  if (!liveStack && !seg.is2D()) {
    copySpanClipped(seg.pixels, (unsigned)dstLen, src.pixels, (unsigned)srcLen, off1);
    return;
  }
  #ifndef WLED_DISABLE_2D
  // 1D segment living inside a 2D matrix (single row or single column) needs 2D addressing into _pixels
  const bool srcInMatrix = liveStack && isMatrix && src.start < Segment::maxWidth && src.stop <= Segment::maxWidth && src.stopY <= Segment::maxHeight;
  const bool srcVert = srcInMatrix && src.width() == 1 && src.height() > 1;
  #endif
  for (int i = 0; i < dstLen; i++) {
    const int si = (int32_t)i + off1;
    uint32_t color = 0;
    if (si >= 0 && si < srcLen) {
      if (liveStack) {
        #ifndef WLED_DISABLE_2D
        if (srcInMatrix) {
          const unsigned sx = src.start + (srcVert ? 0U : (unsigned)si);
          const unsigned sy = src.startY + (srcVert ? (unsigned)si : 0U);
          color = getPixelColorNoMap(sy * Segment::maxWidth + sx);
        } else
        #endif
          color = getPixelColorNoMap(si + src.start);
      } else {
        color = src.pixels[si];
      }
    }
    seg.setPixelColor(i, color);
  }
}

#ifndef WLED_DISABLE_2D
// Slow path for out-of-bounds wrap (edge=1) or mirror (edge=2); kept non-inline to share division code
static int32_t wrapGeoCoordSlow(int32_t v, int32_t dim, uint8_t edge) {
  if (edge == 1) {
    v %= dim;
    return (v < 0) ? (v + dim) : v;
  }
  if (edge == 2) {
    // floor-divide into tile index t (handles negative v); reflect odd tiles
    int32_t t = (v >= 0) ? (v / dim) : ((v - dim + 1) / dim);
    v -= t * dim;
    return (t & 1) ? (dim - 1 - v) : v;
  }
  return v;
}

static inline int32_t wrapGeoCoord(int32_t v, int32_t dim, uint8_t edge) {
  return ((uint32_t)v < (uint32_t)dim) ? v : wrapGeoCoordSlow(v, dim, edge);
}

// rotate segment, original code credit @Brandon502, PR #5202
static void applyRotateMod(uint32_t *buf, uint32_t base, uint32_t stride, uint32_t w, uint32_t h, SegMod &m, uint32_t dt, uint32_t *&scratch, uint32_t &scratchLen) {
  if (w < 2 || h < 2) return;
  if (m.p[0] > 0) {
    if (dt > 0) {
      const uint16_t step = (uint16_t)((dt * (uint32_t)m.p[0] * 321U) >> 10);
      if (m.flags & MOD_ROT_CCW) m.state -= step;
      else m.state += step;
    }
  } else {
    m.state = 0;
  }
  const uint16_t deg = (uint16_t)((((uint32_t)m.state * 360U) >> 16) + (((uint32_t)m.p[1] * 360U) >> 8)) % 360U;
  if (deg == 0) return;

  if (!allocateModBuf(scratch, scratchLen, w * h)) return; // graceful OOM bypass

  copyRectToDense(scratch, buf + base, stride, w, h);

  constexpr int32_t Fixed_Scale = 1024;
  constexpr int32_t RoundVal = 512;
  // Fold angles >90° by 180° flip so |tan(halfRad)| <= 1 (avoids shear blow-up near 180°)
  const bool flip = (deg > 90 && deg < 270);
  const uint16_t shearDeg = flip ? (deg + 180U) % 360U : deg;
  const float rad = radians((float)shearDeg);
  const float halfRad = rad * 0.5f;
  // Paeth 3-shear rotation coefficients in Q10 fixed-point: X-shear = -tan(θ/2), Y-shear = sin(θ)
  const float tanHalf = sin_approx(halfRad) / cos_approx(halfRad);
  const int32_t shearX = (int32_t)lroundf(-tanHalf * Fixed_Scale);
  const int32_t shearY = (int32_t)lroundf(sin_approx(rad) * Fixed_Scale);

  // Double-resolution centered coords (cx2 = w-1) avoid half-pixel fractions for even dimensions
  const int32_t cx2 = (int32_t)w - 1;
  const int32_t cy2 = (int32_t)h - 1;
  const uint8_t edge = (m.flags & MOD_GEO_EDGE_MASK) >> 2;
  const bool wrap = (edge == 1 || edge == 2);

  for (unsigned destY = 0; destY < h; destY++) {
    uint32_t *dstRow = buf + base + (size_t)destY * stride;
    const int32_t dy2 = 2 * (int32_t)destY - cy2;
    int32_t x1 = -cx2 - ((shearX * dy2 + RoundVal) >> 10); // 1st shear (destX-invariant base; steps by +2)
    if (wrap) {
      for (unsigned destX = 0; destX < w; destX++, x1 += 2) {
        const int32_t y0 = dy2 - ((shearY * x1 + RoundVal) >> 10);
        const int32_t x0 = x1 - ((shearX * y0 + RoundVal) >> 10);
        int32_t srcX = wrapGeoCoord(((flip ? (cx2 - x0) : (cx2 + x0)) + 1) >> 1, (int32_t)w, edge);
        int32_t srcY = wrapGeoCoord(((flip ? (cy2 - y0) : (cy2 + y0)) + 1) >> 1, (int32_t)h, edge);
        dstRow[destX] = scratch[(size_t)srcY * w + (size_t)srcX];
      }
    } else {
      for (unsigned destX = 0; destX < w; destX++, x1 += 2) {
        const int32_t y0 = dy2 - ((shearY * x1 + RoundVal) >> 10);
        const int32_t x0 = x1 - ((shearX * y0 + RoundVal) >> 10);
        const int32_t srcX = ((flip ? (cx2 - x0) : (cx2 + x0)) + 1) >> 1;
        const int32_t srcY = ((flip ? (cy2 - y0) : (cy2 + y0)) + 1) >> 1;
        if ((uint32_t)srcX >= w || (uint32_t)srcY >= h) {
          dstRow[destX] = 0;
        } else {
          dstRow[destX] = scratch[(size_t)srcY * w + (size_t)srcX];
        }
      }
    }
  }
}

// zoom segment, original code credit @Brandon502, PR #5202
static void applyZoomMod(uint32_t *buf, uint32_t base, uint32_t stride, uint32_t w, uint32_t h, SegMod &m, uint32_t dt,
                         uint32_t *&scratch, uint32_t &scratchLen) {
  if (w < 2 && h < 2) return;
  uint8_t curVal = m.p[1]; // default static zoom uses Start slider
  if (m.p[0] > 0) {
    if (dt > 0) {
      const uint16_t step = (uint16_t)((dt * (uint32_t)m.p[0] * 160U) >> 8);
      m.state += step;
    }
    const uint32_t t = (uint32_t)(32767 - (int32_t)cos16_t(m.state)); // 0 -> 65534 -> 0 smoothly
    curVal = (uint8_t)((int32_t)m.p[1] + (((int32_t)m.p[2] - (int32_t)m.p[1]) * (int32_t)t) / 65534);
  } else {
    m.state = 0;
  }
  if (curVal == 128) return; // exact 1.0x identity

  if (!allocateModBuf(scratch, scratchLen, w * h)) return; // graceful OOM bypass

  copyRectToDense(scratch, buf + base, stride, w, h);

  constexpr int32_t RoundVal = 512;
  // Piecewise-linear Q10 zoom scale: 0..128 -> 0.25x..1.0x (256..1024), 128..255 -> 1.0x..4.0x (1024..4096)
  const int32_t zoomScale = (curVal >= 128)
    ? (1024 + (((int32_t)curVal - 128) * 3072) / 127)
    : (256 + ((int32_t)curVal * 768) / 128);
  const int32_t invZoom = (1L << 20) / zoomScale; // Q10 inverse scale (src step per dst pixel)
  const int32_t invZoom2 = invZoom << 1;          // step per pixel in 2x-centered coordinates

  const int32_t cx2 = (int32_t)w - 1;
  const int32_t cy2 = (int32_t)h - 1;
  const uint8_t edge = (m.flags & MOD_GEO_EDGE_MASK) >> 2;
  const bool wrap = (edge == 1 || edge == 2);

  // Precompute srcX once per frame (independent of destY); stack-bounded to 128 columns (256 B)
  int16_t srcXMap[128];
  const bool useMap = (w <= 128);
  unsigned xMin = 0, xMax = w;
  if (useMap) {
    if (!wrap) { xMin = w; xMax = 0; }
    int32_t sxAcc = -cx2 * invZoom + RoundVal;
    for (unsigned destX = 0; destX < w; destX++, sxAcc += invZoom2) {
      int32_t srcX = ((cx2 + (sxAcc >> 10)) + 1) >> 1;
      if (wrap) {
        srcXMap[destX] = (int16_t)wrapGeoCoord(srcX, (int32_t)w, edge);
      } else if ((uint32_t)srcX < w) {
        srcXMap[destX] = (int16_t)srcX;
        if (destX < xMin) xMin = destX;
        xMax = destX + 1;
      } else {
        srcXMap[destX] = -1;
      }
    }
  }

  int32_t syAcc = -cy2 * invZoom + RoundVal;
  int32_t prevSrcY = -1;
  uint32_t *prevDstRow = nullptr;
  for (unsigned destY = 0; destY < h; destY++, syAcc += invZoom2) {
    uint32_t *dstRow = buf + base + (size_t)destY * stride;
    int32_t srcY = ((cy2 + (syAcc >> 10)) + 1) >> 1;
    if (wrap) {
      srcY = wrapGeoCoord(srcY, (int32_t)h, edge);
    } else if ((uint32_t)srcY >= h) {
      memset(dstRow, 0, w * sizeof(uint32_t));
      continue;
    }
    if (srcY == prevSrcY) { // zoom-in row repeat: reuse already-sampled row
      memcpy(dstRow, prevDstRow, w * sizeof(uint32_t));
      continue;
    }
    prevSrcY = srcY;
    prevDstRow = dstRow;
    const uint32_t *srcRow = scratch + (size_t)srcY * w;
    if (useMap) {
      if (wrap) {
        for (unsigned destX = 0; destX < w; destX++) dstRow[destX] = srcRow[srcXMap[destX]];
      } else if (xMin >= xMax) {
        memset(dstRow, 0, w * sizeof(uint32_t));
      } else {
        if (xMin > 0) memset(dstRow, 0, xMin * sizeof(uint32_t));
        for (unsigned destX = xMin; destX < xMax; destX++) dstRow[destX] = srcRow[srcXMap[destX]];
        if (xMax < w) memset(dstRow + xMax, 0, (w - xMax) * sizeof(uint32_t));
      }
    } else {
      int32_t sxAcc = -cx2 * invZoom + RoundVal;
      for (unsigned destX = 0; destX < w; destX++, sxAcc += invZoom2) {
        int32_t srcX = ((cx2 + (sxAcc >> 10)) + 1) >> 1;
        if (wrap) {
          srcX = wrapGeoCoord(srcX, (int32_t)w, edge);
        } else if ((uint32_t)srcX >= w) {
          dstRow[destX] = 0;
          continue;
        }
        dstRow[destX] = srcRow[srcX];
      }
    }
  }
}
#endif

void WS2812FX::applyModifiers(Segment &seg, bool stack, uint32_t diff, uint32_t *buf, uint32_t bufLen, bool &needsTransformScratch) {
  if (!buf || !seg.mods || seg.modCnt == 0 || bufLen == 0) return;

  const uint32_t dt = (diff > 250U) ? 250U : diff;

  #ifndef WLED_DISABLE_2D
  // Stack modifiers operate in-place on the segment's rect inside global _pixels (stride = maxWidth);
  // local modifiers operate on the dense segment scratch buffer (base = 0, stride = virtualWidth).
  const bool seg2D = stack
    ? (isMatrix && seg.start < Segment::maxWidth && seg.stop <= Segment::maxWidth && seg.stopY <= Segment::maxHeight)
    : seg.is2D();
  const uint32_t w = seg2D ? (stack ? seg.width() : seg.virtualWidth()) : (stack ? (uint32_t)(seg.stop - seg.start) : (uint32_t)seg.virtualLength());
  const uint32_t h = seg2D ? (stack ? seg.height() : seg.virtualHeight()) : 1U;
  const uint32_t stride = seg2D ? (stack ? (uint32_t)Segment::maxWidth : w) : 1U;
  const uint32_t base = stack ? (seg2D ? (seg.start + (uint32_t)seg.startY * Segment::maxWidth) : seg.start) : 0;
  if (w == 0 || h == 0) return;
  if (seg2D ? (base + (h - 1U) * stride + w > bufLen) : (base + w > bufLen)) return;
  #else
  constexpr bool seg2D = false;
  const uint32_t w = stack ? (uint32_t)(seg.stop - seg.start) : (uint32_t)seg.virtualLength();
  const uint32_t h = 1U;
  const uint32_t stride = 1U;
  const uint32_t base = stack ? seg.start : 0;
  if (w == 0 || base + w > bufLen) return;
  #endif

  for (uint8_t mi = 0; mi < seg.modCnt; mi++) {
    SegMod &m = seg.mods[mi];
    if (!(m.flags & MOD_FLAG_ON)) continue;
    if (m.type == MOD_COPY || ((bool)(m.flags & MOD_FLAG_STACK) != stack)) continue;

    switch (m.type) {
      case MOD_COLOR: {
        const int32_t bri = ((int32_t)m.p[0] - 128) * 2;
        const int32_t hue = m.p[1];
        const int32_t sat = ((int32_t)m.p[2] - 128) * 2;
        if (hue == 0 && sat == 0 && bri == 0) break;
        for (unsigned y = 0; y < h; y++) {
          uint32_t *row = buf + base + (size_t)y * stride;
          for (unsigned x = 0; x < w; x++) {
            const uint32_t px = row[x];
            if (px == 0) continue; // keep black pixels black even when increasing brightness
            CRGBW c(px);
            adjust_color(c, hue, sat, bri);
            if (c.w && bri) c.w = (uint8_t)constrain((int32_t)c.w + bri, 0, 255);
            row[x] = c.color32;
          }
        }
        break;
      }

      #ifndef WLED_DISABLE_2D
      case MOD_ROTATE:
        if (seg2D) {
          needsTransformScratch = true;
          applyRotateMod(buf, base, stride, w, h, m, dt, _modTransformScratch, _modTransformScratchLen);
        }
        break;

      case MOD_ZOOM:
        if (seg2D) {
          needsTransformScratch = true;
          applyZoomMod(buf, base, stride, w, h, m, dt, _modTransformScratch, _modTransformScratchLen);
        }
        break;
      #endif
      // blur and temporal smoothing: based on idea by @DanielWeigl PR #5988
      case MOD_BLUR_X: {
        if (m.p[0] == 0 || (w <= 1 && h <= 1)) break;
        const unsigned p = m.p[0];
        const uint8_t binomAmt = (p >= 64) ? 255 : (uint8_t)((p * 255U + 32U) >> 6); // binomial full strength at p = 64 (linear ramp)
        const uint8_t alpha = 255 - ((155U * p) >> 8); // alpha: 255 at p = 0 down to 100 at p = 255 (controls size of blur)
        const uint8_t bwdInit = ((255U - alpha) * 255U) / (510U - alpha); // jump-free backward-pass at edges
        if (seg2D) {
          const bool runH = (w > 1), runV = (h > 1);
          if (runH) {
            for (unsigned y = 0; y < h; y++)
              blurGaussian(buf + base + (size_t)y * stride, w, 1, alpha, bwdInit, binomAmt, true, !runV);
          }
          if (runV) {
            for (unsigned x = 0; x < w; x++)
              blurGaussian(buf + base + x, h, stride, alpha, bwdInit, binomAmt, !runH, true);
          }
        } else {
          blurGaussian(buf + base, w, 1, alpha, bwdInit, binomAmt, true, true);
        }
        break;
      }
      case MOD_SMOOTH_T: {
        // Temporal EMA in sRGB space with gamma-matched asymmetric rise/fall alphas (preserves hue and linear energy)
        if (m.p[0] == 0) {
          freeModBuf(m.history, m.historyLen);
          break;
        }
        bool fresh = false;
        if (!allocateModBuf(m.history, m.historyLen, w * h, true, &fresh)) break; // graceful OOM bypass
        if (fresh) {
          copyRectToDense(m.history, buf + base, stride, w, h);
          break;
        }
        const uint32_t tau = (uint32_t)m.p[0] * 8U; // time constant in ms (255*8=2040 ~2s max)
        const uint8_t aT = dt ? (uint8_t)constrain((dt * 255U) / (tau + dt), 1U, 255U) : 1;
        // Map linear EMA factor aT to sRGB: fall = 1 - (1 - aT)^(1/γ);
        // rise blends aT with aT^(1/γ) (50/50) to soften the leading edge without dimming fast moving pixels too much
        const uint8_t aUp   = max<uint8_t>((uint8_t)(((unsigned)aT + gamma8inv(aT)) >> 1), 1);
        const uint8_t aDown = max<uint8_t>(255 - gamma8inv(255 - aT), 1);
        m.state = (m.state + PHASE_GOLDEN_STEP) & 0xFFU;
        const uint32_t ph2 = m.state | ((uint32_t)m.state << 16);
        const uint32_t phInv2 = 0x00FF00FFu - ph2;
        uint8_t visFloor, visFloor2;
        const uint8_t effBri = stack ? getBrightness() : (uint8_t)(((unsigned)getBrightness() * seg.currentBri()) >> 8);
        computeFadeVisFloors(effBri, visFloor, visFloor2);
        for (unsigned y = 0; y < h; y++) {
          uint32_t *dstRow = buf + base + (size_t)y * stride;
          uint32_t *bufRow = m.history + (size_t)y * w;
          for (unsigned x = 0; x < w; x++) {
            const uint32_t prev = bufRow[x];
            const uint32_t next = dstRow[x];
            if (prev == next) continue;
            uint32_t c = color_blend_smooth(prev, next, aUp, aDown, ph2, phInv2);
            if (next == 0) c = applyHueTailCutoff(c, visFloor, visFloor2);
            bufRow[x] = c;
            dstRow[x] = c;
          }
        }
        break;
      }

      default: break;
    }
  }
}
#endif
// AI: end

void WS2812FX::show() {
  #ifndef WLED_DISABLE_GLOBAL_PIXELBUFFER
  if (!_pixels) {
    DEBUGFX_PRINTLN("Error: no _pixels!");
    errorFlag = ERR_NORAM;
    return; // no pixels allocated, nothing to show
  }
  #endif
  BusManager::updateGammaUse(); // update gamma use in case something changed
  unsigned long showNow = millis();
  size_t diff = showNow - _lastShow;

  size_t totalLen = getLengthTotal();
  // CCT per-pixel tracking: only needed when multiple active segments have *different* CCT values.
  // When all segments share the same CCT we skip the allocation entirely and set Bus::_cct once
  // before the paint loop — identical to the original per-pixel-change path but without the buffer.
  #ifndef WLED_DISABLE_GLOBAL_PIXELBUFFER
  uint8_t uniformCCT = 127; // neutral 50:50 CCT; used when no buffer is allocated
  if ((hasCCTBus() || correctWB) && !cctFromRgb) {
    int16_t firstCCT = -1; // -1 = "no active segment seen yet"
    for (const Segment &seg : _segments) {
      if (!seg.isActive() || (!seg.on && !seg.isInTransition())) continue;
      uint8_t segCCT = seg.currentCCT();
      if (firstCCT < 0) {
        firstCCT = segCCT;
        uniformCCT = segCCT;
      } else if ((uint8_t)firstCCT != segCCT) {
        // segments have different CCT values — need per-pixel buffer
        _pixelCCT = static_cast<uint8_t*>(allocate_buffer(totalLen * sizeof(uint8_t), BFRALLOC_PREFER_PSRAM));
        if (_pixelCCT) memset(_pixelCCT, 127, totalLen); // set neutral (50:50) CCT
        break;
      }
    }
  }
  #else
  while (!BusManager::canAllShow()) yield(); // wait for all buses to finish before clear/blend/overlay/show
  int oldCCT = Bus::getCCT(); // preserve global CCT across per-segment CCT updates
  #endif

  if (realtimeMode == REALTIME_MODE_INACTIVE || useMainSegmentOnly || realtimeOverride > REALTIME_OVERRIDE_NONE) {
    #ifdef WLED_DISABLE_GLOBAL_PIXELBUFFER
    // Direct-to-bus mode: clear bus encode buffers then blend segments directly into them.
    // Per-pixel CCT tracking is not supported; CCT is set per-segment in blendSegment().
    if (cctFromRgb) BusManager::setSegmentCCT(-1); // set once; blendSegment skips CCT if cctFromRgb
    BusManager::clearPixels(totalLen);
    for (Segment &seg : _segments) if (seg.isActive() && (seg.on || seg.isInTransition())) {
      blendSegment(seg);
    }
    #else
// AI: below section was generated by an AI
#ifndef WLED_DISABLE_MODIFIERS
    auto activeCopyMod = [](const Segment &s) -> const SegMod* {
      return (!s.isActive() || s.freeze || (!s.on && !s.isInTransition())) ? nullptr : s.findMod(MOD_COPY);
    };
    // Run Copy modifiers that read previous-frame _pixels (higher/self stack copies) or unmodified segment buffers
    // before clearing _pixels; defer lower-stack copies (srcId < i) to run inline against the live stack before
    // blending, and defer per-segment copies whose source is not yet ready (has local mods or pending copy).
    static_assert(MAX_NUM_SEGMENTS <= 64, "Copy modifier bitmasks require MAX_NUM_SEGMENTS <= 64");
    uint64_t copiedMask = 0;
    uint64_t deferredCopyMask = 0;
    for (size_t i = 0; i < _segments.size(); i++) {
      Segment &seg = _segments[i];
      if (const SegMod *cm = activeCopyMod(seg)) {
        const bool liveStack = (cm->flags & MOD_FLAG_STACK) != 0;
        const uint32_t srcId = cm->p[0];
        if (liveStack) {
          if (srcId >= i) { runCopyMod(seg, i, *cm, true); copiedMask |= (1ULL << i); }
        } else {
          deferredCopyMask |= (1ULL << i);
        }
      }
    }
    // Resolve pure local-copy chains in any z-order before clearing _pixels; leave copies whose source
    // has active local mods or awaits a lower-stack/unresolved copy in deferredCopyMask.
    bool progress = (deferredCopyMask != 0);
    while (progress) {
      progress = false;
      for (size_t i = 0; i < _segments.size(); i++) {
        if (!(deferredCopyMask & (1ULL << i))) continue;
        Segment &seg = _segments[i];
        const SegMod *cm = activeCopyMod(seg);
        const uint32_t srcId = cm->p[0];
        if (srcId < _segments.size() && srcId != i) {
          const Segment &src = _segments[srcId];
          if (src.isActive() && (src.on || src.isInTransition())) {
            const SegMod *srcCopy = activeCopyMod(src);
            const bool srcPending = (deferredCopyMask & (1ULL << srcId)) || (srcCopy && (srcCopy->flags & MOD_FLAG_STACK) && !(copiedMask & (1ULL << srcId)));
            if (segHasLocalMods(src) || srcPending) continue;
          }
        }
        runCopyMod(seg, i, *cm, false);
        deferredCopyMask &= ~(1ULL << i);
        copiedMask |= (1ULL << i);
        progress = true;
      }
    }
#endif
    // clear frame buffer
    memset(_pixels, 0, sizeof(uint32_t) * totalLen);
#ifndef WLED_DISABLE_MODIFIERS
    uint32_t maxScratch = 0;
    bool needsTransformScratch = false;
#endif
    // blend all segments in z-order and apply segment modifiers inline
    for (size_t i = 0; i < _segments.size(); i++) {
      Segment &seg = _segments[i];
      if (!seg.isActive() || (!seg.on && !seg.isInTransition())) {
        seg.freeModBufs();
        continue;
      }
#ifndef WLED_DISABLE_MODIFIERS
      // Lower-stack Copy runs inline here while _pixels holds the live composed stack of segments 0..i-1
      if (const SegMod *cm = activeCopyMod(seg)) {
        if ((cm->flags & MOD_FLAG_STACK) && cm->p[0] < i) {
          runCopyMod(seg, i, *cm, true);
        }
      }
      bool hasLocalMods = false, hasStackMods = false;
      if (seg.mods && seg.modCnt) {
        for (uint8_t mi = 0; mi < seg.modCnt; mi++) {
          if (!(seg.mods[mi].flags & MOD_FLAG_ON)) {
            freeModBuf(seg.mods[mi].history, seg.mods[mi].historyLen);
            continue;
          }
          if (seg.mods[mi].type == MOD_COPY) continue;
          if (seg.mods[mi].flags & MOD_FLAG_STACK) hasStackMods = true;
          else hasLocalMods = true;
        }
      }
      Segment *segO = seg.getOldSegment();
      const bool hasOldLocalMods = segO && segO->isActive() && segO->pixels && segHasLocalMods(*segO);
      uint32_t *origPx = seg.pixels;
      uint32_t *origOldPx = hasOldLocalMods ? segO->pixels : nullptr;
      const uint32_t segLen = (hasLocalMods && origPx) ? seg.rawLength() : 0;
      const uint32_t segOLen = hasOldLocalMods ? segO->rawLength() : 0;
      const uint32_t totalScratch = segLen + segOLen;
      // Local modifiers run on a scratch copy so stateful effects keep their unmodified pixels buffer;
      // during a transition, segO gets the trailing slice of _modScratch so blendSegment() sees both modified buffers
      if (totalScratch > 0 && allocateModBuf(_modScratch, _modScratchLen, totalScratch)) {
        if (totalScratch > maxScratch) maxScratch = totalScratch;
        if (segLen > 0) {
          memcpy(_modScratch, origPx, segLen * sizeof(uint32_t));
          applyModifiers(seg, false, diff, _modScratch, segLen, needsTransformScratch);
          seg.pixels = _modScratch;
        }
        if (segOLen > 0) {
          uint32_t *oldScratch = _modScratch + segLen;
          memcpy(oldScratch, origOldPx, segOLen * sizeof(uint32_t));
          applyModifiers(*segO, false, diff, oldScratch, segOLen, needsTransformScratch);
          segO->pixels = oldScratch;
        }
      }
#endif
      blendSegment(seg);              // blend segment's buffer into frame buffer
#ifndef WLED_DISABLE_MODIFIERS
      if (deferredCopyMask) {
        for (size_t j = 0; j < _segments.size(); j++) {
          if (j == i || !(deferredCopyMask & (1ULL << j))) continue;
          Segment &dst = _segments[j];
          if (const SegMod *cm = activeCopyMod(dst)) {
            if (cm->p[0] == i) {
              runCopyMod(dst, j, *cm, false); // seg.pixels points to post-local-modifier _modScratch here
              deferredCopyMask &= ~(1ULL << j);
            }
          }
        }
      }
      seg.pixels = origPx;
      if (origOldPx) segO->pixels = origOldPx;
      if (hasStackMods) applyModifiers(seg, true, diff, _pixels, totalLen, needsTransformScratch);
#endif
    }
#ifndef WLED_DISABLE_MODIFIERS
    if (maxScratch == 0) freeModBuf(_modScratch, _modScratchLen);
    else if (maxScratch < _modScratchLen) allocateModBuf(_modScratch, _modScratchLen, maxScratch, true);
    if (!needsTransformScratch) freeModBuf(_modTransformScratch, _modTransformScratchLen);
#endif
    #endif
  } else {
#ifndef WLED_DISABLE_MODIFIERS
    freeAllModBufs();
#endif
  // AI: end
  }

  // Paint overlays in to pixel buffer
  handleOverlayDraw();

  #ifndef WLED_DISABLE_GLOBAL_PIXELBUFFER
  while (!BusManager::canAllShow()) yield(); // wait for all buses to finish sending the previous frame
  // paint actual pixels
  int oldCCT = Bus::getCCT(); // store original CCT value (since it is global)
  // when cctFromRgb is true we implicitly calculate WW and CW from RGB values (cct==-1)
  if (cctFromRgb) BusManager::setSegmentCCT(-1);
  else if (!_pixelCCT) BusManager::setSegmentCCT(uniformCCT, correctWB); // uniform CCT: set once before loop

  for (size_t i = 0; i < totalLen; i++) {
    // when correctWB is true setSegmentCCT() will convert CCT into K with which we can then
    // correct/adjust RGB value according to desired CCT value, it will still affect actual WW/CW ratio
    if (_pixelCCT) { // cctFromRgb already excluded at allocation
      if (i == 0 || _pixelCCT[i-1] != _pixelCCT[i]) BusManager::setSegmentCCT(_pixelCCT[i], correctWB);
    }
    uint32_t c = _pixels[i]; // need a copy, do not modify _pixels directly (no byte access allowed on ESP32)
    BusManager::setPixelColor(getMappedPixelIndex(i), c);
  }
  Bus::setCCT(oldCCT);  // restore old CCT for ABL adjustments

  p_free(_pixelCCT);
  _pixelCCT = nullptr;
  #else
  Bus::setCCT(oldCCT);
  #endif

  // pass the pixels on to the buses and start sending them out
  BusManager::show();

  if (diff > 0) { // skip calculation if no time has passed
    size_t fpsCurr = (1000 << FPS_CALC_SHIFT) / diff; // fixed point math
    _cumulativeFps = (FPS_CALC_AVG * _cumulativeFps + fpsCurr + FPS_CALC_AVG / 2) / (FPS_CALC_AVG + 1);   // "+FPS_CALC_AVG/2" for proper rounding
    _lastShow = showNow;
  }
}

void WS2812FX::setRealtimePixelColor(unsigned i, uint32_t c) {
  if (useMainSegmentOnly) {
    const Segment &seg = getMainSegment();
    if (seg.isActive() && i < seg.length()) seg.setPixelColorRaw(i, c);
  } else {
    setPixelColor(i, c);
  }
}

// reset all segments
void WS2812FX::restartRuntime() {
  suspend();
  waitForIt();
  for (Segment &seg : _segments) seg.markForReset().resetIfRequired();
  resume();
}

// start global power on/off or stop transition for all segments
void WS2812FX::setTransitionMode(bool start) {
  suspend();
  waitForIt();
  for (Segment &seg : _segments) {
    if (start) seg.startTransition(_transitionDur, TRANSITION_KIND_DEFAULT | _poweringOnOff); // set color kind to let startTransition() determine if we need a segment copy or not
    else seg.stopTransition();
  }
  resume();
}

// wait until frame is over (service() has finished or time for 2 frames have passed; yield() crashes on 8266)
// the latter may, in rare circumstances, lead to incorrectly assuming strip is done servicing but will not block
// other processing "indefinitely"
// rare circumstances are: setting FPS to high number (i.e. 120) and have very slow effect that will need more
// time than 2 * _frametime (1000/FPS) to draw content
void WS2812FX::waitForIt() {
  unsigned long waitStart = millis();
  unsigned long maxWait = 2*getFrameTime() + 100; // TODO: this needs a proper fix for timeout! see #4779
  while (isServicing() && (millis() - waitStart < maxWait)) delay(1); // safe even when millis() rolls over
  #ifdef WLED_DEBUG
  if (millis()-waitStart >= maxWait) DEBUG_PRINTLN("Waited for strip to finish servicing.");
  #endif
};

void WS2812FX::setTargetFps(unsigned fps) {
  if (fps <= 250) _targetFps = fps;
  if (_targetFps > 0) _frametime = 1000 / _targetFps;
  else _frametime = MIN_FRAME_DELAY;     // unlimited mode
}

void WS2812FX::setCCT(uint16_t k) {
  for (Segment &seg : _segments) {
    if (seg.isActive() && seg.isSelected()) {
      seg.setCCT(k);
    }
  }
}

// direct=true either expects the caller to call show() themselves (realtime modes) or be ok waiting for the next frame for the change to apply
// direct=false immediately triggers an effect redraw
void WS2812FX::setBrightness(uint8_t b, bool direct) {
  setBrightness16((uint16_t)b << 8, direct);
}

void WS2812FX::setBrightness16(uint16_t b, bool direct) {
  const uint16_t maxBri16 = 255U << 8;
  if (b > maxBri16) b = maxBri16; // safety clamp just in case
  if (gammaCorrectBri && b > 0) {
    b = (int)(powf((float)b / maxBri16, gammaCorrectVal) * maxBri16 + 0.5f); // use float math not the gamma LUT to preserve 16bit precision
    if (b < (1U << 8)) b = 1U << 8; // prevent 0 brightness (after shifting) so LEDs do not turn off
  }
  if (_brightness16 == b) return;
  _brightness16 = b;
  if (_brightness16 == 0) { // unfreeze all segments on power off and stop all ongoing segment transitions
    for (Segment &seg : _segments) {
      seg.freeze = false; // freeze is mutable
      seg.stopTransition(); // stop transition, nothing to display anymore
    }
  }
  BusManager::setBrightness16(scaledBri16(b));
  if (!direct) {
    unsigned long t = millis();
    if (t - _lastShow > min(_frametime, uint16_t(FRAMETIME_FIXED))) trigger(); //apply brightness change immediately if no refresh soon, but don't speed up above 42fps
  }
}

uint8_t WS2812FX::getActiveSegsLightCapabilities(bool selectedOnly) const {
  uint8_t totalLC = 0;
  for (const Segment &seg : _segments) {
    if (seg.isActive() && (!selectedOnly || seg.isSelected())) totalLC |= seg.getLightCapabilities();
  }
  return totalLC;
}

uint8_t WS2812FX::getFirstSelectedSegId() const {
  size_t i = 0;
  for (const Segment &seg : _segments) {
    if (seg.isActive() && seg.isSelected()) return i;
    i++;
  }
  // if none selected, use the main segment
  return getMainSegmentId();
}

void WS2812FX::setMainSegmentId(unsigned n) {
  _mainSegment = getLastActiveSegmentId();
  if (n < _segments.size() && _segments[n].isActive()) {  // only set if segment is active
    _mainSegment = n;
  }
  return;
}

uint8_t WS2812FX::getLastActiveSegmentId() const {
  for (size_t i = _segments.size() -1; i > 0; i--) {
    if (_segments[i].isActive()) return i;
  }
  return 0;
}

uint8_t WS2812FX::getActiveSegmentsNum() const {
  unsigned c = 0;
  for (const Segment &seg : _segments) if (seg.isActive()) c++;
  return c;
}

uint16_t WS2812FX::getLengthTotal() const {
  unsigned len = Segment::maxWidth * Segment::maxHeight; // will be _length for 1D (see finalizeInit()) but should cover whole matrix for 2D
  if (isMatrix && _length > len) len = _length; // for 2D with trailing strip
  if (isMatrix && customMappingSize > len) len = customMappingSize; // sparse matrix ledmap with gaps and trailing strip (see deserializeMap())
  return len;
}

uint16_t WS2812FX::getLengthPhysical() const {
  return BusManager::getTotalLength(true);
}

//used for JSON API info.leds.rgbw. Little practical use, deprecate with info.leds.rgbw.
//returns if there is an RGBW bus (supports RGB and White, not only white)
//not influenced by auto-white mode, also true if white slider does not affect output white channel
bool WS2812FX::hasRGBWBus() const {
  for (size_t b = 0; b < BusManager::getNumBusses(); b++) {
    const Bus *bus = BusManager::getBus(b);
    if (!bus || !bus->isOk()) break;
    if (bus->hasRGB() && bus->hasWhite()) return true;
  }
  return false;
}

bool WS2812FX::hasCCTBus() const {
  if (cctFromRgb && !correctWB) return false;
  for (size_t b = 0; b < BusManager::getNumBusses(); b++) {
    const Bus *bus = BusManager::getBus(b);
    if (!bus || !bus->isOk()) break;
    if (bus->hasCCT()) return true;
  }
  return false;
}

void WS2812FX::purgeSegments() {
  // remove all inactive segments (from the back)
  int deleted = 0;
  if (_segments.size() <= 1) return;
  for (size_t i = _segments.size()-1; i > 0; i--)
    if (_segments[i].stop == 0) {
      deleted++;
      _segments.erase(_segments.begin() + i);
    }
  if (deleted) {
    _segments.shrink_to_fit();
    setMainSegmentId(0);
  }
}

Segment& WS2812FX::getSegment(unsigned id) {
  return _segments[id >= _segments.size() ? getMainSegmentId() : id]; // vectors
}

// WARNING: resetSegments(), makeAutoSegments() and fixInvalidSegments() must not be called while
// strip is being serviced (strip.service()), you must call suspend prior if changing segments outside
// loop() context
void WS2812FX::resetSegments() {
  if (isServicing()) return;
  _segments.clear();          // destructs all Segment as part of clearing
  _segments.emplace_back(0, isMatrix ? Segment::maxWidth : _length, 0, isMatrix ? Segment::maxHeight : 1);
  if (getActiveSegmentsNum() == 0) {
    _segments.clear();        // free failed segment
    _segments.emplace_back(); // if out of heap, create a default 30 pixel segment
    errorFlag = ERR_NORAM_PX;
  }
  _segments.shrink_to_fit();  // just in case ...
  _mainSegment = 0;
}

void WS2812FX::makeAutoSegments(bool forceReset) {
  if (isServicing()) return;
  if (autoSegments) { //make one segment per bus
    unsigned segStarts[MAX_NUM_SEGMENTS] = {0};
    unsigned segStops [MAX_NUM_SEGMENTS] = {0};
    size_t s = 0;

    #ifndef WLED_DISABLE_2D
    // 2D segment is the 1st one using entire matrix
    if (isMatrix) {
      segStarts[0] = 0;
      segStops[0]  = Segment::maxWidth*Segment::maxHeight;
      s++;
    }
    #endif

    for (size_t i = s; i < BusManager::getNumBusses(); i++) {
      const Bus *bus = BusManager::getBus(i);
      if (!bus) break;

      segStarts[s] = bus->getStart();
      segStops[s]  = segStarts[s] + bus->getLength();

      #ifndef WLED_DISABLE_2D
      if (isMatrix && segStops[s] <= Segment::maxWidth*Segment::maxHeight) continue; // ignore buses comprising matrix
      if (isMatrix && segStarts[s] < Segment::maxWidth*Segment::maxHeight) segStarts[s] = Segment::maxWidth*Segment::maxHeight;
      #endif

      //check for overlap with previous segments
      for (size_t j = 0; j < s; j++) {
        if (segStops[j] > segStarts[s] && segStarts[j] < segStops[s]) {
          //segments overlap, merge
          segStarts[j] = min(segStarts[s],segStarts[j]);
          segStops [j] = max(segStops [s],segStops [j]); segStops[s] = 0;
          s--;
        }
      }
      s++;
    }

    _segments.clear();
    _segments.reserve(s); // prevent reallocations
    // there is always at least one segment (but we need to differentiate between 1D and 2D)
    #ifndef WLED_DISABLE_2D
    if (isMatrix)
      _segments.emplace_back(0, Segment::maxWidth, 0, Segment::maxHeight);
    else
    #endif
      _segments.emplace_back(segStarts[0], segStops[0]);
    for (size_t i = 1; i < s; i++) {
      _segments.emplace_back(segStarts[i], segStops[i]);
    }
    for (size_t i = 0; i < _segments.size(); i++) {
      _segments[i].colors[0] = DEFAULT_COLOR; // set color to default orange on all segments
    }
    DEBUGFX_PRINTF_P("%d auto segments created.\n", _segments.size());

  } else {

    if (forceReset || getSegmentsNum() == 0) resetSegments();
    //expand the main seg to the entire length, but only if there are no other segments, or reset is forced
    else if (getActiveSegmentsNum() == 1) {
      size_t i = getLastActiveSegmentId();
      #ifndef WLED_DISABLE_2D
      _segments[i].setGeometry(0, Segment::maxWidth, 1, 0, 0xFFFF, 0, Segment::maxHeight);
      #else
      _segments[i].setGeometry(0, _length);
      #endif
    }
  }
  if (getActiveSegmentsNum() == 0) resetSegments(); // fallback if auto segment creation failed
  _mainSegment = 0;

  fixInvalidSegments();
}

void WS2812FX::fixInvalidSegments() {
  if (isServicing()) return;
  //make sure no segment is longer than total (sanity check)
  for (size_t i = getSegmentsNum()-1; i > 0; i--) {
    if (isMatrix) {
    #ifndef WLED_DISABLE_2D
      if (_segments[i].start >= Segment::maxWidth * Segment::maxHeight) {
        // 1D segment at the end of matrix (trailing strip; logical length may exceed physical _length for sparse matrix ledmaps)
        if (_segments[i].start >= getLengthTotal() || _segments[i].startY > 0 || _segments[i].stopY > 1) { _segments.erase(_segments.begin()+i); continue; }
        if (_segments[i].stop  >  getLengthTotal()) _segments[i].stop = getLengthTotal();
        continue;
      }
      if (_segments[i].start >= Segment::maxWidth || _segments[i].startY >= Segment::maxHeight) { _segments.erase(_segments.begin()+i); continue; }
      if (_segments[i].stop  >  Segment::maxWidth)  _segments[i].stop  = Segment::maxWidth;
      if (_segments[i].stopY >  Segment::maxHeight) _segments[i].stopY = Segment::maxHeight;
    #endif
    } else {
      if (_segments[i].start >= _length) { _segments.erase(_segments.begin()+i); continue; }
      if (_segments[i].stop  >  _length) _segments[i].stop = _length;
    }
  }
  // if any segments were deleted free memory
  purgeSegments();
  // this is always called as the last step after finalizeInit(), update covered bus types
  for (const Segment &seg : _segments)
    seg.refreshLightCapabilities();
}

//true if all segments align with a bus, or if a segment covers the total length
//irrelevant in 2D set-up
bool WS2812FX::checkSegmentAlignment() const {
  bool aligned = false;
  for (const Segment &seg : _segments) {
    for (unsigned b = 0; b<BusManager::getNumBusses(); b++) {
      const Bus *bus = BusManager::getBus(b);
      if (!bus || !bus->isOk()) break;
      if (seg.start == bus->getStart() && seg.stop == bus->getStart() + bus->getLength()) aligned = true;
    }
    if (seg.start == 0 && seg.stop == _length) aligned = true;
    if (!aligned) return false;
  }
  return true;
}

// used by analog clock overlay
void WS2812FX::setRange(uint16_t i, uint16_t i2, uint32_t col) {
  if (i2 < i) std::swap(i,i2);
  for (unsigned x = i; x <= i2; x++) setPixelColor(x, col);
}

#ifdef WLED_DEBUG
void WS2812FX::printSize() {
  size_t size = 0;
  for (const Segment &seg : _segments) size += seg.getSize();
  DEBUG_PRINTF_P("Segments: %d -> %u/%dB\n", _segments.size(), size, Segment::getUsedSegmentData());
  for (const Segment &seg : _segments) DEBUG_PRINTF_P("  Seg: %d,%d [A=%d, 2D=%d, RGB=%d, W=%d, CCT=%d]\n", seg.width(), seg.height(), seg.isActive(), seg.is2D(), seg.hasRGB(), seg.hasWhite(), seg.isCCT());
  DEBUG_PRINTF_P("Effects: %u builtin (PROGMEM), %u custom (%uB)\n", (unsigned)MODE_COUNT, (unsigned)_customModes.size(), (unsigned)(_customModes.capacity()*sizeof(CustomMode)));
  DEBUG_PRINTF_P("Map: %d*%d=%uB\n", sizeof(uint16_t), (int)customMappingSize, customMappingSize*sizeof(uint16_t));
}
#endif

// load custom mapping table from JSON file (called from finalizeInit() or deserializeState())
// if this is a matrix set-up and default ledmap.json file does not exist, create mapping table using setUpMatrix() from panel information
// WARNING: effect drawing has to be suspended (strip.suspend()) or must be called from loop() context
bool WS2812FX::deserializeMap(unsigned n) {
  char fileName[32];
  strcpy_P(fileName, "/ledmap");
  if (n) sprintf(fileName +7, "%d", n);
  strcat(fileName, ".json");
  bool isFile = WLED_FS.exists(fileName);

  customMappingSize = 0; // prevent use of mapping if anything goes wrong
  currentLedmap = 0;
  if (n == 0 || isFile) interfaceUpdateCallMode = CALL_MODE_WS_SEND; // schedule WS update (to inform UI)
  uint32_t lengthTotalBefore = strip.getLengthTotal();

  if (!isFile && n==0 && isMatrix) {
    // 2D panel support creates its own ledmap (on the fly) if a ledmap.json does not exist
    setUpMatrix();
    if (strip.getLengthTotal() != lengthTotalBefore)
      strip.updatePixelBuffer(); // allocate _pixels[] to match new length
    return false;
  }

  if (!isFile || !requestJSONBufferLock(JSON_LOCK_LEDMAP)) return false;

  StaticJsonDocument<64> filter;
  filter["width"]  = true;
  filter["height"] = true;
  if (!readObjectFromFile(fileName, nullptr, pDoc, &filter)) {
    DEBUG_PRINTF_P("ERROR Invalid ledmap in %s\n", fileName);
    releaseJSONBufferLock();
    return false; // if file does not load properly then exit
  } else
    DEBUG_PRINTF_P("Reading LED map from %s\n", fileName);

  JsonObject root = pDoc->as<JsonObject>();
  // if we are loading default ledmap (at boot) set matrix width and height from the ledmap (compatible with WLED MM ledmaps)
  if (n == 0 && (!root["width"].isNull() || !root["height"].isNull())) {
    Segment::maxWidth  = min(max(root["width"].as<int>(), 1), 255);
    Segment::maxHeight = min(max(root["height"].as<int>(), 1), 255);
    isMatrix = true;
    DEBUG_PRINTF_P("LED map width=%d, height=%d\n", Segment::maxWidth, Segment::maxHeight);
  }
  releaseJSONBufferLock();

  d_free(customMappingTable);
  customMappingTable = nullptr;

  if (isMatrix) {
    // 2D set-up: read the file twice: first pass counts valid pixel entries (numPhy)
    // then allocate matrixSize + trailingCount and fill it on the second pass including trailing pixels
    // if entries are missing, they are appended (fallback)
    const unsigned matrixSize = Segment::maxWidth * Segment::maxHeight;

    // count entries and physical pixels used in the matrix, any left-over physical pixels are trailing pixels
    unsigned entries = 0;
    unsigned numPhy = 0;
    File f = WLED_FS.open(fileName, "r");
    if (f && f.find("\"map\"")) {
      int value;
      while (entries++ < matrixSize && readNextIntFromFile(f, value)) {
        if (value >= 0 && value < (int)_length) numPhy++; // valid physical pixel entry
      }
      f.seek(0); // go back to the start of the file (closing and re-opening is slow)
    }
    // we now know the max physical pixel used in the map, check if we have unmapped pixels left (_length is total  physical)
    if (entries > 0) {
      const unsigned trailingCount = (_length > numPhy) ? _length - numPhy : 0;
      const unsigned mapSize = matrixSize + trailingCount;
      customMappingTable = static_cast<uint16_t*>(d_malloc(sizeof(uint16_t) * mapSize)); // prefer DRAM for speed

      if (customMappingTable) {
        DEBUG_PRINTF_P("ledmap allocated: %uB\n", sizeof(uint16_t) * mapSize);
        memset(customMappingTable, 0xFF, sizeof(uint16_t) * mapSize); // pre-fill with "-1" i.e. unmapped pixel

        // second pass: fill matrix entries from file
        numPhy = 0; // reset
        unsigned mapindex = 0;
        if (f && f.find("\"map\"")) { // advance to "map", readNextIntFromFile discards any chars up to the first number
          int value;
          while (mapindex < mapSize && readNextIntFromFile(f, value)) {
            if (value < 0 || value >= _length) value = 0xFFFF; // set out of range mappings to unused
            customMappingTable[mapindex++] = (uint16_t)value;
            //if (value < 0xFFFF) numPhy++; // count valid physical pixel entries (needed for auto-trailing only, see below)
          }
        }

        // TODO: this is a design choice: leave unmapped pixels black or append them as a strip?
        // append any pixels missing in the LEDmap at the end in ascending order
        // very simple walk-through search, users should map all pixels, this is a fallback
        /*
        if (numPhy < _length) {
          for (unsigned p = 0; p < _length; p++) {
            bool used = false;
            // go through the whole map and check if this pixel index is not yet mapped
            for (unsigned i = 0; i < mapSize; i++) {
              if (customMappingTable[i] == p) { used = true; break; }
            }
            if (!used) customMappingTable[mapindex++] = (uint16_t)p; // append the unmapped pixel
            if (mapindex >= mapSize) break; // safety check, should not happen
          }
        }
        */
        customMappingSize = mapSize;
        currentLedmap = n;
      } else {
        DEBUG_PRINTLN("ERROR LED map allocation error.");
      }
    }
    f.close(); // all done, close the file
  } else {
    // 1D set-up: allocate strip length and fill with entries from file
    // partial maps leave indices beyond customMappingSize unmapped (-1)  TODO: see note above about appending unmapped pixels
    const unsigned mapSize = getLengthTotal();
    customMappingTable = static_cast<uint16_t*>(d_malloc(sizeof(uint16_t) * mapSize)); // prefer DRAM for speed

    if (customMappingTable) {
      memset(customMappingTable, 0xFF, sizeof(uint16_t) * mapSize); // pre-fill with "-1" i.e. unmapped pixel
      DEBUG_PRINTF_P("ledmap allocated: %uB\n", sizeof(uint16_t)*mapSize);
      File f = WLED_FS.open(fileName, "r");
      if (f && f.find("\"map\"")) { // advance to "map", readNextIntFromFile discards any chars up to the first number
        int value;
        unsigned mapindex = 0;
        while (mapindex < mapSize && readNextIntFromFile(f, value)) {
          if (value < 0 || value >= _length) value = 0xFFFF; // prevent integer wrap around
          customMappingTable[mapindex++] = (uint16_t)value;
        }
        customMappingSize = mapSize;
        currentLedmap = n;
        f.close();
      }
    } else {
      DEBUG_PRINTLN("ERROR LED map allocation error.");
    }
  }

  #ifdef WLED_DEBUG
  if (customMappingSize) {
    DEBUG_PRINT("Loaded ledmap:");
    for (unsigned i=0; i<customMappingSize; i++) {
      if (!(i%Segment::maxWidth)) DEBUG_PRINTLN();
      DEBUG_PRINTF_P("%4d,", customMappingTable[i] < 0xFFFFU ? customMappingTable[i] : -1);
    }
    DEBUG_PRINTLN();
  }
  #endif

  if (strip.getLengthTotal() != lengthTotalBefore)
    strip.updatePixelBuffer(); // allocate _pixels[] to match new length
  return (customMappingSize > 0);
}


const char JSON_mode_names[] PROGMEM = R"=====(["FX names moved"])=====";
const char JSON_palette_names[] PROGMEM = R"=====([
"Default","* Random Cycle","* Color 1","* Colors 1&2","* Color Gradient","* Colors Only","Party","Cloud","Lava","Ocean",
"Forest","Rainbow","Rainbow Bands","Sunset","Rivendell","Breeze","Red & Blue","Yellowout","Analogous","Splash",
"Pastel","Sunset 2","Beach","Vintage","Departure","Landscape","Beech","Sherbet","Hult","Hult 64",
"Drywet","Jul","Grintage","Rewhi","Tertiary","Fire","Icefire","Cyane","Light Pink","Autumn",
"Magenta","Magred","Yelmag","Yelblu","Orange & Teal","Tiamat","April Night","Orangery","C9","Sakura",
"Aurora","Atlantica","C9 2","C9 New","Temperature","Aurora 2","Retro Clown","Candy","Toxy Reaf","Fairy Reaf",
"Semi Blue","Pink Candy","Red Reaf","Aqua Flash","Yelblu Hot","Lite Light","Red Flash","Blink Red","Red Shift","Red Tide",
"Candy2","Traffic Light","Fireworks"
])=====";
