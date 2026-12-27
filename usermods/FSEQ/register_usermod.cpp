#include "usermod_fpp.h"
#include "usermod_fseq.h"
#include "wled.h"

UsermodFseq usermodFseq;
REGISTER_USERMOD(usermodFseq);

UsermodFPP usermodFpp;
REGISTER_USERMOD(usermodFpp);

// Called by the FSEQ Player effect to control other players in the network.
bool FPP_sendEffectSyncMessage(uint8_t action, const String &fileName,
                               uint32_t currentFrame, float secondsElapsed,
                               bool sendMulticast, bool sendBroadcast) {
  UsermodFPP *instance = FPP_usermodInstance();
  return instance ? instance->sendSyncMessage(action, fileName, currentFrame,
                                              secondsElapsed, sendMulticast,
                                              sendBroadcast)
                  : false;
}
