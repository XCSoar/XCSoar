// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

class ProfileMap;

namespace Profile {

/**
 * The file a setting is stored in.  All of them are loaded into the
 * one in-memory profile map; the owner only decides where a key is
 * written.
 */
enum class Store : uint8_t {
  /** the shareable look, "profiles/NAME.prf" */
  PROFILE,

  /** who is flying, "pilots/NAME.xpl" */
  PILOT,

  /** where: map, waypoints, airspace and home, "regions/NAME.xcr" */
  REGION,

  /**
   * this computer and what it is plugged into, and the plane it is
   * used in, "devices/NAME.xcd"
   */
  DEVICE,

  /** what varies between launches, "xcsoar-session.txt" */
  SESSION,

  COUNT,
};

/**
 * Which file owns this key?  Returns std::nullopt for a name that
 * this version does not know.
 *
 * To move a setting to another file, change its row in the table:
 * LoadStores() still reads the value from the old file,
 * SyncStores() writes it to the new one and DropMovedKeys() removes
 * it from the old.
 */
[[gnu::pure]]
std::optional<Store>
GetKeyStore(std::string_view key) noexcept;

using NativeKeyPredicate = bool (*)(std::string_view key) noexcept;

/**
 * The in-memory contents of one store file.
 */
struct StoreImage {
  ProfileMap *image;

  /**
   * Keys of the file that are not profile settings and never enter
   * the profile map; may be nullptr.
   */
  NativeKeyPredicate is_native = nullptr;

  [[gnu::pure]]
  bool IsNative(std::string_view key) const noexcept {
    return is_native != nullptr && is_native(key);
  }
};

/** One image per #Store, indexed by it. */
using StoreImages = std::array<StoreImage, std::size_t(Store::COUNT)>;

/**
 * Copy all store files into the profile map.  When a key is in more
 * than one of them, the file of its owner wins; without one, local
 * files win over shared ones.
 */
void
LoadStores(ProfileMap &map, const StoreImages &images) noexcept;

/**
 * Is this the file the key is saved to?  A key without an owner
 * stays in the file it was read from; a new one goes to
 * #Store::PROFILE.
 */
[[gnu::pure]]
bool
BelongsTo(const StoreImages &images, Store store,
          std::string_view key) noexcept;

/**
 * Make the images match the profile map: each takes over the keys
 * its store owns and loses the ones that were removed from the map.
 * An image is marked modified only if its contents changed.
 *
 * A key without an owner stays in the file it was read from; a new
 * one goes to #Store::PROFILE.
 *
 * A key that has moved to another store is kept in its old file as
 * well, until DropMovedKeys().
 */
void
SyncStores(const StoreImages &images, const ProfileMap &map) noexcept;

/**
 * Does a file still hold a key that SyncStores() has copied to the
 * store that owns it now?
 */
[[gnu::pure]]
bool
HasMovedKeys(const StoreImages &images) noexcept;

/**
 * Remove those keys from their old files.  To be called after the
 * files of their new owners were written, so that a failed write
 * loses nothing.
 */
void
DropMovedKeys(const StoreImages &images) noexcept;

} // namespace Profile
