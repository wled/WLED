#pragma once

#include "wled.h"
#include "sd_adapter_compat.h"

// True if the path ends with the given extension, e.g. ".fseq". Upper and lower case are treated as equal.
inline bool FSEQ_hasExtension(const String &path, const char *extension) {
  const size_t extensionLen = strlen(extension);
  if (path.length() < extensionLen) return false;
  return strcasecmp(path.c_str() + path.length() - extensionLen, extension) == 0;
}

// The effect selects files with the slider custom3, which can only store 0-31.
constexpr uint8_t FSEQ_SLIDER_POSITIONS = 32;
// FPP sync packets carry at most 64 characters of the file name.
constexpr size_t FSEQ_MAX_NAME_LENGTH = 64;

// Returns the number a file name starts with, e.g. 2 for "/02_Fate.fseq", or -1 if it has none.
// A number is two digits from 00 to 31, followed by '_', '-' or a space.
inline int FSEQ_numberOf(const String &path) {
  const char *name = path.c_str();
  if (*name == '/') name++;
  if (!isdigit((unsigned char)name[0]) || !isdigit((unsigned char)name[1])) return -1;
  if (name[2] != '_' && name[2] != '-' && name[2] != ' ') return -1;
  if (name[3] == '\0' || name[3] == '.') return -1; // nothing left except the extension
  const int number = (name[0] - '0') * 10 + (name[1] - '0');
  return number < FSEQ_SLIDER_POSITIONS ? number : -1;
}

// "/02_Fate.fseq" and "/Fate.fseq" both give "Fate.fseq".
inline String FSEQ_nameWithoutNumber(const String &path) {
  const unsigned start = path.startsWith("/") ? 1 : 0;
  return path.substring(FSEQ_numberOf(path) < 0 ? start : start + 3);
}

// Files are written to this folder first and moved to their final place when they are complete.
// Everything in it belongs to this usermod, so files of the user are never overwritten or deleted by accident.
#define FSEQ_TEMP_DIR "/.fseq-tmp"

// Creates the folder if needed. The first call also cleans up after a power loss.
// Must be called before a temporary file is written. Returns false if there is no usable SD card.
bool FSEQ_prepareTempDir();

// Name used while the given file is still being written.
String FSEQ_tempPath(const String &path);

// Moves the completely written temporary file to its final name.
// An existing file is only given up once the new one is in place. Returns false if the old state was kept.
bool FSEQ_commitTempFile(const String &path);

// Must be called after files in the SD root were changed.
void FSEQ_invalidateFileIndexCache();

// Gets the file at a slider position. Returns false if there is none.
bool FSEQ_getFileAtPosition(uint8_t position, String &path);

// Returns the slider position of a file, or -1 if it cannot be selected with the slider.
int FSEQ_getPosition(const String &path);

// Finds the file FPP asks for. The number may differ, because it can be changed on this device.
// Returns the given path if there is no such file.
String FSEQ_findFile(const String &path);

// Returns the path an uploaded file is stored under. "Fate.fseq" replaces an existing "02_Fate.fseq" and keeps
// its number. A file that is sent with a number is stored exactly as it is named.
String FSEQ_uploadTarget(const String &path);

// Renames a sequence in the SD root. Sets the HTTP status and a message, also if it fails.
bool FSEQ_renameFile(const String &from, const String &to, int &statusCode, String &message);

// Checks if a request may change files on the SD card, with the same rules as the WLED file editor.
// Returns nullptr if it may, otherwise the reason. statusCode is set to the matching HTTP status.
inline const char *FSEQ_denyFileChange(AsyncWebServerRequest *request, int &statusCode) {
  if (!isTrustedSource(request)) {
    statusCode = 403;
    return "Cross-site request blocked.";
  }
  if (!correctPIN) {
    statusCode = 401;
    return "Please unlock settings using PIN code!";
  }
  return nullptr;
}
