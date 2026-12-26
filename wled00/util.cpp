#include "wled.h"
#include "fcn_declare.h"
#include "const.h"
#include "src/dependencies/fastled_slim/fastled_slim.h"
#ifdef ESP8266
#include "user_interface.h" // for bootloop detection
#include <Hash.h>            // for SHA1 on ESP8266
#else
#include <Update.h>
// for rtc_get_reset_reason()
#include "rom/rtc.h"
#if CONFIG_IDF_TARGET_ESP32P4
  #define RTCWDT_BROWN_OUT_RESET RESET_REASON::BROWN_OUT_RESET    // P4 has BROWN_OUT_RESET instead of RTCWDT_BROWN_OUT_RESET
#endif
// for bootloop detection
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 5, 0)
  #include "esp_rtc_time.h"
#else
  #include "esp32/rtc.h"
#endif
#include "mbedtls/sha1.h"   // for SHA1 on ESP32
#include "esp_efuse.h"
#include "esp_chip_info.h"
#include "SHA1Builder.h"
#include <esp_mac.h>
#endif

// helper to remove leading and trailing spaces (in-place - do not use with PROGMEM or F() strings)
void trimString(char* inOut) {
  if ((nullptr == inOut) || (inOut[0] == '\0')) return; // empty string, nothing to do
  size_t sLen = strlen(inOut);
  // delete trailing spaces
  while ((sLen > 0) && inOut[sLen - 1] == ' ') {
    inOut[sLen - 1] = '\0'; // deletes last char
    sLen--;
  }
  // delete leading spaces
  while (((sLen > 0) && inOut[0] == ' ')) {
    (void)memmove(inOut, inOut + 1, sLen); // shifts string left by one
    sLen--;
  }
}

// helper to escape a HTML String - same escaping rules as esc() in common.js
String htmlEscape(const String& input) {
  if (strpbrk(input.c_str(), "&<>\"'") == nullptr) return input; // no escaping needed - return unmodified input

  String escaped;
  size_t inputLen = input.length();
  escaped.reserve(inputLen + 16); // normally only very few chars need escaping
  for (size_t i = 0; i < inputLen; i++) {
    switch (input[i]) {
      case '&':  escaped += "&amp;";  break;
      case '<':  escaped += "&lt;";   break;
      case '>':  escaped += "&gt;";   break;
      case '"':  escaped += "&quot;"; break;
      case '\'': escaped += "&#39;";  break;
      default:   escaped += input[i]; break;
    }
  }
  return escaped;
}

//helper to get int value at a position in string
int getNumVal(const String &req, uint16_t pos)
{
  return req.substring(pos+3).toInt();
}

// parse up to maxLen bytes from a hex string (pairs of hex digits), invalid digits read as 0
uint8_t parseHexBytes(const char* hex, uint8_t* out, uint8_t maxLen) {
  uint8_t len = 0;
  if (hex) for (; len < maxLen && hex[0] && hex[1]; hex += 2) out[len++] = (hex2int(hex[0]) << 4) | hex2int(hex[1]);
  return len;
}

// write len bytes as lowercase hex string into out
void formatHexBytes(const uint8_t* data, uint8_t len, char* out) {
  out[0] = '\0';
  for (unsigned i = 0; i < len; i++) sprintf_P(out + 2*i, "%02x", data[i]);
}

//helper to get int value with in/decrementing support via ~ syntax
void parseNumber(const char* str, byte &val, byte minv, byte maxv)
{
  if (str == nullptr || str[0] == '\0') return;
  if (str[0] == 'r') {val = hw_random8(minv,maxv?maxv:255); return;} // maxv for random cannot be 0
  bool wrap = false;
  if (str[0] == 'w' && strlen(str) > 1) {str++; wrap = true;}
  if (str[0] == '~') {
    int out = atoi(str +1);
    if (out == 0) {
      if (str[1] == '0') return;
      if (str[1] == '-') {
        val = (int)(val -1) < (int)minv ? maxv : min((int)maxv,(val -1)); //-1, wrap around
      } else {
        val = (int)(val +1) > (int)maxv ? minv : max((int)minv,(val +1)); //+1, wrap around
      }
    } else {
      if (wrap && val == maxv && out > 0) out = minv;
      else if (wrap && val == minv && out < 0) out = maxv;
      else {
        out += val;
        if (out > maxv) out = maxv;
        if (out < minv) out = minv;
      }
      val = out;
    }
    return;
  } else if (minv == maxv && minv == 0) { // limits "unset" i.e. both 0
    byte p1 = atoi(str);
    const char* str2 = strchr(str,'~'); // min/max range (for preset cycle, e.g. "1~5~")
    if (str2) {
      byte p2 = atoi(++str2);           // skip ~
      if (p2 > 0) {
        while (isdigit(*(++str2)));     // skip digits
        parseNumber(str2, val, p1, p2);
        return;
      }
    }
  }
  val = atoi(str);
}

// applies a number, "r" or a step ("~", "~-", "[w]~[-]N") to an effect, choosing from first..last; same syntax as parseNumber()
static void parseEffect(const char* str, wled::EffectRef &effect, wled::EffectRef first, wled::EffectRef last)
{
  if (str == nullptr || str[0] == '\0') return;
  if (str[0] == 'r') { if (first <= last) effect = first + hw_random16(last - first + 1); return; }
  bool wrap = false;
  if (str[0] == 'w' && str[1] != '\0') { str++; wrap = true; }
  if (str[0] != '~') { effect = atoi(str); return; }
  int steps = atoi(str + 1);
  if (steps == 0) {
    if (str[1] == '0') return;
    if (str[1] == '-') effect = (effect <= first) ? last  : std::min(last,  effect - 1); // previous, wrap around
    else               effect = (effect >= last)  ? first : std::max(first, effect + 1); // next, wrap around
  }
  else if (wrap && effect == last  && steps > 0) effect = first;
  else if (wrap && effect == first && steps < 0) effect = last;
  else if (steps > last - effect)  effect = last;  // stop at the ends
  else if (steps < first - effect) effect = first;
  else effect += steps;
}

//getVal supports inc/decrementing and random ("X~Y(r|~[w][-][Z])" form)
bool getVal(JsonVariant elem, byte &val, byte vmin, byte vmax) {
  if (elem.is<int>()) {
		if (elem < 0) return false; //ignore e.g. {"ps":-1}
    val = elem;
    return true;
  } else if (elem.is<const char*>()) {
    const char* str = elem;
    size_t len = strnlen(str, 14);
    if (len == 0 || len > 12) return false;
    // fix for #3605 & #4346
    // ignore vmin and vmax and use as specified in API
    if (len > 3 && (strchr(str,'r') || strchr(str,'~') != strrchr(str,'~'))) vmax = vmin = 0; // we have "X~Y(r|~[w][-][Z])" form
    // end fix
    parseNumber(str, val, vmin, vmax);
    return true;
  }
  return false; //key does not exist
}

// getVal() for an effect; also confines "r" and steps to a range of indices ("X~Y" prefix), false if it has no effects
bool getVal(JsonVariant elem, wled::EffectRef &effect) {
  if (elem.is<int>()) {
    int index = elem.as<int>();
    if (index < 0) return false; //ignore e.g. {"fx":-1}
    effect = index;
    return true;
  }
  const char* str = elem.as<const char*>();
  size_t len = str ? strnlen(str, 14) : 0;
  if (len == 0 || len > 12) return false;
  wled::EffectRef first, last = first - 1; // all effects: from Solid to the last one (wraps around)
  char* rest;
  int from = strtol(str, &rest, 10);
  if (rest != str && rest[0] == '~' && isdigit(rest[1])) {
    int to = strtol(rest + 1, &rest, 10);
    if (to > 0 && rest[0] != '\0') {
      // narrow the range to indices in use
      from = std::max(from, 0);
      to = std::min(to, wled::Effects::getHighestIndex());
      while (from <= to && !wled::Effects::at(from)) from++;
      while (from <= to && !wled::Effects::at(to)) to--;
      if (from > to) return false; // no effects in the range
      first = from;
      last = to;
      str = rest;
    }
  }
  parseEffect(str, effect, first, last);
  return true;
}

static constexpr size_t MAX_EFFECT_LIST = 64; // names in "in"; every name is compared with all others

// Goes through the effects named in list, skipping repeated and unknown names. Returns the one at position (nullptr if
// there are fewer), and gives the position of current in the list (-1 if it is not in there) and the number of effects.
static const wled::Effect* scanEffectList(JsonArrayConst list, int position, wled::EffectRef current, int &currentPosition, int &count) {
  const wled::Effect* result = nullptr;
  int total = 0, found = -1;
  for (auto item = list.begin(); item != list.end(); ++item) {
    const char* name = item->as<const char*>();
    if (!name) continue;
    bool repeated = false;
    for (auto earlier = list.begin(); earlier != item && !repeated; ++earlier) {
      const char* earlierName = earlier->as<const char*>();
      repeated = earlierName && strcmp(earlierName, name) == 0;
    }
    const wled::Effect* effect = repeated ? nullptr : wled::Effects::find(name);
    if (!effect) continue;
    if (effect == current) found = total;
    if (total == position) result = effect;
    total++;
  }
  currentPosition = found;
  count = total;
  return result;
}

// Applies an "ef" value to effect; false if it is missing or malformed (no change)
//   "name"         that effect, or Solid if there is none with this name
//   {"step":n}     n effects forward (backward if negative), wrapping around, or stopping at the ends with "wrap":false
//   {"random":true}
// Objects can be limited to a range in index order ("from":"name", "to":"name", either may be missing; no change if
// "from" is after "to") or to a list ("in":["name",...], at most MAX_EFFECT_LIST, in this order; repeated and unknown names are skipped).
// Stepping from an effect outside the limits starts at the near end. An unknown name in the range, or a list without
// known names, selects Solid.
static bool parseEf(JsonVariantConst elem, wled::EffectRef &effect) {
  if (const char* name = elem.as<const char*>()) {
    if (name[0] == '\0') return false;
    effect = wled::Effects::find(name);
    return true;
  }
  JsonObjectConst change = elem.as<JsonObjectConst>();
  const bool random = change["random"] | false;
  const int steps = change["step"] | 0;
  const bool wrap = change["wrap"] | true;
  if (random == (steps != 0)) return false; // needs exactly one of them (also if this is not an object)

  // the effects to choose from: a list, or first..last
  JsonVariantConst list = change["in"], from = change["from"], to = change["to"];
  wled::EffectRef first, last = first - 1; // all effects: from Solid to the last one (wraps around)
  int count, position = -1; // position of the current effect, -1 if it is not one of them
  if (!list.isNull()) {
    if (!list.is<JsonArrayConst>() || !from.isNull() || !to.isNull()) return false;
    if (list.size() > MAX_EFFECT_LIST) return false;
    scanEffectList(list, -1, effect, position, count);
    if (count == 0) { effect = wled::EffectRef(); return true; }
  } else {
    const char *fromName = from.as<const char*>(), *toName = to.as<const char*>();
    if ((!fromName && !from.isNull()) || (!toName && !to.isNull())) return false; // not a name
    const wled::Effect* fromEffect = fromName ? wled::Effects::find(fromName) : first.get();
    const wled::Effect* toEffect = toName ? wled::Effects::find(toName) : last.get();
    if (!fromEffect || !toEffect) { effect = wled::EffectRef(); return true; }
    first = fromEffect;
    last = toEffect;
    count = last - first + 1;
    if (count <= 0) return false;
    if (effect >= first && effect <= last) position = effect - first;
  }

  if (random)            position = hw_random16(count);
  else if (position < 0) position = steps > 0 ? 0 : count - 1; // from outside: start at the near end
  else if (wrap)         position = (position + steps % count + count) % count;
  else position = constrain(position + constrain(steps, -count, count), 0, count - 1);
  effect = list.isNull() ? first + position : wled::EffectRef(scanEffectList(list, position, effect, position, count));
  return true;
}

// Applies "ef" and/or "fx" to effect; false if neither selects one. If both are present:
// - If there is no effect with the name in "ef", a core effect with exactly the index in "fx" is used (it was renamed), else Solid.
// - Saved state (preferEf) uses "ef", because "fx" may come from another build.
// - Otherwise the one that changes the effect is used, "ef" first: a client may change "fx" and send back the "ef" it received.
//   This depends on the current effect, so clients should not send different effects in "ef" and "fx" to several segments.
bool getEffect(JsonVariant ef, JsonVariant fx, wled::EffectRef &effect, bool preferEf) {
  wled::EffectRef efEffect = effect, fxEffect = effect;
  const bool hasEf = parseEf(ef, efEffect);
  const bool hasFx = getVal(fx, fxEffect);
  if (!hasEf && !hasFx) return false;
  bool useFx = !hasEf;
  if (hasEf && hasFx) {
    const char* name = ef.as<const char*>();
    if (name && !wled::Effects::find(name)) {
      const int index = fx | -1;
      useFx = index < wled::EFFECT_INDEX_NONE && fxEffect == index;
    } else {
      useFx = !preferEf && efEffect == effect;
    }
  }
  effect = useFx ? fxEffect : efEffect;
  return true;
}


bool getBoolVal(const JsonVariant &elem, bool dflt) {
  if (elem.is<const char*>() && elem.as<const char*>()[0] == 't') {
    return !dflt;
  } else {
    return elem | dflt;
  }
}


bool updateVal(const char* req, const char* key, byte &val, byte minv, byte maxv)
{
  const char *v = strstr(req, key);
  if (v) v += strlen(key);
  else return false;
  parseNumber(v, val, minv, maxv);
  return true;
}

// updateVal() for an effect
bool updateVal(const char* req, const char* key, wled::EffectRef &effect)
{
  const char *v = strstr(req, key);
  if (!v) return false;
  parseEffect(v + strlen(key), effect, wled::EffectRef(), wled::EffectRef() - 1); // all effects: from Solid to the last one (wraps around)
  return true;
}

static size_t printSetFormInput(Print& settingsScript, const char* key, const char* selector, int value) {
  return settingsScript.printf_P("d.Sf.%s.%s=%d;", key, selector, value);
}

size_t printSetFormCheckbox(Print& settingsScript, const char* key, int val) {
  return printSetFormInput(settingsScript, key, "checked", val);
}
size_t printSetFormValue(Print& settingsScript, const char* key, int val) {
  return printSetFormInput(settingsScript, key, "value", val);
}
size_t printSetFormIndex(Print& settingsScript, const char* key, int index) {
  return printSetFormInput(settingsScript, key, "selectedIndex", index);
}

// AI: below section was generated by an AI
// prints the contents of a double-quoted JS/JSON string literal: escapes quote, backslash, '<' (no "</script>") and control characters
size_t printEscapedString(Print& out, const char* str) {
  if (!str) return 0;
  size_t n = 0;
  for (const char *p = str; *p; p++) {
    char c = *p;
    if (c == '"' || c == '\\') { n += out.write('\\'); n += out.write(c); }
    else if ((unsigned char)c < 0x20 || c == '<') n += out.printf_P("\\u%04x", (unsigned char)c);
    else n += out.write(c);
  }
  return n;
}

size_t printSetFormValue(Print& settingsScript, const char* key, const char* val) {
  size_t n = settingsScript.printf_P("d.Sf.%s.value=\"", key);
  n += printEscapedString(settingsScript, val);
  return n + settingsScript.print("\";");
}
// AI: end

size_t printSetClassElementHTML(Print& settingsScript, const char* key, const int index, const char* val) {
  return settingsScript.printf_P("d.getElementsByClassName(\"%s\")[%d].innerHTML=\"%s\";", key, index, val);
}


// in-place hostname sanitizer, extracted from prepareHostname()
static void sanitizeHostname(char* hostname, size_t maxLen) {
  if (hostname == nullptr || maxLen < 1 || strlen(hostname) < 1) return;

  char *pC = hostname;
  unsigned pos = 0;
  while (*pC && pos < maxLen) {
    char c = *pC;
    if (isalnum((unsigned char)c)) {
      hostname[pos++] = c;
    } else if (c == ' ' || c == '_' || c == '-' || c == '+' || c == '!' || c == '?' || c == '*') { // convert certain characters to hyphens
      if (pos > 0 && hostname[pos -1] != '-') hostname[pos++] = '-'; // keep single non-leading hyphens only
    }
    // else: drop any character not valid in a DNS hostname label
    pC++;
  }
  // Hostname must not end with a hyphen.
  while (pos > 0 && hostname[pos -1] == '-') pos--;
  hostname[min(pos, maxLen-1)] = '\0'; // terminate string
}

/*
 * Stores sanitized hostname into buffer provided by caller
 *   maxLen = hostname buffer size including \0
 *   preferMDNSname -> use mDNS name if set, otherwise fall back to WLED "server description" name (legacy behaviour)
 */
void getWLEDhostname(char* hostname, size_t maxLen, bool preferMDNS) {
  if (maxLen <= 6) { strlcpy(hostname, "wled", maxLen); return; } // buffer too small (should not happen)
  if (preferMDNS && (strlen(cmDNS) > 0) && (strcmp_P(cmDNS, DEFAULT_MDNS_NAME) != 0)) {     // avoid "x" = not set (use wled-MAC)
    strlcpy(hostname, cmDNS, maxLen);
    sanitizeHostname(hostname, maxLen);  // sanitize cmDNS name
    if (strlen(hostname) < 1) {          // if result is empty -> fall back to wled-MAC
      snprintf_P(hostname, maxLen, "wled-%*s", 6, escapedMac.c_str() + 6);
      hostname[maxLen -1] = '\0';        // ensure string termination
    }
  } else {
    prepareHostname(hostname, maxLen); // use legacy hostname based on "server description" - already sanitized
  }
  DEBUG_PRINTF_P("getWLEDHostname: '%s'\n", hostname);
}

/* Legacy hostname construction:
 *   Start with "wled-" + serverDescription as suffix.
 *   Sanitize only the suffix (always keep wled- prefix intact).
 *   If the sanitized suffix ends up empty, fall back to wled-<mac>.
 */
void prepareHostname(char* hostname, size_t maxLen)
{
  if (maxLen <= 6) { strlcpy(hostname, "wled", maxLen); return; } // buffer too small (should not happen)
  if (strncasecmp(serverDescription, "wled", 4) == 0)     // avoid wled-WLED-... as a hostname
    strlcpy(hostname, serverDescription, maxLen);
  else
    snprintf_P(hostname, maxLen, "wled-%s", serverDescription);
  hostname[maxLen -1] = '\0';                             // ensure string termination

  size_t sanOffset = hostname[4] != '-' ? 4 : 5;            // ensure that "WLED foo" and "WLED!foo" get sanitized
  sanitizeHostname(hostname+sanOffset, maxLen-sanOffset);   // sanitize name, keep "wled-" intact
  if (strlen(hostname) <= sanOffset)
    snprintf_P(hostname, maxLen, "wled-%*s", 6, escapedMac.c_str() + 6); // fallback to wled-MAC if sanitization cleaned everything
}


bool isAsterisksOnly(const char* str, byte maxLen)
{
  for (unsigned i = 0; i < maxLen; i++) {
    if (str[i] == 0) break;
    if (str[i] != '*') return false;
  }
  //at this point the password contains asterisks only
  return (str[0] != 0); //false on empty string
}

/*
  UTF-8 to unicode conversion:
  1 byte:  0xxxxxxx: U+0000 - U+007F
  2 bytes: 110xxxxx 10xxxxxx: U+0080 - U+07FF
  3 bytes: 1110xxxx 10xxxxxx 10xxxxxx: U+0800 - U+FFFF
  4 bytes: 11110xxx 10xxxxxx 10xxxxxx 10xxxxxx: U+10000 - U+10FFFF
*/
#define UTF8_LEN(c) ((c) < 0x80 ? 1 : ((c) < 0xE0 ? 2 : ((c) < 0xF0 ? 3 : 4))) // determine UTF-8 sequence length from first byte

uint32_t utf8_decode(const char *s, uint8_t *len)
{
  uint8_t c = (uint8_t)s[0];
  if (c == '\0') {
    return 0;
  }
  uint8_t n = UTF8_LEN(c);   // number of bytes in this UTF-8 sequence
  uint32_t cp = c;
  *len = n; // return byte count to caller
  if (n > 1) {
    // check if there are enough continuation bytes
    for (uint8_t i = 1; i < n; i++) {
      if ((s[i] & 0xC0) != 0x80) { // not a valid continuation byte (also catches '\0')
        *len = 1; // invalid sequence, return default char
        return '?';
      }
    }
    cp &= (1U << (8 - n)) - 1; // mask off the UTF-8 prefix bits (110, 1110, 11110)
    for (uint8_t i = 1; i < n; i++)
      cp = (cp << 6) | (s[i] & 0x3F); // Each continuation byte has the form: 10xxxxxx, the lower 6 bits are appended to the code point.
  }
  return cp;
}

// Count the number of UTF-8 characters in a string
size_t utf8_strlen(const char *s)
{
  size_t len = 0;
  while (*s != '\0') {
    uint8_t charLen;
    uint32_t unicode = utf8_decode(s, &charLen); // decode the UTF-8 character to get its length
    if (!unicode) break; // stop at null terminator (just in case, should not happen but to avoid infinite loop on malformed strings)
    s += charLen; // advance by the length of the current UTF-8 character
    len++;
  }
  return len;
}

// Runtime state private to this file - previously WLED_GLOBAL, a leftover from
// when all state lived in one big extern block regardless of who used it.
#if defined(ARDUINO_ARCH_ESP32)
static SemaphoreHandle_t jsonBufferLockMutex = xSemaphoreCreateRecursiveMutex();
#endif
static volatile uint8_t jsonBufferLock = 0;

//threading/network callback details: https://github.com/wled-dev/WLED/pull/2336#discussion_r762276994
bool requestJSONBufferLock(uint8_t moduleID, bool wait)
{
  if (pDoc == nullptr) {
    DEBUG_PRINTLN("ERROR: JSON buffer not allocated!");
    return false;
  }

#if defined(ARDUINO_ARCH_ESP32)
  // Use a recursive mutex type in case our task is the one holding the JSON buffer.
  // This can happen during large JSON web transactions.  In this case, we continue immediately
  // and then will return out below if the lock is still held.
  if (xSemaphoreTakeRecursive(jsonBufferLockMutex, wait ? 250 : 0) == pdFALSE) return false;  // lock is taken (timed out if waiting)
#elif defined(ARDUINO_ARCH_ESP8266)
  // If we're in system context, delay() won't return control to the user context, so there's
  // no point in waiting.
  if (wait && can_yield()) {
    unsigned long now = millis();
    while (jsonBufferLock && (millis()-now < 250)) delay(1); // wait for fraction for buffer lock
  }
#else
  #error Unsupported task framework - fix requestJSONBufferLock
#endif  
  // If the lock is still held - by us, or by another task
  if (jsonBufferLock) {
    DEBUG_PRINTF_P("ERROR: Locking JSON buffer (%d) failed! (still locked by %d)\n", moduleID, jsonBufferLock);
#ifdef ARDUINO_ARCH_ESP32
    xSemaphoreGiveRecursive(jsonBufferLockMutex);
#endif
    return false;
  }

  jsonBufferLock = moduleID ? moduleID : 255;
  DEBUG_PRINTF_P("JSON buffer locked. (%d)\n", jsonBufferLock);
  pDoc->clear();
  return true;
}


void releaseJSONBufferLock()
{
  DEBUG_PRINTF_P("JSON buffer released. (%d)\n", jsonBufferLock);
  jsonBufferLock = 0;
#ifdef ARDUINO_ARCH_ESP32
  xSemaphoreGiveRecursive(jsonBufferLockMutex);
#endif  
}


// extracts palette name from names serialized string
// caller must provide large enough buffer for name (including SR extensions)! maxLen is (buffersize - 1)
uint8_t extractModeName(uint8_t mode, const char *src, char *dest, uint8_t maxLen)
{
  if (src == JSON_palette_names) {
    if (mode > WLED_CUSTOM_PALETTE_ID_BASE) {
      // usermod palette (IDs 201-255)
      uint8_t umIdx = WLED_USERMOD_PALETTE_ID_BASE - mode;
      if (umIdx >= usermodPalettes.size()) {
        dest[0] = '\0'; // empty string if requested index is out of bounds
        return 0;
      }
      const UsermodPalette &ump = usermodPalettes[umIdx];
      char base[33];
      strncpy_P(base, ump.name, sizeof(base) - 1);
      base[sizeof(base) - 1] = '\0';
      if (ump.palName) {
        // usermod supplied a specific display name — prefix with the usermod name (e.g. "AudioReactive: Hue")
        char palName[33];
        strncpy_P(palName, ump.palName, sizeof(palName) - 1);
        palName[sizeof(palName) - 1] = '\0';
        snprintf_P(dest, maxLen + 1, "%s: %s", base, palName);
      } else {
        // fallback: "UMName index" (e.g. "AudioReactive 1")
        snprintf_P(dest, maxLen + 1, "%s %u", base, (unsigned)ump.palIndex);
      }
      return strlen(dest);
    }
    if (mode >= FIXED_PALETTE_COUNT && mode <= WLED_CUSTOM_PALETTE_ID_BASE) {
      // user custom palette (IDs FIXED_PALETTE_COUNT up to WLED_CUSTOM_PALETTE_ID_BASE=200)
      snprintf_P(dest, maxLen, "~ Custom %d ~", WLED_CUSTOM_PALETTE_ID_BASE - mode);
      dest[maxLen] = '\0';
      return strlen(dest);
    }
  }

  unsigned qComma = 0;
  bool insideQuotes = false;
  unsigned printedChars = 0;
  char singleJsonSymbol;
  size_t len = strlen_P(src);

  // Find the mode name in JSON
  for (size_t i = 0; i < len; i++) {
    singleJsonSymbol = pgm_read_byte_near(src + i);
    if (singleJsonSymbol == '\0') break;
    if (singleJsonSymbol == '@' && insideQuotes && qComma == mode) break; //stop when SR extension encountered
    switch (singleJsonSymbol) {
      case '"':
        insideQuotes = !insideQuotes;
        break;
      case '[':
      case ']':
        break;
      case ',':
        if (!insideQuotes) qComma++;
      default:
        if (!insideQuotes || (qComma != mode)) break;
        dest[printedChars++] = singleJsonSymbol;
    }
    if ((qComma > mode) || (printedChars >= maxLen)) break;
  }
  dest[printedChars] = '\0';
  return strlen(dest);
}


void checkSettingsPIN(const char* pin) {
  if (!pin) return;
  if (!correctPIN && millis() - lastEditTime < PIN_RETRY_COOLDOWN) return; // guard against PIN brute force
  //bool correctBefore = correctPIN; // unused
  correctPIN = (strlen(settingsPIN) == 0 || strncmp(settingsPIN, pin, 4) == 0);
  lastEditTime = millis();
}


uint16_t crc16(const unsigned char* data_p, size_t length) {
  uint8_t x;
  uint16_t crc = 0xFFFF;
  if (!length) return 0x1D0F;
  while (length--) {
    x = crc >> 8 ^ *data_p++;
    x ^= x>>4;
    crc = (crc << 8) ^ ((uint16_t)(x << 12)) ^ ((uint16_t)(x <<5)) ^ ((uint16_t)x);
  }
  return crc;
}

// FastLED Reference
// -----------------
// The following beat functions derived from FastLED @ 3.6.0 (https://github.com/FastLED/FastLED) are licensed under the MIT license
// See /src/dependencies/fastled_slim/LICENSE.txt for details

// Generates a 16-bit "sawtooth" wave at a given BPM, with BPM specified in Q8.8 fixed-point format:
// for 120 BPM it would be 120*256 = 30720. If you just want to specify "120", use beat16() or beat8().
// timebase is the time offset of the wave from strip.now, the effect time that sync and the JSON "tb" move
uint16_t beat88(uint16_t beats_per_minute_88, uint32_t timebase) {
  return ((strip.now - timebase) * beats_per_minute_88 * 280) >> 16;
}

// Generates a 16-bit "sawtooth" wave at a given BPM
uint16_t beat16(uint16_t beats_per_minute, uint32_t timebase) {
  if (beats_per_minute < 256) beats_per_minute <<= 8;
  return beat88(beats_per_minute, timebase);
}

/// Generates an 8-bit "sawtooth" wave at a given BPM
uint8_t beat8(uint16_t beats_per_minute, uint32_t timebase) {
  return beat16(beats_per_minute, timebase) >> 8;
}

// Generates a 16-bit sine wave at a given BPM that oscillates within a given range. see fastled for details.
uint16_t beatsin88_t(uint16_t beats_per_minute_88, uint16_t lowest, uint16_t highest, uint32_t timebase, uint16_t phase_offset) {
  uint16_t beat = beat88(beats_per_minute_88, timebase);
  uint16_t beatsin = (sin16_t( beat + phase_offset) + 32768);
  uint16_t rangewidth = highest - lowest;
  uint16_t scaledbeat = scale16(beatsin, rangewidth);
  uint16_t result = lowest + scaledbeat;
  return result;
}

// Generates a 16-bit sine wave at a given BPM that oscillates within a given range. see fastled for details.
uint16_t beatsin16_t(uint16_t beats_per_minute, uint16_t lowest, uint16_t highest, uint32_t timebase, uint16_t phase_offset) {
  uint16_t beat = beat16(beats_per_minute, timebase);
  uint16_t beatsin = sin16_t(beat + phase_offset) + 32768;
  uint16_t rangewidth = highest - lowest;
  uint16_t scaledbeat = scale16(beatsin, rangewidth);
  uint16_t result = lowest + scaledbeat;
  return result;
}

// Generates an 8-bit sine wave at a given BPM that oscillates within a given range. see fastled for details.
uint8_t beatsin8_t(uint16_t beats_per_minute, uint8_t lowest, uint8_t highest, uint32_t timebase, uint8_t phase_offset) {
  uint8_t beat = beat8(beats_per_minute, timebase);
  uint8_t beatsin = sin8_t(beat + phase_offset);
  uint8_t rangewidth = highest - lowest;
  uint8_t scaledbeat = scale8(beatsin, rangewidth);
  uint8_t result = lowest + scaledbeat;
  return result;
}
// end of FastLED functions

///////////////////////////////////////////////////////////////////////////////
// Begin simulateSound (to enable audio enhanced effects to display something)
///////////////////////////////////////////////////////////////////////////////
// Currently 4 types defined, to be fine tuned and new types added
// (only 2 used as stored in 1 bit in segment options, consider switching to a single global simulation type)
typedef enum UM_SoundSimulations {
  UMS_BeatSin = 0,
  UMS_WeWillRockYou,
  UMS_10_13,
  UMS_14_3
} um_soundSimulations_t;

um_data_t* simulateSound(uint8_t simulationId)
{
  static uint8_t samplePeak;
  static float   FFT_MajorPeak;
  static uint8_t maxVol;
  static uint8_t binNum;

  static float    volumeSmth;
  static uint16_t volumeRaw;
  static float    my_magnitude;

  //arrays
  uint8_t *fftResult;

  static um_data_t* um_data = nullptr;

  if (!um_data) {
    //claim storage for arrays
    fftResult = (uint8_t *)malloc(sizeof(uint8_t) * 16);

    // initialize um_data pointer structure
    // NOTE!!!
    // This may change as AudioReactive usermod may change
    um_data = new um_data_t;
    um_data->u_size = 8;
    um_data->u_type = new um_types_t[um_data->u_size];
    um_data->u_data = new void*[um_data->u_size];
    um_data->u_data[0] = &volumeSmth;
    um_data->u_data[1] = &volumeRaw;
    um_data->u_data[2] = fftResult;
    um_data->u_data[3] = &samplePeak;
    um_data->u_data[4] = &FFT_MajorPeak;
    um_data->u_data[5] = &my_magnitude;
    um_data->u_data[6] = &maxVol;
    um_data->u_data[7] = &binNum;
  } else {
    // get arrays from um_data
    fftResult =  (uint8_t*)um_data->u_data[2];
  }

  uint32_t ms = millis();

  switch (simulationId) {
    default:
    case UMS_BeatSin:
      for (int i = 0; i<16; i++)
        fftResult[i] = beatsin8_t(120 / (i+1), 0, 255);
        // fftResult[i] = (beatsin8_t(120, 0, 255) + (256/16 * i)) % 256;
      volumeSmth = fftResult[8];
      break;
    case UMS_WeWillRockYou:
      if (ms%2000 < 200) {
        volumeSmth = hw_random8();
        for (int i = 0; i<5; i++)
          fftResult[i] = hw_random8();
      }
      else if (ms%2000 < 400) {
        volumeSmth = 0;
        for (int i = 0; i<16; i++)
          fftResult[i] = 0;
      }
      else if (ms%2000 < 600) {
        volumeSmth = hw_random8();
        for (int i = 5; i<11; i++)
          fftResult[i] = hw_random8();
      }
      else if (ms%2000 < 800) {
        volumeSmth = 0;
        for (int i = 0; i<16; i++)
          fftResult[i] = 0;
      }
      else if (ms%2000 < 1000) {
        volumeSmth = hw_random8();
        for (int i = 11; i<16; i++)
          fftResult[i] = hw_random8();
      }
      else {
        volumeSmth = 0;
        for (int i = 0; i<16; i++)
          fftResult[i] = 0;
      }
      break;
    case UMS_10_13:
      for (int i = 0; i<16; i++)
        fftResult[i] = perlin8(beatsin8_t(90 / (i+1), 0, 200)*15 + (ms>>10), ms>>3);
      volumeSmth = fftResult[8];
      break;
    case UMS_14_3:
      for (int i = 0; i<16; i++)
        fftResult[i] = perlin8(beatsin8_t(120 / (i+1), 10, 30)*10 + (ms>>14), ms>>3);
      volumeSmth = fftResult[8];
      break;
  }

  samplePeak    = hw_random8() > 250;
  FFT_MajorPeak = 21 + (volumeSmth*volumeSmth) / 8.0f; // walk thru full range of 21hz...8200hz
  maxVol        = 31;  // this gets feedback fro UI
  binNum        = 8;   // this gets feedback fro UI
  volumeRaw = volumeSmth;
  my_magnitude = 10000.0f / 8.0f; //no idea if 10000 is a good value for FFT_Magnitude ???
  if (volumeSmth < 1 ) my_magnitude = 0.001f;             // noise gate closed - mute

  return um_data;
}

static const char s_ledmap_tmpl[] PROGMEM = "ledmap%d.json";
// enumerate all ledmapX.json files on FS and extract ledmap names if existing
void enumerateLedmaps() {
  StaticJsonDocument<64> filter;
  filter["n"] = true;
  ledMaps = 1;
  for (size_t i=1; i<WLED_MAX_LEDMAPS; i++) {
    char fileName[33] = "/";
    sprintf_P(fileName+1, s_ledmap_tmpl, i);
    bool isFile = WLED_FS.exists(fileName);

    #ifndef ESP8266
    if (ledmapNames[i-1]) { //clear old name
      free(ledmapNames[i-1]);
      ledmapNames[i-1] = nullptr;
    }
    #endif

    if (isFile) {
      ledMaps |= 1 << i;

      #ifndef ESP8266
      if (requestJSONBufferLock(JSON_LOCK_LEDMAP_ENUM)) {
        if (readObjectFromFile(fileName, nullptr, pDoc, &filter)) {
          size_t len = 0;
          JsonObject root = pDoc->as<JsonObject>();
          if (!root["n"].isNull()) {
            // name field exists
            const char *name = root["n"].as<const char*>();
            if (name != nullptr) len = strlen(name);
            if (len > 0 && len < 33) {
              ledmapNames[i-1] = static_cast<char*>(malloc(len+1));
              if (ledmapNames[i-1]) strlcpy(ledmapNames[i-1], name, 33);
            }
          }
          if (!ledmapNames[i-1]) {
            char tmp[33];
            snprintf_P(tmp, 32, s_ledmap_tmpl, i);
            len = strlen(tmp);
            ledmapNames[i-1] = static_cast<char*>(malloc(len+1));
            if (ledmapNames[i-1]) strlcpy(ledmapNames[i-1], tmp, 33);
          }
        }
        releaseJSONBufferLock();
      }
      #endif
    }

  }
}

/*
 * Returns a new, random color wheel index with a minimum distance of 42 from pos.
 */
uint8_t get_random_wheel_index(uint8_t pos) {
  uint8_t r = 0, x = 0, y = 0, d = 0;
  while (d < 42) {
    r = hw_random8();
    x = abs(pos - r);
    y = 255 - x;
    d = MIN(x, y);
  }
  return r;
}

// float version of map()
float mapf(float x, float in_min, float in_max, float out_min, float out_max) {
  return (x - in_min) * (out_max - out_min) / (in_max - in_min) + out_min;
}

uint32_t hashInt(uint32_t s) {
  // borrowed from https://stackoverflow.com/questions/664014/what-integer-hash-function-are-good-that-accepts-an-integer-hash-key
  s = ((s >> 16) ^ s) * 0x45d9f3b;
  s = ((s >> 16) ^ s) * 0x45d9f3b;
  return (s >> 16) ^ s;
}

// 32 bit random number generator, inlining uses more code, use hw_random16() if speed is critical (see fcn_declare.h)
uint32_t hw_random(uint32_t upperlimit) {
  uint32_t rnd = hw_random();
  uint64_t scaled = uint64_t(rnd) * uint64_t(upperlimit);
  return scaled >> 32;
}

int32_t hw_random(int32_t lowerlimit, int32_t upperlimit) {
  if(lowerlimit >= upperlimit) {
    return lowerlimit;
  }
  uint32_t diff = upperlimit - lowerlimit;
  return hw_random(diff) + lowerlimit;
}

// PSRAM compile time checks to provide info for misconfigured env
#if defined(BOARD_HAS_PSRAM)
#if defined(CONFIG_IDF_TARGET_ESP32C3) || defined(CONFIG_IDF_TARGET_ESP32C6) || defined(ESP8266)
    #error "ESP32-C3/C6 and ESP8266 with PSRAM is not supported, please remove BOARD_HAS_PSRAM definition"
  #else
  #if defined(ARDUINO_ARCH_ESP32) && defined(CONFIG_IDF_TARGET_ESP32) // PSRAM fix only needed for classic esp32
    // BOARD_HAS_PSRAM also means that compiler flag "-mfix-esp32-psram-cache-issue" has to be used for old "rev.1" esp32
    #warning "BOARD_HAS_PSRAM defined, make sure to use -mfix-esp32-psram-cache-issue to prevent issues on rev.1 ESP32 boards \
              see https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-guides/external-ram.html#esp32-rev-v1-0"
  #endif
  #endif
#else
  #if !defined(CONFIG_IDF_TARGET_ESP32C3) && !defined(CONFIG_IDF_TARGET_ESP32C6) && !defined(ESP8266)
    #pragma message("BOARD_HAS_PSRAM not defined, not using PSRAM.")
  #endif
#endif

// memory allocation functions with minimum free heap size check
#ifdef ESP8266
static void *validateFreeHeap(void *buffer) {
  // make sure there is enough free heap left if buffer was allocated in DRAM region, free it if not
  // note: ESP826 needs very little contiguous heap for webserver, checking total free heap works better
  if (getFreeHeapSize() < MIN_HEAP_SIZE) {
    free(buffer);
    return nullptr;
  }
  return buffer;
}

void *d_malloc(size_t size) {
  // note: using "if (getContiguousFreeHeap() > MIN_HEAP_SIZE + size)" did perform worse in tests with regards to keeping heap healthy and UI working
  void *buffer = malloc(size);
  return validateFreeHeap(buffer);
}

void *d_calloc(size_t count, size_t size) {
  void *buffer = calloc(count, size);
  return validateFreeHeap(buffer);
}

// realloc with malloc fallback, note: on ESPS8266 there is no safe way to ensure MIN_HEAP_SIZE during realloc()s, free buffer and allocate new one
void *d_realloc_malloc(void *ptr, size_t size) {
  //void *buffer = realloc(ptr, size);
  //buffer = validateFreeHeap(buffer);
  //if (buffer) return buffer; // realloc successful
  //d_free(ptr); // free old buffer if realloc failed (or min heap was exceeded)
  //return d_malloc(size); // fallback to malloc
  free(ptr);
  return d_malloc(size);
}
#else
static void *validateFreeHeap(void *buffer) {
  // make sure there is enough free heap left if buffer was allocated in DRAM region, free it if not
  // TODO: between allocate and free, heap can run low (async web access), only IDF V5 allows for a pre-allocation-check of all free blocks
  if ((uintptr_t)buffer > SOC_DRAM_LOW && (uintptr_t)buffer < SOC_DRAM_HIGH && getContiguousFreeHeap() < MIN_HEAP_SIZE) {
    free(buffer);
    return nullptr;
  }
  return buffer;
}

#ifdef BOARD_HAS_PSRAM
#define RTC_RAM_THRESHOLD 1024 // use RTC RAM for allocations smaller than this size
#else
#define RTC_RAM_THRESHOLD 65535 // without PSRAM, allow any size into RTC RAM (useful especially on S2 without PSRAM)
#endif

void *d_malloc(size_t size) {
  void *buffer = nullptr;
  #if defined(WLED_HAVE_RTC_MEMORY_HEAP)
  // the newer ESP32 variants have byte-accessible fast RTC memory that can be used as heap, access speed is on-par with DRAM
  // the system does prefer normal DRAM until full, since free RTC memory is ~7.5k only, its below the minimum heap threshold and needs to be allocated explicitly
  // use RTC RAM for small allocations or if DRAM is running low to improve fragmentation
  if (size <= RTC_RAM_THRESHOLD || getContiguousFreeHeap() < 2*MIN_HEAP_SIZE + size)
    buffer = heap_caps_malloc_prefer(size, 2, MALLOC_CAP_RTCRAM, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (buffer == nullptr) // no RTC RAM allocation: use DRAM
  #endif
  buffer = heap_caps_malloc(size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); // allocate in any available heap memory
  buffer = validateFreeHeap(buffer); // make sure there is enough free heap left
  #ifdef BOARD_HAS_PSRAM
  if (!buffer)
    return heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); // DRAM failed, use PSRAM if available
  #endif
  return buffer;
}

void *d_calloc(size_t count, size_t size) {
  void *buffer = d_malloc(count * size);
  if (buffer) memset(buffer, 0, count * size); // clear allocated buffer
  return buffer;
}

// realloc with malloc fallback, original buffer is freed if realloc fails but not copied!
void *d_realloc_malloc(void *ptr, size_t size) {
  if (size == 0) { // we need to handle the size=0 case separately
    d_free(ptr);
    return nullptr;
  }
  void *buffer = heap_caps_realloc(ptr, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  bool reallocOK = buffer != nullptr; // realloc successful? 
  buffer = validateFreeHeap(buffer);
  if (buffer) return buffer; // realloc and free-heap validation successful
  if (!reallocOK) d_free(ptr); // free old buffer if realloc failed
  return d_malloc(size); // fallback to malloc
}

#ifdef BOARD_HAS_PSRAM
// p_xalloc: prefer PSRAM, use DRAM as fallback
void *p_malloc(size_t size) {
  void *buffer = heap_caps_malloc_prefer(size, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  return validateFreeHeap(buffer);
}

void *p_calloc(size_t count, size_t size) {
  void *buffer = p_malloc(count * size);
  if (buffer) memset(buffer, 0, count * size); // clear allocated buffer
  return buffer;
}

// realloc with malloc fallback, original buffer is freed if realloc fails but not copied!
void *p_realloc_malloc(void *ptr, size_t size) {
  if (size == 0) { // we need to handle the size=0 case separately
    p_free(ptr);
    return nullptr;
  }
  void *buffer = heap_caps_realloc(ptr, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (buffer) return buffer; // realloc successful
  p_free(ptr); // free old buffer if realloc failed
  return p_malloc(size); // fallback to malloc
}
#endif
#endif

// allocation function for buffers like pixel-buffers and segment data
// optimises the use of memory types to balance speed and heap availability, always favours DRAM if possible
// if multiple conflicting types are defined, the lowest bits of "type" take priority (see fcn_declare.h for types)
void *allocate_buffer(size_t size, uint32_t type) {
  void *buffer = nullptr;
  #ifdef CONFIG_IDF_TARGET_ESP32
  // only classic ESP32 has "32bit accessible only" aka IRAM type. Using it frees up normal DRAM for other purposes
  // this memory region is used for IRAM_ATTR functions, whatever is left is unused and can be used for pixel buffers
  // prefer this type over PSRAM as it is slightly faster, except for _pixels where it is on-par as PSRAM-caching does a good job for mostly sequential access
  if (type & BFRALLOC_NOBYTEACCESS) {
    // prefer 32bit region, then PSRAM, fallback to any heap. Note: if adding "INTERNAL"-flag this wont work
    buffer = heap_caps_malloc_prefer(size, 3, MALLOC_CAP_32BIT, MALLOC_CAP_SPIRAM, MALLOC_CAP_8BIT);
    buffer = validateFreeHeap(buffer);
  }
  else
  #endif
  #if !defined(BOARD_HAS_PSRAM)
  buffer = d_malloc(size);
  #else
  if (type & BFRALLOC_PREFER_DRAM) {
    if ((getContiguousFreeHeap() < 3*(MIN_HEAP_SIZE/2) + size && size > PSRAM_THRESHOLD) || size > 2*PSRAM_THRESHOLD)
      buffer = p_malloc(size); // prefer PSRAM for large allocations & when DRAM is low or when buffer is huge
    else
      buffer = d_malloc(size); // allocate in DRAM if enough free heap is available, PSRAM as fallback
  }
  else if (type & BFRALLOC_ENFORCE_DRAM)
    buffer = heap_caps_malloc(size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); // use DRAM only, otherwise return nullptr
  else if (type & BFRALLOC_PREFER_PSRAM) {
    // if DRAM is plenty, prefer it over PSRAM for speed, reserve enough DRAM for segment data: if MAX_SEGMENT_DATA is exceeded, always uses PSRAM
    if (getContiguousFreeHeap() > 4*MIN_HEAP_SIZE + size + ((uint32_t)(MAX_SEGMENT_DATA - Segment::getUsedSegmentData())))
      buffer = d_malloc(size);
    else
      buffer = p_malloc(size); // prefer PSRAM
  }
  else if (type & BFRALLOC_ENFORCE_PSRAM)
    buffer = p_malloc(size); // use PSRAM if available, fall back to DRAM if not (safeguard for boards without PSRAM #5629)
  buffer = validateFreeHeap(buffer);
  #endif
  if (buffer && (type & BFRALLOC_CLEAR))
    memset(buffer, 0, size); // clear allocated buffer
  /*
  #if !defined(ESP8266) && defined(WLED_DEBUG)
  if (buffer) {
    DEBUG_PRINTF_P(PSTR("*Buffer allocated: size:%d, address:%p"), size, (uintptr_t)buffer);
    if ((uintptr_t)buffer > SOC_DRAM_LOW && (uintptr_t)buffer < SOC_DRAM_HIGH)
      DEBUG_PRINTLN(F(" in DRAM"));
    #ifndef CONFIG_IDF_TARGET_ESP32C3
    else if ((uintptr_t)buffer > SOC_EXTRAM_DATA_LOW && (uintptr_t)buffer < SOC_EXTRAM_DATA_HIGH)
      DEBUG_PRINTLN(F(" in PSRAM"));
    #endif
    #ifdef CONFIG_IDF_TARGET_ESP32
    else if ((uintptr_t)buffer > SOC_IRAM_LOW && (uintptr_t)buffer < SOC_IRAM_HIGH)
      DEBUG_PRINTLN(F(" in IRAM"));   // only used on ESP32 (MALLOC_CAP_32BIT)
    #else
    else if ((uintptr_t)buffer > SOC_RTC_DRAM_LOW && (uintptr_t)buffer < SOC_RTC_DRAM_HIGH)
      DEBUG_PRINTLN(F(" in RTCRAM")); // not available on ESP32
    #endif
    else
      DEBUG_PRINTLN(F(" in ???")); // unknown (check soc.h for other memory regions)
  } else
    DEBUG_PRINTF_P(PSTR("Buffer allocation failed: size:%d\n"), size);
  #endif 
  */
  return buffer;
}

// bootloop detection and handling
// checks if the ESP reboots multiple times due to a crash or watchdog timeout
// if a bootloop is detected: restore settings from backup, then reset settings, then switch boot image (and repeat)

#define BOOTLOOP_INTERVAL_MILLIS 120000  // time limit between crashes: 120 seconds (2 minutes)
#define BOOTLOOP_THRESHOLD       5     // number of consecutive crashes to trigger bootloop detection
#define BOOTLOOP_ACTION_RESTORE  0     // default action: restore config from /bkp.cfg.json
#define BOOTLOOP_ACTION_RESET    1     // if restore does not work, reset config (rename /cfg.json to /rst.cfg.json)
#define BOOTLOOP_ACTION_OTA      2     // swap the boot partition
#define BOOTLOOP_ACTION_DUMP     3     // nothing seems to help, dump files to serial and reboot (until hardware reset)

// Platform-agnostic abstraction
enum class ResetReason {
  Power,
  Software,
  Crash,
  Brownout
};

#ifdef ESP8266
// Place variables in RTC memory via references, since RTC memory is not exposed via the linker in the Non-OS SDK
// Use an offset of 32 as there's some hints that the first 128 bytes of "user" memory are used by the OTA system
// Ref: https://github.com/esp8266/Arduino/blob/78d0d0aceacc1553f45ad8154592b0af22d1eede/cores/esp8266/Esp.cpp#L168
static volatile uint32_t& bl_last_boottime = *(RTC_USER_MEM + 32);
static volatile uint32_t& bl_crashcounter = *(RTC_USER_MEM + 33);
static volatile uint32_t& bl_actiontracker = *(RTC_USER_MEM + 34);

static inline ResetReason rebootReason() {
  uint32_t resetReason = system_get_rst_info()->reason;
  if (resetReason == REASON_EXCEPTION_RST
      || resetReason == REASON_WDT_RST
      || resetReason == REASON_SOFT_WDT_RST)
      return ResetReason::Crash;
  if (resetReason == REASON_SOFT_RESTART)
    return ResetReason::Software;
  return ResetReason::Power;
}

static inline uint32_t getRtcMillis() { return system_get_rtc_time() / 160; };  // rtc ticks ~160000Hz

#else
// variables in RTC_NOINIT memory persist between reboots (but not on hardware reset)
RTC_NOINIT_ATTR static uint32_t bl_last_boottime;
RTC_NOINIT_ATTR static uint32_t bl_crashcounter;
RTC_NOINIT_ATTR static uint32_t bl_actiontracker;

static inline ResetReason rebootReason() {
  // check RTC restart reason first - brownout is not reliably reported by esp_reset_reason()
  if (rtc_get_reset_reason(0) == RTCWDT_BROWN_OUT_RESET) return ResetReason::Brownout; // core0 brownout
  #if SOC_CPU_CORES_NUM > 1
  if (rtc_get_reset_reason(1) == RTCWDT_BROWN_OUT_RESET) return ResetReason::Brownout; // core1 brownout
  #endif
  esp_reset_reason_t reason = esp_reset_reason();
  if (reason == ESP_RST_BROWNOUT) return ResetReason::Brownout;
  if (reason == ESP_RST_SW) return ResetReason::Software;
  if (reason == ESP_RST_PANIC || reason == ESP_RST_WDT || reason == ESP_RST_INT_WDT || reason == ESP_RST_TASK_WDT) return ResetReason::Crash;
  return ResetReason::Power;
}

static inline uint32_t getRtcMillis() { return esp_rtc_get_time_us() / 1000; }

void bootloopCheckOTA() { bl_actiontracker = BOOTLOOP_ACTION_OTA; } // swap boot image if bootloop is detected instead of restoring config

#endif

// detect bootloop by checking the reset reason and the time since last boot
static bool detectBootLoop() {
  uint32_t rtctime = getRtcMillis();
  bool result = false;

  switch(rebootReason()) {
    case ResetReason::Power:
      bl_actiontracker = BOOTLOOP_ACTION_RESTORE; // init action tracker if not an intentional reboot (e.g. from OTA or bootloop handler)
      // fall through
    case ResetReason::Software:
      // no crash detected, reset counter
      bl_crashcounter = 0;
      break;

    case ResetReason::Crash:
    {
      DEBUG_PRINTLN("crash detected!");
      errorFlag = ERR_SYS_REBOOT;
      uint32_t rebootinterval = rtctime - bl_last_boottime;
      if (rebootinterval < BOOTLOOP_INTERVAL_MILLIS) {
        bl_crashcounter++;
        if (bl_crashcounter >= BOOTLOOP_THRESHOLD) {
          DEBUG_PRINTLN("!BOOTLOOP DETECTED!");
          bl_crashcounter = 0;  
          if(bl_actiontracker > BOOTLOOP_ACTION_DUMP) bl_actiontracker = BOOTLOOP_ACTION_RESTORE; // reset action tracker if out of bounds
          result = true;
        }
      } else {
        // Reset counter on long intervals to track only consecutive short-interval crashes
        bl_crashcounter = 0;
        // TODO: crash reporting goes here
      }
      break;
    }

    case ResetReason::Brownout:
      // crash due to brownout can't be detected unless using flash memory to store bootloop variables
      DEBUG_PRINTLN("brownout detected");
      errorFlag = ERR_SYS_BROWNOUT;
      //restoreConfig(); // TODO: blindly restoring config if brownout detected is a bad idea, need a better way (if at all)
      break;
  }

  bl_last_boottime = rtctime; // store current runtime for next reboot

  return result;
}

void handleBootLoop() {
  DEBUG_PRINTF_P("checking for bootloop: time %d, counter %d, action %d\n", bl_last_boottime, bl_crashcounter, bl_actiontracker);
  if (!detectBootLoop()) return; // no bootloop detected

  switch(bl_actiontracker) {
    case BOOTLOOP_ACTION_RESTORE:
      restoreConfig();
      ++bl_actiontracker;
      break;
    case BOOTLOOP_ACTION_RESET:
      resetConfig();
      ++bl_actiontracker;
      break;
    case BOOTLOOP_ACTION_OTA:
#ifndef ESP8266
      if(Update.canRollBack()) {
        DEBUG_PRINTLN("Swapping boot partition...");
        Update.rollBack(); // swap boot partition
      }
      ++bl_actiontracker;
      break;
#else
      // fall through
#endif
    case BOOTLOOP_ACTION_DUMP:
      dumpFilesToSerial();
      break;
  }

  ESP.restart(); // restart cleanly and don't wait for another crash
}

/*
 * Fixed point integer based Perlin noise functions by @dedehai
 * Note: optimized for speed and to mimic fastled inoise functions, not for accuracy or best randomness
 */
#define PERLIN_SHIFT 1

// calculate gradient for corner from hash value
static inline __attribute__((always_inline)) int32_t hashToGradient(uint32_t h) {
  // using more steps yields more "detailed" perlin noise but looks less like the original fastled version (adjust PERLIN_SHIFT to compensate, also changes range and needs proper adustment)
  // return (h & 0xFF) - 128; // use PERLIN_SHIFT 7
  // return (h & 0x0F) - 8; // use PERLIN_SHIFT 3
  // return (h & 0x07) - 4; // use PERLIN_SHIFT 2
  return (h & 0x03) - 2; // use PERLIN_SHIFT 1 -> closest to original fastled version
}

// Gradient functions for 1D, 2D and 3D Perlin noise  note: forcing inline produces smaller code and makes it 3x faster!
static inline __attribute__((always_inline)) int32_t gradient1D(uint32_t x0, int32_t dx) {
  uint32_t h = x0 * 0x27D4EB2D;
  h ^= h >> 15;
  h *= 0x92C3412B;
  h ^= h >> 13;
  h ^= h >> 7;
  return (hashToGradient(h) * dx) >> PERLIN_SHIFT;
}

static inline __attribute__((always_inline)) int32_t gradient2D(uint32_t x0, int32_t dx, uint32_t y0, int32_t dy) {
  uint32_t h = (x0 * 0x27D4EB2D) ^ (y0 * 0xB5297A4D);
  h ^= h >> 15;
  h *= 0x92C3412B;
  h ^= h >> 13;
  return (hashToGradient(h) * dx + hashToGradient(h>>PERLIN_SHIFT) * dy) >> (1 + PERLIN_SHIFT);
}

static inline __attribute__((always_inline)) int32_t gradient3D(uint32_t x0, int32_t dx, uint32_t y0, int32_t dy, uint32_t z0, int32_t dz) {
  // fast and good entropy hash from corner coordinates
  uint32_t h = (x0 * 0x27D4EB2D) ^ (y0 * 0xB5297A4D) ^ (z0 * 0x1B56C4E9);
  h ^= h >> 15;
  h *= 0x92C3412B;
  h ^= h >> 13;
  return ((hashToGradient(h) * dx + hashToGradient(h>>(1+PERLIN_SHIFT)) * dy + hashToGradient(h>>(1 + 2*PERLIN_SHIFT)) * dz) * 85) >> (8 + PERLIN_SHIFT); // scale to 16bit, x*85 >> 8 = x/3
}

// fast cubic smoothstep: t*(3 - 2t²), optimized for fixed point, scaled to avoid overflows
static uint32_t smoothstep(const uint32_t t) {
  uint32_t t_squared = (t * t) >> 16;
  uint32_t factor = (3 << 16) - ((t << 1));
  return (t_squared * factor) >> 18; // scale to avoid overflows and give best resolution
}

// simple linear interpolation for fixed-point values, scaled for perlin noise use
static inline int32_t lerpPerlin(int32_t a, int32_t b, int32_t t) {
    return a + (((b - a) * t) >> 14); // match scaling with smoothstep to yield 16.16bit values
}

// 1D Perlin noise function that returns a value in range of -24691 to 24689
int32_t perlin1D_raw(uint32_t x, bool is16bit) {
  // integer and fractional part coordinates
  int32_t x0 = x >> 16;
  int32_t x1 = x0 + 1;
  if(is16bit) x1 = x1 & 0xFF; // wrap back to zero at 0xFF instead of 0xFFFF

  int32_t dx0 = x & 0xFFFF;
  int32_t dx1 = dx0 - 0x10000;
  // gradient values for the two corners
  int32_t g0 = gradient1D(x0, dx0);
  int32_t g1 = gradient1D(x1, dx1);
  // interpolate and smooth function
  int32_t tx = smoothstep(dx0);
  int32_t noise = lerpPerlin(g0, g1, tx);
  return noise;
}

// 2D Perlin noise function that returns a value in range of -20633 to 20629
int32_t perlin2D_raw(uint32_t x, uint32_t y, bool is16bit) {
  int32_t x0 = x >> 16;
  int32_t y0 = y >> 16;
  int32_t x1 = x0 + 1;
  int32_t y1 = y0 + 1;

  if(is16bit) {
    x1 = x1 & 0xFF; // wrap back to zero at 0xFF instead of 0xFFFF
    y1 = y1 & 0xFF;
  }

  int32_t dx0 = x & 0xFFFF;
  int32_t dy0 = y & 0xFFFF;
  int32_t dx1 = dx0 - 0x10000;
  int32_t dy1 = dy0 - 0x10000;

  int32_t g00 = gradient2D(x0, dx0, y0, dy0);
  int32_t g10 = gradient2D(x1, dx1, y0, dy0);
  int32_t g01 = gradient2D(x0, dx0, y1, dy1);
  int32_t g11 = gradient2D(x1, dx1, y1, dy1);

  uint32_t tx = smoothstep(dx0);
  uint32_t ty = smoothstep(dy0);

  int32_t nx0 = lerpPerlin(g00, g10, tx);
  int32_t nx1 = lerpPerlin(g01, g11, tx);

  int32_t noise = lerpPerlin(nx0, nx1, ty);
  return noise;
}

// 3D Perlin noise function that returns a value in range of -16788 to 16381
int32_t perlin3D_raw(uint32_t x, uint32_t y, uint32_t z, bool is16bit) {
  int32_t x0 = x >> 16;
  int32_t y0 = y >> 16;
  int32_t z0 = z >> 16;
  int32_t x1 = x0 + 1;
  int32_t y1 = y0 + 1;
  int32_t z1 = z0 + 1;

  if(is16bit) {
    x1 = x1 & 0xFF; // wrap back to zero at 0xFF instead of 0xFFFF
    y1 = y1 & 0xFF;
    z1 = z1 & 0xFF;
  }

  int32_t dx0 = x & 0xFFFF;
  int32_t dy0 = y & 0xFFFF;
  int32_t dz0 = z & 0xFFFF;
  int32_t dx1 = dx0 - 0x10000;
  int32_t dy1 = dy0 - 0x10000;
  int32_t dz1 = dz0 - 0x10000;

  int32_t g000 = gradient3D(x0, dx0, y0, dy0, z0, dz0);
  int32_t g001 = gradient3D(x0, dx0, y0, dy0, z1, dz1);
  int32_t g010 = gradient3D(x0, dx0, y1, dy1, z0, dz0);
  int32_t g011 = gradient3D(x0, dx0, y1, dy1, z1, dz1);
  int32_t g100 = gradient3D(x1, dx1, y0, dy0, z0, dz0);
  int32_t g101 = gradient3D(x1, dx1, y0, dy0, z1, dz1);
  int32_t g110 = gradient3D(x1, dx1, y1, dy1, z0, dz0);
  int32_t g111 = gradient3D(x1, dx1, y1, dy1, z1, dz1);

  uint32_t tx = smoothstep(dx0);
  uint32_t ty = smoothstep(dy0);
  uint32_t tz = smoothstep(dz0);

  int32_t nx0 = lerpPerlin(g000, g100, tx);
  int32_t nx1 = lerpPerlin(g010, g110, tx);
  int32_t nx2 = lerpPerlin(g001, g101, tx);
  int32_t nx3 = lerpPerlin(g011, g111, tx);
  int32_t ny0 = lerpPerlin(nx0, nx1, ty);
  int32_t ny1 = lerpPerlin(nx2, nx3, ty);

  int32_t noise = lerpPerlin(ny0, ny1, tz);
  return noise;
}

// scaling functions for fastled replacement
uint16_t perlin16(uint32_t x) {
  return ((perlin1D_raw(x) * 1159) >> 10) + 32803; //scale to 16bit and offset (fastled range: about 4838 to 60766)
}

uint16_t perlin16(uint32_t x, uint32_t y) {
 return ((perlin2D_raw(x, y) * 1537) >> 10) + 32725; //scale to 16bit and offset (fastled range: about 1748 to 63697)
}

uint16_t perlin16(uint32_t x, uint32_t y, uint32_t z) {
  return ((perlin3D_raw(x, y, z) * 1731) >> 10) + 33147; //scale to 16bit and offset (fastled range: about 4766 to 60840)
}

uint8_t perlin8(uint16_t x) {
  return (((perlin1D_raw((uint32_t)x << 8, true) * 1353) >> 10) + 32769) >> 8; //scale to 16 bit, offset, then scale to 8bit
}

uint8_t perlin8(uint16_t x, uint16_t y) {
  return (((perlin2D_raw((uint32_t)x << 8, (uint32_t)y << 8, true) * 1620) >> 10) + 32771) >> 8; //scale to 16 bit, offset, then scale to 8bit
}

uint8_t perlin8(uint16_t x, uint16_t y, uint16_t z) {
  return (((perlin3D_raw((uint32_t)x << 8, (uint32_t)y << 8, (uint32_t)z << 8, true) * 2015) >> 10) + 33168) >> 8; //scale to 16 bit, offset, then scale to 8bit
}

#if !defined(ARDUINO_ARCH_ESP32) || (ESP_IDF_VERSION < ESP_IDF_VERSION_VAL(6, 0, 0))    // ToDO: validate behaviour in V5

// Platform-agnostic SHA1 computation from String input
String computeSHA1(const String& input) {
  #ifdef ESP8266
    return sha1(input); // ESP8266 has built-in sha1() function
  #else
    // ESP32: Compute SHA1 hash using mbedtls
    unsigned char shaResult[20]; // SHA1 produces 20 bytes
    mbedtls_sha1_context ctx;

    mbedtls_sha1_init(&ctx);
    mbedtls_sha1_starts(&ctx);
    mbedtls_sha1_update(&ctx, (const unsigned char*)input.c_str(), input.length());
    mbedtls_sha1_finish(&ctx, shaResult);
    mbedtls_sha1_free(&ctx);

    // Convert to hexadecimal string
    char hexString[41];
    formatHexBytes(shaResult, 20, hexString);

    return String(hexString);
  #endif
}

#ifdef ESP32
#if CONFIG_IDF_TARGET_ESP32 || CONFIG_IDF_TARGET_ESP32S2 || CONFIG_IDF_TARGET_ESP32C3 || CONFIG_IDF_TARGET_ESP32S3
// Functions to reproduce the legacy ADC calibration factors to be used as "salt" for device ID
// AI: below section was (mostly) generated by an AI, tested and confirmed working as intended on all targets
#if CONFIG_IDF_TARGET_ESP32
// ESP32 legacy ADC calibration factors Line Fitting + LUT (LUT is consolidated into a single value)
#include "soc/soc.h"
#include "soc/efuse_reg.h"
#define VREF_REG          EFUSE_BLK0_RDATA4_REG
#define VREF_MASK         0x1F
#define VREF_STEP_SIZE    7
#define VREF_OFFSET       1100
#define TP_REG            EFUSE_BLK3_RDATA3_REG
#define BLK3_RESERVED_REG EFUSE_BLK0_RDATA3_REG
#define TP_LOW1_OFFSET    278
#define TP_LOW_MASK       0x7F
#define TP_LOW_VOLTAGE    150
#define TP_HIGH1_OFFSET   3265
#define TP_HIGH_MASK      0x1FF
#define TP_HIGH_VOLTAGE   850
#define TP_STEP_SIZE      4
#define ADC_12_BIT_RES    4096
// Hardcoded legacy constants for ADC_ATTEN_DB_12 (Index 3)
constexpr uint32_t TP_ATTEN_SCALE_DB12    = 224310;
constexpr uint32_t TP_ATTEN_OFFSET_DB12   = 54;
constexpr uint32_t VREF_ATTEN_SCALE_DB12  = 196602;
constexpr uint32_t VREF_ATTEN_OFFSET_DB12 = 142;
// Compile-time pre-calculated XOR sums of the first 8 elements of the legacy 20-point LUTs (replaces the V4 XOR for-loop)
constexpr uint32_t LUT_ADC1_LOW_XOR_8  = 2240 ^ 2297 ^ 2352 ^ 2405 ^ 2457 ^ 2512 ^ 2564 ^ 2616;
constexpr uint32_t LUT_ADC1_HIGH_XOR_8 = 2667 ^ 2706 ^ 2745 ^ 2780 ^ 2813 ^ 2844 ^ 2873 ^ 2901;

static inline int32_t decodeBits(uint32_t bits, uint32_t mask, bool twosComplement) {
  if (bits & (~(mask >> 1) & mask)) {
    return twosComplement ? -(int32_t)(((~bits) + 1) & (mask >> 1)) : -(int32_t)(bits & (mask >> 1));
  }
  return (int32_t)(bits & (mask >> 1));
}

static void getLegacyAdcCoeffs(uint32_t *coeff_a, uint32_t *coeff_b) {
  bool tpBurned = (REG_GET_FIELD(BLK3_RESERVED_REG, EFUSE_RD_BLK3_PART_RESERVE) != 0) &&
                  (REG_GET_FIELD(TP_REG, EFUSE_RD_ADC1_TP_LOW) != 0) &&
                  (REG_GET_FIELD(TP_REG, EFUSE_RD_ADC1_TP_HIGH) != 0);

  if (tpBurned) {
    uint32_t lowBits  = REG_GET_FIELD(TP_REG, EFUSE_RD_ADC1_TP_LOW);
    uint32_t highBits = REG_GET_FIELD(TP_REG, EFUSE_RD_ADC1_TP_HIGH);

    uint32_t low  = TP_LOW1_OFFSET + decodeBits(lowBits, TP_LOW_MASK, true) * TP_STEP_SIZE;
    uint32_t high = TP_HIGH1_OFFSET + decodeBits(highBits, TP_HIGH_MASK, true) * TP_STEP_SIZE;

    uint32_t delta_x = high - low;
    uint32_t delta_v = TP_HIGH_VOLTAGE - TP_LOW_VOLTAGE;

    *coeff_a = (delta_v * TP_ATTEN_SCALE_DB12 + delta_x / 2) / delta_x;
    *coeff_b = TP_HIGH_VOLTAGE - ((delta_v * high + delta_x / 2) / delta_x) + TP_ATTEN_OFFSET_DB12;
  } else {
    bool vrefBurned = (REG_GET_FIELD(VREF_REG, EFUSE_RD_ADC_VREF) != 0);
    uint32_t vrefBits = REG_GET_FIELD(VREF_REG, EFUSE_ADC_VREF);
    uint32_t vref = vrefBurned ? (VREF_OFFSET + decodeBits(vrefBits, VREF_MASK, false) * VREF_STEP_SIZE) : 1100;

    *coeff_a = (vref * VREF_ATTEN_SCALE_DB12) / ADC_12_BIT_RES;
    *coeff_b = VREF_ATTEN_OFFSET_DB12;
  }
}
#endif

#if CONFIG_IDF_TARGET_ESP32S2
#include "hal/adc_types.h"
#include "esp_efuse_rtc_table.h"
// note: this is confirmed working on v2 calib S2 chips, had no v1 S2 to test
static void getLegacyAdcCoeffs(uint32_t *coeff_a, uint32_t *coeff_b) {
  *coeff_a = 0;
  *coeff_b = 0;
  static const uint32_t v_high = 2000; // Hardcoded legacy constant for ADC_ATTEN_DB_12
  const uint32_t v_low = 250;
  const int atten = ADC_ATTEN_DB_12;  // 3

  int version = esp_efuse_rtc_table_read_calib_version();
  if (version == 1) {
    int tag_l = esp_efuse_rtc_table_get_tag(1, ADC_UNIT_1, atten, RTCCALIB_V1_PARAM_VLOW);
    int tag_h = esp_efuse_rtc_table_get_tag(1, ADC_UNIT_1, atten, RTCCALIB_V1_PARAM_VHIGH);
    uint32_t low  = (uint32_t)esp_efuse_rtc_table_get_parsed_efuse_value(tag_l, false);
    uint32_t high = (uint32_t)esp_efuse_rtc_table_get_parsed_efuse_value(tag_h, false);
    uint32_t delta = high - low;
    if (delta == 0) return;
    // identical operand types/order to v4.4 characterize_using_two_point()
    *coeff_a = 65536u * (v_high - v_low) / delta;
    *coeff_b = 1024u * (v_low * high - v_high * low) / delta;  // non-zero on v1 chips!
  } else if (version == 2) {
    int tag = esp_efuse_rtc_table_get_tag(2, ADC_UNIT_1, atten, RTCCALIB_V2_PARAM_VHIGH);
    uint32_t high = (uint32_t)esp_efuse_rtc_table_get_parsed_efuse_value(tag, false);
    if (high != 0) *coeff_a = 65536u * v_high / high;
    // v4.4: coeff_b = 0
  }
}
#endif
// ESP32-S3 & ESP32-C3 coefficient extraction matching IDF V4
#if CONFIG_IDF_TARGET_ESP32S3 || CONFIG_IDF_TARGET_ESP32C3
#include "hal/adc_types.h"
#include "esp_efuse_rtc_calib.h"

static void getLegacyAdcCoeffs(uint32_t *coeff_a, uint32_t *coeff_b) {
  *coeff_a = 0;
  *coeff_b = 0;  // v4.4: coeff_b = 0 on both targets
  int ver = esp_efuse_rtc_calib_get_ver();
  if (ver != 1) return;  // v4.4: ESP_ADC_CAL_VAL_NOT_SUPPORTED

  uint32_t digi = 0, voltage = 0;
  // C3 ignores the unit arg (V1 calib exists only for ADC1); S3 uses it
  esp_err_t ret = esp_efuse_rtc_calib_get_cal_voltage(ver, ADC_UNIT_1, ADC_ATTEN_DB_12, &digi, &voltage);
  if (ret != ESP_OK || digi == 0) return;

  #if CONFIG_IDF_TARGET_ESP32S3
  *coeff_a = 1000000u * voltage / digi;  // v4.4 S3: coeff_a_scaling = 1000000
  #else
  *coeff_a = 65536u * voltage / digi;    // v4.4 C3: coeff_a_scaling = 65536
  #endif
}
#endif // S3 or C3
#else // not ESP32, S2, C3 or S3 and V5: read data from efuse BLOCK2 as salt
#include "esp_efuse.h"
uint32_t get_calib_entropy(void) {
  // Bytes 0-15 are OPTIONAL_UNIQUE_ID, which may be all-zero (undocumented feature)
  // Bytes 16+ fall in the calibration-trim region (temp calib, ADC init codes, etc.),
  // which IS reliably burned on every chip and varies die-to-die due to manufacturing variance.
  uint8_t sys_data[32] = {0};
  esp_efuse_read_block(EFUSE_BLK2, sys_data, 0, sizeof(sys_data) * 8); // size is in bits
  uint32_t entropy = 0;
  for (int i = 16; i < 32; i++) entropy = entropy * 16777619u ^ sys_data[i];
  return entropy;
}
#endif // ESP32, S2, C3, S3
// AI: end

String generateDeviceFingerprint() {
  uint32_t fp[2] = {0, 0}; // create 64 bit fingerprint
  esp_chip_info_t chip_info;
  esp_chip_info(&chip_info);
  esp_efuse_mac_get_default((uint8_t*)fp);
  fp[1] ^= ESP.getFlashChipSize();
  fp[0] ^= chip_info.revision | (chip_info.model << 16);

  #if CONFIG_IDF_TARGET_ESP32 || CONFIG_IDF_TARGET_ESP32S2 || CONFIG_IDF_TARGET_ESP32C3 || CONFIG_IDF_TARGET_ESP32S3
  uint32_t coeff_a = 0, coeff_b = 0;
  // get equivalent to legacy V4 adc coefficients without using the deprecated esp_adc_cal_characterize()
  getLegacyAdcCoeffs(&coeff_a, &coeff_b); // use ADC calibration coefficients
  fp[0] ^= coeff_a;
  fp[1] ^= coeff_b; // note: is zero on S3 and C3 as well as S2 "v2"
  #if CONFIG_IDF_TARGET_ESP32
  // Mix in the pre-calculated LUT XOR sums to match pre 17.0 fingerprint
  fp[0] ^= LUT_ADC1_LOW_XOR_8;
  fp[1] ^= LUT_ADC1_HIGH_XOR_8;
  #endif // ESP32

  #else  // ESP32 family but not classic ESP32, S2, S3 or C3
  fp[0] ^= get_calib_entropy(); // add BLOCK2 efuse values containing calibration data
  fp[0] ^= chip_info.features | chip_info.cores << 16; // some extra salt
  fp[1] ^= ESP.getFlashSourceFrequencyMHz() | ESP.getFlashClockDivider() << 8 ;
  #endif
  char fp_string[17];  // 16 hex chars + null terminator
  sprintf(fp_string, "%08X%08X", fp[1], fp[0]);
  return String(fp_string);
}
#else // ESP8266
String generateDeviceFingerprint() {
  uint32_t fp[2] = {0, 0}; // create 64 bit fingerprint
  WiFi.macAddress((uint8_t*)&fp); // use MAC address as fingerprint base
  fp[0] ^= ESP.getFlashChipId();
  fp[1] ^= ESP.getFlashChipSize() | ESP.getFlashChipVendorId() << 16;
  char fp_string[17];  // 16 hex chars + null terminator
  sprintf(fp_string, "%08X%08X", fp[1], fp[0]);
  return String(fp_string);
}
#endif

// Generate a device ID based on SHA1 hash of MAC address salted with other unique device info
// Returns: original SHA1 + last 2 chars of double-hashed SHA1 (42 chars total)
String getDeviceId() {
  static String cachedDeviceId = "";
  if (cachedDeviceId.length() > 0) return cachedDeviceId;
  // The device string is deterministic as it needs to be consistent for the same device, even after a full flash erase
  // MAC is salted with other consistent device info to avoid rainbow table attacks.
  // If the MAC address is known by malicious actors, they could precompute SHA1 hashes to impersonate devices,
  // but as WLED developers are just looking at statistics and not authenticating devices, this is acceptable.
  // If the usage data was exfiltrated, you could not easily determine the MAC from the device ID without brute forcing SHA1

  String firstHash = computeSHA1(generateDeviceFingerprint());

  // Second hash: SHA1 of the first hash
  String secondHash = computeSHA1(firstHash);

  // Concatenate first hash + last 2 chars of second hash
  cachedDeviceId = firstHash + secondHash.substring(38);

  return cachedDeviceId;
}
#endif // V5/V6 workaround

