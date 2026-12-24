# Independent research review: PR #854--#856

This is a research review, not a GitHub approval or merge authorization.

## PR #854 — THQ4 packed Hamming

HEAD `315c39f2e13ac12f231b59f15d6688c305770c2f`. The diff is limited to the
internal ordinal-Hamming implementation, its test, CMake registration and an
experiment note. It does not add a public scorer, change a production default,
or change the retrieval API. The arithmetic path is isolated behind the
research target and the test checks packed ordinals, ties and invalid inputs.

The original run had a timed-out macOS Framed Zstd check. A failed-job rerun
was requested; the replacement job is still pending. Do not merge while the
required gate is pending.

## PR #855 — compact Search Serving lab

HEAD `5239e270a4a461b2a234b0c27ae59bdff64ae79d`. The diff is research-only:
reports, scripts, compact scan/route controls and receipts. It does not change
the production build or defaults. Its evidence is tied to the Search Serving
lab base rather than directly to `main`; manifests and source hashes must stay
bound to that worktree. The rerun of its macOS Framed Zstd check is still
pending.

Two additional synthetic controls were added on the separate Search Serving
lab branch (PR #852) at
`3bda2e9bef0fd6171af31bf09e437976e4d3a40e`: `filtered_ann_control.py` and
`activation_pool_control.py`. Both pass Python syntax and produce deterministic
receipts; neither is a production qualification.

## PR #856 — Personal Memory PM1 evidence

Corrective HEAD `2df57e843cc2c7b2775f8c83ec7389107cca0123`. Independent review
found no source, public API, dependency or default regression. The one
reproducibility defect was fixed: the README now invokes the native binary at
`$BUILD/pm1_storage`, matching the single-config CMake target (Windows adds
`.exe`). The Python suite is **32/32**; native PM1 boundary tests are **4/4**
and the direct long-thread sweep covers 64/65/341/342/512 messages. The new
hosted CI run is still in progress and the PR remains Draft without an
independent GitHub approval.

The receipt's local source and result hashes were independently checked. The
result bundle is retained in the local research workspace, but it is not an
externally linked release asset; an external reviewer needs that retained
bundle to verify the result hashes.

## Gate

All three PRs remain research-only and HOLD. Merge requires completed green CI,
an independent GitHub review where required, and explicit user authorization.
No production defaults, Product Search, or release decision follows from this
document.
