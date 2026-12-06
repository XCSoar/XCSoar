###############
Release process
###############

XCSoar uses two separate version changes for each minor release: marking the
current version as released and starting development of the next version.
Keeping these operations separate ensures that development builds, release
artifacts, and release notes all use the same version.

Version files
=============

The release manager must keep these files in sync:

``VERSION.txt``
  Contains the version used by the build system.  A build whose commit is not
  tagged with the matching ``v<version>`` tag gets a Git commit suffix.

``NEWS.txt``
  Contains the cumulative release notes.  The first block describes the
  version currently under development.  See :doc:`policy` for release-note
  guidelines.

``debian/changelog``
  Contains a top stanza for the current version.

``xcsoar.spec``
  Contains the RPM version and changelog. See `RPM spec`_.

``android/AndroidManifest.xml.template``
  Contains the baseline Android ``versionName`` and ``versionCode``.  CI
  replaces these values for master and tag builds, but the checked-in values
  must still match ``VERSION.txt``.

The Android version code is calculated as::

  major * 10000000 + minor * 100000 + patch * 10000 + build

``patch`` and ``build`` are zero for a normal minor release.  For example,
version 7.46 uses version code ``74600000``, and 7.46.1 uses ``74610000``.
CI uses its run number for the ``build`` field on master and zero for a
release tag.

Preparing a minor release
=========================

#. Finalise the release notes in the first ``NEWS.txt`` block.  Follow the
   section, wording, and issue-reference conventions in :doc:`policy`.
#. Verify that ``VERSION.txt``, the first ``NEWS.txt`` version, the first
   ``debian/changelog`` stanza, and the Android ``versionName`` all contain
   the version being released.
#. Verify that the Android ``versionCode`` matches the formula above.
#. Replace ``not yet released`` in the ``NEWS.txt`` version heading with the
   release date in ``YYYY-MM-DD`` format.
#. Refresh the maintainer timestamp in the existing ``debian/changelog``
   stanza.  Do not add another stanza for the same version.  Replace the
   placeholder ``* new release`` bullet with the changes from that
   ``NEWS.txt`` block.  See `Debian changelog`_ below.
#. Write the Play Store What's New text for this version code.  See
   `Play Store`_ below.
#. Check that the release-note extractor finds the intended block::

     ./tools/changelog.sh v7.46

#. Build and test the release as appropriate for the supported targets.
#. Commit the release metadata.  The current commit-message pattern is::

     NEWS.txt, debian/changelog: Mark v7.46 released

At this point ``VERSION.txt`` and the Android manifest template do not change;
they have contained the release version throughout its development cycle.

Tagging and publication
=======================

Create an annotated ``v<version>`` tag on the release commit and push it::

  git tag -a v7.46 -m "v7.46"
  git push upstream v7.46

The tag version must match ``VERSION.txt``.  The native-build workflow uses
the tag to extract the corresponding ``NEWS.txt`` block, create the GitHub
release, build release artifacts, and run the configured publication jobs.
Release branches are maintained according to the branch policy in
:doc:`policy`.

Linux packages on OBS
---------------------

The Open Build Service builds the Debian and RPM packages and the
AppImages (``.github/workflows/obs.yml``):

- A release tag without ``-rc`` moves the ``obs-release`` branch to the
  tag, unless it already holds a newer release.  ``home:xcsoar/xcsoar``
  syncs that branch, and the workflow asks OBS to sync and build it.
- Every Monday, with the Play open-testing promotion,
  ``home:xcsoar/xcsoar-testing`` syncs and builds ``master``.

OBS builds neither package on a plain push.  Each has a runservice
token, stored as ``OBS_RELEASE_TOKEN`` and ``OBS_TESTING_TOKEN``::

  osc token --create --operation runservice home:xcsoar xcsoar
  osc token --create --operation runservice home:xcsoar xcsoar-testing

OBS publishes only the latest build.  After a release, copy the signed
AppImages from the ``AppImage`` repository to the XCSoar download
server.

Starting the next development cycle
===================================

After publishing a minor release, bump master to the next minor version in
one commit:

#. Increment ``VERSION.txt``.
#. Add ``Version <next> - not yet released`` and a blank line at the top of
   ``NEWS.txt``.
#. Add a new top stanza to ``debian/changelog`` for the next version,
   with a ``* new release`` placeholder.  When that version is marked
   released, refresh the timestamp and replace the placeholder.  See
   `Debian changelog`_.
#. Update ``versionName`` and the baseline ``versionCode`` in
   ``android/AndroidManifest.xml.template``.
#. Verify the changes with ``git diff --check`` and an appropriate build.

The current commit-message pattern is::

  VERSION.txt, NEWS, debian, android: Bump to v7.47 development

Do not update ``src/Version.hpp`` for a release bump.  Its declarations use
the value supplied by the build system from ``VERSION.txt``.

Patch releases
==============

Patch releases use all three version components, for example ``7.46.1``.
Make the changes on the current minor branch as described in
:doc:`policy`.  A patch is not already the version in ``VERSION.txt``:
the development cycle left that file on the minor release.

#. Set ``VERSION.txt`` to ``X.Y.Z``.
#. Date the ``NEWS.txt`` heading.  The block is already at the top.
#. Add a new top ``debian/changelog`` stanza for ``X.Y.Z``.  Leave the
   previous version's stanza in place.  List the ``NEWS.txt`` changes
   in the new stanza.
#. Set the Android ``versionName`` to ``X.Y.Z`` and the baseline
   ``versionCode`` to the formula above with ``build`` 0.  For 7.46.1
   that is ``74610000``.
#. Add the Play What's New file for that version code.
#. Run ``./tools/changelog.sh vX.Y.Z`` and ``dpkg-parsechangelog``.

Debian changelog
================

The top stanza lists the same changes as the ``NEWS.txt`` block for
that version.  One Debian bullet per ``NEWS.txt`` bullet, including
``* development`` items.  Older stanzas stay as they were written.

There is no character cap.  Wrap each line at 80 columns.  Continuation
lines are indented four spaces.  ``dpkg-parsechangelog`` must accept
the file.

RPM spec
========

When opening a development cycle or preparing a patch release, set
``Version:`` in ``xcsoar.spec`` to the new version, keep
``Release: 1%{?dist}``, and add a top ``%changelog`` entry. Use
``7.47~rc1`` for a prerelease such as ``v7.47-rc1``. When releasing
the development version, set ``Version:`` to the final version (for
example ``7.47``) and refresh the date of its existing entry.

Renovate updates the OBS Boost and ZXing source URLs with the build pins.
Update ``BOOST_SHA256`` when accepting a new Boost archive.

Announcing the release in XCSoar
================================

Windows, macOS, Kobo, Linux AppImage and Android builds tell the pilot
about a new release (Config → Setup → Software Update).  They read
``type = software-update`` entries from the main repository index,
``https://download.xcsoar.org/repository``.  After publishing the
packages, add one entry per build target::

  name = xcsoar-WIN64OPENGL
  uri = https://xcsoar.org/download/
  type = software-update
  target = WIN64OPENGL
  version = 7.48
  channel = stable

``target`` is the build's ``TARGET`` (``UNIX``, ``KOBO``,
``WIN32OPENGL``, ``WIN64OPENGL``, ``MACOS``, ``ANDROID``).  Android
checks only in the APK from download.xcsoar.org: package
``org.xcsoar.foss`` signed with the XCSoar release key.  The Play build
has another package, and F-Droid's build is signed with F-Droid's key.
If the release key changes, update ``RELEASE_CERTIFICATE_SHA256`` in
``android/src/ApkInstaller.java``.  ``version`` has two or
three numbers; ``uri`` must be an ``http://`` or ``https://`` link to
the download page.  An entry with another ``channel`` or a malformed
field is ignored, and older XCSoar versions ignore all of them.

Builds which can install a release (the Linux AppImage, the Kobo,
Android) also need the package: the AppImage as signed by OBS, the
``KoboRoot.tgz`` signed as described below, or the release APK.  CI
uploads the APK as ``XCSoar-<version>.apk``, with a symlink
``XCSoar.apk`` for older links: the release APK offers an APK on a
USB stick or SD card only if its name has the version.  Link the
versioned name on the download page, so pilots get a file XCSoar
recognises.

Add these fields to the entry; a missing, malformed or larger than 512 MiB
package makes XCSoar ignore the whole entry::

  architecture = x86_64
  package = https://download.xcsoar.org/releases/7.48/XCSoar-7.48-x86_64.AppImage
  package-size = 98765432
  sha256 = <SHA-256 of the package, 64 hex digits>

``architecture`` (``x86_64``, ``aarch64``, ``armhf``) is needed where
one target has packages for several CPUs, i.e. the Linux AppImages;
publish one entry per CPU.  An entry without ``architecture`` applies
to every build of its target, but the AppImage installs only from an
entry naming its architecture.

``tools/software_update_entry.py`` prints such an entry, with the size
and the SHA-256 read from the package::

  tools/software_update_entry.py --target UNIX --version 7.48 \
      --architecture x86_64 \
      --package-url https://download.xcsoar.org/releases/7.48/XCSoar-7.48-x86_64.AppImage \
      XCSoar-7.48-x86_64.AppImage

It refuses a package URL which does not end in the file's name, and an
AppImage whose name does not contain the version and the architecture.
It does not look inside the package: XCSoar reads the version from the
package before installing it and refuses one which is not the
announced version.

To test without touching the main index, serve such an index with
``tools/RunUpdateServer.py`` (see ``doc/test_debug_utilities.rst``,
which also describes tests on a Kobo and on Android), and add the
printed URL under Config → Site Files → User repositories.  Use a
version newer than the build under test; **Check now** shows the
result, and the message names the user repository.  On Linux, start
the build with ``APPIMAGE`` set, since other Linux installations do
not check.

To test **Install**, point ``APPIMAGE`` at a writable dummy file and
offer a published AppImage from the test index.  Build the XCSoar under
test as an older version, e.g. ``touch src/Version.cpp`` and
``make VERSION=7.46``; the installer refuses images which are not
newer than the running build.

Signing Kobo packages
---------------------

The Kobo checks an Ed25519 signature in the gzip header of
``KoboRoot.tgz``, because it cannot check TLS certificates.  The
maintainers keep the private key; CI holds it as a secret.  Create it
once::

  openssl genpkey -algorithm ed25519 -out kobo-signing-key.pem
  tools/sign_kobo_package.py --public-key kobo-signing-key.pem

Build the Kobo release with the printed public key, and sign the
package before publishing it::

  make TARGET=KOBO KOBO_SIGNING_KEY=<public key> output/KOBO/KoboRoot.tgz
  tools/sign_kobo_package.py kobo-signing-key.pem \
      output/KOBO/KoboRoot.tgz KoboRoot-7.48.tgz

A build without the key cannot install official packages
(**Install** is missing), only packages from user repositories, after
a warning.  Check a package with ``RunKoboPackage`` (see
``doc/test_debug_utilities.rst``).  A Kobo entry needs no
``architecture``.

Play Store
==========

Google Play allows 500 characters of What's New text per language.
Write the English text at::

  fastlane/metadata/android/en-US/changelogs/<versionCode>.txt

``<versionCode>`` is the tag's Android version code (``build`` 0), so
7.46.1 is ``74610000.txt``.  Count the text without a final newline;
499 or fewer characters leaves room for that newline.  This is a short
summary, not a copy of ``NEWS.txt``.

The Android bundle upload sends this file
(``.github/workflows/build-native.yml``).  A metadata-only update and
the open-testing promotion do not.  Other listing languages have no
changelog file; Play shows the English text for them.
