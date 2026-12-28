#!/usr/bin/env bash
# Builds static zlib and libpng for Android into a prefix that the JNI build
# consumes through -DTF_DEPS_PREFIX (see android/app/src/main/cpp/CMakeLists.txt).
#
# Usage:
#   ANDROID_NDK_HOME=/path/to/ndk scripts/build-android-deps.sh [PREFIX]
#
# Environment overrides:
#   TF_ABI            Android ABI (default: arm64-v8a)
#   TF_ANDROID_API    Minimum API level (default: 26, matches minSdk)
#   TF_DEPS_WORK      Scratch directory for sources and build trees
#
# Requires: cmake >= 3.22, curl, tar, and a native build tool (make or ninja).
# Output layout: PREFIX/include/{png.h,pnglibconf.h,zlib.h,zconf.h}, PREFIX/lib/{libpng16.a,libz.a}

set -euo pipefail

readonly ZLIB_VERSION="1.3.1"
readonly PNG_VERSION="1.6.43"
readonly ABI="${TF_ABI:-arm64-v8a}"
readonly API="${TF_ANDROID_API:-26}"

readonly SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
readonly REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
readonly PREFIX="${1:-${REPO_ROOT}/build-android-deps/prefix}"
readonly WORK="${TF_DEPS_WORK:-${REPO_ROOT}/build-android-deps/work}"

: "${ANDROID_NDK_HOME:?ANDROID_NDK_HOME must point to the NDK root directory}"
readonly TOOLCHAIN="${ANDROID_NDK_HOME}/build/cmake/android.toolchain.cmake"
if [[ ! -f "${TOOLCHAIN}" ]]; then
    echo "error: NDK CMake toolchain not found: ${TOOLCHAIN}" >&2
    exit 1
fi

mkdir -p "${WORK}" "${PREFIX}"

# Downloads a source tarball and unpacks it into WORK/<name>, replacing any previous copy.
# TODO(security): pin SHA-256 checksums for both tarballs once they are verified against upstream.
fetch_and_unpack() {
    local url="$1" name="$2" archive
    archive="${WORK}/${name}.tar.gz"
    rm -rf "${WORK}/${name}"
    if [[ ! -f "${archive}" ]]; then
        curl --fail --location --silent --show-error --output "${archive}.part" "${url}"
        mv "${archive}.part" "${archive}"
    fi
    # Listing goes to a file, not a pipe: with pipefail, `tar | head` can fail on SIGPIPE.
    tar -tzf "${archive}" > "${archive}.list"
    local extracted
    extracted="$(head -1 "${archive}.list" | cut -d/ -f1)"
    tar -xzf "${archive}" -C "${WORK}"
    # GitHub archives unpack to <repo>-<tag>/; normalise to WORK/<name>.
    mv "${WORK}/${extracted}" "${WORK}/${name}"
}

# Configures, builds and installs one CMake project for the target ABI.
# Usage: build_cmake <name> <source-dir> [extra cmake args...]
build_cmake() {
    local name="$1" src="$2"
    shift 2
    local bdir="${WORK}/build-${name}"
    rm -rf "${bdir}"
    cmake -S "${src}" -B "${bdir}" \
        -DCMAKE_TOOLCHAIN_FILE="${TOOLCHAIN}" \
        -DANDROID_ABI="${ABI}" \
        -DANDROID_PLATFORM="android-${API}" \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
        -DBUILD_SHARED_LIBS=OFF \
        -DCMAKE_INSTALL_PREFIX="${PREFIX}" \
        "$@"
    cmake --build "${bdir}" --config Release --parallel
    cmake --install "${bdir}" --config Release
}

# 1. zlib (static). libpng depends on it, so it is built first.
fetch_and_unpack "https://github.com/madler/zlib/archive/refs/tags/v${ZLIB_VERSION}.tar.gz" "zlib"
build_cmake zlib "${WORK}/zlib" \
    -DZLIB_BUILD_SHARED=OFF \
    -DZLIB_BUILD_STATIC=ON \
    -DZLIB_BUILD_TESTING=OFF

# 2. libpng (static), linked against the zlib installed above.
fetch_and_unpack "https://github.com/glennrp/libpng/archive/refs/tags/v${PNG_VERSION}.tar.gz" "libpng"
build_cmake libpng "${WORK}/libpng" \
    -DPNG_SHARED=OFF \
    -DPNG_STATIC=ON \
    -DPNG_TESTS=OFF \
    -DZLIB_INCLUDE_DIR="${PREFIX}/include" \
    -DZLIB_LIBRARY="${PREFIX}/lib/libz.a"

# 3. Verify the layout that CMakeLists.txt expects, so a silent failure stops here.
for f in include/png.h include/pnglibconf.h include/zlib.h lib/libpng16.a lib/libz.a; do
    if [[ ! -f "${PREFIX}/${f}" ]]; then
        echo "error: expected file missing after install: ${PREFIX}/${f}" >&2
        exit 1
    fi
done

echo "Android deps installed to ${PREFIX} (ABI=${ABI}, API=${API}, zlib ${ZLIB_VERSION}, libpng ${PNG_VERSION})"
