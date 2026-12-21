# Commit message errata

e200 fork only. History is not rewritten to correct a commit message,
so wrong statements in committed messages are corrected here instead,
each in its own commit. A reader of `git log` for the expansion
should read this file alongside it.

| Commit | Field | As committed | Correct | Cause |
| --- | --- | --- | --- | --- |
| `2cbf1b07cac0` | `Fixes:` | `a5369d1db4ea` | `a5369d1db431` ("hw/gpio/mpc57xx_siul2: Add the MPC5748G SIUL2") | Hash lengthened by hand instead of with `git rev-parse --short=12` |
| `22abd3e0a336` | `Fixes:` | `149de68470fa` | `149de6847091` ("eabivle: Record the baseline for the e200 microcontroller expansion") | Same |

The subjects in both trailers are correct and identify the commits
without ambiguity. Hashes in later trailers are produced with
`git rev-parse --short=12`.
