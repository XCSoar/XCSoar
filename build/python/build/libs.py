# -*- coding: utf-8 -*-
from os.path import abspath

from build.zlib import ZlibProject
from build.autotools import AutotoolsProject
from build.meson import MesonProject
from build.cmake import CmakeProject, configure as configure_cmake
from build.openssl import OpenSSLProject
from build.angle import AngleProject
from build.gcc import BinutilsProject, GccProject, GccBootstrapProject
from build.linux import SabotageLinuxHeadersProject
from build.lua import LuaProject
from build.musl import MuslProject


def _tag_version(tag: str) -> str:
    return tag[1:] if tag.startswith("v") else tag


# {tag} is the GitHub release tag. {version} is that tag with a
# leading "v" removed, unless the repo is listed in _GITHUB_VERSION.
# Renovate edits the tag and the sha256; these templates build the
# URLs. Archive entries unpack to a directory the tarball name does
# not imply, so github_tarball sets base for those.
_GITHUB_URLS = {
    "fmtlib/fmt": (
        "https://github.com/fmtlib/fmt/releases/download/{tag}/fmt-{version}.zip",
    ),
    "openssl/openssl": (
        "https://github.com/openssl/openssl/releases/download/{tag}/{tag}.tar.gz",
        "https://www.openssl.org/source/{tag}.tar.gz",
    ),
    "jedisct1/libsodium": (
        "https://github.com/jedisct1/libsodium/releases/download/{tag}/libsodium-{version}.tar.gz",
        "https://download.libsodium.org/libsodium/releases/libsodium-{version}.tar.gz",
    ),
    "madler/zlib": (
        "https://github.com/madler/zlib/releases/download/{tag}/zlib-{version}.tar.xz",
        "http://zlib.net/zlib-{version}.tar.xz",
    ),
    "c-ares/c-ares": (
        "https://github.com/c-ares/c-ares/releases/download/{tag}/c-ares-{version}.tar.gz",
    ),
    "curl/curl": (
        "https://github.com/curl/curl/releases/download/{tag}/curl-{version}.tar.xz",
        "https://curl.se/download/curl-{version}.tar.xz",
    ),
    "zxing-cpp/zxing-cpp": (
        "https://github.com/zxing-cpp/zxing-cpp/releases/download/{tag}/zxing-cpp-{version}.tar.gz",
    ),
    "libjpeg-turbo/libjpeg-turbo": (
        "https://github.com/libjpeg-turbo/libjpeg-turbo/releases/download/{tag}/libjpeg-turbo-{version}.tar.gz",
    ),
    "libusb/libusb": (
        "https://github.com/libusb/libusb/releases/download/{tag}/libusb-{version}.tar.bz2",
        "http://sourceforge.net/projects/libusb/files/libusb-1.0/libusb-{version}/libusb-{version}.tar.bz2",
    ),
    "felixhaedicke/simple_usbmodeswitch": (
        "https://github.com/felixhaedicke/simple_usbmodeswitch/releases/download/{tag}/simple_usbmodeswitch-{version}.tar.bz2",
        "http://s15356785.onlinehome-server.info/~felix/simple_usbmodeswitch/simple_usbmodeswitch-{version}.tar.bz2",
    ),
    "libsdl-org/SDL": (
        "https://github.com/libsdl-org/SDL/releases/download/{tag}/SDL2-{version}.tar.gz",
        "http://www.libsdl.org/release/SDL2-{version}.tar.gz",
    ),
    "OSGeo/PROJ": (
        "https://github.com/OSGeo/PROJ/releases/download/{tag}/proj-{version}.tar.gz",
        "https://download.osgeo.org/proj/proj-{version}.tar.gz",
    ),
    "Unidata/netcdf-c": (
        "https://github.com/Unidata/netcdf-c/archive/refs/tags/{tag}.tar.gz",
    ),
}

_GITHUB_VERSION = {
    "openssl/openssl": lambda tag: tag.removeprefix("openssl-"),
    "jedisct1/libsodium": lambda tag: tag.removesuffix("-RELEASE"),
    "curl/curl": lambda tag: tag.removeprefix("curl-").replace("_", "."),
    "libsdl-org/SDL": lambda tag: tag.removeprefix("release-"),
}

# shortcut: netcdf-c releases ship no tarball, so Renovate keeps the
# previous sha256. Replace it before merging a bump.
_GITHUB_ARCHIVE = {
    "Unidata/netcdf-c",
}


def github_tarball(cls, repo, tag, sha256, installed, *args, **kwargs):
    version = _GITHUB_VERSION.get(repo, _tag_version)(tag)
    urls = tuple(url.format(tag=tag, version=version)
                 for url in _GITHUB_URLS[repo])
    if repo in _GITHUB_ARCHIVE:
        name = repo.rsplit("/", 1)[-1]
        kwargs.setdefault("base", f"{name}-{version}")
    return cls(urls[0] if len(urls) == 1 else urls, sha256, installed,
               *args, **kwargs)


class LibPngProject(CmakeProject):
    def configure(self, toolchain):
        src = self.unpack(toolchain)
        build = self.make_build_path(toolchain)

        configure_args = list(self.configure_args)
        if toolchain.is_windows:
            configure_args += self.windows_configure_args
        if toolchain.is_android:
            configure_args += self.android_configure_args
            if toolchain.is_aarch64:
                # libpng 1.6.43 enables arm/filter_neon.S for aarch64, but that
                # source is ARM32 assembly and fails with the Android arm64 toolchain.
                configure_args.append("-DPNG_ARM_NEON=off")
        if toolchain.is_darwin:
            configure_args += self.darwin_configure_args

        configure_cmake(toolchain, src, build, configure_args, self.env)
        return build

binutils = BinutilsProject(
    (
        "https://ftp.gnu.org/gnu/binutils/binutils-2.42.tar.xz",
        "https://sourceware.org/pub/binutils/releases/binutils-2.42.tar.xz",
    ),
    "f6e4d41fd5fc778b06b7891457b3620da5ecea1006c6a4a41ae998109f85a800",
    "bin/as",
    [
        "--with-system-zlib",
        "--enable-gold",
        "--disable-ld",
        "--disable-libquadmath",
        "--disable-lto",
    ],
)

linux_headers = SabotageLinuxHeadersProject(
    (
        "https://ftp.barfooze.de/pub/sabotage/tarballs/linux-headers-4.19.88.tar.xz",
        "https://mirrors.2f30.org/sabotage/tarballs/linux-headers-4.19.88.tar.xz",
    ),
    "5a975ba49b577869f2338aa80f44efd4e94f76e5b4bda11a6a1761a6d646848fdeaad7c820339b2c1c20d55f9bbf0e686121d621ac1cfa1dfc6cd71a166ade3a",
    "include/linux/input.h",
)

gcc = GccProject(
    (
        "https://ftpmirror.gnu.org/gcc/gcc-13.2.0/gcc-13.2.0.tar.xz",
        "https://sourceware.org/ftp/gcc/releases/gcc-13.2.0/gcc-13.2.0.tar.xz",
    ),
    "e275e76442a6067341a27f04c5c6b83d8613144004c0413528863dc6b5c743da",
    "lib/libstdc++.a",
    [
        # GCC fails to build if we disable the shared libstdc++
        #'--disable-shared', '--enable-static',
        "--with-gcc",
        "--with-gnu-ld",
        "--with-gnu-as",
        "--disable-nls",
        "--disable-lto",
        "--enable-clocale=generic",
        "--enable-languages=c,c++",
        "--disable-bootstrap",
        "--disable-multilib",
        "--without-newlib",
        "--disable-wchar_t",
        "--disable-symvers",
        "--disable-decimal-float",
        "--disable-libatomic",
        "--disable-libgomp",
        "--disable-libmpx",
        "--disable-libquadmath",
        "--disable-libssp",
        "--disable-libvtv",
        "--disable-libsanitizer",
        "--disable-libstdcxx-verbose",
        "--disable-libstdcxx-dual-abi",
        "--disable-libstdcxx-backtrace",
        "--disable-libstdcxx-filesystem-ts",
        # TODO: don't hard-code Kobo settings
        "--with-arch=armv7-a+vfpv3",
        "--with-fpu=neon",
        "--with-float=hard",
    ],
)

gcc_bootstrap = GccBootstrapProject(
    gcc.url,
    gcc.md5,
    "../bin/armv7a-kobo-linux-musleabihf-g++",
    gcc.configure_args,
    install_target="install-gcc",
)

musl = MuslProject(
    (
        "https://www.musl-libc.org/releases/musl-1.1.18.tar.gz",
        # Ubuntu distfiles mirror as fallback
        "https://launchpad.net/ubuntu/+archive/primary/+sourcefiles/musl/1.1.18-1/musl_1.1.18.orig.tar.gz",
    ),
    "d017ee5d01aec0c522a1330fdff06b1e428cb409e1db819cc4935d5da4a5a118",
    "include/unistd.h",
    [
        "--disable-shared",
    ],
    patches=abspath("lib/musl/patches"),
)

openssl = github_tarball(
    OpenSSLProject,
    "openssl/openssl", "openssl-3.1.7",
    "053a31fa80cf4aebe1068c987d2ef1e44ce418881427c4464751ae800c31d06c",
    "include/openssl/ossl_typ.h",
)

openssh = AutotoolsProject(
    (
        "http://ftp.openbsd.org/pub/OpenBSD/OpenSSH/portable/openssh-7.9p1.tar.gz",
        "http://ftp.nluug.nl/security/OpenSSH/openssh-7.9p1.tar.gz",
    ),
    "6b4b3ba2253d84ed3771c8050728d597c91cfce898713beb7b64a305b6f11aad",
    "opt/openssh/sbin/sshd",
    [
        "--disable-etc-default-login",
        "--disable-lastlog",
        "--disable-utmp",
        "--disable-utmpx",
        "--disable-wtmp",
        "--disable-wtmpx",
        "--disable-libutil",
        "--disable-pututline",
        "--disable-pututxline",
        "--without-openssl",
        "--without-ssh1",
        "--without-stackprotect",
        "--without-hardening",
        "--without-shadow",
        "--without-sandbox",
        "--without-selinux",
    ],
    ldflags="-static",
    install_prefix="/opt/openssh",
    install_target="install-nosysconf",
    use_destdir=True,
)

libfmt = github_tarball(
    CmakeProject,
    "fmtlib/fmt", "11.2.0",
    "203eb4e8aa0d746c62d8f903df58e0419e3751591bb53ff971096eaa0ebd4ec3",
    "lib/libfmt.a",
    [
        "-DBUILD_SHARED_LIBS=OFF",
        "-DFMT_DOC=OFF",
        "-DFMT_TEST=OFF",
    ],
)

zxing_cpp = github_tarball(
    CmakeProject,
    "zxing-cpp/zxing-cpp", "v3.1.1",
    "c3c02c29c0b519de7bd4e25b376e606e87f0761befd1282815642a2246613d14",
    "lib/libZXing.a",
    [
        "-DBUILD_SHARED_LIBS=OFF",
        # QR only.  OLD is zxing's own writer (a module grid),
        # without the bundled Zint encoder.
        "-DZXING_READERS=ON",
        "-DZXING_WRITERS=OLD",
        "-DZXING_ENABLE_1D=OFF",
        "-DZXING_ENABLE_AZTEC=OFF",
        "-DZXING_ENABLE_DATAMATRIX=OFF",
        "-DZXING_ENABLE_MAXICODE=OFF",
        "-DZXING_ENABLE_PDF417=OFF",
        "-DZXING_ENABLE_QRCODE=ON",
        "-DZXING_C_API=OFF",
        "-DZXING_EXAMPLES=OFF",
        "-DZXING_UNIT_TESTS=OFF",
        "-DZXING_BLACKBOX_TESTS=OFF",
        # never fetch anything from the network during the build
        "-DZXING_DEPENDENCIES=LOCAL",
        # Android's libc++ falls back to __bsd_locale_fallbacks.h below
        # API 24, and precompiling that header with NDK r26d fails with
        # a va_list mismatch.  GTIN.cpp compiles fine without the PCH.
        "-DZXING_DISABLE_PCH=ON",
    ],
    # CreateBarcode.cpp calls the deprecated MultiFormatWriter.
    extra_cxxflags="-Wno-deprecated-declarations",
)

libsodium = github_tarball(
    AutotoolsProject,
    "jedisct1/libsodium", "1.0.20-RELEASE",
    "ebb65ef6ca439333c2bb41a0c1990587288da07f6c7fd07cb3a18cc18d30ce19",
    "include/sodium/crypto_hash_sha256.h",
    [
        "--disable-shared",
        "--enable-static",
    ],
    per_arch_cflags={
        # workaround for https://github.com/jedisct1/libsodium/issues/1314
        "aarch64-linux-android": "-march=armv8-a+crypto",
    },
    # suppress "visibility default" from sodium/export.h
    cppflags="-DSODIUM_STATIC",
)

zlib = github_tarball(
    ZlibProject,
    "madler/zlib", "v1.3.2",
    "d7a0654783a4da529d1bb793b7ad9c3318020af77667bcae35f95d0e42a792f3",
    "lib/libz.a",
)

freetype = MesonProject(
    (
        "http://download.savannah.gnu.org/releases/freetype/freetype-2.13.2.tar.xz",
        "http://downloads.sourceforge.net/project/freetype/freetype2/2.13.2/freetype-2.13.2.tar.xz",
    ),
    "12991c4e55c506dd7f9b765933e62fd2be2e06d421505d7950a132e4f1bb484d",
    "lib/libfreetype.a",
    [
        "-Dbrotli=disabled",
        "-Dbzip2=disabled",
        "-Dharfbuzz=disabled",
        "-Dpng=disabled",
        "-Dzlib=enabled",
    ],
    patches=abspath("lib/freetype/patches"),
)

cares = github_tarball(
    CmakeProject,
    "c-ares/c-ares", "v1.34.9",
    "9364b70a12eb59a06830fb488d9357f90100dff0d98b23ea3593a183d43e6f2f",
    "lib/libcares.a",
    [
        "-DCARES_STATIC=ON",
        "-DCARES_SHARED=OFF",
        "-DCARES_STATIC_PIC=ON",
        "-DCARES_BUILD_TOOLS=OFF",
        "-DCARES_THREADS=OFF",
    ],
)

curl = github_tarball(
    CmakeProject,
    "curl/curl", "curl-8_14_1",
    "f4619a1e2474c4bbfedc88a7c2191209c8334b48fa1f4e53fd584cc12e9120dd",
    "lib/libcurl.a",
    [
        "-DBUILD_CURL_EXE=OFF",
        "-DBUILD_SHARED_LIBS=OFF",
        "-DENABLE_ARES=ON",
        "-DCURL_DISABLE_LDAP=ON",
        "-DCURL_DISABLE_TELNET=ON",
        "-DCURL_DISABLE_DICT=ON",
        "-DCURL_DISABLE_FILE=ON",
        "-DCURL_DISABLE_TFTP=ON",
        "-DCURL_DISABLE_LDAPS=ON",
        "-DCURL_DISABLE_RTSP=ON",
        "-DCURL_DISABLE_PROXY=ON",
        "-DCURL_DISABLE_POP3=ON",
        "-DCURL_DISABLE_IMAP=ON",
        "-DCURL_DISABLE_SMTP=ON",
        "-DCURL_DISABLE_GOPHER=ON",
        "-DCURL_DISABLE_COOKIES=ON",
        "-DCURL_USE_LIBPSL=OFF",
        "-DBUILD_TESTING=OFF",
        "-DHAVE_FSEEKO=0",
    ],
    windows_configure_args=[
        "-DCURL_USE_SCHANNEL=ON",
    ],
    android_configure_args=[
        "-DENABLE_ARES=OFF",  # Disable c-ares on Android - use system getaddrinfo() instead
        "-DCURL_DISABLE_NETRC=ON",
    ],
    # Darwin/iOS: use SecureTransport for SSL
    darwin_configure_args=[
        "-DCURL_USE_OPENSSL=OFF",
        "-DCURL_USE_SECTRANSP=ON",
        # CMake may find the host's pipe2() while cross-compiling for iOS.
        "-DHAVE_PIPE2=0",
    ],
)

# Needed by proj
sqlite3 = AutotoolsProject(
    (
        "https://www.sqlite.org/2023/sqlite-autoconf-3420000.tar.gz",
        # MacPorts distfiles mirror
        "https://distfiles.macports.org/sqlite3/sqlite-autoconf-3420000.tar.gz",
    ),
    "7abcfd161c6e2742ca5c6c0895d1f853c940f203304a0b49da4e1eca5d088ca6",
    "lib/libsqlite3.a",
    [
        "--disable-shared",
        "--enable-static",
        "--disable-fts5",
    ],
    patches=abspath("lib/sqlite/patches"),
    autogen=True,
)

proj = github_tarball(
    CmakeProject,
    "OSGeo/PROJ", "9.4.0",
    "3643b19b1622fe6b2e3113bdb623969f5117984b39f173b4e3fb19a8833bd216",
    "lib/libproj.a",
    [
        "-DBUILD_TESTING=OFF",
        "-DENABLE_TIFF=OFF",
        "-DENABLE_CURL=OFF",
        "-DBUILD_CCT=OFF",
        "-DBUILD_CS2CS=OFF",
        "-DBUILD_GEOD=OFF",
        "-DBUILD_GIE=OFF",
        "-DBUILD_PROJ=OFF",
        "-DBUILD_PROJINFO=OFF",
        "-DBUILD_PROJSYNC=OFF",
        "-DBUILD_SHARED_LIBS=OFF",
        "-DUSE_THREAD=OFF",
    ],
    env={
        # suppress "visibility default" from geodesic.h
        "CFLAGS": "-DGEOD_DLL=",
        "CXXFLAGS": "-DGEOD_DLL=",
    },
    patches=abspath("lib/proj/patches"),
)

libpng = LibPngProject(
    (
        "https://pub.sortix.org/mirror/libpng/libpng-1.6.43.tar.xz",
        "http://downloads.sourceforge.net/project/libpng/libpng16/1.6.43/libpng-1.6.43.tar.xz",
    ),
    "6a5ca0652392a2d7c9db2ae5b40210843c0bbc081cbd410825ab00cc59f14a6c",
    "lib/libpng.a",
    [
        "-DPNG_SHARED=OFF",
        "-DPNG_TESTS=OFF",
    ],
    env={
        # unwind tables are needed for throwing C++ exceptions from C
        # error callbacks
        "CFLAGS": "-funwind-tables",
    },
)

libjpeg = github_tarball(
    CmakeProject,
    "libjpeg-turbo/libjpeg-turbo", "3.2.1",
    "c27ad72a68da151177929aa969ae773a2da5ac2af9ce946079314fdac8cece7f",
    "lib/libjpeg.a",
    [
        "-DENABLE_STATIC=ON",
        "-DENABLE_SHARED=OFF",
    ],
    env={
        # unwind tables are needed for throwing C++ exceptions from C
        # error callbacks
        "CFLAGS": "-funwind-tables",
    },
)

libwebp = CmakeProject(
    "https://storage.googleapis.com/downloads.webmproject.org/releases/webp/libwebp-1.6.0.tar.gz",
    "e4ab7009bf0629fd11982d4c2aa83964cf244cffba7347ecd39019a9e38c4564",
    "lib/libwebpdecoder.a",
    [
        "-DBUILD_SHARED_LIBS=OFF",

        # only the decoder library is used
        "-DWEBP_BUILD_ANIM_UTILS=OFF",
        "-DWEBP_BUILD_CWEBP=OFF",
        "-DWEBP_BUILD_DWEBP=OFF",
        "-DWEBP_BUILD_GIF2WEBP=OFF",
        "-DWEBP_BUILD_IMG2WEBP=OFF",
        "-DWEBP_BUILD_VWEBP=OFF",
        "-DWEBP_BUILD_WEBPINFO=OFF",
        "-DWEBP_BUILD_LIBWEBPMUX=OFF",
        "-DWEBP_BUILD_WEBPMUX=OFF",
        "-DWEBP_BUILD_EXTRAS=OFF",
    ],
)

libusb = github_tarball(
    AutotoolsProject,
    "libusb/libusb", "v1.0.30",
    "fea36f34f9156400209595e300840767ab1a385ede1dc7ee893015aea9c6dbaf",
    "lib/libusb-1.0.a",
    [
        "--disable-shared",
        "--enable-static",
        "--disable-udev",
    ],
)

simple_usbmodeswitch = github_tarball(
    AutotoolsProject,
    "felixhaedicke/simple_usbmodeswitch", "v1.0",
    "35e8a6ed8551ef419baf7310e54d6d1a81e18bf44e111b07d74285001f18e98d",
    "bin/simple_usbmodeswitch",
    ldflags="-pthread",
)

libtiff = CmakeProject(
    (
        "http://download.osgeo.org/libtiff/tiff-4.6.0.tar.xz",
        "https://download.osgeo.org/libtiff/tiff-4.6.0.tar.xz",
    ),
    "e178649607d1e22b51cf361dd20a3753f244f022eefab1f2f218fc62ebaf87d2",
    "lib/libtiff.a",
    [
        "-DBUILD_SHARED_LIBS=OFF",
        "-Dtiff-tools=OFF",
        "-Dtiff-tests=OFF",
        "-Dtiff-contrib=OFF",
        "-Dtiff-docs=OFF",
        "-Dtiff-deprecated=OFF",
        "-Dtiff-install=ON",
        "-Dld-version-script=OFF",
        "-Dccitt=OFF",
        "-Dpackbits=OFF",
        "-Dlzw=OFF",
        "-Dthunder=OFF",
        "-Dnext=OFF",
        "-Dlogluv=OFF",
        "-Dmdi=OFF",
        "-Dpixarlog=OFF",
        "-DCMAKE_DISABLE_FIND_PACKAGE_Deflate=ON",
        "-DCMAKE_DISABLE_FIND_PACKAGE_JPEG=ON",
        "-DCMAKE_DISABLE_FIND_PACKAGE_JBIG=ON",
        "-DCMAKE_DISABLE_FIND_PACKAGE_liblzma=ON",
        "-DCMAKE_DISABLE_FIND_PACKAGE_ZSTD=ON",
        "-DCMAKE_DISABLE_FIND_PACKAGE_LERC=ON",
        "-DCMAKE_DISABLE_FIND_PACKAGE_WebP=ON",
        "-DCMAKE_DISABLE_FIND_PACKAGE_OpenGL=ON",
        "-DCMAKE_DISABLE_FIND_PACKAGE_GLUT=ON",
        "-Dcxx=OFF",
        "-Dstrip-chopping=OFF",
        "-Dextrasample-as-alpha=OFF",
        # workaround for build failure with -Dstrip-chopping=OFF
        "-DSTRIP_SIZE_DEFAULT=8192",
        "-DCMAKE_EXE_LINKER_FLAGS=-lm",
    ],
    patches=abspath("lib/libtiff/patches"),
)

libgeotiff = CmakeProject(
    (
        "http://download.osgeo.org/geotiff/libgeotiff/libgeotiff-1.7.4.tar.gz",
        "https://download.osgeo.org/geotiff/libgeotiff/libgeotiff-1.7.4.tar.gz",
    ),
    "c598d04fdf2ba25c4352844dafa81dde3f7fd968daa7ad131228cd91e9d3dc47",
    "lib/libgeotiff.a",
    [
        "-DWITH_UTILITIES=OFF",
        "-DBUILD_SHARED_LIBS=OFF",
    ],
    patches=abspath("lib/libgeotiff/patches"),
)

netcdf = github_tarball(
    CmakeProject,
    "Unidata/netcdf-c", "v4.10.0",
    "ce160f9c1483b32d1ba8b7633d7984510259e4e439c48a218b95a023dc02fd4c",
    "lib/pkgconfig/netcdf.pc",
    [
        "-DBUILD_SHARED_LIBS=OFF",
        "-DNETCDF_ENABLE_HDF5=OFF",
        "-DNETCDF_ENABLE_DAP=OFF",
        "-DNETCDF_ENABLE_NCZARR=OFF",
        "-DNETCDF_ENABLE_REMOTE_FUNCTIONALITY=OFF",
        "-DNETCDF_ENABLE_BYTERANGE=OFF",
        "-DNETCDF_BUILD_UTILITIES=OFF",
        "-DNETCDF_ENABLE_TESTS=OFF",
        "-DNETCDF_ENABLE_EXAMPLES=OFF",
        "-DNETCDF_ENABLE_LIBXML2=OFF",
        "-DNETCDF_ENABLE_PLUGINS=OFF",
    ],
    android_configure_args=[
        "-DHAVE_LIBM=m",
        "-DZLIB_LIBRARY=z",
        "-DNETCDF_ENABLE_MMAP=OFF",
    ],
    patches=abspath("lib/netcdf/patches"),
)

sdl2 = github_tarball(
    CmakeProject,
    "libsdl-org/SDL", "release-2.30.0",
    "36e2e41557e0fa4a1519315c0f5958a87ccb27e25c51776beb6f1239526447b0",
    "lib/libSDL2.a",
    [
        "-DBUILD_SHARED_LIBS=OFF",
        "-DSDL_TEST=OFF",
        # subsystems
        "-DSDL_RENDER=OFF",
        "-DSDL_JOYSTICK=ON", # won't compile for iOS without SDL_JOYSTICK
        "-DSDL_HAPTIC=OFF",
        "-DSDL_HIDAPI=OFF",
        "-DSDL_POWER=OFF",
        "-DSDL_TIMERS=ON", # needs to be enabled for SDL_Delay() to work on iOS
        "-DSDL_FILE=OFF",
        "-DSDL_LOADSO=OFF",
        "-DSDL_CPUINFO=OFF",
        "-DSDL_FILESYSTEM=OFF",
        "-DSDL_SENSOR=OFF",
        "-DSDL_LOCALE=OFF",
        "-DSDL_MISC=OFF",
        "-DSDL2_DISABLE_SDL2MAIN=OFF",
        "-DSDL_DISKAUDIO=OFF",
        "-DSDL_DUMMYAUDIO=OFF",
        "-DSDL_DUMMYVIDEO=OFF",
        "-DSDL_OPENGL=OFF",
        "-DSDL_OPENGLES=ON",
        "-DSDL_OSS=OFF",
        "-DSDL_JACK=OFF",
        "-DSDL_ESD=OFF",
        "-DSDL_ARTS=OFF",
        "-DSDL_NAS=OFF",
        "-DSDL_SNDIO=OFF",
        "-DSDL_LIBSAMPLERATE=OFF",
        "-DSDL_COCOA=OFF",
    ],
    windows_configure_args=[
        # Windows-specific SDL2 options for OpenGL ES via ANGLE
        "-DSDL_DIRECTX=OFF",
        "-DSDL_WASAPI=OFF",
        "-DSDL_RENDER_D3D=OFF",
        "-DSDL_LOADSO=ON",  # Required for SDL_VIDEO on Windows
        # Disable joystick/xinput to avoid mingw-w64 header conflicts
        "-DSDL_JOYSTICK=OFF",
        "-DSDL_XINPUT=OFF",
    ],
    patches=abspath("lib/sdl2/patches"),
)

angle = AngleProject()

lua = LuaProject(
    (
        "http://www.lua.org/ftp/lua-5.4.6.tar.gz",
        "https://github.com/mesonbuild/wrapdb/releases/download/lua_5.4.6-4/lua-5.4.6.tar.gz",
    ),
    "7d5ea1b9cb6aa0b59ca3dde1c6adcb57ef83a1ba8e5432c0ecd06bf439b3ad88",
    "lib/liblua.a",
    patches=abspath("lib/lua/patches"),
)

libsalsa = AutotoolsProject(
    (
        "https://ftp.suse.com/pub/people/tiwai/salsa-lib/salsa-lib-0.1.6.tar.bz2",
        "ftp://ftp.suse.com/pub/people/tiwai/salsa-lib/salsa-lib-0.1.6.tar.bz2",
    ),
    "26aa9b2ad7ed5640b62877d5b4ce8256261e1a3ab90535bb5f391f420aba2c31",
    "lib/libsalsa.a",
    ["--disable-4bit", "--disable-user-elem", "--enable-shared=no", "--enable-tlv"],
    patches=abspath("lib/salsa-lib/patches"),
)
