#!/bin/bash
#
# Check that a built Rasqal tree has the features and Raptor that the CI
# job meant to test. configure silently turns off a feature when its
# library is missing.
#
# USAGE: check-build.sh full|minimal
#
# Uses the PKG_CONFIG_PATH and RAPTOR_PREFIX set by install-raptor.sh

set -euo pipefail

usage="USAGE: $0 full|minimal"
features=${1:?$usage}
config=src/rasqal_config.h
status=0

require() {
  if ! grep -q "^#define $1 1\$" "$config"; then
    echo "ERROR: $1 is not defined in $config" >&2
    status=1
  fi
}

require HAVE_GMTIME_R
require HAVE_TIMEGM

# roqet lists the result formats it was built with
formats=$(./utils/roqet -h)
srj=no
if grep -qw srj <<< "$formats"; then
  srj=yes
fi

case "$features" in
  full)
    require RASQAL_DECIMAL_MPFR
    require RASQAL_REGEX_PCRE2
    require RASQAL_DIGEST_MHASH
    require RASQAL_UUID_LIBUUID
    expected_srj=yes
    ;;
  minimal)
    require RASQAL_DECIMAL_NONE
    require RASQAL_REGEX_POSIX
    require RASQAL_DIGEST_INTERNAL
    require RASQAL_UUID_INTERNAL
    expected_srj=no
    ;;
  *)
    echo "$usage" >&2
    exit 1
    ;;
esac

if test "$srj" != "$expected_srj"; then
  echo "ERROR: roqet SRJ support is '$srj', expected '$expected_srj'" >&2
  status=1
fi

echo "Raptor version: $(pkg-config --modversion raptor2)"
raptor=$(ldd src/.libs/librasqal.so | grep libraptor2)
echo "$raptor"
if ! grep -qF "$RAPTOR_PREFIX/lib/" <<< "$raptor"; then
  echo "ERROR: Rasqal is not using the Raptor in $RAPTOR_PREFIX" >&2
  status=1
fi

exit "$status"
