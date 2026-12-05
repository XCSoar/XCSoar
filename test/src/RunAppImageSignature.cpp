// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

/*
 * Check the OBS signature embedded in an AppImage and print "valid",
 * "missing" or "invalid".  The optional second argument is a PEM
 * public key to use instead of the XCSoar OBS key.
 */

#include "Update/AppImage/Signature.hpp"
#include "Operation/Operation.hpp"
#include "ProductName.hpp"
#include "Version.hpp"
#include "system/StandardVersion.hpp"
#include "util/StringCompare.hxx"
#include "io/FileReader.hxx"
#include "system/Args.hpp"
#include "system/Path.hpp"
#include "util/PrintException.hxx"

#include <cstdio>
#include <cstdlib>
#include <string>

static constexpr const char canonical_name[] = "RunAppImageSignature";

static void
PrintHelp() noexcept
{
  printf("Usage: %s IMAGE [PUBLIC_KEY.pem]\n"
         "Check the OBS signature embedded in an AppImage and print\n"
         "\"valid\", \"missing\" or \"invalid\".  Without PUBLIC_KEY.pem,\n"
         "the XCSoar OBS key is used.\n"
         "\n"
         "  -h, --help     display this help and exit\n"
         "  --version      output version information and exit\n"
         "\n"
         "Report bugs to: <%s>\n"
         "%s home page: <%s>\n",
         canonical_name, PRODUCT_BUGS_URL, PRODUCT_NAME,
         PRODUCT_WEB_SITE_URL);
}

static std::string
ReadKey(Path path)
{
  FileReader file(path);
  std::string key(file.GetSize(), '\0');
  file.ReadFull(std::as_writable_bytes(std::span{key}));
  return key;
}

int
main(int argc, char **argv)
try {
  if (argc > 1 && (StringIsEqual(argv[1], "-h") ||
                   StringIsEqual(argv[1], "--help"))) {
    PrintHelp();
    return EXIT_SUCCESS;
  }

  if (argc > 1 && StringIsEqual(argv[1], "--version")) {
    PrintStandardVersion(canonical_name, XCSoar_Version);
    return EXIT_SUCCESS;
  }

  Args args(argc, argv, "IMAGE [PUBLIC_KEY.pem]");
  const auto image = args.ExpectNextPath();
  std::string key{XCSOAR_APPIMAGE_SIGNING_KEY};
  if (!args.IsEmpty())
    key = ReadKey(args.ExpectNextPath());
  args.ExpectEnd();

  NullOperationEnvironment env;
  switch (VerifyAppImageSignature(image, key, env)) {
  case AppImageSignature::VALID:
    puts("valid");
    break;

  case AppImageSignature::MISSING:
    puts("missing");
    break;

  case AppImageSignature::INVALID:
    puts("invalid");
    break;
  }

  return EXIT_SUCCESS;
} catch (...) {
  PrintException(std::current_exception());
  return EXIT_FAILURE;
}
