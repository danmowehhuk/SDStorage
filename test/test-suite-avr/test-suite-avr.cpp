// test/test-suite-avr/test-suite-avr.cpp
//
// Real-hardware AVR build of the tests in ../test-suite/HardwareTests.h -
// exercises StorageProvider's real methods (through SDStorage's public
// API) against an actual SD card over BareMetalHAL's SPI/FatFs driver.
// SimulIDE cannot simulate an SD card, so this is not SimulIDE-
// verifiable (same constraint as BareMetalHAL's own sd-basic-avr
// example). The card must already carry a FAT12/16/32 filesystem -
// this build has f_mkfs() disabled and exFAT unsupported.
#include <BareMetalHAL.h>
#include <TestTool.h>
#include <SDStorage.h>
#include <StreamableDTO.h>
#include "avr/fatfs/ff.h"
#include "avr/fatfs/ffext.h"

using namespace BareMetalHAL;

#include "../test-suite/HardwareTests.h"

// Hardware SPI is SCK=PB1/MOSI=PB2/MISO=PB3 (verified against
// pins_arduino.h). The SD card's chip-select pin depends on the board,
// so build.sh's -c option passes it in as SD_CS_PORT and SD_CS_BIT.
#if !defined(SD_CS_PORT) || !defined(SD_CS_BIT)
#error "Build with ./build.sh -c <port><bit> (e.g. -c E6) for the SD card's chip-select pin"
#endif
static const uint8_t SD_CS_PIN = pin(Port::SD_CS_PORT, SD_CS_BIT);

static const char TESTROOT[] PROGMEM = "TESTROOT";

SDStorage sdStorage(SD_CS_PIN, TESTROOT, true, errFunction);

// The card primitives HardwareTests.h needs, through FatFs
FIL cardFile;

bool cardExists(const char* path) {
  FILINFO fno;
  return f_stat(path, &fno) == FR_OK;
}

bool cardRemove(const char* path) {
  return f_unlink(path) == FR_OK;
}

bool cardMkdir(const char* path) {
  return f_mkdir(path) == FR_OK;
}

bool cardLink(const char* oldPath, const char* newPath) {
  return f_link(oldPath, newPath) == FR_OK;
}

bool cardRmdir(const char* path) {
  return f_unlink(path) == FR_OK;
}

bool cardDirEmpty(const char* path) {
  FATFS_DIR dir;
  FILINFO fno;
  if (f_opendir(&dir, path) != FR_OK) return false;
  bool empty = f_readdir(&dir, &fno) == FR_OK && fno.fname[0] == 0;
  f_closedir(&dir);
  return empty;
}

bool cardFreeClusters(uint32_t* count) {
  FATFS* fs;
  DWORD free;
  bool counted = f_getfree("", &free, &fs) == FR_OK;
  *count = free;
  return counted;
}

bool cardRead(const char* path, char* buffer, size_t bufferSize) {
  FIL fil;
  if (f_open(&fil, path, FA_READ) != FR_OK) return false;
  UINT read;
  bool success = f_read(&fil, buffer, bufferSize - 1, &read) == FR_OK;
  buffer[success ? read : 0] = '\0';
  return f_close(&fil) == FR_OK && success;
}

bool cardWriteBegin(const char* path) {
  return f_open(&cardFile, path, FA_CREATE_ALWAYS | FA_WRITE) == FR_OK;
}

bool cardWriteChunk(const char* text) {
  UINT written;
  return f_write(&cardFile, text, strlen(text), &written) == FR_OK && written == strlen(text);
}

bool cardWriteEnd() {
  return f_close(&cardFile) == FR_OK;
}

int main() {
  Uart0::begin(9600);
  timingInit();
  // PB0 is this chip's hardware SS pin, so it needs its own OUTPUT
  // configuration even when the card's CS is another pin - and it must happen BEFORE
  // spiBegin(), not after: spiBegin() writes MSTR=1 to SPCR, and if SS
  // is still an input reading LOW at that exact moment, the hardware
  // immediately clears MSTR back to 0 (auto-switch to Slave mode, per
  // the datasheet) - configuring PB0 OUTPUT afterward doesn't undo
  // that. Confirmed as a real hang on real hardware from getting this
  // ordering backwards.
  pinMode(pin(Port::B, 0), OUTPUT);
  spiBegin(pin(Port::B, 1), pin(Port::B, 2), pin(Port::B, 3));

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
  runTestSuiteShowMem(tests, before);

  while (true) {}
  return 0;
}
