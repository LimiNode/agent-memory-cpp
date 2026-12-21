from view import View



class Session:
    """Host experiment: validate the whole authorized partition, not just hits."""

    def __init__(self):
        self.key = None
        self.view = None

    def get(self, q, events, policy="cross", revoked=frozenset()):
        from corpus import frontier
        visible = frontier(q, events, policy, revoked)
        key = (q.viewer, q.chat, q.day, policy, visible)
        if key != self.key:
            self.view = View(visible)
            self.key = key
        return self.view


def commit_if_current(projection, pending, visible):
    # The host has serialized mutations and supplies fresh, authorized rows.
    # An absent source must not be reinserted by a late projection job.
    if pending.deleted or pending not in visible:
        return False
    projection.update(pending)
    return True
