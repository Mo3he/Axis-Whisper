#!/usr/bin/env sh
# Unit tests for the transcript filters (common/app/textfilter.c) and the
# settings file (common/app/settings.c), with Address/UB sanitizers. Run by CI (build.yml) and acap-build.sh.
set -eu
cd "$(dirname "$0")/.."
cc=${CC:-cc}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
for name in textfilter settings; do
	# shellcheck disable=SC2046 # pkg-config output is a list of flags
	"$cc" -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -Icommon/app \
		"common/app/$name.c" "tests/test_$name.c" $(pkg-config --cflags --libs glib-2.0) -o "$out/test_$name"
	"$out/test_$name"
done
