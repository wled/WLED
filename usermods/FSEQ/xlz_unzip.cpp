#include "wled.h"
#include "xlz_unzip.h"
#include "usermod_fseq.h" // Contains FSEQ playback logic and getter methods for pins
#include "fseq_player.h"
#include "fseq_file_utils.h"

namespace {
constexpr size_t XLZ_BUFFER_SIZE = 8192;

// Owns the unzipLIB work area, a fixed structure of roughly 41 KB, while one archive is unpacked.
// It is too large for the task stack (stack-canary panic in loopTask), and a static instance
// would permanently take this RAM away from the rest of WLED.
class UnzipWorkspace {
public:
  UnzipWorkspace() {
    void* mem = allocate_buffer(sizeof(UNZIP), BFRALLOC_PREFER_PSRAM);
    if (mem) _zip = new (mem) UNZIP;
  }
  ~UnzipWorkspace() {
    if (!_zip) return;
    _zip->~UNZIP();
    p_free(_zip);
  }
  UnzipWorkspace(const UnzipWorkspace&) = delete;
  UnzipWorkspace& operator=(const UnzipWorkspace&) = delete;

  // Returns nullptr if there was not enough memory.
  UNZIP* get() const { return _zip; }

private:
  UNZIP* _zip = nullptr;
};

static String normalizePath(const String& path) {
  if (path.isEmpty()) return String("/");
  if (path[0] == '/') return path;
  return String("/") + path;
}
} // namespace

bool XLZUnzip::hasXLZExtension(const String& path) {
  return FSEQ_hasExtension(path, ".xlz");
}

void* XLZUnzip::openZip(const char* filename, int32_t* size) {
  if (size) *size = 0;

  String path = filename ? String(filename) : String();
  path = normalizePath(path);
  DEBUG_PRINTF("[XLZ] openZip('%s')\n", path.c_str());

  FsHandle* h = new FsHandle();
  h->file = SD_ADAPTER.open(path.c_str(), FILE_READ);

  if (!h->file) {
    delete h;
    DEBUG_PRINTF("[XLZ] Failed to open archive: %s\n", path.c_str());
    return nullptr;
  }

  if (size) *size = static_cast<int32_t>(h->file.size());
  h->pos = 0;
  return h;
}

void XLZUnzip::closeZip(void* p) {
  if (!p) return;
  ZIPFILE* zf = static_cast<ZIPFILE*>(p);
  FsHandle* h = static_cast<FsHandle*>(zf->fHandle);
  if (h) {
    if (h->file) h->file.close();
    delete h;
    zf->fHandle = nullptr;
  }
}

int32_t XLZUnzip::readZip(void* p, uint8_t* buffer, int32_t length) {
  if (!p || !buffer || length <= 0) return 0;

  ZIPFILE* zf = static_cast<ZIPFILE*>(p);
  FsHandle* h = static_cast<FsHandle*>(zf->fHandle);
  if (!h || !h->file) return 0;

  if (h->file.position() != h->pos && !h->file.seek(h->pos)) return 0;

  const int32_t bytesRead = static_cast<int32_t>(h->file.read(buffer, length));
  if (bytesRead > 0) h->pos += bytesRead;
  return bytesRead;
}

int32_t XLZUnzip::seekZip(void* p, int32_t position, int iType) {
  if (!p) return -1;

  ZIPFILE* zf = static_cast<ZIPFILE*>(p);
  FsHandle* h = static_cast<FsHandle*>(zf->fHandle);
  if (!h || !h->file) return -1;

  int32_t newPos = position;
  switch (iType) {
    case SEEK_SET:
      newPos = position;
      break;
    case SEEK_CUR:
      newPos = h->pos + position;
      break;
    case SEEK_END:
      newPos = static_cast<int32_t>(h->file.size()) + position;
      break;
    default:
      return -1;
  }

  if (newPos < 0) newPos = 0;
  if (!h->file.seek(newPos)) return -1;
  h->pos = newPos;
  return h->pos;
}

String XLZUnzip::sanitizeEntryName(const char* rawName) {
  String name = rawName ? String(rawName) : String();
  name.replace('\\', '/');
  name.trim();

  while (name.startsWith("/")) {
    name.remove(0, 1);
  }
  while (name.startsWith("./")) {
    name.remove(0, 2);
  }

  // prevent path traversal on extraction
  if (name.indexOf("../") >= 0 || name == "..") {
    return String();
  }

  return name;
}

bool XLZUnzip::unpackCurrentFile(UNZIP& zip, const String& outputPath, uint32_t expectedSize) {
  if (zip.openCurrentFile() != UNZ_OK) {
    DEBUG_PRINTLN(F("[XLZ] openCurrentFile() failed"));
    return false;
  }

  File out = SD_ADAPTER.open(outputPath.c_str(), FILE_WRITE);
  if (!out) {
    DEBUG_PRINTF("[XLZ] Failed to create output file: %s\n", outputPath.c_str());
    zip.closeCurrentFile();
    return false;
  }

  uint8_t* buffer = static_cast<uint8_t*>(d_malloc(XLZ_BUFFER_SIZE));
  if (!buffer) {
    DEBUG_PRINTLN(F("[XLZ] Failed to allocate unzip buffer"));
    out.close();
    SD_ADAPTER.remove(outputPath.c_str());
    zip.closeCurrentFile();
    return false;
  }

  bool ok = true;
  bool done = false;
  uint32_t written = 0;

  do {
    const int rc = zip.readCurrentFile(buffer, XLZ_BUFFER_SIZE);
    if (rc < 0) {
      DEBUG_PRINTF("[XLZ] readCurrentFile() failed: %d\n", rc);
      ok = false;
      break;
    }

    if (rc == 0) {
      done = true;
    } else {
      if (out.write(buffer, static_cast<size_t>(rc)) != static_cast<size_t>(rc)) {
        DEBUG_PRINTLN(F("[XLZ] Failed while writing decompressed data"));
        ok = false;
        break;
      }

      written += static_cast<uint32_t>(rc);
      delay(1); // yield() would not let the idle task run and reset the watchdog
    }
  } while (!done);

  d_free(buffer);
  out.flush();
  out.close();

  const int closeRc = zip.closeCurrentFile();
  if (closeRc != UNZ_OK) {
    DEBUG_PRINTF("[XLZ] closeCurrentFile() failed: %d\n", closeRc);
    ok = false;
  }

  if (ok && expectedSize > 0 && written != expectedSize) {
    DEBUG_PRINTF("[XLZ] Size mismatch. expected=%lu actual=%lu\n",
                 static_cast<unsigned long>(expectedSize),
                 static_cast<unsigned long>(written));
    ok = false;
  }

  if (!ok) {
    SD_ADAPTER.remove(outputPath.c_str());
  }

  return ok;
}

// True if the current archive entry starts like an FSEQ file.
bool XLZUnzip::isSequenceEntry(UNZIP& zip) {
  static constexpr char FSEQ_MAGIC[4] = {'P', 'S', 'E', 'Q'};
  uint8_t start[sizeof(FSEQ_MAGIC)] = {0};
  if (zip.openCurrentFile() != UNZ_OK) return false;
  const int bytesRead = zip.readCurrentFile(start, sizeof(start));
  zip.closeCurrentFile();
  return bytesRead == (int)sizeof(start) && memcmp(start, FSEQ_MAGIC, sizeof(start)) == 0;
}

bool XLZUnzip::unpackArchive(const String& archivePath, String& finalOutputPath) {
  const String zipPath = normalizePath(archivePath);
  DEBUG_PRINTF("[XLZ] unpackArchive('%s')\n", zipPath.c_str());

  const UnzipWorkspace workspace;
  if (!workspace.get()) {
    // keep the archive, it is picked up again by the next scan
    DEBUG_PRINTF("[XLZ] Not enough memory to unpack (%u bytes needed)\n", (unsigned)sizeof(UNZIP));
    errorFlag = ERR_LOW_MEM;
    return false;
  }
  UNZIP& zip = *workspace.get();

  const int openRc = zip.openZIP(zipPath.c_str(), openZip, closeZip, readZip, seekZip);
  if (openRc != UNZ_OK) {
    DEBUG_PRINTF("[XLZ] openZIP() failed for %s: %d\n", zipPath.c_str(), openRc);
    return false;
  }

  // Look for the sequence, the archive may also contain folders or other files. It is recognized by its
  // content, because the name inside the archive is chosen by the sender and can be a temporary name.
  unz_file_info fileInfo{};
  char entryName[256] = {0};
  bool found = false;
  for (int rc = zip.gotoFirstFile(); rc == UNZ_OK && !found; ) {
    if (zip.getFileInfo(&fileInfo, entryName, sizeof(entryName), nullptr, 0, nullptr, 0) != UNZ_OK) break;
    entryName[sizeof(entryName) - 1] = '\0'; // long names are not terminated by the library
    found = isSequenceEntry(zip);
    if (!found) rc = zip.gotoNextFile();
  }

  if (!found) {
    DEBUG_PRINTLN(F("[XLZ] Archive contains no FSEQ file"));
    zip.closeZIP();
    return false;
  }

  finalOutputPath = zipPath;
  if (hasXLZExtension(finalOutputPath)) {
    finalOutputPath.remove(finalOutputPath.length() - 4);
    finalOutputPath += ".fseq";
  } else {
    const String safeName = sanitizeEntryName(entryName);
    if (safeName.isEmpty()) {
      DEBUG_PRINTLN(F("[XLZ] Invalid filename inside archive"));
      zip.closeZIP();
      return false;
    }
    finalOutputPath = normalizePath(safeName);
    if (!FSEQ_hasExtension(finalOutputPath, ".fseq")) {
      finalOutputPath += ".fseq";
    }
  }

  finalOutputPath = FSEQ_uploadTarget(finalOutputPath); // an existing file keeps its number

  const String tempPath = FSEQ_tempPath(finalOutputPath);
  if (!FSEQ_prepareTempDir()) {
    DEBUG_PRINTLN(F("[XLZ] Cannot create the folder for temporary files"));
    zip.closeZIP();
    return false;
  }

  const uint64_t totalBytes = SD_ADAPTER.totalBytes();
  const uint64_t usedBytes = SD_ADAPTER.usedBytes();
  const uint64_t freeBytes = (totalBytes >= usedBytes) ? (totalBytes - usedBytes) : 0;
  if (fileInfo.uncompressed_size > freeBytes) {
    DEBUG_PRINTF("[XLZ] Not enough free space. need=%lu free=%lu\n",
                 static_cast<unsigned long>(fileInfo.uncompressed_size),
                 static_cast<unsigned long>(freeBytes));
    zip.closeZIP();
    return false;
  }

  DEBUG_PRINTF("[XLZ] Extracting %s -> %s\n", zipPath.c_str(), finalOutputPath.c_str());
  const bool unpacked = unpackCurrentFile(zip, tempPath, static_cast<uint32_t>(fileInfo.uncompressed_size));
  zip.closeZIP();

  // an existing recording is kept until the new one is complete
  return unpacked && FSEQ_commitTempFile(finalOutputPath);
}

bool XLZUnzip::unpackAndDelete(const String& archivePath, String* outFile) {
  DEBUG_PRINTF("[XLZ] raw archivePath='%s'\n", archivePath.c_str());

  const String zipPath = normalizePath(archivePath);
  DEBUG_PRINTF("[XLZ] normalized archivePath='%s'\n", zipPath.c_str());

  if (!hasXLZExtension(zipPath)) {
    DEBUG_PRINTF("[XLZ] Not an .xlz file: %s\n", zipPath.c_str());
    return false;
  }

  if (!SD_ADAPTER.exists(zipPath.c_str())) {
    DEBUG_PRINTF("[XLZ] Archive not found: %s\n", zipPath.c_str());
    return false;
  }

  String finalOutputPath;
  const bool ok = unpackArchive(zipPath, finalOutputPath);
  if (!ok) return false;

  if (!SD_ADAPTER.remove(zipPath.c_str())) {
    DEBUG_PRINTF("[XLZ] Extracted, but could not delete archive: %s\n", zipPath.c_str());
  }

  if (outFile) {
    *outFile = finalOutputPath;
  }

  DEBUG_PRINTF("[XLZ] Done: %s\n", finalOutputPath.c_str());
  return true;
}

uint8_t XLZUnzip::processAllPendingXLZ() {
  DEBUG_PRINTLN("[XLZ] processAllPendingXLZ() entered");

  File root = SD_ADAPTER.open("/");
  if (!root || !root.isDirectory()) {
    DEBUG_PRINTLN("[XLZ] failed to open root directory");
    return 0;
  }

  uint8_t count = 0;
  File file = root.openNextFile();
  while (file) {
    String path = String(file.name());
    path = normalizePath(path);
    DEBUG_PRINTF("[XLZ] found entry: %s\n", path.c_str());

    const bool isDir = file.isDirectory();
    file.close();

    if (!isDir && hasXLZExtension(path)) {
      DEBUG_PRINTF("[XLZ] unpacking: %s\n", path.c_str());
      if (unpackAndDelete(path, nullptr)) {
        ++count;
      }
    }

    file = root.openNextFile();
    delay(1);
  }

  root.close();
  DEBUG_PRINTF("[XLZ] processAllPendingXLZ() done, count=%u\n", count);
  return count;
}
