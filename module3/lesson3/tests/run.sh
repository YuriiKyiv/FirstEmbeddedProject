#!/bin/sh
# Збирає плеєр, синтезатор і їхні перевірки звичайним компілятором хоста (без ESP-IDF).
set -eu
project_dir=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
test_build_dir="$project_dir/build/host-tests"
mkdir -p "$test_build_dir"
cd "$project_dir"
cc -std=c11 -Wall -Wextra -Werror -pedantic -I main \
    main/player.c main/melody.c tests/test_player.c -o "$test_build_dir/test-player"
cc -std=c11 -Wall -Wextra -Werror -pedantic -I main \
    main/synth.c tests/test_synth.c -o "$test_build_dir/test-synth"
"$test_build_dir/test-player"
"$test_build_dir/test-synth"
