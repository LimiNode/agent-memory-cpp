"""Generate a test-only population translation unit, never patch library sources."""
from pathlib import Path
import sys


def instrument(source):
    anchors = [
        't.insert_or_assign("C" + base, encode(r), tx);',
        'const auto actual = payload_hash(base, id, effective(proof, tx, base, id, budget));',
        'require(r.hash == digest(event, 72), "forked sequence");',
        'require(proof.erase("D" + suffix, tx), "missing overlay");',
        'require(proof.erase(key, tx), "lost journal");',
    ]
    for phase, anchor in enumerate(anchors, 1):
        if source.count(anchor) != 1:
            raise ValueError(f"expected a unique rollback site: {anchor}")
        second = "r.sequence == 2" if phase == 1 else "i == 1"
        hook = (f'if (population_fault == {phase} && {second}) '
                f'throw std::runtime_error("injected {phase}");')
        if phase == 2:
            # Negative control: the same exception AFTER a partial commit.
            hook += '\nif (population_fault == -2 && i == 1) { tx.commit(); throw std::runtime_error("injected 2"); }'
        source = source.replace(anchor, anchor + "\n" + hook)
    # Challenge both the cached sibling comparison and the independent
    # primary comparison. Keep the first ID valid and the root unchanged.
    for anchor, replacement in (
        ("const auto hash = payload_hash(base, id, payload, &result);",
         "auto hash = payload_hash(base, id, payload, &result);\n"
         "if (population_fault == 6 && verified && id == 2) hash[0] ^= 1;"),
        ("must(primary, tx, std::to_string(id), budget) == *payload",
         "must(primary, tx, std::to_string(id), budget) == "
         "((population_fault == 7 && verified && id == 2) ? *payload + 'x' : *payload)"),
    ):
        if source.count(anchor) != 1:
            raise ValueError(f"expected a unique read site: {anchor}")
        source = source.replace(anchor, replacement)
    return "int population_fault = 0;\n" + source


if __name__ == "__main__":
    original, output = map(Path, sys.argv[1:])
    if output.name != "population_faults.cpp" or output.resolve() == original.resolve():
        raise ValueError("expected a separate build output")
    output.write_text(instrument(original.read_text(encoding="utf-8")), encoding="utf-8")
