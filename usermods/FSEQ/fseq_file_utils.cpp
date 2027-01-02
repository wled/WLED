#include "fseq_file_utils.h"
#include "fseq_player.h"
#include <new>

namespace {
// More files than slider positions, because FPP starts files by name.
constexpr uint16_t MAX_LISTED_FILES = 128;
constexpr char BACKUP_EXTENSION[] = ".bak";

struct ListedFile {
  String path;
  int8_t position; // on the slider of the effect, -1 if it cannot be selected there
};

// The list is used by the effect (loop task) and by the web pages (web server task).
SemaphoreHandle_t listMutex = xSemaphoreCreateMutex();

class ListLock {
public:
  ListLock() { xSemaphoreTake(listMutex, portMAX_DELAY); }
  ~ListLock() { xSemaphoreGive(listMutex); }
  ListLock(const ListLock &) = delete;
  ListLock &operator=(const ListLock &) = delete;
};

ListedFile *listedFiles = nullptr; // MAX_LISTED_FILES entries, allocated by the first scan and then kept
uint16_t listedFileCount = 0;
volatile bool listOutdated = true;

void insertSorted(const String &path) {
  if (listedFileCount >= MAX_LISTED_FILES) return;
  uint16_t pos = listedFileCount++;
  for (; pos > 0 && strcasecmp(path.c_str(), listedFiles[pos - 1].path.c_str()) < 0; pos--) {
    listedFiles[pos].path = listedFiles[pos - 1].path;
  }
  listedFiles[pos].path = path;
}

// The number in the name is the slider position. Files without a number follow after the highest number.
// If a number is used twice, the first file in alphabetical order gets it.
void assignPositions() {
  bool used[FSEQ_SLIDER_POSITIONS] = {};
  int next = 0;
  for (uint16_t i = 0; i < listedFileCount; i++) {
    const int number = FSEQ_numberOf(listedFiles[i].path);
    listedFiles[i].position = -1;
    if (number < 0 || used[number]) continue;
    used[number] = true;
    listedFiles[i].position = number;
    if (number >= next) next = number + 1;
  }
  for (uint16_t i = 0; i < listedFileCount && next < FSEQ_SLIDER_POSITIONS; i++) {
    if (FSEQ_numberOf(listedFiles[i].path) < 0) listedFiles[i].position = next++;
  }
}

// Reads the SD root again if files were changed. The caller must hold the lock.
void updateList() {
  if (!listOutdated) return;
  if (!listedFiles) listedFiles = new (std::nothrow) ListedFile[MAX_LISTED_FILES];
  if (!listedFiles) return;

  listedFileCount = 0;
  File root = SD_ADAPTER.open("/");
  if (!root || !root.isDirectory()) return;

  listOutdated = false; // cleared first, a change during the scan sets it again
  for (File file = root.openNextFile(); file; file = root.openNextFile()) {
    if (!file.isDirectory()) {
      String name = file.name();
      if (!name.startsWith("/")) name = "/" + name;
      if (FSEQ_hasExtension(name, ".fseq")) insertSorted(name);
    }
    file.close();
  }
  assignPositions();
}

// Path of a file in FSEQ_TEMP_DIR that belongs to the given file of the user.
String workPath(const String &path, const char *extension) {
  String name = path.substring(1);
  name.replace("/", "%2f");
  return String(FSEQ_TEMP_DIR "/") + name + extension;
}

// Removes what an interrupted upload left behind. If the power failed while a file was being replaced,
// the previous version is restored.
void cleanTempDir() {
  File dir = SD_ADAPTER.open(FSEQ_TEMP_DIR);
  if (!dir || !dir.isDirectory()) return;
  for (File file = dir.openNextFile(); file; file = dir.openNextFile()) {
    String name = file.name();
    name = name.substring(name.lastIndexOf('/') + 1);
    file.close();
    const String workFile = String(FSEQ_TEMP_DIR "/") + name;

    if (FSEQ_hasExtension(name, BACKUP_EXTENSION)) {
      String original = "/" + name.substring(0, name.length() - strlen(BACKUP_EXTENSION));
      original.replace("%2f", "/");
      if (!SD_ADAPTER.exists(original) && SD_ADAPTER.rename(workFile, original)) {
        listOutdated = true;
        continue;
      }
    }
    SD_ADAPTER.remove(workFile);
  }
}
}  // namespace

void FSEQ_invalidateFileIndexCache() { listOutdated = true; }

bool FSEQ_getFileAtPosition(uint8_t position, String &path) {
  const ListLock lock;
  updateList();
  for (uint16_t i = 0; i < listedFileCount; i++) {
    if (listedFiles[i].position != position) continue;
    path = listedFiles[i].path;
    return true;
  }
  return false;
}

int FSEQ_getPosition(const String &path) {
  const ListLock lock;
  updateList();
  for (uint16_t i = 0; i < listedFileCount; i++) {
    if (listedFiles[i].path.equalsIgnoreCase(path)) return listedFiles[i].position;
  }
  return -1;
}

String FSEQ_findFile(const String &path) {
  if (SD_ADAPTER.exists(path)) return path;
  const String wanted = FSEQ_nameWithoutNumber(path);
  const ListLock lock;
  updateList();
  for (uint16_t i = 0; i < listedFileCount; i++) {
    if (FSEQ_nameWithoutNumber(listedFiles[i].path).equalsIgnoreCase(wanted)) return listedFiles[i].path;
  }
  return path;
}

String FSEQ_uploadTarget(const String &path) {
  if (!FSEQ_hasExtension(path, ".fseq") || FSEQ_numberOf(path) >= 0) return path;
  return FSEQ_findFile(path);
}

bool FSEQ_prepareTempDir() {
  static bool cleaned = false;
  const ListLock lock; // only one task cleans up, and no file is written before that is done
  const bool exists = SD_ADAPTER.exists(FSEQ_TEMP_DIR);
  if (exists && !cleaned) cleanTempDir();
  if (!exists && !SD_ADAPTER.mkdir(FSEQ_TEMP_DIR)) return false;
  cleaned = true; // from now on the folder contains files that are being written
  return true;
}

String FSEQ_tempPath(const String &path) { return workPath(path, ".part"); }

bool FSEQ_commitTempFile(const String &path) {
  const String tempPath = FSEQ_tempPath(path);
  const String backupPath = workPath(path, BACKUP_EXTENSION);
  const bool replacesFile = SD_ADAPTER.exists(path);

  if (replacesFile) {
    if (SD_ADAPTER.exists(backupPath)) SD_ADAPTER.remove(backupPath);
    if (FSEQPlayer::isFileInUse(path) || !SD_ADAPTER.rename(path, backupPath)) {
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
  FSEQ_invalidateFileIndexCache();
  return true;
}

// Returns the file that uses the number, or an empty string. The given file itself is not considered.
static String findNumberOwner(int number, const String &except) {
  const ListLock lock;
  updateList();
  for (uint16_t i = 0; i < listedFileCount; i++) {
    const String &path = listedFiles[i].path;
    if (FSEQ_numberOf(path) == number && !path.equalsIgnoreCase(except)) return path;
  }
  return String();
}

bool FSEQ_renameFile(const String &from, const String &to, int &statusCode, String &message) {
  statusCode = 400;
  if (!FSEQ_hasExtension(from, ".fseq") || !FSEQ_hasExtension(to, ".fseq")) {
    message = F("Only .fseq files can be renamed");
    return false;
  }

  const String name = to.substring(1);
  if (FSEQ_nameWithoutNumber(to).length() <= strlen(".fseq")) {
    message = F("The name is empty");
    return false;
  }
  if (name.length() > FSEQ_MAX_NAME_LENGTH) {
    message = F("The name is too long, FPP supports 64 characters");
    return false;
  }
  for (unsigned i = 0; i < name.length(); i++) {
    if ((uint8_t)name[i] >= ' ' && !strchr("\\/:*?\"<>|", name[i])) continue;
    message = F("These characters are not allowed: \\ / : * ? \" < > |");
    return false;
  }

  if (!SD_ADAPTER.exists(from)) {
    statusCode = 404;
    message = F("File not found");
    return false;
  }
  if (FSEQPlayer::isFileInUse(from)) {
    statusCode = 423;
    message = F("The file is playing, stop it first");
    return false;
  }

  statusCode = 409;
  if (!to.equalsIgnoreCase(from) && SD_ADAPTER.exists(to)) {
    message = F("A file with this name already exists");
    return false;
  }
  const int number = FSEQ_numberOf(to);
  if (number >= 0 && number != FSEQ_numberOf(from)) {
    const String owner = findNumberOwner(number, from);
    if (owner.length() > 0) {
      message = "This number is already used by " + owner.substring(1);
      return false;
    }
  }

  if (!SD_ADAPTER.rename(from, to)) {
    statusCode = 500;
    message = F("Rename failed");
    return false;
  }
  FSEQ_invalidateFileIndexCache();
  statusCode = 200;
  message = F("File renamed");
  return true;
}
