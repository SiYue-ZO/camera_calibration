#!/usr/bin/env bash
set -euo pipefail

package_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
if [[ ! -f "${package_dir}/platform.env" || ! -f "${package_dir}/runtime-packages.txt" ]]; then
  printf 'Run this script from an extracted release archive.\n' >&2
  exit 1
fi

source "${package_dir}/platform.env"
source /etc/os-release
if [[ "${ID}" != "${BUILD_OS_ID}" || "${VERSION_ID}" != "${BUILD_OS_VERSION_ID}" \
      || "$(uname -m)" != "${BUILD_ARCH}" ]]; then
  printf 'This package requires %s %s / %s. Download the matching archive.\n' \
    "${BUILD_OS_ID}" "${BUILD_OS_VERSION_ID}" "${BUILD_ARCH}" >&2
  exit 1
fi

mapfile -t packages < "${package_dir}/runtime-packages.txt"
if [[ "${EUID}" -eq 0 ]]; then
  apt-get update
  apt-get install -y -- "${packages[@]}"
else
  sudo apt-get update
  sudo apt-get install -y -- "${packages[@]}"
fi
printf '\nSystem libraries installed. Install the complete Hikrobot MVS SDK separately.\n'
