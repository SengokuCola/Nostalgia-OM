#!/bin/sh
{
  echo "ADUI_SH arg=$1"
  chmod +x /tmp/adui/airdrop_ui /tmp/adui/a53send
  /tmp/adui/airdrop_ui "$1" --daemon
  echo "DAEMON_RC=$?"
} >/tmp/ad_boot.log 2>&1
/tmp/adui/a53send /tmp/ad_boot.log >/dev/null 2>&1
exit 0
