# Recovery storage cohabitation fixture

Status: **tested opt-in subset; not expanded-profile qualification**. The
fixture combines the public Conversation API (main `27e3d241`), experimental
Runtime Record Store `79e80fa2`, and Recovery Holds `8efd1d28`. It does not
activate a default environment or migrate an existing profile.

| Actual adapter | Named DBIs |
| --- | ---: |
| Conversation import/history | 3 |
| Runtime Durable Record Store | 3 |
| Raw Artifact Catalog | 6 |
| Recovery Artifact Holds | 1 |
| Typed KnowledgeUnit Store | 5 |
| **Observed total** | **18** |

One host-owned `MdbxStorageContext` uses 4 KiB pages (observed native key
limit 2022 bytes) and 34 named slots, leaving the required 16 free. The
fixture opens actual adapters with exact declared peaks and distinct
prefixes. The host starts independent write operations concurrently,
then resolves exact Conversation, Runtime, Raw CAS, hold and KnowledgeUnit
data. It refuses incompatible Conversation quotas, Runtime incarnation
and hold incarnation; a native logical key/value inventory proves those
refusals and dropping a Conversation handle do not change another table.
After all handles and the connection close, a fresh context opens and
verifies all five profiles. Conversation replay does not add another entry.

MinGW 15.2 Release, Windows x64, pinned libmdbx `fc8b8e4`,
mdbx-containers `b28ce3a`: targeted CTest `recovery_storage_cohabitation`
passes 1/1. This is not the 83-DBI expanded configuration, an MDBX failure
matrix, device durability, or a claim that one cross-profile transaction
coordinates independent writes.
