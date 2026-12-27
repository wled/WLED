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

struct EffectState {
  String lastFileName;
  uint32_t syncStartMs = 0;
  uint32_t lastSyncMs = 0;
  bool wasPlaying = false;
  bool wasSyncing = false;
  bool lastSendMulticast = false;
  bool lastSendBroadcast = false;
};

// Allocated when the effect first runs on a segment, then kept until reboot.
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
  state.syncStartMs = 0;
  state.lastSyncMs = 0;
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

void mode_fseq_player() {
  const uint8_t segId = strip.getCurrSegmentId();
  EffectState *effectState = acquireEffectState(segId);
  if (!effectState) {
    errorFlag = ERR_LOW_MEM;
    SEGMENT.fill(BLACK);
    return;
  }
  EffectState &state = *effectState;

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
    return;
  }

  const bool fileChanged = !state.lastFileName.equals(currentFileName);

  if (fileChanged) {
    char path[256];
    currentFileName.toCharArray(path, sizeof(path));
    FSEQPlayer::loadRecordingForSegment(segId, path, 0.0f, loop);
    state.syncStartMs = millis();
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

  const uint32_t now = millis();
  if (!state.wasPlaying || state.syncStartMs == 0) {
    state.syncStartMs = now;
  }

  if (!sendSyncEnabled) {
    stopSyncIfNeeded(state, currentFileName);
  } else {
    const float secondsElapsed = (float)(now - state.syncStartMs) / 1000.0f;
    const bool transportChanged = (state.lastSendMulticast != sendSyncMulticast) ||
                                  (state.lastSendBroadcast != sendSyncBroadcast);
    const bool needsStart = fileChanged || !state.wasPlaying || !state.wasSyncing || transportChanged;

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

    state.lastSendMulticast = sendSyncMulticast;
    state.lastSendBroadcast = sendSyncBroadcast;
  }

  state.wasPlaying = true;
  FSEQPlayer::renderSegmentFrame(segId, SEGMENT);
}
