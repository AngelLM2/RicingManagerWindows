#pragma once

#include <cstddef>
#include <cstdint>

// Every limit applied to external input lives here (docs/06 §4, docs/12 §6, docs/08 §3 rule 8).
namespace rmw::limits
{

// Packages (.rice / .rmwp)
inline constexpr std::size_t kPackageMaxEntries = 1'000;
inline constexpr std::uint64_t kPackageMaxTotalBytes = 1ull << 30; // 1 GiB, counted as decompressed
inline constexpr std::uint32_t kPackageMaxCompressionRatio = 100;
inline constexpr std::uint64_t kVideoMaxBytes = 512ull << 20;
inline constexpr std::uint64_t kImageMaxBytes = 64ull << 20;
inline constexpr std::uint64_t kCursorMaxBytes = 1ull << 20;
inline constexpr std::uint64_t kInfMaxBytes = 64ull << 10;
inline constexpr std::uint64_t kSoundMaxBytes = 10ull << 20; // a .wav of a sound event (M14)
inline constexpr std::uint64_t kIconMaxBytes = 4ull << 20;   // an .ico of an icon pack (M14)
inline constexpr std::size_t kRiceMaxIconApps = 128;          // [icons.apps] programs (M14)
inline constexpr std::uint64_t kManifestMaxBytes = 64ull << 10; // rice.toml, plugin.toml
inline constexpr std::size_t kPathComponentMaxChars = 255;
inline constexpr std::size_t kRelativePathMaxChars = 160;

// Images
inline constexpr std::uint32_t kImageMaxSide = 16'384;
inline constexpr std::uint64_t kImageMaxPixels = 64ull * 1000 * 1000;
inline constexpr std::uint32_t kAnimatedImageMaxSide = 4'096;

// 3D models (.glb), for a companion of one's own. Counted as drawn: a shape used twice counts twice.
inline constexpr std::uint64_t kModelMaxBytes = 64ull << 20;
inline constexpr std::size_t kModelJsonMaxBytes = 8u << 20;
inline constexpr std::size_t kModelJsonMaxElements = 500'000;
inline constexpr std::size_t kModelMaxVertices = 500'000;
inline constexpr std::size_t kModelMaxTriangles = 500'000;
inline constexpr std::size_t kModelMaxPieces = 1'024;
inline constexpr std::size_t kModelMaxNodes = 4'096;
inline constexpr std::size_t kModelMaxDepth = 128; // of the tree of nodes
inline constexpr std::size_t kModelMaxSkins = 64;
inline constexpr std::size_t kModelMaxJoints = 512; // per skin
inline constexpr std::size_t kModelMaxMaterials = 1'024;
inline constexpr std::size_t kModelMaxTextures = 32;
inline constexpr std::uint32_t kModelMaxTextureSide = 8'192; // in the file; kept much smaller
inline constexpr std::size_t kModelMaxClips = 256;
inline constexpr std::size_t kModelMaxKeys = 1'000'000; // in the clips that are used, all together
inline constexpr float kModelMaxClipSeconds = 600.0F;

// rice.toml / plugin.toml contents
inline constexpr std::size_t kShortTextMaxBytes = 128;  // names, authors, licenses, ids
inline constexpr std::size_t kLongTextMaxBytes = 2'048; // descriptions
inline constexpr std::size_t kRiceMaxMonitorRules = 16;
inline constexpr std::size_t kWallpaperMaxParticleLayers = 8; // per monitor rule
inline constexpr std::uint32_t kParticleMaxCount = 1'000;     // per layer
inline constexpr std::size_t kRiceMaxBars = 16;
inline constexpr std::size_t kBarMaxItemsPerZone = 32;
inline constexpr std::size_t kRiceMaxWidgets = 32; // [[widget]], on the desktop
inline constexpr std::size_t kStartMaxPinned = 24; // our Start menu's pinned apps (M11)
inline constexpr std::size_t kPaletteMaxColors = 64;
inline constexpr std::size_t kRiceMaxPluginRequirements = 64;
inline constexpr std::size_t kConfigValueMaxElements = 1'000; // per plugin/widget config tree

// Structured data
inline constexpr std::size_t kTomlMaxDepth = 32;
inline constexpr std::size_t kJsonMaxDepth = 32;
inline constexpr std::size_t kJsonMaxElements = 100'000;

// IPC
inline constexpr std::size_t kIpcMaxMessageBytes = 1u << 20;

// Plugins
inline constexpr std::size_t kPluginVmMaxBytes = 16u << 20;
inline constexpr std::uint32_t kPluginCallbackMaxMs = 50;
inline constexpr std::uint32_t kPluginMinUpdateIntervalMs = 250;
inline constexpr std::size_t kPluginStorageMaxBytes = 1u << 20;
inline constexpr std::size_t kPluginNetResponseMaxBytes = 1u << 20;

// Updates (the project's releases on GitHub)
inline constexpr std::size_t kUpdateChecksumsMaxBytes = 64u << 10;      // SHA256SUMS.txt
inline constexpr std::uint64_t kUpdateInstallerMaxBytes = 512ull << 20; // one setup.exe
inline constexpr std::size_t kUpdateUrlMaxChars = 8'192;                // a redirect's address is signed: long
inline constexpr int kUpdateMaxRedirects = 5;
inline constexpr std::uint64_t kUpdateStateMaxBytes = 16ull << 10; // <data>\updates\state.json, report.json

// Logging
inline constexpr std::uint64_t kLogFileMaxBytes = 2ull << 20;
inline constexpr std::uint32_t kLogMaxFiles = 5;
inline constexpr std::size_t kLogMessageMaxBytes = 16u << 10;

} // namespace rmw::limits
