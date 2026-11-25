#!/usr/bin/env bash
set -euo pipefail

package_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
binary="${package_dir}/bin/hik_calibration"

# The archive uses the SDK installed on the user's machine, never a bundled copy.
sdk_root="${HIK_SDK_ROOT:-/opt/MVS}"
for sdk_lib_dir in "${sdk_root}/lib/64" "${sdk_root}/lib/amd64" \
                   "${sdk_root}/lib/aarch64" "${sdk_root}/lib/arm64" "${sdk_root}/lib"; do
  if [[ -d "${sdk_lib_dir}" ]]; then
    export LD_LIBRARY_PATH="${sdk_lib_dir}${LD_LIBRARY_PATH:+:${LD_LIBRARY_PATH}}"
  fi
done

if [[ ! -x "${binary}" ]]; then
  printf 'Missing executable: %s\n' "${binary}" >&2
  exit 1
fi

if ! dependencies="$(LC_ALL=C ldd "${binary}" 2>&1)" || [[ "${dependencies}" == *"not found"* ]]; then
  printf '%s\n' "${dependencies}" >&2
  printf '\nInstall system dependencies using ./install-dependencies.sh.\n' >&2
  printf 'Install the complete Hikrobot MVS SDK; set HIK_SDK_ROOT if it is outside /opt/MVS.\n' >&2
  printf 'Use the archive matching your Ubuntu version and CPU architecture.\n' >&2
  exit 1
fi

# Keep the caller's working directory, so relative data/config paths stay meaningful.
exec "${binary}" "$@"
