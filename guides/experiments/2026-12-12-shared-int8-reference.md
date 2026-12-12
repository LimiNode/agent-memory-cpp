# Shared INT8 reconstructed-cosine reference

The internal C++17 scorer ranks already-selected rows over one signed-byte
code table. It retains only K winners, using the computed binary64 score
followed by canonical numeric unit ID. The encoder's positive row scale
cancels in cosine; this scalar reference derives the norm directly from the
code and rejects zero-direction inputs. It does not duplicate or adopt the
historical FP32 reduction or persisted inverse-norm sidecar.

The prior 392-byte/document research arm counts a 384-byte signed code and
two FP32 side fields. A future matched storage comparison must include all
side fields, revision bindings and physical overhead. This slice does not
select a layout, emit a codebook, or persist FP32 document vectors.
The [historical packed comparison](2026-10-03-native-flat-and-r4-finalist-wave.md)
remains separate evidence.

The focused control uses analytical cosine values, signed extremes, reversed
ID ties at the cutoff and a late invalid row. Both a direct arm and a future
THQ prefilter may pass the same borrowed rows to this scorer. This test does
not qualify that prefilter, independently establish candidate eligibility,
run Modern R4 or measure fresh qrels, runtime or persisted footprint.
