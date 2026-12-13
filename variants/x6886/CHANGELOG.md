# Changelog

## v1.0.0

- Separate shell-only module for Infinix X6886, XOS 15 / Android 15.
- Require an enabled, selected metamodule and reject Universal conflicts.
- Run logger checks only from manual Action; remove automatic boot hooks.
- Match exact X6886 init service declarations and apply their vendor logger/debug triggers.
- Stop selected services through init and stage a shell-only `logcat` stub.
- Preserve vendor property values for removal; use only finite exact-executable kill checks.
