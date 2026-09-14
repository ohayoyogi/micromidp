# Repository instructions

- Start with `README.md`, `docs/README.md`, and the relevant setup or design document.
- phoneME is tracked directly in this repository. Do not add a clone, vendor copy, patch queue,
  or an `apply-patches` preparation step.
- Preserve upstream source headers and licenses. Mark non-obvious project changes with a concise
  `microMIDP:` comment when the reason cannot be recovered from the code itself.
- Run `scripts/check.sh` for every change, plus the narrow build or test covering the changed path.
- Treat build success, process startup, rendering, input, audio, and hardware verification as
  separate claims. Never upgrade `docs/STATUS.md` without evidence for that exact claim.
- Record hardware measurements with the tested commit, date, board, screen mode, audio setting,
  memory configuration, and application when those conditions affect the result.
- Keep temporary agent notes outside Git. The code, commits, and PR must be sufficient to resume.
- Use the PR template as the durable record of what changed, why, validation, and unresolved work.
- Before resuming old work, compare its base with current `main` and inspect related open PRs.
