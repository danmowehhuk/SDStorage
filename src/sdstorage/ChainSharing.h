#ifndef _SDStorage_ChainSharing_h
#define _SDStorage_ChainSharing_h

#include <stdint.h>

namespace sdstorage {

// Whether two directory entries share one cluster chain, as a rename cut
// short between its two directory writes leaves them.
enum class ChainSharing : uint8_t {
  SEPARATE,  // different chains, or an empty file, which has none
  SHARED,
  UNKNOWN    // an entry couldn't be read
};

}

#endif
