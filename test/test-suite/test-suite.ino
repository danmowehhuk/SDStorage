#include <avr/wdt.h>
#include <SDStorage.h>
#include <StreamableDTO.h>
#include <TestTool.h>
#include "SDStorageTestHelper.h"
#include "HardwareTests.h"

#ifndef OVERRIDE_PINS
  #ifndef SD_CS_PIN
  #define SD_CS_PIN 53
  #endif
#endif

static const char TESTROOT[] PROGMEM = "TESTROOT";

SDStorage sdStorage(SD_CS_PIN, TESTROOT, true, errFunction);

// The card primitives HardwareTests.h needs, through SdFat
SdFat* sdFat = helper.getSdFat(&sdStorage);
File cardFile;

bool cardExists(const char* path) {
  return sdFat->exists(path);
}

bool cardRemove(const char* path) {
  return sdFat->remove(path);
}

bool cardRmdir(const char* path) {
  return sdFat->rmdir(path);
}

bool cardDirEmpty(const char* path) {
  File dir = sdFat->open(path);
  bool empty = dir && !dir.openNextFile();
  dir.close();
  return empty;
}

bool cardMkdir(const char* path) {
  return sdFat->mkdir(path);
}

// SdFat can't make two entries share a chain, so the tests that need it
// report SKIPPED here.
bool cardLink(const char* /*oldPath*/, const char* /*newPath*/) {
  return false;
}

bool cardFreeClusters(uint32_t* count) {
  int32_t free = sdFat->freeClusterCount();
  *count = free;
  return free >= 0;
}

bool cardRead(const char* path, char* buffer, size_t bufferSize) {
  File file = sdFat->open(path, O_RDONLY);
  if (!file) return false;
  int read = file.read(buffer, bufferSize - 1);
  buffer[read > 0 ? read : 0] = '\0';
  file.close();
  return read >= 0;
}

bool cardWriteBegin(const char* path) {
  cardFile = sdFat->open(path, O_WRONLY | O_CREAT | O_TRUNC);
  return cardFile;
}

bool cardWriteChunk(const char* text) {
  return cardFile.write(text, strlen(text)) == strlen(text);
}

bool cardWriteEnd() {
  return cardFile.close();
}

void setup() {
  Serial.begin(9600);
  while (!Serial);

  wdt_disable(); // disable watchdog timer

  // Disable anything else connected to the SPI bus
  const int usbChipSelect = 3;
  pinMode(usbChipSelect, OUTPUT);
  digitalWrite(usbChipSelect, HIGH);

  // Not run by the maintainer: the dev board's SD chip-select pin isn't an
  // Arduino pin, and SimulIDE has no SD card. The same tests run on hardware
  // in ../test-suite-avr.
  TestFunction tests[] = {
    testBegin,
    testExists_absentFile,
    testMkdir,
    testSaveLoadErase,
    testLoad_statusesOnCard,
    testCreateFile_empty,
    testCreateFile_inDirectory,
    testSimpleStorage,
    testSimpleStorage_makesDirs,
    testPurge,
    testIndexUpsertLookupRemove,
    testCreateIndex,
    testIdxRename_toLastKey,
    testIdxRename_toExistingLaterKey,
    testIdxRename_toExistingEarlierKey,
    testIdxUpsert_stopsAtEmptyKey,
    testTransaction_writeAfterFailedRename,
    testIdx_largeIndex,
    testTransaction_erase,
    testTransaction_success,
    testTransaction_abort,
    testIdxCheck_onCard,
    testSeqCheck_onCard,
    testListDir_onCard,
    testIdxClear_rebuildsDamagedIndex,
    testSeqCurrentNext,
    testSeqPeekNext_matchesNextInTxn,
    testFsckRecoversStaleTransaction,
    testFsck,
    testTransaction_repeatFileEdit,
    testTransaction_repeatFileAndIndexEdits,
    testTransaction_repeatFileIndexAndSequenceEdits,
    testFsck_tornSaveKeepsSavedFile,
    testFsck_tornTxnToCommitRename,
    testFsck_tornWorkDirMove,
    testFsck_uncleanableWorkDirMovesToLost,
    testFsck_unappliableEntryIsLost,
    testFsck_damagedCommitFileMovesWorkDir,
    testMoveToLost_onCard,
    testMoveToLost_largeFileIsQuick,
    testListDir_moveToLostWhileListing,
    testPurge_keepsLostDir,
    testReadCardCid_sameTwice
  };

  runTestSuiteShowMem(tests, before, nullptr);
}


void loop() {}

