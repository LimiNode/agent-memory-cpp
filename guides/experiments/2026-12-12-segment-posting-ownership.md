# CODE-006: segmented posting ownership before encoding

The incremental writer builds the postings directly in the row consumed by
the existing segment encoder. The rebuilding writer transfers its owning
segment to the row after constructing the key and membership witness.
Neither writer changes the inputs to the encoder or the key encoding.

Audit B's `checks/postings.cpp` at
`ab55a79d39c3c92d1b4709c93db06b50cd25d553` was rerun on Windows GNU 15.2.
For 1,024 postings it observed one allocation request (122,880 bytes) for
copy assignment and none for move assignment. This is the count observed
by the probe's replacement allocator on this host, not a count of all
allocator activity across library boundaries. The audit's Linux probe
reported 2,049 requests and 321,536 bytes for the copy, zero for the move.
Neither comparison is a whole-writer latency or throughput measurement.
