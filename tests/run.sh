#!/usr/bin/env sh
# Unit tests for the transcript filters (common/app/textfilter.c), with
# Address/UB sanitizers. Run by CI (build.yml) and acap-build.sh.
set -eu
cd "$(dirname "$0")/.."
cc=${CC:-cc}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
# shellcheck disable=SC2046 # pkg-config output is a list of flags
"$cc" -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -Icommon/app \
	common/app/textfilter.c tests/test_textfilter.c $(pkg-config --cflags --libs glib-2.0) -o "$out/test_textfilter"
"$out/test_textfilter"
