# runs in the guest as root: repeat the T4 start (two players, then a status read) and record any hang
n=${1:-20}
for i in $(seq 1 $n); do
  aplay -q --fatal-errors -D pcmPreferredp --period-size=960 --buffer-size=3840 /tmp/vsnd-440.wav & a=$!
  ready=0; for step in $(seq 1 300); do info=$(/tmp/vsnd-info 2>/dev/null); case $info in *'clients=1 '*) case $info in *' submitted=0 '*) ;; *' submitted='*) ready=1; break ;; esac ;; esac; done
  echo "ITER $i first ready=$ready after $step reads"
  aplay -q --fatal-errors -D pcmPreferredp --period-size=960 --buffer-size=3840 /tmp/vsnd-660.wav & b=$!
  sleep 2
  /tmp/vsnd-info > /tmp/p-info.txt 2>&1 & v=$!
  t=0; while kill -0 $v 2>/dev/null && [ $t -lt 10 ]; do sleep 1; t=$((t+1)); done
  if kill -0 $v 2>/dev/null; then
    echo "ITER $i STATUS READ HUNG over 10 s"
    echo "--- pidin io-snd"; pidin -p io-snd
    echo "--- pidin aplay"; pidin -p aplay
    echo "--- pidin vsnd-info"; pidin -p vsnd-info
    echo "--- counters (shm)"; cat /tmp/p-info.txt
    echo "--- slog2"; slog2info 2>/dev/null | tail -60
  else
    echo "ITER $i status ok after ${t}s: $(grep counters /tmp/p-info.txt)"
  fi
  t=0; while { kill -0 $a 2>/dev/null || kill -0 $b 2>/dev/null; } && [ $t -lt 25 ]; do sleep 1; t=$((t+1)); done
  if kill -0 $a 2>/dev/null || kill -0 $b 2>/dev/null; then
    echo "ITER $i PLAYERS STILL RUNNING after 25 s"; pidin -p aplay; pidin -p io-snd
    kill -9 $a $b $v 2>/dev/null; sleep 2
  else
    wait $a; ra=$?; wait $b; rb=$?; echo "ITER $i players rc=$ra,$rb"
  fi
  kill -9 $v 2>/dev/null
  sleep 1
done
echo PROBEEND
