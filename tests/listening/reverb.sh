#!/bin/bash
# bash tests/listening/reverb.sh SONG...   (.mid needs SOUNDFONT=bank.sf2)
set -euo pipefail
export LC_ALL=C
umask 077
die() { echo "reverb.sh: $*" >&2; exit 1; }
kind() { printf %s "${1##*.}" | tr '[:upper:]' '[:lower:]'; }

[ $# -gt 0 ] || die 'usage: bash tests/listening/reverb.sh SONG...'
root=$(cd "$(dirname "$0")/../.." && pwd)
songs=()
bank=
for song in "$@"; do
    [[ -f $song && -r $song ]] || die "cannot read song: $song"
    [[ $song = /* ]] || song=$PWD/$song
    songs+=("$song")
    if [ "$(kind "$song")" = mid ]; then
        bank=${SOUNDFONT:-}
        [ -n "$bank" ] || die "set SOUNDFONT to a sound bank for: $song"
        [[ -f $bank && -r $bank ]] || die "cannot read SOUNDFONT: $bank"
        [[ $bank = /* ]] || bank=$PWD/$bank
    fi
done

work=$(mktemp -d /tmp/sm-listen.XXXXXXXX)
echo "$work"
mkdir "$work/listen" "$work/private"
p=$work/private
shasum -a 256 "${songs[@]}" ${bank:+"$bank"} "$root"/tests/listening/{reverb.cpp,reverb.sh} > "$p/inputs.sha256"
cd "$p"
raw=(-f f32le -ar 48000 -ac 2)

# Decode every song first, so a bad one fails before the build.
ids=()
for song in "${songs[@]}"; do
    id=$(printf %02d $((${#ids[@]} + 1)))
    ids+=("$id")
    echo "$id $song" >> songs.txt
    source=$id-source.wav
    case $(kind "$song") in
        mod|xm|s3m|it) openmpt123 --batch -q --samplerate 48000 --end-time 40 -o "$source" "$song" > "$id-source.log" ;;
        mid) fluidsynth -ni -R 0 -C 0 -r 48000 -F "$source" -T wav -O float "$bank" "$song" > "$id-source.log" ;;
        *) source=$song ;;
    esac
    ffmpeg -nostdin -v error -i "$source" \
        -af aresample=48000,atrim=start_sample=480000:end_sample=1680000,volume=-12dB \
        "${raw[@]}" "$id.raw" || die "cannot decode: $song"
    [ "$(wc -c < "$id.raw")" -eq 9600000 ] || die "song is shorter than 35 s: $song"
done

cmake -S "$root" -B build -DBUILD_TESTING=OFF -DCMAKE_BUILD_TYPE=Release > build.log
cmake --build build >> build.log
# Same floating-point flags as CMakeLists.txt; headers are the patched copies.
c++ -std=c++17 -O3 -DNDEBUG -fno-fast-math -ffp-contract=off -fwrapv -I "$root/include" \
    -isystem build/sm-deps/basics/include -isystem build/sm-deps/dsp/include \
    "$root/tests/listening/reverb.cpp" build/libshared_mixer.a -o render

measure() {
    ffmpeg -nostdin -hide_banner "$@" -af loudnorm=print_format=json -f null - 2>&1 |
        awk -F'"' '/"input_i"/ {i=$4} /"input_tp"/ {tp=$4} END {if (i !~ /^-?[0-9.]+$/ || tp !~ /^-?[0-9.]+$/) exit 1; print i,tp}'
}
# Listening folder names sort by room, then by amount: name roomMs rt20 mix
levels='00-reference 80 1.0 0
11-small-light 30 0.17 0.30
12-small-mid 30 0.17 0.37
13-small-strong 30 0.17 0.46
21-medium-light 60 0.40 0.30
22-medium-mid 60 0.40 0.38
23-medium-strong 60 0.40 0.46
31-midhall-light 70 0.66 0.33
32-midhall-mid 70 0.66 0.41
33-midhall-strong 70 0.66 0.49
41-hall-light 80 1.0 0.35
42-hall-mid 80 1.0 0.44
43-hall-strong 80 1.0 0.52'
echo 'clip name roomMs rt20 mix input_LUFS input_dBTP gain_dB output_LUFS output_dBTP' > levels.txt
for id in "${ids[@]}"; do
    mkdir "../listen/$id"
    while read -r name room rt20 mix; do
        ./render "$room" "$rt20" "$mix" < "$id.raw" > "$id-$name.raw"
        read -r i tp < <(measure "${raw[@]}" -i "$id-$name.raw") || die "cannot measure (silent?): clip $id"
        gain=$(awk -v i="$i" 'BEGIN {print -26-i}')
        file=../listen/$id/$name.wav
        ffmpeg -nostdin -v error "${raw[@]}" -i "$id-$name.raw" -af "volume=${gain}dB" -map_metadata -1 -c:a pcm_s24le "$file"
        read -r out peak < <(measure -i "$file") || die "cannot measure: $file"
        echo "$id $name $room $rt20 $mix $i $tp $gain $out $peak" >> levels.txt
        awk -v i="$out" -v tp="$peak" 'BEGIN {exit !(i>=-26.1 && i<=-25.9 && tp<=-1)}' ||
            die "clip $id $name is out of range: $out LUFS, $peak dBTP"
    done <<< "$levels"
    test "$(shasum -a 256 ../listen/"$id"/*.wav | cut -d' ' -f1 | sort -u | wc -l)" -eq 13 ||
        die "clip $id: the outputs are not all different"
done
shasum -a 256 *.raw ../listen/*/*.wav > outputs.sha256
