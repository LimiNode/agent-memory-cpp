// RAM-only negative control. A trusted root authenticates a supplied path,
// not the unread physical bytes behind a stored sibling digest.
using Digest = std::array<std::uint8_t, 32>;
struct Commitment final {
    am::Sha256Accumulator hash;
    void number(Id value) {
        char bytes[8];
        for(int i = 7; i >= 0; --i) { bytes[i] = static_cast<char>(value & 255U); value >>= 8U; }
        hash.update({bytes, 8});
    }
    template<class T> void blob(const T& bytes) {
        number(bytes.size());
        hash.update({reinterpret_cast<const char*>(bytes.data()), bytes.size()});
    }
    Digest finish() const { return hash.finish(); }
};
Digest leaf(const Checkpoint& cp, Id pos, Read& read) {
    Commitment h;
    h.hash.update("probe-leaf-v1");
    h.number(pos);
    if(pos > cp.root_count) return h.finish();
    const auto root = cp.root(pos);
    h.number(static_cast<Id>(root.status));
    h.number(root.snapshot);
    for(const auto key : {root.origin, root.state, root.billed, root.content}) {
        h.number(key.entry);
        h.number(key.rev);
        if(!key.entry) continue;
        const auto frame = read.read(key, cp.frontier);
        h.number(frame.generation);
        h.blob(am::serialize_conversation_envelope(frame.envelope));
    }
    return h.finish();
}
Digest parent(const Digest& a, const Digest& b) {
    Commitment h;
    h.hash.update("probe-parent-v1");
    h.blob(a);
    h.blob(b);
    return h.finish();
}
Digest bind_root(const Checkpoint& cp, const Digest& root) {
    Commitment h;
    h.hash.update("probe-binding-v1");
    h.number(cp.version);
    h.blob(cp.incarnation);
    h.blob(cp.policy);
    h.number(cp.snapshot);
    h.number(cp.frontier);
    h.number(cp.root_count);
    h.blob(root);
    return h.finish();
}
void commitment_controls(Store& store, const Checkpoint& cp) {
    Read read(store);
    cp.check(store, read, cp.frontier);
    require(cp.root_count == 96, "bounded tree control");
    std::array<Digest, 256> tree{};
    for(Id i = 0; i < 128; ++i) tree[128 + i] = leaf(cp, i + 1, read);
    for(Id i = 127; i; --i) tree[i] = parent(tree[i * 2], tree[i * 2 + 1]);
    const auto trusted = bind_root(cp, tree[1]);
    const auto verify = [&](const Checkpoint& source, Id pos) {
        auto actual = leaf(source, pos, read);
        for(Id i = 127 + pos; i > 1; i >>= 1U)
            actual = i & 1U ? parent(tree[i - 1], actual) : parent(actual, tree[i + 1]);
        return bind_root(source, actual) == trusted;
    };
    for(Id i = 1; i <= cp.root_count; ++i) require(verify(cp, i), "clean proof failed");
    auto bad = cp;
    bad.roots[0] = bad.roots[1];
    require(!verify(bad, 1), "root substitution");
    bad = cp;
    --bad.frontier;
    require(!verify(bad, 96), "stale binding");
    bad = cp;
    --bad.root_count;
    require(!verify(bad, 1), "short inventory");
    tree[129][0] ^= 1U;
    require(!verify(cp, 1), "sibling substitution");
    tree[129][0] ^= 1U;
    for(bool missing : {false, true}) {
        Fault hidden{physical(cp.roots.back().origin), missing, false, {}};
        read.fault = &hidden;
        require(verify(cp, 1) && !hidden.observed, "unread sibling is not a scrub");
        refused([&]{ (void)verify(cp, 96); }, "selected corruption accepted");
        require(hidden.observed, "proof did not reach damaged leaf");
        read.fault = nullptr;
    }
}
