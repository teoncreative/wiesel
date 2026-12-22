// Bits of InstanceData.materialFlags: the texture slots the bound material
// fills. Mirrors MaterialTextureFlag in w_utils.h.
const uint kMaterialFlagHasTexture = 1u << 0;
const uint kMaterialFlagHasNormalMap = 1u << 1;
const uint kMaterialFlagHasSpecularMap = 1u << 2;
const uint kMaterialFlagHasHeightMap = 1u << 3;
const uint kMaterialFlagHasAlbedoMap = 1u << 4;
const uint kMaterialFlagHasRoughnessMap = 1u << 5;
const uint kMaterialFlagHasMetallicMap = 1u << 6;
const uint kMaterialFlagHasOpacityMap = 1u << 7;
