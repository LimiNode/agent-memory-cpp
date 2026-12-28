# Recovering a session without repeating tool effects

This is an experimental host example using the existing
[Conversation importer](conversation-source-import.md) and
[durable journal](durable-record-mdbx-profile.md). It exercises a single,
bounded development session on disposable files. It does not activate a
runtime, change Current, execute real tools, or send messages.

## Evidence and authority

The host supplies an authenticated role, a trusted path/incarnation pair,
immutable test evidence and the allowed operation. CLI arguments model
trusted dispatch, **not** authentication. The shared chat and the worker's
private note use different Conversation scopes. The reviewer can resume
the public session; it does not read the private stream. The worker can
also see the private note. The host checks the role/command pair before
opening storage, including on stale sessions and verifier retries. Entry
numbers do not grant rights.

The shared message has an original revision and a corrected representation
with an explicit reason. Recovery uses the bounded, complete Current view
for display and exact references for past evidence. A failed or partial read
is not an empty chat. The request keeps the original parameter artifact,
while the host separately identifies the admitted, narrower parameters.
The authored source observations in the example are the synthetic fixture
evidence; they are not a production artifact catalog.

## Restart boundary

The single host publisher serializes transitions. A journal checkpoint
names exact, already committed Conversation occurrences. Advancing its
stream head is the local publication point, not a distributed commit.
Interrupted response admission can be replayed under the same occurrence
key without another call. Restart alone never dispatches anything.

1. `requested` is an observed tool call, not dispatch.
2. `attempted` authorizes no retry. A crash here leaves the effect unknown.
3. `reported` binds a source-reported successful result to its exact call.
   A report and even a matching call token do not prove any effect.
4. Only an independent verifier observing the exact test-service record
   for this incarnation, task, chat, source revision, exact call, original
   and effective parameters, attempt and reported result can confirm it.
   Checkpoint four retains the full matched observation including the
   simulator occurrence ID (scoped by incarnation) and outcome, not
   merely a flag or a reference to the source-reported result.
   The fixture uses a second local file controlled by a simulator process.
   Its trust comes from the test harness, not a file name or signature.
5. The checkpoint remains historical if the chat changes. A new task
   revision must not silently reuse the old confirmation. Reauthorize,
   compare the exact source and reconcile outside the agent before acting.

The host must fence concurrent semantic writers and authenticate the
observer, source artifacts and receipts in a deployment. An ambiguous
commit is not evidence that it is safe to repeat an external action.

## Reproduce

With MDBX and tests enabled build `agent_memory_managed_session`, then
run `ctest -R agent_memory_managed_session_test --output-on-failure`.
With the C++17 SDK and providers installed, configure
`packaging/consumers/mdbx-installed`, build
`agent_memory_session_installed_consumer` and pass its path to
`python3 tests/infrastructure/mdbx/check_managed_session.py`. The script
generates a fresh incarnation and uses separate processes for all steps.
Its disposable simulator uses Python's standard SQLite module, not an
Agent Memory backend or a new dependency of the library.

After an interrupted report, `resume` returns the last published checkpoint
without inferring delivery from an orphaned observation. The authorized
host retries **import of the original report**, not execution. A successful
observation from the simulator is one exact, newline-terminated line on
the verifier's stdin followed by EOF. The terminator is LF or CRLF;
trailing bytes (including SUB / 0x1A) are not EOF. Missing, mismatched,
truncated and duplicate evidence stays unknown. The simulator models an
independently observable, successful test run; no real build is requested.
On a task correction the view labels old evidence as historical and
refuses further actions against the earlier task. The example handles
one bounded session; it does not solve general checkpoint retention, large
chat pagination, automatic reconciliation, or external exactly-once calls.
