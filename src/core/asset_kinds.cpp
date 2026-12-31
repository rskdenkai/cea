#include "asset_kinds.h"

#include "ui_keys.h"

namespace cea {

const char* AssetSuffix(AssetKind kind) {
  switch (kind) {
    case AssetKind::kB1:   return "b1";
    case AssetKind::kB2:   return "b2";
    case AssetKind::kW1:   return "w1";
    case AssetKind::kW2:   return "w2";
    case AssetKind::kT1:   return "t1";
    case AssetKind::kT2:   return "t2";
    case AssetKind::kMask: return "mask";
    default:               return "";
  }
}

const char* AssetLabelKey(AssetKind kind) {
  switch (kind) {
    case AssetKind::kB1:   return keys::kLabelAssetB1;
    case AssetKind::kB2:   return keys::kLabelAssetB2;
    case AssetKind::kW1:   return keys::kLabelAssetW1;
    case AssetKind::kW2:   return keys::kLabelAssetW2;
    case AssetKind::kT1:   return keys::kLabelAssetT1;
    case AssetKind::kT2:   return keys::kLabelAssetT2;
    case AssetKind::kMask: return keys::kLabelAssetMask;
    default:               return "";
  }
}

std::vector<AssetKind> AllAssetKinds() {
  std::vector<AssetKind> result;
  for (int i = 0; i < static_cast<int>(AssetKind::kCount); ++i) {
    result.push_back(static_cast<AssetKind>(i));
  }
  return result;
}

}
