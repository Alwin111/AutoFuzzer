"""PL-02 independent recomputation. SEPARATE implementation: plain json + dict counting, does NOT import tools/analyze.py.
Counts per-outcome, per-class (tx), and per-event-type straight from run.jsonl."""
import json


def recompute(path):
    outcomes, per_class, events, packets = {}, {}, {}, 0
    with open(path) as f:
        for line in f:
            if not line.strip():
                continue
            e = json.loads(line)
            events[e["ev"]] = events.get(e["ev"], 0) + 1
            if e["ev"] == "tx":
                packets += 1
                per_class[e["cls"]] = per_class.get(e["cls"], 0) + 1
            elif e["ev"] == "outcome":
                outcomes[e["outcome"]] = outcomes.get(e["outcome"], 0) + 1
    return {"outcomes": outcomes, "per_class_tx": per_class, "events": events, "packets": packets}
