# k3cmp.sh [CAPTURE] [ENV=VALUE...] (REF=EXE: another reference; empty build/runs/k3cmp then): replays a capture (default build/runs/caps/k3_evacuation.kzc) at 720 and 2160 lines with the reference build (build/ref/rsxreplay.exe) and with
# build/svc/rsxreplay.exe, validation on, and compares the picture and every colour surface of each frame byte for byte. docs/RENDERER.md, "Killzone 3 performance".
cd "$(dirname "$0")/../.."; cap=build/runs/caps/k3_evacuation.kzc; case "$1" in *.kzc) cap=$1; shift;; esac; T=build/runs/k3cmp; b=$(basename "$cap" .kzc); N=$T/new_$b # several captures may run side by side
for H in 720 2160; do mkdir -p $T/ref$H; rm -rf $N$H; mkdir -p $N$H
  ls $T/ref$H/${b}_*.bmp > /dev/null 2>&1 || "${REF:-build/ref/rsxreplay.exe}" "$cap" --height $H --surfaces --shot $T/ref$H/${b}_ > $T/ref$H/out.txt 2>&1
  env "$@" build/svc/rsxreplay.exe "$cap" --height $H --surfaces --validate --shot $N$H/${b}_ > $N$H/out.txt 2>&1; n=0; bad=0
  for f in $T/ref$H/${b}_*.bmp; do n=$((n+1)); cmp -s "$f" "$N$H/$(basename "$f")" || { bad=$((bad+1)); echo "  differs: $H $(basename "$f")"; }; done
  echo "$H lines: $n pictures, $bad differ; $(grep -a 'validation errors' $N$H/out.txt | head -1 | cut -c1-120)"; grep -a "FATAL" $N$H/out.txt | head -3; done
