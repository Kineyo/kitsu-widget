## Summary

Describe the changes in this pull request and link any related issue (e.g. `Fixes #123`).

## Type of Change

- [ ] Bug fix
- [ ] New feature
- [ ] Refactor / performance improvement
- [ ] Documentation / packaging / CI

## Verification Checklist

- [ ] `blood check` passes cleanly
- [ ] `blood test` passes cleanly
- [ ] `make all` succeeds without warnings
- [ ] `bash -n` passes on all modified shell scripts
- [ ] Zero `"Pensando..."` strings or thinking-state regressions (`grep -rn -i 'pensando' pkg/ app/ src/ lib/ lua/`)
- [ ] Zero Unicode emojis in code, UI strings, and documentation
- [ ] Local `llama-server` invocations remain capped at max 3 threads (`-t 3 -tb 3`), `nice -n 15`, and `--reasoning off --reasoning-budget 0`
- [ ] Sprite assets verified with `./bin/kitsu sprites-process --verify assets/states` (if assets or sprite logic changed)
