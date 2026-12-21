"""Host-side fixture only; not a new AccessPolicy API."""

from math import isfinite

from corpus import GROUPS, frontier


def population(q, events, requested, default=None, *, grants, role,
               country, minimum=None, trust=None, cross=True):
    """Fixed fixture: private DM + membership scopes; synthetic jurisdiction XX."""
    if not requested:
        if not default:
            raise ValueError("unspecified scope")
        requested = {default}
    elif default is not None and default not in requested:
        raise ValueError("default outside request")
    if not set(requested) <= grants or q.chat not in grants:
        raise ValueError("ungranted scope")
    if role != "member" or country != "XX":
        return ()
    visible = frontier(q, events, "cross" if cross else "same")
    selected = []
    for event in visible:
        if event.chat not in requested:
            continue
        if minimum is not None:
            value = (trust or {}).get(event.signature)
            if value is None or not isfinite(value) or not 0 <= minimum <= value <= 1:
                continue
        selected.append(event)
    return tuple(selected)


def explicit_template(q):
    scopes = {q.chat}
    if q.chat == "dm:" + q.viewer:
        scopes.update(chat for chat, people in GROUPS.items() if q.viewer in people)
    return scopes
