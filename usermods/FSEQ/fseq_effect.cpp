#include "wled.h"
#include "fseq_effect.h"
#include "fseq_player.h"

bool FPP_sendEffectSyncMessage(uint8_t action, const String &fileName,
                               uint32_t currentFrame, float secondsElapsed,
                               bool sendMulticast, bool sendBroadcast);

const char _data_FX_MODE_FSEQ_PLAYER[] PROGMEM =
    "FSEQ Player@,,,,Index,Loop,Send Sync Multicast,Send Sync Broadcast;;;c3=0,o1=1,o2=0,o3=0";

namespace {
constexpr uint32_t FSEQ_EFFECT_SYNC_INTERVAL_MS = 500;
constexpr uint32_t FSEQ_LOAD_RETRY_INTERVAL_MS = 2000;
constexpr uint32_t FSEQ_UNUSED_CHECK_INTERVAL_MS = 500;
constexpr uint32_t FSEQ_UNUSED_TIMEOUT_MS = 2000; // longer than the gap between two effect calls, also during transitions

struct EffectState {
  String lastFileName;
  uint32_t lastRunMs = 0;
  uint32_t lastLoadMs = 0;
  uint32_t lastSyncMs = 0;
  float lastSyncSeconds = 0.0f;
  bool loadFailed = false;
  bool wasPlaying = false;
  bool wasSyncing = false;
  bool lastSendMulticast = false;
  bool lastSendBroadcast = false;
};

// Allocated when the effect first runs on a segment, see FSEQ_releaseUnusedSegments().
EffectState *effectStates[MAX_NUM_SEGMENTS] = {};

// Returns the state of a segment, or nullptr if there was not enough memory.
EffectState *acquireEffectState(uint8_t segId) {
  if (segId >= MAX_NUM_SEGMENTS) return nullptr;
  if (!effectStates[segId]) {
    void *mem = d_malloc(sizeof(EffectState));
    if (mem) effectStates[segId] = new (mem) EffectState();
  }
  return effectStates[segId];
}

// Marks the segment as not playing.
void resetPlaybackTiming(EffectState &state) {
  state.wasPlaying = false;
  state.lastSyncMs = 0;
  state.lastSyncSeconds = 0.0f;
}

// Tells sync receivers to stop, if this segment was sending sync packets.
void stopSyncIfNeeded(EffectState &state, const String &fileName = String()) {
  if (!state.wasSyncing) return;

  FPP_sendEffectSyncMessage(1, fileName, 0, 0.0f, state.lastSendMulticast, state.lastSendBroadcast);
  resetPlaybackTiming(state);
  state.wasSyncing = false;
  state.lastSendMulticast = false;
  state.lastSendBroadcast = false;
}
}  // namespace

// Frees playback and effect state of segments that were removed or switched to another effect.
// Without this their files stay open, and .xlz archives are not unpacked because playback seems active.
void FSEQ_releaseUnusedSegments(uint8_t fseqEffectId) {
  static uint32_t lastCheckMs = 0;
  const uint32_t now = millis();
  if (now - lastCheckMs < FSEQ_UNUSED_CHECK_INTERVAL_MS) return;
  lastCheckMs = now;

  for (uint8_t segId = 0; segId < MAX_NUM_SEGMENTS; segId++) {
    EffectState *state = effectStates[segId];
    if (!state) continue;

    if (segId < strip.getSegmentsNum()) {
      const Segment &segment = strip.getSegment(segId);
      if (segment.isActive() && segment.mode == fseqEffectId) continue; // may be paused, frozen or overridden by FPP
    }
    if (now - state->lastRunMs < FSEQ_UNUSED_TIMEOUT_MS) continue; // still visible in a transition

    stopSyncIfNeeded(*state, state->lastFileName);
    FSEQPlayer::clearSegmentPlayback(segId);
    effectStates[segId] = nullptr;
    state->~EffectState();
    d_free(state);
  }
}

void mode_fseq_player() {
  const uint8_t segId = strip.getCurrSegmentId();
  EffectState *effectState = acquireEffectState(segId);
  if (!effectState) {
    errorFlag = ERR_LOW_MEM;
    SEGMENT.fill(BLACK);
    return;
  }
  EffectState &state = *effectState;
  const uint32_t now = millis();
  state.lastRunMs = now;

  // While FPP is active, local segmented playback must stay out of the way.
  if (FSEQ_isFppOverrideActive()) {
    stopSyncIfNeeded(state);
    resetPlaybackTiming(state);
    SEGMENT.fill(BLACK);
    return;
  }

  const uint16_t fileCount = FSEQ_getFileIndexCount();
  const uint8_t selectedIndex = SEGMENT.custom3;
  const bool loop = SEGMENT.check1;
  const bool sendSyncMulticast = SEGMENT.check2;
  const bool sendSyncBroadcast = SEGMENT.check3;
  const bool sendSyncEnabled = sendSyncMulticast || sendSyncBroadcast;

  String currentFileName;
  const bool hasValidFile =
      (fileCount > 0) &&
      (selectedIndex < fileCount) &&
      FSEQ_getFileNameByIndex(selectedIndex, currentFileName) &&
      currentFileName.length() > 0;

  if (!hasValidFile) {
    FSEQPlayer::clearSegmentPlayback(segId);
    stopSyncIfNeeded(state, currentFileName);
    resetPlaybackTiming(state);
    SEGMENT.fill(BLACK);
    state.lastFileName = String();
    state.loadFailed = false;
    return;
  }

  const bool fileChanged = !state.lastFileName.equals(currentFileName);

  const bool retryLoad = state.loadFailed && (now - state.lastLoadMs >= FSEQ_LOAD_RETRY_INTERVAL_MS);

  if (fileChanged || retryLoad) {
    char path[256];
    currentFileName.toCharArray(path, sizeof(path));
    FSEQPlayer::loadRecordingForSegment(segId, path, 0.0f, loop);
    // only failed loads are repeated, a sequence that has played to its end is not started again
    state.loadFailed = !FSEQPlayer::isSegmentPlaying(segId);
    state.lastLoadMs = now;
    state.lastSyncMs = 0;
  }

  state.lastFileName = currentFileName;

  FSEQPlayer::setSegmentLooping(segId, loop);

  if (!FSEQPlayer::isSegmentPlaying(segId)) {
    stopSyncIfNeeded(state, currentFileName);
    resetPlaybackTiming(state);
    SEGMENT.fill(BLACK);
    return;
  }

  if (!sendSyncEnabled) {
    stopSyncIfNeeded(state, currentFileName);
  } else {
    const float secondsElapsed = FSEQPlayer::getSegmentElapsedSeconds(segId);
    const bool loopRestarted = secondsElapsed < state.lastSyncSeconds;
    const bool transportChanged = (state.lastSendMulticast != sendSyncMulticast) ||
                                  (state.lastSendBroadcast != sendSyncBroadcast);
    const bool needsStart = fileChanged || !state.wasPlaying || !state.wasSyncing || transportChanged || loopRestarted;

    if (needsStart) {
      if (state.wasSyncing && transportChanged) {
        FPP_sendEffectSyncMessage(1, currentFileName, 0, 0.0f,
                                  state.lastSendMulticast, state.lastSendBroadcast);
      }
      FPP_sendEffectSyncMessage(0, currentFileName, 0, secondsElapsed,
                                sendSyncMulticast, sendSyncBroadcast);
      state.lastSyncMs = now;
      state.wasSyncing = true;
    } else if ((now - state.lastSyncMs) >= FSEQ_EFFECT_SYNC_INTERVAL_MS) {
      FPP_sendEffectSyncMessage(2, currentFileName, 0, secondsElapsed,
                                sendSyncMulticast, sendSyncBroadcast);
      state.lastSyncMs = now;
    }

    state.lastSyncSeconds = secondsElapsed;
    state.lastSendMulticast = sendSyncMulticast;
    state.lastSendBroadcast = sendSyncBroadcast;
  }

  state.wasPlaying = true;
  FSEQPlayer::renderSegmentFrame(segId, SEGMENT);
}
