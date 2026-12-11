"""Extend only an isolated copy of #716's test fixture with a healthy comparison."""
from pathlib import Path
import sys

p = Path(sys.argv[1]) / "tools/conversation-qualification/current_root_local_corruption.ipp"
src = p.read_text()
needle = '    store.scrub_projection();\n    return result;\n}'
start = src.index(needle, src.index("result.query_frontier = correction.commit_generation"))
insert = '''    const auto at_query = store.canonical_read(result.query_frontier);
    require_current_page_equal(store.read(result.query_frontier, 0, false), at_query,
        "healthy query and canonical query differ");
    require(at_query.messages.front().state == result.corrected &&
        !(at_query.messages.front().state == result.historical.messages.front().state),
        "expected pre- and post-correction states to differ");
    std::cerr << "pre=" << result.historical_frontier << " query=" << result.query_frontier
              << " pre_revision=" << result.historical.messages.front().state.revision.value()
              << " query_revision=" << at_query.messages.front().state.revision.value() << '\\n';
'''
if 'const auto at_query' in src:
    raise SystemExit("already instrumented")
p.write_text(src[:start] + insert + src[start:])
