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

Permission to bind or edit is not permission to read. A new binding or
edit returns its actual status and reference, omitting the optional block
if that revision cannot be read. An edit receipt records that same result.
A history request checks each requested revision and fails with `Denied`
and no entries if any of them is forbidden. Only the trusted host may
export or supply binding metadata; a snapshot is not an access token.

### Authorizing a binding transition

The host's `can_rebind` is a predicate, not a notification. A transition
must be allowed on the existing reference (even a detached one) **and**
the new destination. A source grant cannot authorize a different block.
Before looking up the destination the facade checks the proposed document
and block with binding generation zero. This preliminary check uses the
requested document revision or zero for an implicit head. Zero here cannot
distinguish a current lookup from an explicit revision zero. Policies that
restrict revisions should allow the preliminary lookup of permitted targets
and check the exact revision on the nonzero generation.

The facade checks the actual destination with its resolved document revision
and assigned nonzero generation before installing it. A denied transition
returns no destination text and leaves bindings, history and receipts intact.
An identical active binding retains its generation. Detach checks the source
only. This policy does not grant read or edit access.

Generation zero is never issued. A snapshot can retain the final unsigned
64-bit generation. Rebinding to a different target, reactivating, detaching
or deleting when no successor exists returns `Conflict` without changing
the binding or canonical content. Reads, edits within that generation and
idempotent binding operations remain available subject to their usual checks.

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

### New edits and recorded outcomes

Only the canonical editor decides `NoChange` for a new edit. It checks the
expected document head in the same operation, even for an empty append or a
replacement equal to the pinned text. A stale request conflicts, regardless
of text equality. A confirmed no-op publishes no revision.

An operation ID is optional and unique across keys for one principal in one
facade. For an authorized edit on an active binding, `Applied`, `NoChange`
and `Conflict` are final for that ID. This includes target and revision
preconditions rejected by the facade and conflicts from the editor. Rebase
with a **new ID**. Reuse for different input cannot replace a receipt.
Invalid requests, missing keys/content and denied edits do not reserve IDs.

Replay checks the active binding generation, all original request fields
and current edit authority. Returning recorded text also requires permission
to read **that historical revision**. A denial returns no text and does not
erase the receipt. An identical authorized retry reports the original
outcome without another commit, not proof of the current text. Use a fresh
binding to inspect the latest canonical head; a named read stays pinned.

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
a historical revision. The last active reference must resolve. Missing
historical blocks are allowed if at least one entry resolves; for example
a retired deletion may refer to a revision without the deleted block.
The host chooses a trusted snapshot of the correct store and reconciles
its freshness; internal consistency alone cannot establish either.

Failed restoration keeps every binding and receipt. Successful restoration,
even of the same snapshot, clears **all** in-process receipts. Otherwise
they last until facade destruction, with no automatic eviction. Bound the
facade lifetime and number/size of commands accordingly. An absent receipt
after restart or restore says nothing about an earlier effect. The host
must reconcile durable operations separately: two independent commits
are not atomic even when they use the same storage context.

Rebuild consumers against matching headers and library: the additional
`expected_target` changes the public request layout. No mixed ABI is implied.

Prompt compilation remains a separate pure operation. A key read or edit does
not make a block `required`, activate a profile, or guarantee delivery. A host
must check required revisions and final inclusion after compilation.
