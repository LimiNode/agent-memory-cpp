"""Descriptive paired interventions, not independent hyperparameter selection."""
import numpy as np

from metrics import paired
from prepare_nf import require


def effects(panels, ids):
    """Compare actual replacements. A local residual fit depends on its base."""
    controls = [
        ("centers", "transport", "recenter"),
        ("cuts_and_centers", "transport", "base"),
        ("base_after_centers", "recenter", "base"),
        ("book_given_source_base", "transport", "fixed"),
        ("book_given_local_base", "base", "joint"),
        ("all", "transport", "joint"),
    ]
    rows = []
    for scorer in ("base","tq","pq","lsq32","plsq4","plsq6","rslm1"):
        for suffix in ("cos","adc128","l1128","adc2048","l12048"):
            name = scorer+"."+suffix
            for effect,before,after in controls:
                if scorer in ("tq","base","rslm1") and effect not in ("centers","all"):
                    continue
                a,b = panels[before,name],panels[after,name]
                require(a.shape==b.shape==(len(ids),3) and np.isfinite(a).all() and
                        np.isfinite(b).all(),"different effect sample")
                delta = b-a
                for i,metric in enumerate(("fp_recall","ndcg","mrr")):
                    diff = delta[:,i]
                    lo,hi = paired(diff)
                    rows.append(dict(method=name,effect=effect,before=before,after=after,
                                     metric=metric,topics=len(diff),mean=float(diff.mean()),
                                     lo=lo,hi=hi,down=int((diff<0).sum()),up=int((diff>0).sum()),
                                     tail_loss_010=int((diff<=-.10).sum()) if i else "",
                                     worst=float(diff.min()),best=float(diff.max()),
                                     first_worst_id=ids[int(diff.argmin())]))
    return rows
