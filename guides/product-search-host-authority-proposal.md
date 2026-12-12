# Product Search: host authority at the final read frontier

Source baseline (2026-12-10): `07b2039ea8895cd79a9b39cf1ec16b50b1a4cbe5`.
Implementation decision (2026-12-11): the first opt-in candidate uses Profile A
with explicit approval of the ranking population and separate hit disclosure.
The [Product Lexical Path specification](https://github.com/LimiNode/agent-memory-cpp/pull/692)
records the normative owner update. This companion document does not enable
the route, change Conversation Core authority, or establish that a host
binding has been tested. Profile B and product activation remain **HOLD**.

## Authority boundary

[Conversation Core's admission contract](conversation-reference-store.md#admission-and-authority)
assigns authentication and per-operation authorization to the trusted host.
The host supplies an exact scope and a binding for the relevant principal,
permissions, and policy revision. A scope, actor, observer, role, or cursor
does not grant access. [Its continuation contract](conversation-reference-store.md#bounded-reads-and-frontiers)
also requires current host authorization on each use; an opaque binding is
not proof that access remains current. The proposed search path retains
this boundary without reusing Conversation Core cursor or storage types.

The host owns the authenticated subject, selection of execution profile, and
permitted disclosure to a specific consumer. Search owns verification of the
selected canonical scope, unit/projection revision, source digest and range,
and completeness of its query universe. A valid grant cannot make a stale
source current. An unchanged MDBX transaction ID cannot make a grant current.
Neither establishes the integrity of returned CAS bytes.

Two facts from the source baseline constrain implementation:

- The [persistent lexical adapter](../src/agent_memory/infrastructure/mdbx/MdbxPersistentLexicalCandidateAdapter.hpp)
  supplies a bounded, non-authoritative candidate window. Its `Complete`
  describes lexical membership, not permitted top-K. It is not a host adapter
  and does not apply authority before scoring.
- The [durable exact-generation reader](../src/agent_memory/infrastructure/mdbx/MdbxExactIndexGenerationStore.cpp)
  invokes its existing `authorize` callback inside a read transaction. That
  seam is not suitable for a potentially blocking external authority call or
  proof of authority at T1. Do not pass an external policy client to it.

No accounts, authentication, role storage, ACL language, new DBI, or public
grant API are proposed here. Policy semantics belong to the host.

## Profiles

**A — explicitly bounded trusted local host.** The host chooses this profile
before execution and supplies an operation-bound grant from its own trusted
configuration, not from query fields or content. The grant binds the subject,
audience, exact scope and operation, the allowed ranking population, allowed
search and materialization targets, disclosure, and validity through the
operation's T1. A fixture may represent allowed
targets as an immutable set of exact unit/source revision bindings and
allowed source ranges. A local host using this profile must guarantee that
the grant cannot change within the operation under the agreed semantics
(for example, frozen fixture state or host-controlled operation lifetime).
Copying a live policy decision into an immutable object does not meet that
condition. A revocable live local policy belongs in B as well.

A missing or out-of-profile grant refuses the operation. A disallowed item
within a valid grant is ineligible; it does not consume final K. There is no
scope-only allow, empty-grant allow, or fallback from B to A.

**B — dynamic host policy.** The host provides an immutable, owning view of
the effective grants and disclosure policy, plus a linearizable observation
of a non-reused authority identity. That identity must identify the issuer
and its incarnation and cover the subject, scope, operation, audience,
effective authorization and disclosure inputs for the **whole query
universe**. The host can conservatively version all authority state or use a
scoped identity only if it covers every relevant producer. Membership and
delegation changes, grants and revocations, expiry, policy changes, and
consumer disclosure changes must not be able to change eligibility or
disclosure while leaving this identity valid. The snapshot and its identity
must come from the same observation. This is a semantic contract, not a
required token layout.

## Authority at T1

T0 is the query-data observation; T1 is the final authoritative data
observation after the required byte verification. The data-side proof for
T1 is separate. For a first dynamic implementation, the proposed proof is:

1. Complete authority observation A0 before acquiring T0. Evaluate
   eligibility against the bounded A0 view, on exact candidate/source
   bindings. Apply it before accumulating candidates; hydrate only eligible
   targets, and keep intermediate data private.
2. Verify source bytes outside MDBX transactions. At T1, validate the
   data-side evidence and fix the owning result for this execution. Close
   the transaction. No result or diagnostic reaches the consumer yet.
3. Begin authority observation A1 after closing the final transaction.
   Publish the policy-safe result only if A1 confirms the same effective,
   non-reused identity and grant validity spanning A0 through A1. Any
   relevant intervening change, expiry, restart without continuous identity,
   unavailable evidence, timeout, or cancellation refuses that result.

Because `A0 <= T0 <= T1 <= A1`, a complete identity that cannot be reused
after a relevant change, with validity throughout the bracket, proves the
effective authority used by execution also held at T1. Comparing allow
decisions, policy strings, content fingerprints, timestamps, cached
credentials, or the selected hits alone cannot establish that fact. For
expiry, either the identity must cease to be valid at expiry or the host
must verify coverage of the entire bracket using its own authority clock;
the library's clock is not authority. Changes after T1 but before A1 may
cause conservative refusal. The guarantee is authorization **at T1**, not
an irrevocable entitlement to deliver later. A consumer requiring
revocation to fence delivery needs a separate host-owned delivery guarantee.

In A, the explicit host lifetime guarantee and the same exact bounded grant
provide authority at T1 without A1. Neither profile performs network,
potentially blocking, or re-entrant policy calls within a MDBX transaction.
Use bounded local membership checks over owning evidence, or copy bounded
inputs out before evaluating them. A dynamic host without the stated
freshness, coverage, or validity guarantees stays on HOLD; a second best
effort allow decision cannot substitute for them.

## Safe disclosure and completeness

Return only fields permitted for the specific audience and verified
candidate revision. No denied identifiers, text, provenance or diagnostic
details cross that boundary, including through logs or traces handed to
that consumer. Omit scores, collection and candidate counters, denied
counts, and raw backend diagnostics by default. Only safe, coarse result
states leave the boundary. A genuine budget refusal or missing authority is
not a successful empty search; if a finer status depends on restricted work,
the host must define a policy-safe mapping before exposing it.

Suppressing scores does not suppress rank leakage. If the recipient may not
learn anything from denied units, then every ranking input that influences
which authorized results are returned and in what order must come from
authorized inputs: BM25 `N`, DF and mean length included. For example, a
denied non-hit can still alter mean length and the order of permitted hits.
For Profile A the host must affirmatively approve the entire selected
scope-local population whose N/DF/length feed BM25; approval is not inferred
from the scope identifier or grants to materialize particular units. If that
population is not permitted, select an already permitted population under the
same contract or refuse. Do not silently recompute per-principal statistics
or substitute a smaller unrestricted window. An authorized-corpus statistics
profile is separate. Neither an exact audit nor score omission establishes
timing or completion-category isolation.

For the bounded MDBX reference, the host must also affirmatively accept the
environment's influence on timing and coarse outcomes for this audience.
The primary census charges physical rows outside the ranking population and
the conservative T1 witness may reject after an unrelated write. Permission
to use one ranking population does not authorize either form of influence.
Absent this distinct approval, the route refuses before T0. Hosts needing
isolation must not expose this reference to a hostile observer. The approval
does not expand the exact result allowlist or the set of fields disclosed.

Apply final K after canonical admission, bounded verified hydration, and
deduplication. No result can claim complete current top-K without both
coverage of the admissible universe and the data and authority proofs. A
stable result for the selected generation can still omit newly eligible
units; a later grant can add candidates without changing the MDBX store.

## Acceptance before integration

These are proposed controls, not executed tests. Use the same authority
contract for lexical and exact semantic retrieval; algorithm-specific
coverage and ranking oracles remain separate.

| Control | Required observation |
|---|---|
| Explicit A grant; missing, wrong-scope, expired or B-tagged evidence | Exact in-profile binding can proceed. Invalid evidence returns no candidate data and never falls back to A. |
| K=1, denied would-be leader | The eligible second result wins against an independently computed authorized ranking. A bounded scan that cannot prove coverage reports incompleteness. |
| Same eligibility, with and without explicit whole-population ranking permission | A permitted non-hit may influence average length and ordering without being materialized. An unapproved population must be refused, including when scores and counters would be omitted. |
| Static MDBX data; revoke or change bound range/disclosure between A0 and T1 | No candidate data are released even though the data witness passes. |
| Static MDBX data; grant a previously ineligible leader | No complete result for the old authority identity. |
| Allow → revoke → regrant; issuer restart with local counter reuse; expiry without a write | The old authority evidence is rejected in each case. |
| Authority unavailable, cancelled, or blocked | No fallback; bounded refusal. A blocking-policy test double verifies that A0/A1 run outside MDBX transactions. |
| A1 detects change after T1; change after A1 | First case may conservatively refuse; second does not retroactively invalidate proof at T1. Do not treat either result as delivery-time authorization. |
| Candidate source stale or CAS bytes corrupt while grant is valid | Authority does not bypass canonical revision or materialization failure. |
| Two fixtures differ only in denied units or terms (A16 follow-up) | For a restricted disclosure profile, returned IDs, text, order, published scores, aggregate counts and exposed diagnostics do not reveal the difference. Compare final serialized responses including permitted trace output, with synthetic fixtures only. |

Review the two profiles with the host and Conversation Core owners before
settling A. Owner decisions needed: what can change during a search, which
host service can prove authority at T1, and which outputs (including
ranking and counters) may disclose cross-scope or denied-unit information.
The next executable slice is a frozen-grant fixture comparing the returned
authorized top-K and byte ranges against an independent oracle. It does not
promote a dynamic provider or choose a persisted policy representation.
