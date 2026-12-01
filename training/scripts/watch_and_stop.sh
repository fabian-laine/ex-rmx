#!/bin/bash
# Local watcher: when the VM pipeline ends (or the hard cap is hit), fetch results and stop the VM.
ID=$1; ZONE=$2; HOST=$3; OUT=$4; CAP_H=${5:-34}
SSH="ssh -i $HOME/.ssh/id_ed25519 -o ConnectTimeout=20 -o BatchMode=yes"
start=$(date +%s); mkdir -p "$OUT"
while :; do
  st=$($SSH root@$HOST 'cat /data/STATUS' 2>/dev/null)
  el=$(( ($(date +%s) - start) / 3600 ))
  case "$st" in DONE*|FAILED*) break;; esac
  [ $el -ge $CAP_H ] && { st="CAP reached (${CAP_H}h)"; break; }
  sleep 300
done
echo "status: $st"
rsync -az -e "$SSH" --include='*.bin' --include='metrics.jsonl' --include='ATTRIBUTION.txt' --include='best.pt' \
  --include='args.json' --exclude='*' root@$HOST:/data/runs/v1/ "$OUT/" 2>&1 | tail -2
rsync -az -e "$SSH" root@$HOST:/data/logs/ "$OUT/logs/" 2>&1 | tail -2
scw instance server stop "$ID" zone="$ZONE" 2>&1 | tail -1
sleep 120
scw instance server get "$ID" zone="$ZONE" -o json | python3 -c "import json,sys;print('VM state:', json.load(sys.stdin)['state'])"
