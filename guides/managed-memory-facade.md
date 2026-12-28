# Managed Memory Facade

`ManagedMemoryFacade` is the first small convenience layer over canonical
content. It gives an application exact scoped names such as
`project/preferences` without copying the text into a second key/value store.

The facade deliberately separates four things:

1. a scoped alias (`ManagedMemoryKey`);
2. a canonical document and stable block reference (`ManagedMemoryRef`);
3. the canonical document revision being read or edited; and
4. the host-owned access policy.

Reading a key does not grant access, activate a prompt profile, or attach the
block to a context. The supplied `IManagedMemoryAccessPolicy` is called for
each read, edit, rebind, detach, and delete operation. `AllowAllManagedMemoryAccessPolicy`
is intended only for examples and tests.

## Two API levels

The convenience methods are:

```cpp
memory.bind({"project", "preferences"}, document, block);
memory.read({"project", "preferences"});
memory.replace({"project", "preferences"}, expected_document_revision, text);
memory.append({"project", "preferences"}, expected_document_revision, text,
              "host-operation-id");
memory.detach({"project", "preferences"}, expected_binding_revision);
```

`edit(ManagedMemoryEditRequest)` is the explicit lower-level operation. It
requires both the canonical document revision and binding revision. A stale
request returns `Conflict`; the facade never retries blindly or overwrites a
concurrent edit. An append operation id makes an uncertain retry return the
original result instead of duplicating text. Reusing the same operation id for
different input is a conflict.

Delayed commands should capture the complete reference in `expected_target`
and supply its two revisions to `edit`, or use `erase_exact` for deletion.
A new edit checks the live document revision. An identical authorized retry
within the same active binding returns its recorded result, even after a later
edit. The result names the original revision, which may no longer be current.
A rebind, including a change back to the same block, invalidates the old
command. The convenience methods target the binding current at call time.
This retry contract does not give `erase_exact` an operation receipt.

Detaching a name does not delete canonical content or historical revisions.
Deleting a block is a separate `erase` operation and leaves a retired binding
history. Rebinding a key is also separate from editing its target.

## Current boundary

The facade stores bindings and operation receipts in the facade instance. The
canonical content store remains the source of truth for text and revisions.
`snapshot_bindings()` and `restore_bindings()` export and validate only exact
references, so a host can persist alias metadata in its selected durable-record
backend and reopen the facade without copying the canonical text. Within one
binding generation the document and block identities are stable and document
revisions cannot go backwards. A new binding generation can explicitly select
a historical revision. Operation
receipts are intentionally not part of this snapshot; a host that needs
cross-process retry idempotency persists them separately. A durable MDBX
binding adapter remains a follow-up task and must not introduce a second text
corpus.

Prompt compilation remains a separate pure operation. A key read or edit does
not make a block `required`, activate a profile, or guarantee delivery. A host
must check required revisions and final inclusion after compilation.
