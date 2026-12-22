#!/usr/bin/env bash
# Run only on a disposable Linux CI runner or test VM/container.
# Creates an isolated loopback-only sshd and a fresh test account.
set -euo pipefail

if [[ "$EUID" != 0 || "$#" != 1 || ! -x "$1" ]]; then
  echo "Usage (on an isolated Linux test system): sudo bash $0 /path/to/save_sync_sftp_test" >&2
  exit 2
fi

test_binary="$(realpath "$1")"
server="$(mktemp -d /tmp/dvl-sftp.XXXXXXXX)"
user="dvl-test-$(openssl rand -hex 4)"
created_user=false
pid=
cleanup() {
  if [[ -n "$pid" ]]; then
    kill "$pid" 2>/dev/null || true
    wait "$pid" 2>/dev/null || true
  fi
  if [[ "$created_user" = true ]]; then
    userdel "$user" || true
  fi
  rm -rf -- "$server"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

chmod 755 "$server"
install -d -m 755 /run/sshd
ssh-keygen -q -t ed25519 -N '' -f "$server/host_key"
ssh-keygen -q -t ed25519 -N '' -f "$server/client_key"
useradd -M -U -d "$server/home" -s /bin/sh "$user"
created_user=true
export DVL_SFTP_TEST_PASSWORD="$(openssl rand -hex 24)"
printf '%s:%s\n' "$user" "$DVL_SFTP_TEST_PASSWORD" | chpasswd
install -d -o "$user" -g "$user" -m 700 "$server/home" "$server/home/.ssh"
install -o "$user" -g "$user" -m 600 "$server/client_key.pub" "$server/home/.ssh/authorized_keys"
export DVL_SFTP_TEST_DIRECTORY="$server/devilutionx-sftp-test-$(openssl rand -hex 8)"
install -d -o "$user" -g "$user" -m 700 "$DVL_SFTP_TEST_DIRECTORY"
export DVL_SFTP_TEST_HOST=127.0.0.1 DVL_SFTP_TEST_PORT=2222
export DVL_SFTP_TEST_USER="$user" DVL_SFTP_TEST_ALLOW_WRITE=yes DVL_SFTP_TEST_LOCAL_DIRECTORY=yes
export DVL_SFTP_TEST_PRIVATE_KEY="$server/client_key"
export DVL_SFTP_TEST_HOST_KEY="$(awk '{print $2}' "$server/host_key.pub" | base64 -d | sha256sum | cut -d ' ' -f1)"

cat > "$server/sshd_config" <<EOF
Port $DVL_SFTP_TEST_PORT
ListenAddress 127.0.0.1
HostKey $server/host_key
PidFile $server/sshd.pid
PasswordAuthentication yes
PubkeyAuthentication yes
KbdInteractiveAuthentication no
PermitRootLogin no
UsePAM no
AllowUsers $user
DisableForwarding yes
PermitTTY no
Subsystem sftp internal-sftp
ForceCommand internal-sftp
LogLevel ERROR
EOF
/usr/sbin/sshd -t -f "$server/sshd_config"
/usr/sbin/sshd -D -e -f "$server/sshd_config" &
pid=$!
for ((i = 0; i < 50; ++i)); do
  kill -0 "$pid" || exit 1
  if ssh-keyscan -T 1 -t ed25519 -p "$DVL_SFTP_TEST_PORT" "$DVL_SFTP_TEST_HOST" >/dev/null 2>&1; then
    echo 'Disposable loopback SFTP server ready.'
    "$test_binary" --gtest_filter=SaveSyncSftp.DisposableLocalServer
    exit
  fi
  sleep 0.1
done
echo 'Disposable SFTP server did not start.' >&2
exit 1
