# Managed instructions: a two-consumer host example

This C++17 example joins [named edits](managed-memory-facade.md),
[immutable profiles and the pure compiler](prompt-composition-roadmap.md)
and an application approval stream in the experimental
[record journal](durable-record-mdbx-profile.md). It does not activate a
product policy or change the compiler's profile-relative `required` rule.

The publisher prepares immutable versions first. Only the publisher can
approve an exact document + required control block + profile revision for
a consumer. The application stores an approval and its compiled text and
configuration **digests**, not a copy of the instruction. A newer source
or profile is inert. Approvals are independent per consumer. A publisher
may supersede or revoke a grant by advancing that stream with its expected
head. No implicit latest profile and no fallback to another consumer.

The host binds a single test incarnation and authenticates roles before
dispatch. Separate fixture processes stand for an authenticated publisher,
builder and reviewer. Their arguments are test inputs, not authority. The
publisher is trusted to approve semantics; a digest is not a signature.
The consumer resolves only approved, exact immutable sources. It rejects a
missing, empty, inaccessible or templated mandatory literal, an unavailable
revision, bad render input, a hidden required descendant, or a revision
mismatch. Matching bytes elsewhere are not evidence of inclusion.

The byte budget covers the final UTF-8 prompt, not tokens or provider
framing. The host checks exact included block identities and revisions,
both digests, the unmodified final bytes, and access again at handoff.
It rejects even a one-byte trim.
The CLI writes a status line, the exact approved prompt bytes, then one
framing LF. Windows pipes use binary output to avoid expanding the prompt
after the byte check. A local grant cannot guarantee transport success.
An expected-head append publishes a
**local handoff** only while the same approval is live. Revocation between
preparation and handoff prevents disclosure. No partial prompt is printed
on refusal. A handoff is neither provider delivery nor model use; the host
must fence a real transport separately. There is no cross-adapter commit,
live model, token budget or approval of generated instructions here.

Reproduce with MDBX and tests enabled: build `agent_memory_managed_instructions`
and run `ctest -R agent_memory_managed_instructions_test --output-on-failure`
in the build tree. With installed packages, build
`agent_memory_instructions_installed_consumer` in
`packaging/consumers/mdbx-installed` and pass its path to
`python3 tests/infrastructure/mdbx/check_managed_instructions.py`.
Use a fresh disposable file and unique incarnation, never a production
environment. The script is also a complete example of the command sequence.
