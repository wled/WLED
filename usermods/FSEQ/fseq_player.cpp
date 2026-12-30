#include "wled.h"
#include "fseq_player.h"
#include "usermod_fseq.h"
#include "sd_adapter_compat.h"
#include "fseq_file_utils.h"
#include <Arduino.h>

// Static member definitions
const char UsermodFseq::_name[] PROGMEM = "FSEQ";
uint8_t UsermodFseq::fseqEffectId = 0;

FSEQPlayer::PlaybackState FSEQPlayer::realtimeState;
FSEQPlayer::PlaybackState *FSEQPlayer::segmentStates[MAX_NUM_SEGMENTS] = {};
volatile uint32_t FSEQPlayer::openFiles[MAX_NUM_SEGMENTS + 1] = {};

namespace {
constexpr uint32_t FSEQ_FPP_OVERRIDE_TIMEOUT_MS = 3000;
constexpr size_t FSEQ_SHARED_FRAME_BUFFER_SIZE = 341 * 3; // whole RGB pixels only
constexpr uint32_t FSEQ_SYNC_DEBUG_INTERVAL_MS = 5000;
constexpr uint32_t FSEQ_REALTIME_LOCK_REFRESH_MS = 1000;

uint32_t gLastSoftSyncDebugMs = 0;
uint32_t gLastRealtimeLockMs = 0;

uint32_t gFppLastControlMs = 0;
bool gFppOverrideActive = false;

// Shared read buffer to avoid large stack allocations.
// Rendering is done sequentially in the main loop, so one shared buffer is fine.
static uint8_t gFseqFrameBuffer[FSEQ_SHARED_FRAME_BUFFER_SIZE];

// Identifies a file name in a single value, which other tasks can read while it is changed. Never 0.
uint32_t hashFileName(const char *name) {
  if (*name == '/') name++;
  uint32_t hash = 2166136261u; // FNV-1a
  for (; *name; name++) hash = (hash ^ (uint8_t)tolower((unsigned char)*name)) * 16777619u;
  return hash ? hash : 1;
}
}  // namespace

void FSEQ_markFppControlActivity() {
  gFppLastControlMs = millis();
  gFppOverrideActive = true;
}

void FSEQ_clearFppOverride() { gFppOverrideActive = false; }

bool FSEQ_isFppOverrideActive() {
  if (gFppOverrideActive &&
      (millis() - gFppLastControlMs > FSEQ_FPP_OVERRIDE_TIMEOUT_MS)) {
    gFppOverrideActive = false;
  }
  return gFppOverrideActive;
}

inline uint32_t FSEQPlayer::readUInt32(File &file) {
  uint8_t buffer[4];
  if (file.read(buffer, 4) != 4) return 0;
  return (uint32_t)buffer[0] | ((uint32_t)buffer[1] << 8) |
         ((uint32_t)buffer[2] << 16) | ((uint32_t)buffer[3] << 24);
}

inline uint32_t FSEQPlayer::readUInt24(File &file) {
  uint8_t buffer[3];
  if (file.read(buffer, 3) != 3) return 0;
  return (uint32_t)buffer[0] | ((uint32_t)buffer[1] << 8) |
         ((uint32_t)buffer[2] << 16);
}

inline uint16_t FSEQPlayer::readUInt16(File &file) {
  uint8_t buffer[2];
  if (file.read(buffer, 2) != 2) return 0;
  return (uint16_t)buffer[0] | ((uint16_t)buffer[1] << 8);
}

inline uint8_t FSEQPlayer::readUInt8(File &file) {
  int c = file.read();
  return (c < 0) ? 0 : (uint8_t)c;
}

bool FSEQPlayer::fileOnSD(const char *filepath) {
  uint8_t cardType = SD_ADAPTER.cardType();
  if (cardType == CARD_NONE) return false;
  return SD_ADAPTER.exists(filepath);
}

bool FSEQPlayer::fileOnFS(const char *filepath) { return false; }

void FSEQPlayer::printHeaderInfo(const PlaybackState &state) {
  DEBUG_PRINTLN("FSEQ file header:");
  DEBUG_PRINTF(" channel_data_offset = %d\n", state.file_header.channel_data_offset);
  DEBUG_PRINTF(" minor_version       = %d\n", state.file_header.minor_version);
  DEBUG_PRINTF(" major_version       = %d\n", state.file_header.major_version);
  DEBUG_PRINTF(" header_length       = %d\n", state.file_header.header_length);
  DEBUG_PRINTF(" channel_count       = %lu\n", (unsigned long)state.file_header.channel_count);
  DEBUG_PRINTF(" frame_count         = %lu\n", (unsigned long)state.file_header.frame_count);
  DEBUG_PRINTF(" step_time           = %d\n", state.file_header.step_time);
  DEBUG_PRINTF(" flags               = %d\n", state.file_header.flags);
}

bool FSEQPlayer::ensureFrameDataPosition(PlaybackState &state) {
  if (!state.frame_position_dirty) return true;
  if (!state.recordingFile.seek(state.frame_data_offset)) {
    DEBUG_PRINTLN("[FSEQ] Failed to seek to frame data");
    clearPlaybackState(state);
    return false;
  }
  state.frame_position_dirty = false;
  return true;
}

// Skips the channels of the current frame that are not shown.
bool FSEQPlayer::seekToNextFrame(PlaybackState &state) {
  const uint32_t newOffset = state.frame_data_offset + state.file_header.channel_count;
  if (!state.recordingFile.seek(newOffset)) {
    DEBUG_PRINTLN("[FSEQ] Failed to skip remaining frame data");
    clearPlaybackState(state);
    return false;
  }
  return true;
}

// Sets the time at which state.frame, the next frame to render, is due.
void FSEQPlayer::scheduleNextFrame(PlaybackState &state) {
  const uint32_t step = state.file_header.step_time;
  if (step == 0) {
    state.next_time = 0;
    return;
  }

  state.next_time = state.playback_start_time + (state.frame * step);
}

void FSEQPlayer::resetTimingFromCurrentFrame(PlaybackState &state, uint32_t now) {
  const uint32_t step = state.file_header.step_time;
  if (step == 0) {
    state.playback_start_time = now;
    state.next_time = 0;
    return;
  }

  const uint32_t frameOffsetMs = state.frame * step;
  // Use wrap-safe unsigned timing so late-join can anchor to an elapsed time
  // that is already larger than the local millis() uptime.
  state.playback_start_time = now - frameOffsetMs;
  scheduleNextFrame(state);
}

void FSEQPlayer::alignFrameToLocalTime(PlaybackState &state, uint32_t now) {
  if (!isStatePlaying(state)) return;

  const uint32_t step = state.file_header.step_time;
  if (step == 0) return;
  if (state.file_header.frame_count == 0) return;

  // When we already advanced past the last frame, let stopBecauseAtTheEnd()
  // handle loop/stop logic instead of snapping back to the last frame again.
  if (state.frame >= state.file_header.frame_count) return;

  const uint32_t maxFrame = state.file_header.frame_count - 1U;
  uint32_t localFrame = (uint32_t)(now - state.playback_start_time) / step;
  if (localFrame > maxFrame) localFrame = maxFrame;

  if (localFrame != state.frame) {
    state.frame = localFrame;
    state.frame_data_offset =
        state.file_header.channel_data_offset +
        ((uint32_t)state.file_header.channel_count * state.frame);
    state.frame_position_dirty = true;
  }

  scheduleNextFrame(state);
}

void FSEQPlayer::processFrameDataForSegment(PlaybackState &state, Segment &segment) {
  const uint32_t packetLength = state.file_header.channel_count;
  const uint16_t segLen = segment.length();
  const uint16_t maxLeds = min((uint32_t)segLen, packetLength / 3U);
  const uint32_t bytesToRender = min(packetLength, (uint32_t)maxLeds * 3U);
  uint32_t bytesRemainingToRender = bytesToRender;
  uint16_t index = 0;

  while (bytesRemainingToRender > 0) {
    const uint16_t length =
        (uint16_t)min(bytesRemainingToRender, (uint32_t)FSEQ_SHARED_FRAME_BUFFER_SIZE);

    const size_t bytesRead =
        state.recordingFile.readBytes((char *)gFseqFrameBuffer, length);
    if (bytesRead != length) {
      DEBUG_PRINTF("[FSEQ] Short SD read in segment playback (%u/%u), stopping state\n",
                   (unsigned)bytesRead, (unsigned)length);
      clearPlaybackState(state);
      return;
    }

    bytesRemainingToRender -= length;

    for (uint16_t offset = 0; offset + 2 < length; offset += 3) {
      segment.setPixelColor(
          index,
          RGBW32(gFseqFrameBuffer[offset], gFseqFrameBuffer[offset + 1],
                 gFseqFrameBuffer[offset + 2], 0));
      if (++index >= maxLeds) break;
    }
  }

  for (uint16_t i = index; i < segLen; i++) {
    segment.setPixelColor(i, BLACK);
  }

  if (bytesToRender < packetLength && !seekToNextFrame(state)) return;

  state.frame_data_offset += state.file_header.channel_count;
}

static inline void refreshRealtimeLockIfNeeded(uint32_t now) {
  if (gLastRealtimeLockMs == 0 ||
      (uint32_t)(now - gLastRealtimeLockMs) >= FSEQ_REALTIME_LOCK_REFRESH_MS) {
    realtimeLock(3000, REALTIME_MODE_FSEQ);
    gLastRealtimeLockMs = now;
  }
}

void FSEQPlayer::processFrameDataRealtime(PlaybackState &state) {
  const uint32_t packetLength = state.file_header.channel_count;
  const uint16_t totalLen = strip.getLengthTotal();
  const uint16_t maxLeds = min((uint32_t)totalLen, packetLength / 3U);
  const uint32_t bytesToRender = min(packetLength, (uint32_t)maxLeds * 3U);
  uint32_t bytesRemainingToRender = bytesToRender;
  uint16_t index = 0;

  while (bytesRemainingToRender > 0) {
    const uint16_t length =
        (uint16_t)min(bytesRemainingToRender, (uint32_t)FSEQ_SHARED_FRAME_BUFFER_SIZE);

    const size_t bytesRead =
        state.recordingFile.readBytes((char *)gFseqFrameBuffer, length);
    if (bytesRead != length) {
      DEBUG_PRINTF("[FSEQ] Short SD read in realtime playback (%u/%u), stopping state\n",
                   (unsigned)bytesRead, (unsigned)length);
      clearPlaybackState(state);
      return;
    }

    bytesRemainingToRender -= length;

    for (uint16_t offset = 0; offset + 2 < length; offset += 3) {
      setRealtimePixel(index, gFseqFrameBuffer[offset],
                       gFseqFrameBuffer[offset + 1],
                       gFseqFrameBuffer[offset + 2], 0);
      if (++index >= maxLeds) break;
    }
  }

  if (index < totalLen) {
    for (uint16_t i = index; i < totalLen; i++) {
      setRealtimePixel(i, 0, 0, 0, 0);
    }
  }

  if (bytesToRender < packetLength && !seekToNextFrame(state)) return;

  refreshRealtimeLockIfNeeded(state.now);
  state.frame_data_offset += state.file_header.channel_count;
}

bool FSEQPlayer::stopBecauseAtTheEnd(PlaybackState &state) {
  if (state.frame >= state.file_header.frame_count) {
    if (state.recordingRepeats == RECORDING_REPEAT_LOOP) {
      state.frame = 0;
      state.frame_data_offset = state.file_header.channel_data_offset;
      state.frame_position_dirty = true;
      state.syncErrorFilteredMs = 0.0f;
      state.syncSlewMs = 0.0f;
      state.syncCarryMs = 0.0f;
      state.playback_start_time = millis();
      scheduleNextFrame(state);
      return false;
    }

    if (state.recordingRepeats > 0) {
      state.recordingRepeats--;
      state.frame = 0;
      state.frame_data_offset = state.file_header.channel_data_offset;
      state.frame_position_dirty = true;
      state.syncErrorFilteredMs = 0.0f;
      state.syncSlewMs = 0.0f;
      state.syncCarryMs = 0.0f;
      state.playback_start_time = millis();
      scheduleNextFrame(state);
      DEBUG_PRINTF("Repeat recording again for: %d\n", state.recordingRepeats);
      return false;
    }

    DEBUG_PRINTLN("Finished playing recording");
    clearPlaybackState(state);
    return true;
  }

  return false;
}


void FSEQPlayer::playNextRecordingFrameForSegment(PlaybackState &state, Segment &segment) {
  if (stopBecauseAtTheEnd(state)) return;
  if (!ensureFrameDataPosition(state)) return;

  processFrameDataForSegment(state, segment);
  if (!isStatePlaying(state)) return;

  state.frame++;
  scheduleNextFrame(state);
}

void FSEQPlayer::playNextRealtimeFrame(PlaybackState &state) {
  if (stopBecauseAtTheEnd(state)) return;
  if (!ensureFrameDataPosition(state)) return;

  processFrameDataRealtime(state);
  if (!isStatePlaying(state)) return;

  state.frame++;
  scheduleNextFrame(state);
}

// Reads the header and checks if the file can be played. Returns nullptr if so, otherwise the reason.
const char *FSEQPlayer::readHeader(File &file, FileHeader &header) {
  const uint32_t fileSize = file.size();

  for (int i = 0; i < 4; i++) header.identifier[i] = readUInt8(file);
  header.channel_data_offset = readUInt16(file);
  header.minor_version = readUInt8(file);
  header.major_version = readUInt8(file);
  header.header_length = readUInt16(file);
  header.channel_count = readUInt32(file);
  header.frame_count = readUInt32(file);
  header.step_time = readUInt8(file);
  header.flags = readUInt8(file);
  const uint8_t compression = readUInt8(file); // version 2 only: type in the lower 4 bits, 0 = none

  if (header.step_time < 1) header.step_time = FSEQ_DEFAULT_STEP_TIME;

  if (memcmp(header.identifier, "PSEQ", sizeof(header.identifier)) != 0) return "Not an FSEQ file";
  if (header.major_version >= 2 && (compression & 0x0F) != 0) return "Compressed, export it uncompressed";
  if (header.frame_count == 0 || header.channel_count == 0) return "Contains no frames";
  if (header.header_length > header.channel_data_offset) return "Damaged file header";

  const uint64_t requiredSize = (uint64_t)header.channel_data_offset +
                                (uint64_t)header.channel_count * (uint64_t)header.frame_count;
  if (requiredSize > fileSize) return "Incomplete, upload it again";
  return nullptr;
}

void FSEQPlayer::loadRecordingIntoState(PlaybackState &state, const char *filepath,
                                        float secondsElapsed, bool loop) {
  clearPlaybackState(state);

  DEBUG_PRINTF("FSEQ load animation: %s\n", filepath);
  if (fileOnSD(filepath)) {
    DEBUG_PRINTF("Read file from SD: %s\n", filepath);
    state.recordingFile = SD_ADAPTER.open(filepath, "rb");
  } else if (fileOnFS(filepath)) {
    DEBUG_PRINTF("Read file from FS: %s\n", filepath);
    state.recordingFile = WLED_FS.open(filepath, "rb");
  } else {
    DEBUG_PRINTF("File %s not found on SD or FS\n", filepath);
    return;
  }

  if (!state.recordingFile) {
    DEBUG_PRINTF("Failed to open %s\n", filepath);
    return;
  }

  state.currentFileName = String(filepath);
  if (state.currentFileName.startsWith("/")) {
    state.currentFileName = state.currentFileName.substring(1);
  }

  const char *error = readHeader(state.recordingFile, state.file_header);
  printHeaderInfo(state);
  if (error) {
    DEBUG_PRINTF("Cannot play FSEQ file %s: %s\n", filepath, error);
    clearPlaybackState(state);
    return;
  }
  openFiles[state.id] = hashFileName(filepath);

  state.recordingRepeats = loop ? RECORDING_REPEAT_LOOP : RECORDING_REPEAT_DEFAULT;

  secondsElapsed = max(0.0f, secondsElapsed);
  const float startMs = secondsElapsed * 1000.0f;
  const float stepMs = (float)state.file_header.step_time;

  state.frame = (uint32_t)(startMs / stepMs);
  if (state.frame >= state.file_header.frame_count) {
    state.frame = state.file_header.frame_count - 1U;
  }

  state.frame_data_offset =
      state.file_header.channel_data_offset +
      (state.file_header.channel_count * state.frame);
  state.frame_position_dirty = true;

  const uint32_t now = millis();
  const uint32_t startMsU32 = (uint32_t)startMs;
  // Wrap-safe anchor: allows joining an already-running sequence even when
  // local uptime is still smaller than the elapsed sequence time.
  state.playback_start_time = now - startMsU32;

  state.secondsElapsed = secondsElapsed;
  if (&state == &realtimeState) gLastRealtimeLockMs = 0;
  state.syncErrorFilteredMs = 0.0f;
  state.syncSlewMs = 0.0f;
  state.syncCarryMs = 0.0f;
  alignFrameToLocalTime(state, now);
  scheduleNextFrame(state);
}

void FSEQPlayer::clearPlaybackState(PlaybackState &state) {
  state.frame = 0;
  state.next_time = 0;
  state.playback_start_time = 0;
  state.now = 0;
  state.secondsElapsed = 0;
  state.recordingRepeats = RECORDING_REPEAT_DEFAULT;
  state.frame_data_offset = 0;
  state.frame_position_dirty = true;
  state.file_header = {};
  state.syncErrorFilteredMs = 0.0f;
  state.syncSlewMs = 0.0f;
  state.syncCarryMs = 0.0f;
  if (state.recordingFile) state.recordingFile.close();
  openFiles[state.id] = 0;
  if (&state == &realtimeState) gLastRealtimeLockMs = 0;
  state.currentFileName = "";
}

bool FSEQPlayer::isStatePlaying(const PlaybackState &state) {
  return state.recordingFile && state.file_header.frame_count > 0 &&
         state.frame <= state.file_header.frame_count;
}

void FSEQPlayer::setStateLooping(PlaybackState &state, bool loop) {
  state.recordingRepeats = loop ? RECORDING_REPEAT_LOOP : RECORDING_REPEAT_DEFAULT;
}

float FSEQPlayer::getElapsedSeconds(const PlaybackState &state) {
  if (!isStatePlaying(state)) return 0;

  const uint32_t step = state.file_header.step_time;
  if (step == 0) return 0;

  uint32_t now = millis();
  uint32_t elapsedMs = now - state.playback_start_time;

  const uint32_t maxMs = (state.file_header.frame_count - 1U) * step;
  if (elapsedMs > maxMs) elapsedMs = maxMs;
  return (float)elapsedMs / 1000.0f;
}

// Returns the playback state of a segment, or nullptr if the segment has none.
FSEQPlayer::PlaybackState *FSEQPlayer::getSegmentState(uint8_t segmentId) {
  return (segmentId < MAX_NUM_SEGMENTS) ? segmentStates[segmentId] : nullptr;
}

void FSEQPlayer::loadRecordingForSegment(uint8_t segmentId, const char *filepath,
                                         float secondsElapsed, bool loop) {
  if (segmentId >= MAX_NUM_SEGMENTS) return;

  if (!segmentStates[segmentId]) {
    void *mem = d_malloc(sizeof(PlaybackState));
    if (!mem) {
      DEBUG_PRINTLN("[FSEQ] Not enough memory for segment playback");
      errorFlag = ERR_LOW_MEM;
      return;
    }
    segmentStates[segmentId] = new (mem) PlaybackState();
    segmentStates[segmentId]->id = segmentId;
  }

  loadRecordingIntoState(*segmentStates[segmentId], filepath, secondsElapsed, loop);
  if (!isSegmentPlaying(segmentId)) clearSegmentPlayback(segmentId);
}

// Stops playback on a segment and frees its playback state.
void FSEQPlayer::clearSegmentPlayback(uint8_t segmentId) {
  PlaybackState *state = getSegmentState(segmentId);
  if (!state) return;
  segmentStates[segmentId] = nullptr;
  clearPlaybackState(*state);
  state->~PlaybackState();
  d_free(state);
}

void FSEQPlayer::setSegmentLooping(uint8_t segmentId, bool loop) {
  PlaybackState *state = getSegmentState(segmentId);
  if (state) setStateLooping(*state, loop);
}

bool FSEQPlayer::isSegmentPlaying(uint8_t segmentId) {
  const PlaybackState *state = getSegmentState(segmentId);
  return state && isStatePlaying(*state);
}

// Playback position within the current loop.
float FSEQPlayer::getSegmentElapsedSeconds(uint8_t segmentId) {
  const PlaybackState *state = getSegmentState(segmentId);
  return state ? getElapsedSeconds(*state) : 0.0f;
}

bool FSEQPlayer::isAnySegmentPlaying() {
  for (uint8_t i = 0; i < MAX_NUM_SEGMENTS; i++) {
    if (isSegmentPlaying(i)) return true;
  }
  return false;
}

bool FSEQPlayer::isAnyPlaybackActive() {
  return isStatePlaying(realtimeState) || isAnySegmentPlaying();
}

// True once the current frame was shown for its full time, or if the position was changed.
bool FSEQPlayer::isFrameDue(const PlaybackState &state) {
  return state.frame_position_dirty || state.next_time == 0 ||
         (int32_t)(state.now - state.next_time) >= 0;
}

void FSEQPlayer::renderSegmentFrame(uint8_t segmentId, Segment &segment) {
  PlaybackState *segmentState = getSegmentState(segmentId);
  if (!segmentState) return;
  PlaybackState &state = *segmentState;
  state.now = millis();
  if (!isStatePlaying(state) || !isFrameDue(state)) return;
  if (stopBecauseAtTheEnd(state)) return;

  alignFrameToLocalTime(state, state.now);
  playNextRecordingFrameForSegment(state, segment);
}

void FSEQPlayer::loadRecording(const char *filepath, float secondsElapsed, bool loop) {
  loadRecordingIntoState(realtimeState, filepath, secondsElapsed, loop);
}

void FSEQPlayer::clearLastPlayback() { clearPlaybackState(realtimeState); }

bool FSEQPlayer::isPlaying() { return isStatePlaying(realtimeState); }

bool FSEQPlayer::isFileInUse(const String &path) {
  const uint32_t hash = hashFileName(path.c_str());
  for (const volatile uint32_t &openFile : openFiles) {
    if (openFile == hash) return true;
  }
  return false;
}

void FSEQPlayer::setLooping(bool loop) { setStateLooping(realtimeState, loop); }

String FSEQPlayer::getFileName() { return realtimeState.currentFileName; }

float FSEQPlayer::getElapsedSeconds() { return getElapsedSeconds(realtimeState); }

void FSEQPlayer::renderRealtimeFrame() {
  PlaybackState &state = realtimeState;
  state.now = millis();
  if (!isStatePlaying(state) || !isFrameDue(state)) return;
  if (stopBecauseAtTheEnd(state)) return;

  alignFrameToLocalTime(state, state.now);
  playNextRealtimeFrame(state);
  if (!useMainSegmentOnly) strip.show();
  else strip.trigger();
}

void FSEQPlayer::syncPlayback(float secondsElapsed) {
  PlaybackState &state = realtimeState;

  if (!isStatePlaying(state)) {
    DEBUG_PRINTLN("[FSEQ] Sync: Playback not active, cannot sync.");
    return;
  }

  if (state.file_header.step_time == 0 || state.file_header.frame_count == 0) {
    DEBUG_PRINTLN("[FSEQ] Sync: Invalid timing info.");
    return;
  }

  const float stepMs = (float)state.file_header.step_time;
  const uint32_t now = millis();

  float targetMs = secondsElapsed * 1000.0f;
  const float maxMs = (float)(state.file_header.frame_count - 1U) * stepMs;
  targetMs = constrain(targetMs, 0.0f, maxMs);
  state.secondsElapsed = targetMs / 1000.0f;

  bool timingAdjusted = false;
  if (state.playback_start_time == 0 && (state.frame != 0 || state.secondsElapsed > 0.0f)) {
    const uint32_t targetMsU32 = (uint32_t)targetMs;
    state.playback_start_time = now - targetMsU32;
    timingAdjusted = true;
  }

  const float localMs = (float)(uint32_t)(now - state.playback_start_time);
  const float errorMs = targetMs - localMs;  // >0 = wir sind hinten

  if (fabsf(errorMs) >= 150.0f) {
    uint32_t targetFrame = (uint32_t)(targetMs / stepMs);
    if (targetFrame >= state.file_header.frame_count) {
      targetFrame = state.file_header.frame_count - 1U;
    }

    state.frame = targetFrame;
    state.frame_data_offset =
        state.file_header.channel_data_offset +
        ((uint32_t)state.file_header.channel_count * state.frame);
    state.frame_position_dirty = true;

    const uint32_t targetMsU32 = (uint32_t)targetMs;
    state.playback_start_time = now - targetMsU32;
    state.syncErrorFilteredMs = 0.0f;
    state.syncSlewMs = 0.0f;
    state.syncCarryMs = 0.0f;
    scheduleNextFrame(state);

    DEBUG_PRINTF("[FSEQ] HARD Sync -> frame=%lu err=%.2fms\n",
                 (unsigned long)targetFrame, errorMs);
    return;
  }

  if (fabsf(errorMs) < 1.0f) {
    state.syncErrorFilteredMs *= 0.92f;
    state.syncSlewMs *= 0.85f;
    return;
  }

  state.syncErrorFilteredMs =
      state.syncErrorFilteredMs * 0.92f + errorMs * 0.08f;

  float desiredSlewMs = state.syncErrorFilteredMs * 0.02f;
  desiredSlewMs = constrain(desiredSlewMs, -0.75f, 0.75f);

  state.syncSlewMs = state.syncSlewMs * 0.85f + desiredSlewMs * 0.15f;
  state.syncCarryMs += state.syncSlewMs;

  int32_t adjustMs = 0;
  if (state.syncCarryMs >= 1.0f) {
    adjustMs = (int32_t)floorf(state.syncCarryMs);
  } else if (state.syncCarryMs <= -1.0f) {
    adjustMs = (int32_t)ceilf(state.syncCarryMs);
  }
  state.syncCarryMs -= (float)adjustMs;

  if (adjustMs != 0) {
    state.playback_start_time = (uint32_t)(state.playback_start_time - adjustMs);
    timingAdjusted = true;
  }

  if (timingAdjusted) {
    alignFrameToLocalTime(state, now);
  }

  if ((uint32_t)(now - gLastSoftSyncDebugMs) >= FSEQ_SYNC_DEBUG_INTERVAL_MS) {
    gLastSoftSyncDebugMs = now;
    DEBUG_PRINTF("[FSEQ] Soft Sync err=%.2fms filt=%.2fms slew=%.3fms adj=%ldms\n",
                 errorMs,
                 state.syncErrorFilteredMs,
                 state.syncSlewMs,
                 (long)adjustMs);
  }
}

