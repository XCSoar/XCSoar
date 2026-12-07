// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

/*
 * Check the signature of a KoboRoot.tgz and print "valid", "missing"
 * or "invalid"; optionally unpack its XCSoar program.
 */

#include "Update/Kobo/Package.hpp"
#include "Operation/Operation.hpp"
#include "ProductName.hpp"
#include "Version.hpp"
#include "system/Args.hpp"
#include "system/Path.hpp"
#include "system/StandardVersion.hpp"
#include "util/HexString.hpp"
#include "util/PrintException.hxx"
#include "util/StringCompare.hxx"

#include <cstdio>
#include <cstdlib>

static constexpr const char canonical_name[] = "RunKoboPackage";

static void
PrintHelp() noexcept
{
  printf("Usage: %s PACKAGE PUBLIC_KEY [PROGRAM]\n"
         "Check the signature of a KoboRoot.tgz and print \"valid\",\n"
         "\"missing\" or \"invalid\".  PUBLIC_KEY is the Ed25519 key in\n"
         "hex, as \"tools/sign_kobo_package.py --public-key\" prints it.\n"
         "With PROGRAM, also unpack opt/xcsoar/bin/xcsoar to that file,\n"
         "as the updater does.\n"
         "\n"
         "  -h, --help     display this help and exit\n"
         "  --version      output version information and exit\n"
         "\n"
         "Report bugs to: <%s>\n"
         "%s home page: <%s>\n",
         canonical_name, PRODUCT_BUGS_URL, PRODUCT_NAME,
         PRODUCT_WEB_SITE_URL);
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

  Args args(argc, argv, "PACKAGE PUBLIC_KEY [PROGRAM]");
  const auto package = args.ExpectNextPath();
  const auto key = ParseHexString<32>(args.ExpectNext());
  const Path program = args.IsEmpty() ? nullptr : args.ExpectNextPath();
  args.ExpectEnd();

  NullOperationEnvironment env;
  switch (VerifyKoboPackageSignature(package, key, env)) {
  case KoboPackageSignature::VALID:
    puts("valid");
    break;

  case KoboPackageSignature::MISSING:
    puts("missing");
    break;

  case KoboPackageSignature::INVALID:
    puts("invalid");
    break;
  }

  if (program != nullptr)
    ExtractKoboProgram(package, program, env);

  return EXIT_SUCCESS;
} catch (...) {
  PrintException(std::current_exception());
  return EXIT_FAILURE;
}
