// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Storage/StorageDevice.hpp"
#include "Operation/Cancelled.hpp"
#include "Operation/Operation.hpp"
#include "TestUtil.hpp"
#include "io/FileOutputStream.hxx"
#include "io/MemoryReader.hxx"
#include "io/OutputStream.hxx"
#include "system/FileUtil.hpp"
#include "util/SpanCast.hxx"
#include "util/StringAPI.hxx"

#include <stdexcept>
#include <stdlib.h>
#include <string>
#include <string_view>

/** Larger than the copy buffer, so copying takes several steps. */
static const std::string new_contents(100000, 'n');

class FakeStorageDevice final : public StorageDevice {
public:
  std::string Id() const override { return "fake"; }
  std::string Name() const override { return "fake"; }
  Kind GetKind() const override { return Kind::Removable; }
  bool IsWritable() const override { return false; }

  std::unique_ptr<Reader> OpenRead(Path) const override {
    return std::make_unique<MemoryReader>(AsBytes(new_contents));
  }

  [[noreturn]] std::unique_ptr<OutputStream> OpenWrite(Path, bool) override {
    throw std::runtime_error{"not implemented"};
  }
};

/** Requests cancellation after the first block has been copied. */
class CancelSecondCheck final : public QuietOperationEnvironment {
  mutable unsigned n_checks = 0;

public:
  bool IsCancelled() const noexcept override {
    return ++n_checks > 1;
  }
};

static void
TestCopyToLocal(Path directory)
{
  const FakeStorageDevice device;
  const auto dest = AllocatedPath::Build(directory, "data.txt");

  {
    FileOutputStream file(dest);
    file.Write(AsBytes(std::string_view{"old"}));
    file.Commit();
  }

  /* a cancelled copy must not damage the existing file */
  CancelSecondCheck env;
  bool cancelled = false;
  try {
    device.CopyToLocal(Path{"data.txt"}, dest, &env);
  } catch (OperationCancelled) {
    cancelled = true;
  }
  ok1(cancelled);

  char buffer[16]{};
  ok1(File::ReadString(dest, buffer, sizeof(buffer)));
  ok1(StringIsEqual(buffer, "old"));
  ok1(!File::Exists(dest + ".tmp"));

  /* a completed copy replaces it */
  device.CopyToLocal(Path{"data.txt"}, dest);
  ok1(File::GetSize(dest) == new_contents.size());
}

int
main()
{
  plan_tests(6);

  char directory_template[] = "/tmp/xcsoar-storage-XXXXXX";
  const char *const directory = mkdtemp(directory_template);
  ok1(directory != nullptr);
  if (directory == nullptr)
    skip(5, 0, "mkdtemp failed");
  else {
    TestCopyToLocal(Path{directory});
    Directory::Remove(Path{directory});
  }

  return exit_status();
}
