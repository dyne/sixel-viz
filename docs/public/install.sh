#!/usr/bin/env bash
set -eu

main() {
  case "$(uname -s):$(uname -m)" in
    Linux:x86_64) platform=linux-x86_64 ;;
    Linux:aarch64|Linux:arm64) platform=linux-aarch64 ;;
    Linux:armv7l|Linux:armv8l) platform=linux-armhf ;;
    Linux:riscv64) platform=linux-riscv64 ;;
    Darwin:arm64) platform=macos-arm64 ;;
    *) echo "No release for $(uname -s) $(uname -m)." >&2; exit 1 ;;
  esac

  asset=si-$platform.tar.gz
  url=https://github.com/dyne/sixel-viz/releases/latest/download
  prefix=${SI_PREFIX:-"$HOME/.local"}
  [[ $prefix = /* ]] || { echo 'SI_PREFIX must be an absolute path.' >&2; exit 1; }
  mkdir -p -- "$prefix/bin" "$prefix/lib/sixel-viz"
  tmp=$(mktemp -d "$prefix/.si.XXXXXXXX")
  locked=false
  trap cleanup EXIT
  trap 'exit 130' INT
  trap 'exit 143' TERM
  cd -- "$tmp"

  curl -fsSL --fail-early --retry 2 --connect-timeout 10 --max-time 180 -O "$url/SHA256SUMS.txt" -O "$url/$asset"
  expected=$(awk -v asset="$asset" '$2 == asset { print $1; exit }' SHA256SUMS.txt)
  if command -v sha256sum >/dev/null; then
    actual=$(sha256sum "$asset")
  else
    actual=$(shasum -a 256 "$asset")
  fi
  [[ $expected =~ ^[0-9a-f]{64}$ && ${actual%% *} = "$expected" ]] ||
    { echo "SHA-256 verification failed for $asset." >&2; exit 1; }

  store="$prefix/lib/sixel-viz"
  bundle="$store/current"
  installed=false
  mkdir package
  tar -xzf "$asset" -C package
  [[ -f package/si && -x package/si ]] || { echo "Missing si in $asset." >&2; exit 1; }
  touch package/.si-managed
  printf '#!/usr/bin/env bash\nexec %q "$@"\n' "$bundle/si" > launcher
  chmod +x launcher

  mkdir -- "$store/.install-lock" || { echo "Installation lock at $store/.install-lock. If an installer was killed, remove the empty lock directory before retrying." >&2; exit 1; }
  locked=true
  [[ ! -d $prefix/bin/si ]] || { echo "$prefix/bin/si is a directory." >&2; exit 1; }
  if [[ -e $bundle || -L $bundle ]]; then
    [[ ! -L $bundle && -f $bundle/.si-managed ]] || { echo "Unrecognised installation at $bundle." >&2; exit 1; }
    mv -- "$bundle" "$tmp/previous"
  fi
  mv -- package "$bundle"
  mv -f -- launcher "$prefix/bin/si"
  installed=true
  for old in "$store"/*; do
    [[ ${old##*/} =~ ^[0-9a-f]{64}$ && ! -L $old && -f $old/si && -x $old/si ]] || continue
    # With a custom prefix, leave folders containing anything else untouched.
    extra=$(cd -- "$old" && find . ! -path . ! \( -type f -path ./si \) \
      ! \( -type d -path ./lib \) ! \( -type f -path './lib/*.dylib' \) -print)
    [[ -z $extra ]] && rm -rf -- "$old"
  done
  printf 'Installed %s\n' "$prefix/bin/si"

  if [[ $platform == macos-arm64 && -z ${SI_PREFIX:-} && ${SHELL:-} == */zsh && :$PATH: != *":$prefix/bin:"* ]]; then
    profile="${ZDOTDIR:-$HOME}/.zshrc"
    # shellcheck disable=SC2016 # Expand these variables when zsh starts.
    line='export PATH="$HOME/.local/bin:$PATH"'
    if ! grep -Fxq -- "$line" "$profile" 2>/dev/null; then
      printf '\n%s\n' "$line" >> "$profile"
      printf 'Added %s to PATH in %s\n' "$prefix/bin" "$profile"
    fi
  fi
  if [[ :$PATH: != *":$prefix/bin:"* ]]; then
    printf "For this shell, run: export PATH=%q:\"\$PATH\"\n" "$prefix/bin"
  fi
}

cleanup() {
  if "$locked"; then
    if [[ -d $tmp/previous && ${installed:-false} != true ]]; then
      # Keep a recoverable copy if the restore itself fails.
      if [[ -e $bundle ]]; then mv -- "$bundle" "$tmp/failed" || return 1; fi
      mv -- "$tmp/previous" "$bundle" || return 1
    fi
    rmdir -- "$store/.install-lock"
  fi
  rm -rf -- "$tmp"
}

main
