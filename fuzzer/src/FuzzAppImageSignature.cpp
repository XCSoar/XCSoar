// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Update/AppImage/Signature.hpp"
#include "Operation/Operation.hpp"
#include "system/Path.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>

#include <unistd.h>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int
LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  /* the verifier reads a file (it seeks to the ELF sections), so
     the input goes into one reused temporary file */
  static char path[] = "/tmp/FuzzAppImageSignature-XXXXXX";
  static const int fd = mkstemp(path);
  if (fd < 0)
    abort();

  if (ftruncate(fd, 0) < 0 || pwrite(fd, data, size, 0) != ssize_t(size))
    abort();

  try {
    NullOperationEnvironment env;
    (void)VerifyAppImageSignature(Path{path},
                                  XCSOAR_APPIMAGE_SIGNING_KEY, env);
  } catch (...) {
  }

  return 0;
}
