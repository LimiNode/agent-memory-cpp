# Attribution decision controls

Research only, synthetic data. No inference provider is a dependency of the
C++ library. See [the corrected results](../../../guides/experiments/2026-12-23-decision-controls.md).
These scripts consume the separately supplied C++17 review kit, not a
production model adapter. Preserve exact prompt text and Unicode. Use new
output paths; raw trials are never silently appended to older trials.

## Offline scoring

Use Python 3.11+ with assertions enabled. The review bundle supplies the
kit's `cases.json` and the raw synthetic trials under `models`. No model,
Python packages, network, GPU or training is needed for this step.

```bash
python3 -B score.py "$KIT/cases.json" "$RESULTS/models" "$NEW/score.json" kev08cpu kev4cpu thinking bonsai
```

The scorer validates the normalized LF bytes of `holdout.json`, joins by
case **and** order, and reports separate known/unknown denominators. A
non-answer is not necessarily a refusal: check `invalid`, `abstain_known`,
`answered` and `false_unknown`. `known_with_refs: null` means the output
channel did not provide references. `changed` counts name changes (including
to or from abstention) only in valid pairs. Gate output is a decision about
sufficiency, not a person. The `-dot` arms strip one terminal full stop;
they never replace strict parsing. `staged` checks sufficiency plus valid
nonempty references, not entailment. `direct-check` additionally requires
agreement with one direct statement detected by the simple rule baseline.
It was added after examining results; report as exploratory.

## Regenerating trials

The C++17 kit `AM-Revision-R1-Cpp17-20261222.zip` contains the JSON fixture
and `decision_probe.cpp`. Its complete offline code and provenance accompany
the review bundle. Build its `decision_probe` with CMake >= 3.20, libcurl
and nlohmann/json >= 3.10. Supply the PM1 `tools/personal-memory-lab`
directory from Agent Memory commit
`296e4d8ad27fe6f0fe845dfe808bab0d2bb73bc6` and install `psutil`.
Start in this folder with the paths below bound to local inputs. On the
original Windows host, add `--wsl` to invoke a Linux probe; `--cases` and
`--probe` then name paths in the Linux filesystem. Other paths are local to
the Python process. The server is a local executable, not an endpoint URL.

```bash
args=(--server "$SERVER" --model "$QWEN" --pm1 "$PM1" --probe "$PROBE" --cases "$KIT/cases.json")
python3 -B run_diagnostics.py "${args[@]}" --output "$NEW/main"
python3 -B independent.py "${args[@]}" --output "$NEW/main"
python3 -B permutations.py "${args[@]}" --output "$NEW/main"
python3 -B other_control.py "${args[@]}" --think --sha256 "$QWEN_SHA" --output "$NEW/thinking"
python3 -B other_control.py --server "$SERVER" --model "$BONSAI" --pm1 "$PM1" --probe "$PROBE" \
  --cases "$KIT/cases.json" --sha256 "$BONSAI_SHA" --output "$NEW/bonsai"
```

Use llama.cpp b13581 (50283ac0e), original Windows server SHA-256
`a6be94f5286fddb4f9de13ab16b3d48b912c576f61178fc809a7a8ceda71051e`.
The two GGUF files are separate controls, not a pure model-size contrast.

| Repo and revision | Input / SHA-256 |
|---|---|
| Qwen/Qwen3-0.6B-GGUF `23749fefcc72300e3a2ad315e1317431b06b590a` | `Qwen3-0.6B-Q8_0.gguf` / `9465e63a22add5354d9bb4b99e90117043c7124007664907259bd16d043bb031` |
| prism-ml/Ternary-Bonsai-2.5-27B-GGUF `28a7093cc25bc151cc2b284c5570f12ce343fdcf` | `Ternary-Bonsai-2.5-27B-Q2_0.gguf` / `84496171ca79d4d33fb45612a2afd8303ec494baf916281023b7dc9cb3b3b9fa` |

For the local System One controls use jaredpalmer/kev commit
`c81e69a95987f5bc66e42914492c4e1da675b98e`, Python 3.12.13, CPU PyTorch
2.8.0, transformers 5.27.1 and the pinned inputs below. Populate the
Hugging Face cache before starting. The server subprocess runs offline.
Use the adapter directory corresponding to the cached base model.

| Adapter or base | Revision |
|---|---|
| jaredpalmer/kev-0.8b | `bf75a6a8848ea6960ff2ed108d9ed44c2941174f` |
| jaredpalmer/kev-4b | `6cfce5c2fa4b4bd64026336ab649c5ca78857d52` |
| Qwen/Qwen3.5-0.8B-Base | `dc7cdfe2ee4154fa7e30f5b51ca41bfa40174e68` |
| Qwen/Qwen3.5-4B-Base | `1001bb4d826a52d1f399e183466143f4da7b741b` |

```bash
python -B run_kev.py --source "$KEV" --adapter "$ADAPTER08" --hf "$HF" --probe "$PROBE" \
  --cases "$KIT/cases.json" --output "$NEW/kev08cpu"
python -B run_kev.py --source "$KEV" --adapter "$ADAPTER4" --hf "$HF" --probe "$PROBE" \
  --cases "$KIT/cases.json" --output "$NEW/kev4cpu"
```

Record CPU time and sampled resident bytes of the actual inference process
tree. Windows' virtual-environment launcher alone does not represent that
cost. The archived original `kev08` is used only to compare repeated choices
and scores, never for estimating CPU or RAM. Do not start simultaneous
providers on one host. The budgeted Qwen control retains the length of the
reasoning field and the final answer separately; it never scores intermediate
text. Record final-answer truncation as an invalid response.
