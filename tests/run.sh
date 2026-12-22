#!/usr/bin/env sh
# Unit tests for the transcript filters (common/app/textfilter.c), the settings
# file (common/app/settings.c) and the HTTP requests (common/app/webapi.c), with
# Address/UB sanitizers. Run by CI (build.yml) and acap-build.sh.
set -eu
cd "$(dirname "$0")/.."
cc=${CC:-cc}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
for name in textfilter settings webapi; do
	set -- "common/app/$name.c"
	[ "$name" != webapi ] || set -- "$@" common/app/settings.c common/app/transcript.c
	# shellcheck disable=SC2046 # pkg-config output is a list of flags
	"$cc" -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -Icommon/app \
		"$@" "tests/test_$name.c" $(pkg-config --cflags --libs gio-2.0) -o "$out/test_$name"
	"$out/test_$name"
done
