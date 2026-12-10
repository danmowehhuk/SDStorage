#ifndef _SDStorage_FileStatus_h
#define _SDStorage_FileStatus_h

#include <stdint.h>

namespace sdstorage {

// What reading a whole file found.
enum class FileStatus : uint8_t {
  OK,         // it exists, and was read whole
  MISSING,    // there's no such file
  DAMAGED,    // its checksum line is missing, malformed or doesn't match
  REJECTED,   // it's whole, but the DTO refused its contents
  UNREADABLE  // it couldn't be read: a bad name, or the card failed
};

}

#endif
