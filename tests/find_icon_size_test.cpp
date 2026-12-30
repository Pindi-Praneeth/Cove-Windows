#include "find_icon_size.h"
#include <cassert>
#include <limits>
using namespace cove::find_art::size;
int main(){
 static_assert(Bucket(96)==32 && Bucket(120)==48 && Bucket(144)==48 && Bucket(192)==64);
 static_assert(Bucket(1000)==64 && Bucket(-1)==32);
 static_assert(Normalize(33)==48 && Normalize(1000)==64 && Normalize(-100)==32);
 static_assert(kMaxCacheBytes==512*1024 && Bytes(32)==4096 && Bytes(48)==9216);
 static_assert(!Full(31) && Full(32) && Full(33));
 assert(Bucket(std::numeric_limits<float>::quiet_NaN())==32);
}
