#pragma once

#include "wled.h"
#include "sd_adapter_compat.h"

// True if the path ends with the given extension, e.g. ".fseq". Upper and lower case are treated as equal.
inline bool FSEQ_hasExtension(const String &path, const char *extension) {
  const size_t extensionLen = strlen(extension);
  if (path.length() < extensionLen) return false;
  return strcasecmp(path.c_str() + path.length() - extensionLen, extension) == 0;
}

// Name used while a file is still being written. It is neither listed as a sequence nor unpacked.
inline String FSEQ_tempPath(const String &path) { return path + ".part"; }

// Moves a completely written temporary file to its final name.
// An existing file is only given up once the new one is in place. Returns false if the old state was kept.
inline bool FSEQ_commitTempFile(const String &tempPath, const String &path) {
  const String backupPath = path + ".bak";
  const bool replacesFile = SD_ADAPTER.exists(path);

  if (replacesFile) {
    if (SD_ADAPTER.exists(backupPath)) SD_ADAPTER.remove(backupPath);
    if (!SD_ADAPTER.rename(path, backupPath)) {
      SD_ADAPTER.remove(tempPath);
      return false;
    }
  }

  if (!SD_ADAPTER.rename(tempPath, path)) {
    if (replacesFile) SD_ADAPTER.rename(backupPath, path);
    SD_ADAPTER.remove(tempPath);
    return false;
  }

  if (replacesFile) SD_ADAPTER.remove(backupPath);
  return true;
}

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
