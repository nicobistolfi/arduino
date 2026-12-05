---
name: santa
description: Manage the Santa projector Raspberry Pi over SSH. Use for player deployment, playback diagnostics, file transfers, and system maintenance on the project's Pi.
---

# Santa projector Pi

## Resolve the SSH destination

Use the destination the user gives in the current request. For missing details, consult
the available conversation history for this project's Pi and the environment variables
`SANTA_SSH_HOST` and `SANTA_SSH_USER` for its hostname and SSH login. Read only
the relevant variables. If the sources disagree about the intended target, ask
which one to use. If either value is still missing, ask the user for just that
value before connecting. Never infer the remote login from the local account
or the hostname from the project name.

Use the resolved values as shell variables for the operation. Keep actual SSH
destinations, account names, network profiles, and credentials out of tracked files.

```sh
ssh -o BatchMode=yes -o ConnectTimeout=10 -l "$SANTA_SSH_USER" -- "$SANTA_SSH_HOST" 'uptime'
```

## Operate the player

- Inspect the running player and its launcher to locate the installation. Use the remote account's home directory for user-relative paths.
- Before deploying, check the branch's runtime dependencies on the Pi and back up the scripts being replaced. Preserve local media and broker settings.
- Restart through the existing launcher. Check the player log and, for versions supporting readiness queries, verify a live MQTT acknowledgement. Keep broker credentials out of command arguments and logs.
- For desktop tasks, discover the active graphical session and its Wayland socket on the Pi. Use the session owner's runtime directory.
- For diagnostics, use `systemctl --user` for user services, `journalctl` for service logs, and `vcgencmd measure_temp` or `vcgencmd get_throttled` for Pi health.
- Inspect the installed OS, interfaces, devices, and permissions as needed. Use unprivileged operations where possible. If sudo requires interaction, have the user enter the password in their terminal.
- Confirm disruptive maintenance such as rebooting, updating firmware, repartitioning storage, or changing remote access. For SSH or network changes, back up the active configuration and keep the original connection open until a second connection succeeds.
