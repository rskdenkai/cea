#ifndef CEA_CORE_ASSET_KINDS_H
#define CEA_CORE_ASSET_KINDS_H

#include <vector>

namespace cea {

enum class AssetKind {
  kB1 = 0,
  kB2,
  kW1,
  kW2,
  kT1,
  kT2,
  kMask,
  kCount
};

const char* AssetSuffix(AssetKind kind);
const char* AssetLabelKey(AssetKind kind);
std::vector<AssetKind> AllAssetKinds();

}

#endif
