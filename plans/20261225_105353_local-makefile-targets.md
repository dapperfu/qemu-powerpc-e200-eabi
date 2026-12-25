# Local Makefile targets

Keep the existing `make deb` and Meson `make install`. Add source-tree targets `local-deb`, `local-deb-install`, `local-install`, and `local-uninstall`, with the new `.deb` named by the packaging rule.

## Decisions already made

- Keep existing `make deb` (`qemu-e200-<branch>.<describe>[+dirty].deb`, `/opt/e200-toolchain`) and Meson `make install` in a configured build directory.
- New targets: `make local-deb`, `make local-deb-install`, `make local-install`, `make local-uninstall`.
- `local-deb` uses the same package payload as current `make deb`. Only the filename changes.
- Filename follows `.claude/rules/packaging.md`: `powerpc-vle-qemu[-<tag>]~git<YYYYMMDD>.<12hex>[.dirty].deb`.
- Tag is an exact tag on HEAD, never `git describe`. Several tags on HEAD fail until one is selected. Missing Git metadata fails.
- Date is the committer date in UTC. Dirty includes staged, unstaged, untracked, and submodule changes.
- `local-deb-install` runs `sudo apt install` on that `.deb`.
- `local-install` copies `build-deb/qemu-system-e200` to `~/.local/bin` only. If the binary is missing, build it first.
- `local-uninstall` removes that binary from `~/.local/bin`.
- Filename tests are a shell test that does not need a full QEMU build.

This HEAD has no exact tag (`git describe` is ancestor `deb-41`), so a clean `local-deb` here would be `powerpc-vle-qemu~git<committer-date>.<12hex>.deb`.

## Implementation

Add a filename helper, `scripts/deb-filename.sh`, that prints the packaging-rule name for stem `powerpc-vle-qemu`. Optional `DEB_TAG=` selects one tag when HEAD has several.

Add `scripts/test-deb-filename.sh` covering:

- untagged clean, untagged dirty, tagged clean, tagged dirty
- ancestor tag is not copied into the name
- several tags on HEAD fail unless one is selected
- missing Git metadata fails

Extend `scripts/deb.mak` (already included from the top-level `Makefile`, and already in `UNCHECKED_GOALS` so it works without `configure`):

- `local-deb`: same recipe as `deb`, with `DEB_OUT` set from the helper
- `local-deb-install`: depend on `local-deb`, then `sudo apt install` the written file
- `local-install`: if `build-deb/qemu-system-e200` is missing, configure/build `build-deb` the same way `deb` does; then `install -D` the binary to `$(HOME)/.local/bin/qemu-system-e200`
- `local-uninstall`: `rm -f $(HOME)/.local/bin/qemu-system-e200`

Update `help` and `UNCHECKED_GOALS` in `Makefile`. Leave `.github/workflows/deb.yml` on the current `make deb` name.

New files get a header that they belong to the e200 fork and are not upstream QEMU files.

## Out of scope

- Changing current `make deb` / CI artifact names
- Copying firmware for `local-install`
- Replacing Meson `make install` inside `build/`

## TODOs

- [x] Add `scripts/deb-filename.sh` that emits the packaging.md name for `powerpc-vle-qemu`
- [x] Add `scripts/test-deb-filename.sh` for the four names, ancestor tag, multi-tag, and missing Git
- [ ] Add `local-deb`, `local-deb-install`, `local-install`, and `local-uninstall` in `scripts/deb.mak`
- [ ] Expose the new targets in `Makefile` `UNCHECKED_GOALS` and `help`
- [ ] Run the filename shell tests and a dry check of the new Makefile targets
