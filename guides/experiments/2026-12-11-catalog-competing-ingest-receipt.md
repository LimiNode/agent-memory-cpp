# Competing Raw catalog ingest receipts

Status: **characterization, not acceptance**. The production catalog is
unchanged. This isolated fixture uses temporary databases and synthetic
binary bodies, not existing catalog files.

Both child processes observe the same binding as absent and pause at the
existing `BeforeIntent` fault point. Process A writes its intent. Process B
is released only after A terminates; B still has its original absence
result. A separate read-only transaction fingerprints the intent's exact
encoded value before and after B. A fresh process then opens the catalog,
reads the exact body, and tests replay and conflict. A second table prefix
in the same MDBX environment accepts a different body for the same local
binding key without modifying the first prefix.

| A's committed state at exit | B's proposal | Observed result |
| --- | --- | --- |
| Binding and intent, no acknowledgement and no finalized receipt | Same exact bytes, identity and metadata | B finalizes the exact binding; reopen and same replay return that artifact. |
| Binding and intent, no acknowledgement and no finalized receipt | Different bytes | B replaces the pending intent, then throws `artifact binding identity conflict`. The raw binding remains A's and fresh catalog recovery finalizes A. |
| Intent only, no CAS publication | Different bytes | B replaces the reservation and finalizes B. Fresh recovery sees B, not the first durable reservation. |

The second case proves that even a refused published-binding conflict can
change the pending evidence. The third proves that an intent write is not
an exclusive reservation across catalog instances. The mechanism is the
absence read before the writer transaction followed by unconditional
`insert_or_assign`; a per-instance mutex does not cover the competing
process. Prefix isolation qualifies physical namespaces only, not owner
authentication or authorization within one prefix.

The smallest corrective slice is writer-transaction revalidation of the
binding and pending tuple before creating an intent, plus proving that
publication/finalization still match the reserved tuple. Same proposal
replay is admissible; differing requests return `Conflict` before changing
metadata or publishing a competing CAS file. Retest all three schedules
against that invariant before considering a general Record Store transition.
A duplicate journal would not make binding/catalog/CAS publication atomic;
this evidence does not justify schema migration or catalog replacement.

Windows x64 MinGW 15.2 Release, pinned libmdbx `fc8b8e4`,
mdbx-containers `b28ce3a`, production source `84a5b1b4`: targeted CTest
passed three observed runs. Executable SHA-256:
`4f1687f24b35ec4f54e9b66d37e5385fa25e8e4482be1658eca11eb86c80bd46`.
This
shows the current behaviour under the chosen schedule, not successful
qualification of the desired reservation invariant, native commit failure,
or power-loss durability.
