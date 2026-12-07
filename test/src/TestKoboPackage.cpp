// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Update/Kobo/Package.hpp"
#include "Operation/Operation.hpp"
#include "io/FileOutputStream.hxx"
#include "io/FileReader.hxx"
#include "io/MemoryReader.hxx"
#include "io/StringOutputStream.hxx"
#include "io/TarArchive.hpp"
#include "lib/sodium/SHA256.hxx"
#include "system/Path.hpp"
#include "TestUtil.hpp"

#include <sodium/core.h>
#include <sodium/crypto_sign.h>
#include <zlib.h>

#include <array>
#include <cstdlib>
#include <cstring>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <unistd.h>

using Bytes = std::vector<unsigned char>;

static std::string directory;

static std::string
TempPath(std::string_view name)
{
  return directory + "/" + std::string{name};
}

static void
WriteFile(const std::string &path, const Bytes &data)
{
  FileOutputStream file{Path{path.c_str()}};
  file.Write(std::as_bytes(std::span{data}));
  file.Commit();
}

static std::string
ReadFile(const std::string &path)
{
  FileReader file{Path{path.c_str()}};
  StringOutputStream output;
  std::array<std::byte, 4096> buffer;
  std::size_t n;
  while ((n = file.Read(buffer)) > 0)
    output.Write(std::span{buffer}.first(n));
  return std::move(output).GetValue();
}

static std::string
MakeTar(std::initializer_list<std::pair<std::string_view,
                                        std::string_view>> entries,
        bool finish=true)
{
  StringOutputStream output;
  TarWriter writer{output};
  for (const auto &[name, data] : entries) {
    MemoryReader input{std::as_bytes(std::span{data})};
    writer.Add(name, input, data.size(), 0755);
  }
  if (finish)
    writer.Finish();
  return std::move(output).GetValue();
}

/** gzip @a data with a header without optional fields */
static Bytes
Gzip(std::string_view data)
{
  z_stream z{};
  if (deflateInit2(&z, Z_BEST_SPEED, Z_DEFLATED, 16 + MAX_WBITS, 8,
                   Z_DEFAULT_STRATEGY) != Z_OK)
    throw std::runtime_error{"deflateInit2() failed"};

  /* zlib's next_in is not const */
  Bytes input(data.begin(), data.end());
  Bytes result(deflateBound(&z, input.size()));
  z.next_in = input.data();
  z.avail_in = input.size();
  z.next_out = result.data();
  z.avail_out = result.size();
  if (deflate(&z, Z_FINISH) != Z_STREAM_END)
    throw std::runtime_error{"deflate() failed"};
  result.resize(z.total_out);
  deflateEnd(&z);
  return result;
}

/**
 * Replace the 10-byte header of @a gzip by a signed one, the way
 * tools/sign_kobo_package.py does.
 */
static Bytes
Sign(const Bytes &gzip, const unsigned char *secret_key)
{
  const Bytes body(gzip.begin() + 10, gzip.end());

  SHA256State hash;
  hash.Update(std::as_bytes(std::span{body}));
  const auto digest = hash.Final();

  constexpr std::string_view context = "XCSoar KoboRoot.tgz signature v1\n";
  Bytes message(context.begin(), context.end());
  const auto *d = reinterpret_cast<const unsigned char *>(digest.data());
  message.insert(message.end(), d, d + digest.size());

  unsigned char signature[crypto_sign_BYTES];
  crypto_sign_detached(signature, nullptr, message.data(), message.size(),
                       secret_key);

  Bytes result(gzip.begin(), gzip.begin() + 10);
  result[3] = 0x04; // FEXTRA
  result.insert(result.end(), {4 + crypto_sign_BYTES, 0, 'X', 'S',
                               crypto_sign_BYTES, 0});
  result.insert(result.end(), signature, signature + crypto_sign_BYTES);
  result.insert(result.end(), body.begin(), body.end());
  return result;
}

static KoboPackageSignature
Verify(const Bytes &package, const unsigned char *public_key)
{
  const auto path = TempPath("verify.tgz");
  WriteFile(path, package);
  NullOperationEnvironment env;
  return VerifyKoboPackageSignature(
    Path{path.c_str()},
    std::span<const std::byte, 32>{
      reinterpret_cast<const std::byte *>(public_key), 32},
    env);
}

static void
TestSignature()
{
  unsigned char public_key[crypto_sign_PUBLICKEYBYTES];
  unsigned char secret_key[crypto_sign_SECRETKEYBYTES];
  crypto_sign_keypair(public_key, secret_key);

  unsigned char other_public[crypto_sign_PUBLICKEYBYTES];
  unsigned char other_secret[crypto_sign_SECRETKEYBYTES];
  crypto_sign_keypair(other_public, other_secret);

  const auto gzip = Gzip(MakeTar({{"./opt/xcsoar/bin/xcsoar", "program"}}));
  const auto signed_package = Sign(gzip, secret_key);

  ok1(Verify(gzip, public_key) == KoboPackageSignature::MISSING);
  ok1(Verify(signed_package, public_key) == KoboPackageSignature::VALID);
  ok1(Verify(signed_package, other_public) ==
      KoboPackageSignature::INVALID);

  /* a changed byte after the header */
  auto changed = signed_package;
  changed.back() ^= 1;
  ok1(Verify(changed, public_key) == KoboPackageSignature::INVALID);

  /* another flag next to FEXTRA (FNAME) would be unsigned */
  changed = signed_package;
  changed[3] |= 0x08;
  ok1(Verify(changed, public_key) == KoboPackageSignature::INVALID);

  /* a subfield of the wrong length */
  changed = signed_package;
  changed[14] = crypto_sign_BYTES - 1;
  ok1(Verify(changed, public_key) == KoboPackageSignature::INVALID);

  /* shorter than a signed header */
  try {
    Verify(Bytes(gzip.begin(), gzip.begin() + 20), public_key);
    ok1(false);
  } catch (const std::runtime_error &) {
    ok1(true);
  }
}

static bool
Extract(const Bytes &package, std::string &program)
{
  const auto path = TempPath("extract.tgz");
  const auto destination = TempPath("xcsoar");
  WriteFile(path, package);
  unlink(destination.c_str());
  NullOperationEnvironment env;
  try {
    ExtractKoboProgram(Path{path.c_str()}, Path{destination.c_str()}, env);
  } catch (const std::exception &) {
    return false;
  }
  program = ReadFile(destination);
  return true;
}

static void
TestExtract()
{
  std::string program;
  ok1(Extract(Gzip(MakeTar({{"./opt/xcsoar/bin/KoboMenu", "menu"},
                            {"./opt/xcsoar/bin/xcsoar", "program"},
                            {"./etc/inittab", "init"}})),
              program) &&
      program == "program");

  ok1(Extract(Gzip(MakeTar({{"opt/xcsoar/bin/xcsoar", "plain"}})),
              program) &&
      program == "plain");

  /* the signed header is skipped by zlib */
  unsigned char public_key[crypto_sign_PUBLICKEYBYTES];
  unsigned char secret_key[crypto_sign_SECRETKEYBYTES];
  crypto_sign_keypair(public_key, secret_key);
  ok1(Extract(Sign(Gzip(MakeTar({{"./opt/xcsoar/bin/xcsoar", "signed"}})),
                   secret_key),
              program) &&
      program == "signed");

  ok1(!Extract(Gzip(MakeTar({{"./opt/xcsoar/bin/KoboMenu", "menu"}})),
               program));
  ok1(!Extract(Gzip(MakeTar({{"./opt/xcsoar/bin/xcsoar", "one"},
                             {"./opt/xcsoar/bin/xcsoar", "two"}})),
               program));

  /* no end-of-archive marker */
  ok1(!Extract(Gzip(MakeTar({{"./opt/xcsoar/bin/xcsoar", "program"}},
                            false)),
               program));

  /* cut off */
  auto gzip = Gzip(MakeTar({{"./opt/xcsoar/bin/xcsoar", "program"}}));
  ok1(!Extract(Bytes(gzip.begin(), gzip.end() - 4), program));

  /* wrong CRC in the gzip trailer */
  gzip[gzip.size() - 8] ^= 1;
  ok1(!Extract(gzip, program));

  ok1(!Extract(Bytes{'n', 'o', 't', ' ', 'g', 'z', 'i', 'p'}, program));
}

int
main()
{
  char directory_template[] = "/tmp/TestKoboPackage-XXXXXX";
  if (mkdtemp(directory_template) == nullptr || sodium_init() < 0)
    return EXIT_FAILURE;
  directory = directory_template;

  plan_tests(7 + 9);
  TestSignature();
  TestExtract();

  for (const char *name : {"verify.tgz", "extract.tgz", "xcsoar"})
    unlink(TempPath(name).c_str());
  rmdir(directory.c_str());

  return exit_status();
}
