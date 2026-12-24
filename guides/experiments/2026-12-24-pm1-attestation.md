# PM1: versioned host assessments, 2026-12-24

Question: can an application distinguish a citation from a trusted assessment
without another store or an automatic entailment service? This is a C++17
contract example using the vocabulary draft (#876), not a new verdict built
into R1. See `exact_assessments` in
[revision_store_test.cpp](../../tests/storage/revision_store_test.cpp).
The example deliberately supplies two incompatible observations. Both can
be current and cited. Neither is thereby verified.

## Encoding

Use one identified observation or proposition. An assessment is another
ordinary claim, not a second copy of the observation. Bind one reviewer
decision to one exact proposition, evidence, interpretation rule, context
and validity interval. Keep independent reviewer decisions addressable
separately. Do not treat the number of records as the number of independent
sources.

```cpp
// proposition, source and rule are local revision::Version values.
// reviewer is an ActorRef authenticated by the application, not by this call.
auto checked = terms.predicate("review:corroborates/v1",
                               "Host accepted an exact proposition and basis");
auto verdict = terms.relate(proposition, checked, reviewer,
                            {{proposition, source, rule}}, "public", "local");
verdict.valid = revision::Validity::between(10, 30);
revision::Edit edit;
edit.expected = store.next();
edit.action = revision::Action::Create;
edit.operation = operation;
edit.audit = {reviewer, 20, 1};
edit.content = std::move(verdict);
edit.policy = store.policy();
auto receipt = store.apply(edit);
auto answer = store.resolve(terms.relation(proposition, checked, "local"), read);
```

A successful receipt confirms an operation, not approval of any other
assertion. The host must authenticate writers, control its trusted term
manifest and rule versions, and define the allowed principals. For this
example it accepts only a supported exact finding with the intended reviewer
both in the object and the audit, an explicit create or correction under its
current policy, and the specified three direct grounds. It does not silently
promote a ranking change, an automatic proof reduction, a bare reference or
another party's assertion. Check time and access through R1. Revalidate at
use; composing independent reads is not an atomic grant.

## Distinguishing checks

* A forged reviewer field without the matching accountable actor is not
  accepted by the example. Neither is changing the rating of that record
  under the correct actor. The actor field is host-supplied, not a signature.
* One source may be inaccessible, corrected or erased while another still
  supports the proposition. An earlier valid cut does not undo erasure.
  Managed-row cleanup is not disposal of independently held copies.
* Replacing a rule or correcting the proposition never retargets the old
  assessment. The fresh evaluation corrects the surviving decision through
  its expected version. After an erased peer at this selector, trying to
  admit a new logical ID instead is refused. This negative control was found
  while testing the independent path.
* A previous snapshot can recover a decision from before a correction, not
  override the host's current policy. No interpretation is inferred from
  similar text, a role, a matching account or a present citation.

These are controlled semantic fixtures. They do not prove the quality of
an extractor, the objective truth of the proposition, provider use or
external deletion. A source retained under a separate legal or operational
obligation requires its own lifecycle decision.
