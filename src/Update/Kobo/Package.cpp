// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Package.hpp"
#include "Operation/Cancelled.hpp"
#include "Operation/Operation.hpp"
#include "io/FileOutputStream.hxx"
#include "io/FileReader.hxx"
#include "io/TarArchive.hpp"
#include "lib/sodium/SHA256.hxx"
#include "lib/zlib/GunzipReader.hxx"
#include "system/Path.hpp"

#include <sodium/core.h>
#include <sodium/crypto_sign.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <string_view>

static constexpr std::string_view KOBO_PACKAGE_SIGNATURE_CONTEXT =
  "XCSoar KoboRoot.tgz signature v1\n";

/** the gzip FLG bit of the FEXTRA field */
static constexpr unsigned GZIP_FEXTRA = 0x04;

/**
 * ID1 ID2 CM FLG MTIME XFL OS, XLEN, then the subfield: SI1 SI2 LEN
 * and the signature.
 */
static constexpr std::size_t SIGNED_HEADER_SIZE =
  10 + 2 + 4 + crypto_sign_BYTES;

/**
 * More than a KoboRoot.tgz unpacks to (about 60 MB), so a broken
 * package cannot keep the Kobo busy for long.
 */
static constexpr uint_least64_t MAX_UNPACKED_SIZE = 512 * 1024 * 1024;

static void
CheckCancelled(OperationEnvironment &env)
{
  if (env.IsCancelled())
    throw OperationCancelled{};
}

KoboPackageSignature
VerifyKoboPackageSignature(Path package, std::span<const std::byte, 32> key,
                           OperationEnvironment &env)
{
  FileReader file{package};

  std::array<std::byte, SIGNED_HEADER_SIZE> header;
  file.ReadFull(header);

  const auto byte = [&header](std::size_t i){
    return std::to_integer<unsigned>(header[i]);
  };

  if (!(byte(3) & GZIP_FEXTRA) || byte(12) != 'X' || byte(13) != 'S')
    return KoboPackageSignature::MISSING;

  /* the header must be exactly what sign_kobo_package.py writes;
     anything else in it would not be signed */
  if (byte(0) != 0x1f || byte(1) != 0x8b || byte(2) != 8 ||
      byte(3) != GZIP_FEXTRA ||
      (byte(10) | (byte(11) << 8)) != 4 + crypto_sign_BYTES ||
      (byte(14) | (byte(15) << 8)) != crypto_sign_BYTES)
    return KoboPackageSignature::INVALID;

  SHA256State hash;
  std::array<std::byte, 64 * 1024> buffer;
  std::size_t n;
  while ((n = file.Read(buffer)) > 0) {
    CheckCancelled(env);
    hash.Update(std::span{buffer}.first(n));
  }

  std::array<std::byte, KOBO_PACKAGE_SIGNATURE_CONTEXT.size() +
                        crypto_hash_sha256_BYTES> message;
  std::memcpy(message.data(), KOBO_PACKAGE_SIGNATURE_CONTEXT.data(),
              KOBO_PACKAGE_SIGNATURE_CONTEXT.size());
  hash.Final(std::span{message}.last<crypto_hash_sha256_BYTES>());

  if (sodium_init() < 0)
    throw std::runtime_error{"Failed to initialise libsodium"};

  const auto u8 = [](std::span<const std::byte> s){
    return reinterpret_cast<const unsigned char *>(s.data());
  };
  const auto signature = std::span{header}.last<crypto_sign_BYTES>();
  return crypto_sign_verify_detached(u8(signature), u8(message),
                                     message.size(), u8(key)) == 0
    ? KoboPackageSignature::VALID
    : KoboPackageSignature::INVALID;
}

static bool
IsKoboProgram(std::string_view name) noexcept
{
  if (name.starts_with("./"))
    name.remove_prefix(2);
  return name == "opt/xcsoar/bin/xcsoar";
}

void
ExtractKoboProgram(Path package, Path destination,
                   OperationEnvironment &env)
{
  FileReader file{package};
  GunzipReader gunzip{file};
  TarReader tar{gunzip};

  uint_least64_t unpacked = 0;
  const auto progress = [&env, &unpacked](uint64_t n){
    CheckCancelled(env);
    unpacked += n;
    if (unpacked > MAX_UNPACKED_SIZE)
      throw std::runtime_error{"The package is too large"};
  };

  bool found = false;
  std::string name;
  uint64_t size;
  while (tar.Next(name, size)) {
    if (!IsKoboProgram(name)) {
      tar.Skip(progress);
      continue;
    }

    /* the firmware would install the last one */
    if (found)
      throw std::runtime_error{"The package contains XCSoar twice"};

    FileOutputStream output{destination};
    tar.ReadData(output, progress);
    output.Commit();
    found = true;
  }

  /* read to the end of the gzip stream, so zlib checks its CRC and
     its length */
  std::array<std::byte, 4096> buffer;
  std::size_t n;
  while ((n = gunzip.Read(buffer)) > 0)
    progress(n);

  if (!found)
    throw std::runtime_error{"The package does not contain XCSoar"};
}
