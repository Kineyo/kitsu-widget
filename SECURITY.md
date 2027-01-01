# Security Policy

## Supported Versions

| Version | Supported |
| :--- | :--- |
| 4.0.x (Blood v0.0.29) | Yes |
| 3.0.x (Legacy C11/Lua) | Security fixes only |
| < 3.0.0 | No |

## Security Architecture & Invariants

Kitsu is designed as a local-first desktop AI companion with strict isolation and privilege boundaries:

1. **Secrets & API Keys (`0600` Policy):**
   - Cloud provider credentials (OpenAI, Gemini, Anthropic, OpenRouter) are stored exclusively in `~/.config/kitsu/secrets.json` with atomic file creation and strict `0600` permissions (`rw-------`).
   - API keys are never logged, never passed on command-line arguments visible in `ps`, and never committed to the repository.

2. **Localhost-Only Network Binding (`127.0.0.1`):**
   - `llama-server` binds strictly to `127.0.0.1:9931` (`--host 127.0.0.1`).
   - The PreMiD browser activity bridge binds strictly to `127.0.0.1:9932` with strict origin/token checks and request timeouts.
   - No services bind to `0.0.0.0` or expose unauthenticated LAN listeners.

3. **Zero Shell Interpolation (`no bash -c`):**
   - Untrusted external inputs (window titles, media metadata, browser URLs, clipboard text, or LLM responses) are never interpolated into `bash -c` or `/bin/sh -c` command strings.
   - All subprocesses use vectorized `execve` / `posix_spawn` / `Gio.Subprocess` argument arrays.
   - Tool execution (`bash` skill) is disabled by default and requires explicit user confirmation.

4. **Resource & Process Containment:**
   - Local inference (`llama-server`) is capped at a maximum of 3 CPU threads (`-t 3 -tb 3`) and lowered scheduling priority (`nice -n 15`).
   - On Linux, child inference processes use `PR_SET_PDEATHSIG` (`SIGTERM`) so no orphaned daemons remain if the parent exits.

5. **Safe Asset & Theme Loading:**
   - Theme archives and sprite packs validate paths against directory traversal (`..`) and Zip-Slip attacks before extraction.

## Reporting a Vulnerability

If you discover a security vulnerability in Kitsu:

1. **Do not** open a public GitHub issue with exploit details.
2. Report it privately via GitHub Security Advisories (`https://github.com/Kineyo/kitsu-widget/security/advisories/new`) or contact the maintainers directly.
3. Include:
   - Kitsu version and platform (OS, Wayland compositor / desktop environment).
   - Steps to reproduce or minimal proof-of-concept.
   - Potential impact assessment.

We aim to acknowledge reports within 48 hours and provide a remediation timeline or patch within 7 days for confirmed high-severity issues.
