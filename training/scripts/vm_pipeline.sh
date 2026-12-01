#!/bin/bash
# SPDX-FileCopyrightText: 2026 ex-rmx contributors
# SPDX-License-Identifier: AGPL-3.0-or-later
# Runs on the training VM: wait for downloads, prepare data, train, export.
# Writes /data/STATUS (RUNNING / DONE / FAILED) so the operator can stop the VM.
set -u
cd /opt/ex-rmx-training
HOURS=${HOURS:-24}
echo RUNNING > /data/STATUS
fail() { echo "FAILED: $*" | tee /data/STATUS; exit 1; }

while tmux has-session -t slakh 2>/dev/null; do sleep 60; done
grep -q DONE /data/logs/slakh.log || fail "slakh download"
.venv/bin/python scripts/prepare_slakh.py /data/raw/slakh2100_flac_redux /data/slakh /data/manifests --delete-raw \
  > /data/logs/prepare.log 2>&1 || fail "prepare slakh"
while tmux has-session -t vocals 2>/dev/null; do sleep 60; done

VOC=$(ls /data/manifests/vocals_*.jsonl)
.venv/bin/python -m rmxsep.train --out /data/runs/v1 \
  --manifest /data/manifests/slakh_train.jsonl $VOC \
  --eval-manifest /data/manifests/slakh_validation.jsonl $VOC \
  --batch 4 --workers 7 --synth-prob 0.4 --steps 120000 --max-hours "$HOURS" \
  --eval-every 2000 --eval-items 64 > /data/logs/train.log 2>&1 || fail "training"
.venv/bin/python -m rmxsep.export_ggml /data/runs/v1/best.pt /data/runs/v1/ggml-model-rmxsep-4s-f16.bin \
  >> /data/logs/train.log 2>&1 || fail "export"
cat /data/slakh/ATTRIBUTION.txt /data/vocals/ccmixter_ATTRIBUTION.csv > /data/runs/v1/ATTRIBUTION.txt 2>/dev/null
echo DONE > /data/STATUS
