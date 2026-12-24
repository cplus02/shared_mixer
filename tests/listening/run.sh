#!/bin/bash
# bash tests/listening/run.sh song.mod song.mid bank.sf2 [HeadphoneCrossfeed.swift]
set -euo pipefail
export LC_ALL=C
umask 077
root=$(cd "$(dirname "$0")/../.." && pwd)
legacy=${4:-$root/../midi_player/Sources/MidiAudio/DSP/HeadphoneCrossfeed.swift}
work=$(mktemp -d /tmp/sm-listen.XXXXXXXX)
echo "$work"
mkdir "$work/blind" "$work/private"
p=$work/private
shasum -a 256 "$1" "$2" "$3" "$legacy" "$root"/tests/listening/{main.swift,run.sh} > "$p/inputs.sha256"
cmake -S "$root" -B "$p/build" -DBUILD_TESTING=OFF -DCMAKE_BUILD_TYPE=Release > "$p/build.log"
cmake --build "$p/build" >> "$p/build.log"
swiftc -O -import-objc-header "$root/include/shared_mixer.h" "$root/tests/listening/main.swift" "$legacy" "$p/build/libshared_mixer.a" -lc++ -o "$p/render"
openmpt123 --batch -q --stereo 200 --end-time 40 -o "$p/mod.wav" "$1"
fluidsynth -ni -r 48000 -F "$p/midi.wav" -T wav -O float "$3" "$2"
cd "$p"
raw=(-f f32le -ar 48000 -ac 2)
measure() {
    ffmpeg -nostdin -hide_banner "$@" -af loudnorm=print_format=json -f null - 2>&1 |
        awk -F'"' '/"input_i"/ {i=$4} /"input_tp"/ {tp=$4} END {if (i !~ /^-?[0-9.]+$/ || tp !~ /^-?[0-9.]+$/) exit 1; print i,tp}'
}
echo 'clip code mode input_LUFS input_dBTP gain_dB output_LUFS output_dBTP' > key.txt
for song in mod midi; do
    ffmpeg -v error -ss 10 -i "$song.wav" -t 25 -af volume=-12dB "${raw[@]}" "$song.raw"
    test "$(wc -c < "$song.raw")" -eq 9600000
    shuf -e off rmp bs2b > order
    for code in A B C; do
        read -r mode
        ./render "$mode" < "$song.raw" > "$song-$mode.raw"
        read -r i tp < <(measure "${raw[@]}" -i "$song-$mode.raw")
        gain=$(awk -v i="$i" 'BEGIN {print -26-i}')
        file=../blind/$song-$code.wav
        ffmpeg -nostdin -v error "${raw[@]}" -i "$song-$mode.raw" -af "volume=${gain}dB" -map_metadata -1 -c:a pcm_s24le "$file"
        read -r out peak < <(measure -i "$file")
        echo "$song $code $mode $i $tp $gain $out $peak" >> key.txt
        awk -v i="$out" -v tp="$peak" 'BEGIN {exit !(i>=-26.1 && i<=-25.9 && tp<=-1)}'
    done < order
    touch ../blind/"$song"-*.wav
    test "$(shasum -a 256 ../blind/"$song"-*.wav | cut -d' ' -f1 | sort -u | wc -l)" -eq 3
done
shasum -a 256 *.raw ../blind/*.wav > outputs.sha256
