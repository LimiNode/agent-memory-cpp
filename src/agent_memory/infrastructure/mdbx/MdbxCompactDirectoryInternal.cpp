#include "MdbxCompactDirectoryInternal.hpp"

#include <agent_memory/domain/Sha256.hpp>

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace agent_memory::compact_directory {
namespace {

constexpr Id fanout = 8;
constexpr Id ref_width = 36;
constexpr Id max_bytes = 512 * 1024;
constexpr Id max_blocks = 4096;
constexpr Id max_rows = 1u << 24;
const std::string active = "selector";
using Mode = mdbxc::TransactionMode;
using Status = mdbxc::ReadStatus;

void check(bool valid, const char* message) {
    if(!valid) throw std::runtime_error(message);
}

void append(std::string& out, Id n) {
    for(int s = 24; s >= 0; s -= 8) out.push_back(static_cast<char>(n >> s));
}

void append(std::string& out, const Digest& digest) {
    out.append(reinterpret_cast<const char*>(digest.data()), digest.size());
}

void append(std::string& out, const Ref& ref) {
    append(out, ref.epoch);
    append(out, ref.digest);
}

Ref child(std::string_view node, Id slot, Id latest) {
    check(slot < node.size() / ref_width, "missing child");
    const auto* data = reinterpret_cast<const unsigned char*>(node.data()) + slot * ref_width;
    Ref ref{};
    for(Id i = 0; i < 4; ++i) ref.epoch = (ref.epoch << 8) | data[i];
    check(ref.epoch && ref.epoch <= latest, "invalid block epoch");
    std::copy_n(data + 4, ref.digest.size(), ref.digest.begin());
    return ref;
}

Digest digest(std::string_view key, std::string_view bytes) {
    Sha256Accumulator sha;
    sha.update(key);
    sha.update(bytes);
    return sha.finish();
}

Digest identify(const Layout& s) {
    check(s.capacity && s.capacity <= max_rows && s.retained && s.retained <= 65536 &&
          s.index != Digest{} && s.incarnation != Digest{} &&
          (s.layers.size() == 1 || s.layers.size() == 2), "invalid index layout");
    check(s.layers.size() == 1 || s.layers[0].representation != s.layers[1].representation,
          "duplicate compact representation");
    std::string bytes = "AMCD0001";
    append(bytes, s.index);
    append(bytes, s.incarnation);
    append(bytes, s.capacity);
    append(bytes, s.retained);
    for(const auto& l : s.layers) {
        check(l.representation != Digest{} && l.width && l.width <= 4096 &&
              l.group && l.group <= 64, "invalid layer geometry");
        append(bytes, l.representation);
        append(bytes, l.width);
        append(bytes, l.group);
    }
    return sha256(bytes);
}

std::string db_name(std::string prefix) {
    check(!prefix.empty() && prefix.size() <= 64 &&
          prefix.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")
              == std::string::npos, "invalid compact prefix");
    return prefix + "_compact_directory_exp1";
}

std::shared_ptr<mdbxc::Connection> owner(const std::shared_ptr<MdbxStorageContext>& ctx) {
    check(ctx && ctx->connection(), "missing compact connection");
    return ctx->connection();
}

mdbxc::ReadBudget internal_budget(std::size_t records) {
    mdbxc::ReadLimits limits;
    limits.max_key_bytes = 64;
    limits.max_value_bytes = max_bytes;
    limits.max_probes = limits.max_records = records;
    return mdbxc::ReadBudget(limits);
}

void successor(std::uint64_t before, std::uint64_t after) {
    check(before && after > before, "invalid snapshot order");
    if(after - before != 1)
        throw CommitGap("intervening commit " + std::to_string(before) +
                        " -> " + std::to_string(after));
}

} // namespace

Directory::Directory(std::shared_ptr<MdbxStorageContext> context, std::string prefix, Layout layout)
    : connection(owner(context)), shape(std::move(layout)), identity(identify(shape)),
      name(db_name(std::move(prefix))), table(connection, name) {}

Id Directory::count(Id layer, Id level) const {
    const auto group = shape.layers.at(layer).group;
    Id n = (shape.capacity + group - 1) / group;
    for(Id i = 0; i < level; ++i) n = (n + fanout - 1) / fanout;
    return n;
}

Id Directory::height(Id layer) const {
    Id level = 0;
    while(count(layer, level) != 1) ++level;
    return level;
}

Id Directory::width(Id layer, Id level, Id index) const {
    const auto& spec = shape.layers.at(layer);
    check(index < count(layer, level), "block outside geometry");
    if(level) return ref_width * std::min(fanout, count(layer, level - 1) - index * fanout);
    return spec.width * std::min(spec.group, shape.capacity - index * spec.group);
}

std::string Directory::key(Id layer, Id level, Id index, Id epoch) const {
    std::string result;
    result.reserve(52);
    append(result, identity);
    append(result, layer);
    append(result, epoch);
    // Postorder places an interior node just after the last of its children.
    const Id end = std::min(count(layer, 0), (index + 1) << (3 * level));
    append(result, end);
    append(result, level);
    append(result, index);
    return result;
}

std::string Directory::selector(const Seal& seal) const {
    check(seal.layout == identity && seal.generation && seal.generation <= shape.retained &&
          seal.roots.size() == shape.layers.size(), "wrong seal");
    std::string out;
    append(out, identity);
    append(out, seal.generation);
    append(out, static_cast<Id>(seal.publication >> 32));
    append(out, static_cast<Id>(seal.publication));
    for(const auto& ref : seal.roots) {
        check(ref.epoch && ref.epoch <= seal.generation, "wrong layer epoch");
        append(out, ref);
    }
    return out;
}

void Directory::pin(const mdbxc::Transaction& txn, const Seal& seal, mdbxc::ReadBudget& budget) const {
    const auto expected = selector(seal);
    bool same = false;
    const auto status = table.with_value_view(active, budget, [&](mdbxc::MappedBytes value) {
        same = std::string_view(reinterpret_cast<const char*>(value.data), value.size) == expected;
    }, txn);
    check(status == Status::Complete && same && seal.publication, "selector mismatch");
}

std::string Directory::block(const mdbxc::Transaction& txn, Id layer, Id level, Id index,
    const Ref& ref, mdbxc::ReadBudget& budget, Work& w) const {
    const auto k = key(layer, level, index, ref.epoch);
    const auto expected = width(layer, level, index);
    std::string out;
    const auto status = table.with_value_view(k, budget, [&](mdbxc::MappedBytes value) {
        check(value.size == expected, "wrong block extent");
        std::string_view bytes(reinterpret_cast<const char*>(value.data), value.size);
        check(digest(k, bytes) == ref.digest, "block digest mismatch");
        out.assign(bytes);
    }, txn);
    check(status == Status::Complete, "incomplete block read");
    w.values += out.size();
    ++w.reads;
    return out;
}

Seal Directory::stage(const Rows& source, Work& w) {
    Seal result{identity, 1, {}, 0};
    std::vector<std::pair<std::string, std::string>> pending;
    Id bytes = 0;
    bool started = false;
    const auto finish = [&] {
        if(pending.empty()) return;
        auto tx = connection->transaction(Mode::WRITABLE);
        if(!started) check(table.empty(tx), "stage requires fresh namespace");
        for(const auto& item : pending)
            check(table.insert(item.first, item.second, tx), "duplicate immutable block");
        tx.commit();
        started = true;
        w.writes += pending.size();
        ++w.batches;
        w.largest_batch = std::max(w.largest_batch, std::size_t(bytes));
        pending.clear();
        bytes = 0;
    };
    const auto build = [&](const auto& self, Id layer, Id level, Id index) -> Ref {
        const auto size = width(layer, level, index);
        std::string data;
        data.reserve(size);
        if(level) {
            for(Id i = 0; i < size / ref_width; ++i)
                append(data, self(self, layer, level - 1, index * fanout + i));
        } else {
            const auto& spec = shape.layers[layer];
            for(Id i = 0; i < size / spec.width; ++i) {
                auto row = source(layer, index * spec.group + i);
                check(row.size() == spec.width, "wrong initial row");
                data.append(row);
            }
        }
        const auto k = key(layer, level, index, 1);
        const auto charge = size + k.size();
        check(charge <= max_bytes && data.size() == size, "staging extent");
        if(pending.size() == max_blocks || bytes + charge > max_bytes) finish();
        const auto hash = digest(k, data);
        pending.emplace_back(k, std::move(data));
        bytes += static_cast<Id>(charge);
        return {1, hash};
    };
    for(Id l = 0; l < shape.layers.size(); ++l) {
        result.roots.push_back(build(build, l, height(l), 0));
        finish();
    }
    return result;
}

Certificate Directory::certify(Seal staged, const Rows& authoritative, Work& w) const {
    (void)selector(staged);
    check(staged.generation == 1 && !staged.publication, "invalid initial seal");
    auto tx = connection->transaction(Mode::READ_ONLY);
    std::size_t expected = 0;
    for(Id l = 0; l < shape.layers.size(); ++l)
        for(Id i = 0; i <= height(l); ++i) expected += count(l, i);
    check(table.count(tx) == expected, "unaccounted staged rows");
    auto budget = internal_budget(expected);
    const auto visit = [&](const auto& self, Id layer, Id level, Id index, const Ref& ref) -> void {
        const auto data = block(tx, layer, level, index, ref, budget, w);
        if(level) {
            for(Id i = 0; i < data.size() / ref_width; ++i)
                self(self, layer, level - 1, index * fanout + i, child(data, i, 1));
        } else {
            const auto& spec = shape.layers[layer];
            for(Id i = 0; i < data.size() / spec.width; ++i) {
                const auto row = authoritative(layer, index * spec.group + i);
                check(row.size() == spec.width && !data.compare(i * spec.width, spec.width, row),
                      "independent row mismatch");
            }
        }
    };
    for(Id l = 0; l < shape.layers.size(); ++l) visit(visit, l, height(l), 0, staged.roots[l]);
    Certificate proof;
    proof.opening = connection;
    proof.snapshot = tx.snapshot_id();
    proof.seal = std::move(staged);
    proof.name = name;
    tx.commit();
    return proof;
}

Seal Directory::activate(const Certificate& proof) {
    check(proof.opening.lock() == connection && proof.name == name, "foreign certificate");
    auto tx = connection->transaction(Mode::WRITABLE);
    auto next = proof.seal;
    next.publication = tx.snapshot_id();
    successor(proof.snapshot, next.publication);
    check(table.insert(active, selector(next), tx), "already published");
    tx.commit();
    return next;
}


Seal Directory::revalidate(const Seal& approved, Work& w) {
    auto read = connection->transaction(Mode::READ_ONLY);
    auto budget = internal_budget(1);
    pin(read, approved, budget);
    const auto snapshot = read.snapshot_id();
    check(snapshot >= approved.publication, "stale database");
    const auto visit = [&](const auto& self, Id layer, Id level, Id index, const Ref& ref) -> void {
        auto one = internal_budget(1);
        const auto data = block(read, layer, level, index, ref, one, w);
        if(level) {
            for(Id i = 0; i < data.size() / ref_width; ++i)
                self(self, layer, level - 1, index * fanout + i, child(data, i, ref.epoch));
        }
    };
    for(Id l = 0; l < shape.layers.size(); ++l) visit(visit, l, height(l), 0, approved.roots[l]);
    read.commit();
    auto tx = connection->transaction(Mode::WRITABLE);
    Seal next = approved;
    next.publication = tx.snapshot_id();
    successor(snapshot, next.publication);
    auto current = internal_budget(1);
    pin(tx, approved, current);
    table.insert_or_assign(active, selector(next), tx);
    tx.commit();
    ++w.writes;
    return next;
}

Seal Directory::replace(const Seal& approved, Id ordinal,
                        const std::vector<std::string_view>& rows, Work& w) {
    check(ordinal < shape.capacity && rows.size() == shape.layers.size() &&
          approved.generation < shape.retained, "invalid mutation or retention limit");
    auto tx = connection->transaction(Mode::WRITABLE);
    std::size_t probes = 1;
    for(Id layer = 0; layer < rows.size(); ++layer) probes += height(layer) + 1;
    auto budget = internal_budget(probes);
    pin(tx, approved, budget);
    Seal next = approved;
    ++next.generation;
    next.publication = tx.snapshot_id();
    successor(approved.publication, next.publication);
    for(Id layer = 0; layer < rows.size(); ++layer) {
        const auto row = rows[layer];
        const auto& spec = shape.layers[layer];
        check(row.size() == spec.width, "wrong replacement width");
        const Id leaf = ordinal / spec.group;
        const auto revise = [&](const auto& self, Id level, Id index, const Ref& ref) -> Ref {
            auto data = block(tx, layer, level, index, ref, budget, w);
            if(level == 0) {
                const auto offset = (ordinal % spec.group) * spec.width;
                if(data.compare(offset, spec.width, row) == 0) return ref;
                data.replace(offset, spec.width, row);
            } else {
                const Id sub = leaf >> (3 * (level - 1));
                const Id slot = sub % fanout;
                std::string replacement;
                const auto changed = self(self, level - 1, sub, child(data, slot, ref.epoch));
                if(changed.epoch != next.generation) return ref;
                append(replacement, changed);
                data.replace(slot * ref_width, ref_width, replacement);
            }
            const auto k = key(layer, level, index, next.generation);
            check(table.insert(k, data, tx), "existing immutable block");
            ++w.writes;
            return {next.generation, digest(k, data)};
        };
        next.roots[layer] = revise(revise, height(layer), 0, approved.roots[layer]);
    }
    if(std::none_of(next.roots.begin(), next.roots.end(),
          [&](const Ref& ref) { return ref.epoch == next.generation; })) return approved;
    table.insert_or_assign(active, selector(next), tx);
    ++w.writes;
    tx.commit();
    return next;
}

std::string Directory::read(const mdbxc::Transaction& txn, const Seal& approved, Id layer,
    const std::vector<Id>& ordinals, mdbxc::ReadBudget& budget, Work& w, Cache* cache) const {
    const auto& spec = shape.layers.at(layer);
    check(txn.mode() == Mode::READ_ONLY && connection->owns_active_transaction(txn) &&
          !ordinals.empty() && ordinals.size() <= 65536 && ordinals.back() < shape.capacity &&
          std::adjacent_find(ordinals.begin(), ordinals.end(), std::greater_equal<Id>{}) ==
              ordinals.end(), "invalid compact read");
    pin(txn, approved, budget);
    if(cache) {
        const auto approved_bytes = selector(approved);
        if(cache->root != approved_bytes) {
            cache->pages.clear();
            cache->used = 0;
            cache->root = approved_bytes;
        }
    }
    // Ordinals alone do not fund output. Grow only from admitted leaves.
    std::string output;
    const auto visit = [&](const auto& self, Id level, Id index, const Ref& ref,
                           std::size_t first, std::size_t last) -> void {
        if(!level) {
            const auto leaf = block(txn, layer, level, index, ref, budget, w);
            for(auto i = first; i < last; ++i)
                output.append(leaf, (ordinals[i] % spec.group) * spec.width, spec.width);
            return;
        }
        const auto cache_key = (std::uint64_t(layer) << 48) | (std::uint64_t(level) << 32) | index;
        std::string scratch;
        std::string_view data;
        if(cache) {
            auto pos = cache->pages.find(cache_key);
            if(pos != cache->pages.end()) {
                data = pos->second;
                ++w.hits;
            }
        }
        if(data.empty()) {
            scratch = block(txn, layer, level, index, ref, budget, w);
            data = scratch;
            if(cache && scratch.size() <= cache->limit - cache->used) {
                cache->pages.emplace(cache_key, scratch);
                cache->used += scratch.size();
            }
        }
        const auto sub = [&](std::size_t i) {
            return (ordinals[i] / spec.group) >> (3 * (level - 1));
        };
        while(first < last) {
            const Id child_index = sub(first);
            auto end = first + 1;
            while(end < last && sub(end) == child_index) ++end;
            self(self, level - 1, child_index, child(data, child_index % fanout, ref.epoch),
                 first, end);
            first = end;
        }
    };
    visit(visit, height(layer), 0, approved.roots[layer], 0, ordinals.size());
    return output;
}

} // namespace agent_memory::compact_directory
