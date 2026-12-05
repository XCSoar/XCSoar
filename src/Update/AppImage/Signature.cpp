// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Signature.hpp"
#include "Operation/Cancelled.hpp"
#include "Operation/Operation.hpp"
#include "io/FileReader.hxx"
#include "system/Path.hpp"
#include "lib/sodium/SHA256.hxx"
#include "util/HexFormat.hxx"
#include "util/ScopeExit.hxx"

#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rsa.h>
#include <sodium/utils.h>

#include <elf.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

const std::string_view XCSOAR_APPIMAGE_SIGNING_KEY =
  "-----BEGIN PUBLIC KEY-----\n"
  "MIICIjANBgkqhkiG9w0BAQEFAAOCAg8AMIICCgKCAgEAqVyqkUvcPIMoeETri2fC\n"
  "Kgg7cL5G1mjFsYSUDZ7ieLf6jDz5Yrz8mSL4EzRYsZbBzjWnM7/7nDmIqwHAJTUt\n"
  "zbrDOAw1t79RgDkQvrSegPw2wqfkew76XAomMQoqGJ0Z6hq76WSd25TUZjwUalu1\n"
  "GPLC6H8dxQc4HRyaMC66M83aJ4+bGdTZdtE9COGmm6if5sXMD78NT5vgSERiwQOY\n"
  "6pryJeTjmX2V9jlwFP38zvB5yin+dX4xRjSO8+rmEfmpuZoYJ8WUEem3WifzMf/7\n"
  "pnwOgNteb3LLnkWN/Ym6wCg4AZsxIcjKI4mTldg1gem71FtJNYdG2LGReVwUJJ+I\n"
  "aNH9CIGguWqgqExQvYZds4dNtN6afy9yH4CZxZ3mvVVhSmUunAYbrymm4QReOhJK\n"
  "TxMerOWDo2uCzX5w7HPdcCP60FRKlxK/1sPY1bw+7eWNVy0L4JnxcQGmnM7LuBKt\n"
  "oGmqn4W/A7fPjJJO00hv8WqPfu3NUKzjFIiRGlvKTmVMFIKKQoEetTIJjqTm3JVV\n"
  "1CVObh6NyhZ1o5viTdJ/DQCAgbeLlFavn1uRGVEMwX0fm31DGhNtf+/j01J91jjW\n"
  "4OYJ6dWmnnUzIBhfwUqf7DjsEYd+J1ayitxb/+pZu3NvUf2Jtb3Hux5hswtChR0h\n"
  "AfTi48wzcYv/KZ9sFfUixqcCAwEAAQ==\n"
  "-----END PUBLIC KEY-----\n";

namespace {

struct Section {
  uint64_t offset = 0, size = 0;
};

struct SignatureSections {
  Section signature, key;
};

struct SignaturePacket {
  /** The bytes OpenPGP appends to the signed data before hashing. */
  std::vector<std::byte> trailer;
  std::vector<std::byte> signature;
};

/* Section headers are few; the string table holds a few dozen names. */
constexpr unsigned MAX_SECTIONS = 256;
constexpr uint64_t MAX_SECTION_NAMES = 64 * 1024;
constexpr uint64_t MAX_SIGNATURE_SIZE = 64 * 1024;

template<typename T>
T
GetLE(std::span<const std::byte> data, std::size_t offset) noexcept
{
  T value = 0;
  for (std::size_t i = 0; i < sizeof(T); ++i)
    value |= T(std::to_integer<uint8_t>(data[offset + i])) << (8 * i);
  return value;
}

unsigned
GetBE(std::span<const std::byte> data, std::size_t offset,
      std::size_t size) noexcept
{
  unsigned value = 0;
  for (std::size_t i = 0; i < size; ++i)
    value = (value << 8) | std::to_integer<uint8_t>(data[offset + i]);
  return value;
}

bool
FitsInFile(const Section &section, uint64_t file_size) noexcept
{
  return section.size <= file_size &&
    section.offset <= file_size - section.size;
}

std::vector<std::byte>
ReadSection(FileReader &file, const Section &section)
{
  std::vector<std::byte> data(section.size);
  file.Seek(section.offset);
  file.ReadFull(data);
  return data;
}

/**
 * Find the signature sections.  Throws if the file is not an ELF
 * executable or its section table is broken: that is no AppImage, not
 * an unsigned one.
 *
 * @return std::nullopt if the image has no signature sections
 */
std::optional<SignatureSections>
FindSignatureSections(FileReader &file)
{
  const uint64_t file_size = file.GetSize();
  std::array<std::byte, 64> header;
  if (file_size < header.size())
    throw std::runtime_error{"Not an AppImage"};
  file.Seek(0);
  file.ReadFull(header);

  const auto byte = [&](unsigned i) {
    return std::to_integer<unsigned>(header[i]);
  };
  const bool elf64 = byte(EI_CLASS) == ELFCLASS64;
  if (std::memcmp(header.data(), ELFMAG, SELFMAG) != 0 ||
      (!elf64 && byte(EI_CLASS) != ELFCLASS32) ||
      byte(EI_DATA) != ELFDATA2LSB)
    throw std::runtime_error{"Not an AppImage"};

  const uint64_t table_offset = elf64 ? GetLE<uint64_t>(header, 0x28)
                                      : GetLE<uint32_t>(header, 0x20);
  const unsigned entry_size = GetLE<uint16_t>(header, elf64 ? 0x3a : 0x2e);
  const unsigned count = GetLE<uint16_t>(header, elf64 ? 0x3c : 0x30);
  const unsigned names_index = GetLE<uint16_t>(header, elf64 ? 0x3e : 0x32);
  /* the ELF specification fixes the entry size */
  if (count == 0 || count > MAX_SECTIONS || names_index >= count ||
      entry_size != (elf64 ? sizeof(Elf64_Shdr) : sizeof(Elf32_Shdr)) ||
      !FitsInFile({table_offset, uint64_t(count) * entry_size}, file_size))
    throw std::runtime_error{"Malformed AppImage section table"};

  const auto table = ReadSection(file, {table_offset,
                                        uint64_t(count) * entry_size});
  const auto get = [&](unsigned i) {
    const std::size_t base = std::size_t(i) * entry_size;
    return std::pair{
      GetLE<uint32_t>(table, base),
      Section{
        elf64 ? GetLE<uint64_t>(table, base + 0x18)
              : GetLE<uint32_t>(table, base + 0x10),
        elf64 ? GetLE<uint64_t>(table, base + 0x20)
              : GetLE<uint32_t>(table, base + 0x14),
      },
    };
  };

  const auto names_section = get(names_index).second;
  if (names_section.size > MAX_SECTION_NAMES ||
      !FitsInFile(names_section, file_size))
    throw std::runtime_error{"Malformed AppImage section table"};
  const auto names = ReadSection(file, names_section);
  const auto is_named = [&](uint32_t offset, std::string_view name) {
    return offset < names.size() && names.size() - offset > name.size() &&
      std::memcmp(names.data() + offset, name.data(), name.size()) == 0 &&
      names[offset + name.size()] == std::byte{0};
  };

  std::optional<Section> signature, key;
  for (unsigned i = 0; i < count; ++i) {
    const auto [name, section] = get(i);
    if (is_named(name, ".sha256_sig"))
      signature = section;
    else if (is_named(name, ".sig_key"))
      key = section;
  }

  if (!signature || !key)
    return std::nullopt;

  if (signature->size > MAX_SIGNATURE_SIZE ||
      !FitsInFile(*signature, file_size) || !FitsInFile(*key, file_size))
    throw std::runtime_error{"Malformed AppImage signature section"};
  return SignatureSections{*signature, *key};
}

/** Return the base64 payload of an ASCII-armored signature, if any. */
std::optional<std::vector<std::byte>>
DecodeArmor(std::string_view text)
{
  constexpr std::string_view begin = "-----BEGIN PGP SIGNATURE-----";
  const auto start = text.find(begin);
  if (start == text.npos)
    return std::nullopt;
  /* Skip the rest of the BEGIN line. */
  const auto line_end = text.find('\n', start);
  if (line_end == text.npos)
    return std::nullopt;
  text.remove_prefix(line_end + 1);

  std::string base64;
  bool headers = true;
  while (!text.empty()) {
    const auto end = text.find('\n');
    auto line = text.substr(0, end);
    text = end == text.npos ? std::string_view{} : text.substr(end + 1);
    if (line.ends_with('\r'))
      line.remove_suffix(1);
    if (headers) {
      /* Armor headers such as "Version:" end with an empty line. */
      if (line.empty())
        headers = false;
      continue;
    }
    if (line.starts_with('=') || line.starts_with("-----"))
      break;
    base64 += line;
  }

  std::vector<std::byte> data(base64.size());
  std::size_t length = 0;
  if (base64.empty() ||
      sodium_base642bin(reinterpret_cast<unsigned char *>(data.data()),
                        data.size(), base64.data(), base64.size(), nullptr,
                        &length, nullptr,
                        sodium_base64_VARIANT_ORIGINAL) != 0)
    return std::nullopt;
  data.resize(length);
  return data;
}

/** Parse one RSA/SHA-256 binary-document signature, version 3 or 4. */
std::optional<SignaturePacket>
ParseSignaturePacket(std::span<const std::byte> data)
{
  if (data.size() < 2)
    return std::nullopt;
  const unsigned first = std::to_integer<unsigned>(data[0]);
  if ((first & 0x80) == 0)
    return std::nullopt;

  unsigned tag;
  std::size_t length, offset;
  if (first & 0x40) {
    tag = first & 0x3f;
    const unsigned l0 = std::to_integer<unsigned>(data[1]);
    if (l0 < 192) {
      length = l0;
      offset = 2;
    } else if (l0 < 224 && data.size() >= 3) {
      length = ((l0 - 192) << 8) + GetBE(data, 2, 1) + 192;
      offset = 3;
    } else if (l0 == 255 && data.size() >= 6) {
      length = GetBE(data, 2, 4);
      offset = 6;
    } else {
      return std::nullopt;
    }
  } else {
    tag = (first >> 2) & 0xf;
    static constexpr std::array<std::size_t, 3> sizes{1, 2, 4};
    if ((first & 3) == 3 || data.size() < 1 + sizes[first & 3])
      return std::nullopt;
    length = GetBE(data, 1, sizes[first & 3]);
    offset = 1 + sizes[first & 3];
  }
  if (tag != 2 || length > data.size() - offset)
    return std::nullopt;
  const auto body = data.subspan(offset, length);

  SignaturePacket packet;
  std::size_t mpi;
  unsigned type, algorithm, hash;
  const unsigned version =
    body.empty() ? 0 : std::to_integer<unsigned>(body[0]);
  if (version == 3) {
    /* Hashed: signature type and creation time. */
    if (body.size() < 21 || std::to_integer<unsigned>(body[1]) != 5)
      return std::nullopt;
    type = std::to_integer<unsigned>(body[2]);
    algorithm = std::to_integer<unsigned>(body[15]);
    hash = std::to_integer<unsigned>(body[16]);
    packet.trailer.assign(body.begin() + 2, body.begin() + 7);
    mpi = 19;
  } else if (version == 4) {
    if (body.size() < 6)
      return std::nullopt;
    type = std::to_integer<unsigned>(body[1]);
    algorithm = std::to_integer<unsigned>(body[2]);
    hash = std::to_integer<unsigned>(body[3]);
    const std::size_t hashed = 6 + GetBE(body, 4, 2);
    if (body.size() < hashed + 2)
      return std::nullopt;
    const std::size_t unhashed = GetBE(body, hashed, 2);
    mpi = hashed + 2 + unhashed + 2;
    packet.trailer.assign(body.begin(), body.begin() + hashed);
    for (const unsigned b : {0x04u, 0xffu, unsigned(hashed >> 24),
                             unsigned(hashed >> 16), unsigned(hashed >> 8),
                             unsigned(hashed)})
      packet.trailer.push_back(std::byte(b));
  } else {
    return std::nullopt;
  }

  /* Binary document, RSA, SHA-256. */
  if (type != 0x00 || algorithm != 1 || hash != 8 || body.size() < mpi + 2)
    return std::nullopt;
  const std::size_t bytes = (GetBE(body, mpi, 2) + 7) / 8;
  if (bytes == 0 || body.size() - mpi - 2 < bytes)
    return std::nullopt;
  packet.signature.assign(body.begin() + mpi + 2,
                          body.begin() + mpi + 2 + bytes);
  return packet;
}

std::string
HashWithoutSignature(FileReader &file, const SignatureSections &sections,
                     OperationEnvironment &env)
{
  SHA256State hash;
  const uint64_t size = file.GetSize();
  uint64_t position = 0;
  std::array<std::byte, 65536> buffer;
  file.Seek(0);
  while (position < size) {
    if (env.IsCancelled())
      throw OperationCancelled{};
    const auto n = file.Read(std::span{buffer}.first(
      std::min<uint64_t>(buffer.size(), size - position)));
    if (n == 0)
      throw std::runtime_error("AppImage shrank while verifying");
    for (const auto &section : {sections.signature, sections.key}) {
      const uint64_t from = std::max(position, section.offset);
      const uint64_t to = std::min(position + n,
                                   section.offset + section.size);
      if (from < to)
        std::fill(buffer.begin() + (from - position),
                  buffer.begin() + (to - position), std::byte{0});
    }
    hash.Update(std::span{buffer}.first(n));
    position += n;
  }
  const auto digest = HexFormat(SHA256DigestView{hash.Final()});
  return std::string(digest.data(), digest.size());
}

bool
VerifyRsa(std::string_view signed_text, const SignaturePacket &packet,
          std::string_view public_key_pem)
{
  SHA256State hash;
  hash.Update(std::as_bytes(std::span{signed_text}));
  hash.Update(packet.trailer);
  const auto digest = hash.Final();

  BIO *bio = BIO_new_mem_buf(public_key_pem.data(),
                             int(public_key_pem.size()));
  if (bio == nullptr)
    throw std::bad_alloc{};
  EVP_PKEY *key = PEM_read_bio_PUBKEY(bio, nullptr, nullptr, nullptr);
  BIO_free(bio);
  if (key == nullptr)
    throw std::runtime_error("Invalid AppImage signing key");
  AtScopeExit(key) { EVP_PKEY_free(key); };

  /* OpenPGP strips leading zero bytes; RSA expects the modulus size. */
  const std::size_t key_size = EVP_PKEY_size(key);
  if (packet.signature.size() > key_size)
    return false;
  std::vector<unsigned char> signature(key_size - packet.signature.size(), 0);
  for (const auto b : packet.signature)
    signature.push_back(std::to_integer<unsigned char>(b));

  EVP_PKEY_CTX *context = EVP_PKEY_CTX_new(key, nullptr);
  if (context == nullptr)
    throw std::bad_alloc{};
  AtScopeExit(context) { EVP_PKEY_CTX_free(context); };
  return EVP_PKEY_verify_init(context) > 0 &&
    EVP_PKEY_CTX_set_rsa_padding(context, RSA_PKCS1_PADDING) > 0 &&
    EVP_PKEY_CTX_set_signature_md(context, EVP_sha256()) > 0 &&
    EVP_PKEY_verify(context, signature.data(), signature.size(),
                    reinterpret_cast<const unsigned char *>(digest.data()),
                    digest.size()) == 1;
}

} // namespace

AppImageSignature
VerifyAppImageSignature(Path path, std::string_view public_key_pem,
                        OperationEnvironment &env)
{
  FileReader file(path);
  const auto sections = FindSignatureSections(file);
  if (!sections)
    return AppImageSignature::MISSING;

  const auto raw = ReadSection(file, sections->signature);
  const auto end = std::find(raw.begin(), raw.end(), std::byte{0});
  const std::string_view text(reinterpret_cast<const char *>(raw.data()),
                              std::size_t(end - raw.begin()));
  if (text.find_first_not_of(" \t\r\n") == text.npos)
    return AppImageSignature::MISSING;

  const auto armor = DecodeArmor(text);
  const auto packet = armor ? ParseSignaturePacket(*armor) : std::nullopt;
  if (!packet)
    return AppImageSignature::INVALID;

  const auto digest = HashWithoutSignature(file, *sections, env);
  return VerifyRsa(digest, *packet, public_key_pem)
    ? AppImageSignature::VALID
    : AppImageSignature::INVALID;
}
