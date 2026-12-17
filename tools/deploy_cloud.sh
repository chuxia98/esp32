#!/usr/bin/env bash
# 部署云端中继到 VM：代码 + 页面 + systemd 单元
# 首次部署前先按 cloud/Caddyfile.snippet 配好 Caddy 和 /etc/esp32-relay.env
set -euo pipefail

HOST="${HOST:?请指定服务器，例如 HOST=ubuntu@<your-server-ip> ./tools/deploy_cloud.sh}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"

ssh "$HOST" 'sudo mkdir -p /opt/esp32-relay/web && sudo chown -R ubuntu:ubuntu /opt/esp32-relay'
scp "$ROOT/cloud/relay.py" "$HOST:/opt/esp32-relay/relay.py"
scp "$ROOT/web/index.html" "$ROOT/web/gate.html" "$HOST:/opt/esp32-relay/web/"
scp "$ROOT/cloud/esp32-relay.service" "$HOST:/tmp/esp32-relay.service"

ssh "$HOST" 'sudo mv /tmp/esp32-relay.service /etc/systemd/system/esp32-relay.service \
  && sudo systemctl daemon-reload \
  && sudo systemctl enable --now esp32-relay \
  && sudo systemctl restart esp32-relay \
  && sleep 1 && systemctl --no-pager --lines=5 status esp32-relay'
