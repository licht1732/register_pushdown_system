#include "PreStarBDD.h"
#include "BDDComposition.h"
#include "SaturationValidation.h"

#include <algorithm>
#include <chrono>
#include <initializer_list>

namespace {
using namespace symbolic;
using Clock = std::chrono::steady_clock;

double milliseconds(Clock::time_point start, Clock::time_point end) {
    return std::chrono::duration<double, std::milli>(end - start).count();
}

int bitWidth(std::size_t count) {
    int width = 0;
    for (std::size_t high = count ? count - 1 : 0; high; high >>= 1) ++width;
    return width;
}

struct Layout {
    Layout(int registers, std::size_t states) : k(registers),
        A{2*k+1, {}}, B{2*k+1, {}}, C{2*k+1, {}}, M{2*k+1, {}}, E{2*k+1, {}} {
        // Fixed variable order, corresponding bits interleaved, least
        // significant bit first within each state and register selector.
        allocate(bitWidth(states), {&p, &r, &s, &q});
        allocate(bitWidth(k), {&i, &j});
        for (int left = 0; left < E.symbols; ++left) {
            for (int right = left + 1; right < E.symbols; ++right) {
                allocate(1, {&A.bits, &B.bits, &C.bits, &M.bits, &E.bits});
            }
        }
    }
    void allocate(int width, std::initializer_list<Bits*> fields) {
        for (int n = 0; n < width; ++n) {
            for (Bits* field : fields) field->push_back(dd.newIndex());
        }
    }
    Manager dd;
    int k;
    Bits p, r, s, q, i, j;
    Guard A, B, C, M, E;
};

Bdd encodeGuard(const Manager& dd, const Guard& field, const Phi& guard) {
    Bdd result = dd.one();
    for (int left = field.symbols - 2; left >= 0; --left) {
        for (int right = field.symbols - 1; right > left; --right) {
            const Bdd edge = dd.var(field.edge(left, right));
            result = result & (guard.sameClass(left, right) ? edge : !edge);
        }
    }
    return result;
}

Phi decodeGuard(const Guard& field, const Bits& values) {
    std::vector<std::vector<int>> classes;
    std::vector<bool> seen(field.symbols, false);
    for (int u = 0; u < field.symbols; ++u) {
        if (seen[u]) continue;
        classes.push_back({u});
        for (int v = u + 1; v < field.symbols; ++v) {
            if (values[field.edge(u, v)]) {
                classes.back().push_back(v);
                seen[v] = true;
            }
        }
    }
    return Phi::fromClasses((field.symbols - 1) / 2, classes);
}

std::size_t decodeNumber(const Bits& field, const Bits& values) {
    std::size_t id = 0;
    for (auto bit = field.rbegin(); bit != field.rend(); ++bit) id = 2 * id + values[*bit];
    return id;
}

// Visit complete assignments of precisely the requested fields. Traverse
// both branches for skipped (don't-care) bits, including at the one terminal.
template<class Visitor>
void forEachAssignment(const Manager& dd, const Bdd& relation, Bits fields, Visitor visit) {
    std::sort(fields.begin(), fields.end());
    Bits values(dd.size());
    auto walk = [&](auto& self, std::size_t pos, DdNode* node) -> void {
        if (node == Cudd_ReadLogicZero(dd.get())) return;
        if (pos == fields.size()) {
            if (node != Cudd_ReadOne(dd.get())) throw std::logic_error("unprojected BDD variable");
            visit(values);
            return;
        }
        const unsigned int bit = static_cast<unsigned int>(fields[pos]);
        DdNode* regular = Cudd_Regular(node);
        const unsigned int index = Cudd_NodeReadIndex(regular);
        if (index < bit) throw std::logic_error("unprojected BDD variable");
        const int complement = Cudd_IsComplement(node);
        values[bit] = 0;
        self(self, pos + 1, index == bit ? Cudd_NotCond(Cudd_E(regular), complement) : node);
        values[bit] = 1;
        self(self, pos + 1, index == bit ? Cudd_NotCond(Cudd_T(regular), complement) : node);
    };
    walk(walk, 0, relation.get());
}

using Swap = std::pair<const Bits*, const Bits*>;

Bdd rename(const Manager& dd, const Bdd& relation, std::initializer_list<Swap> swaps) {
    std::vector<int> permutation(dd.size());
    std::iota(permutation.begin(), permutation.end(), 0);
    for (const auto& swap : swaps) {
        for (std::size_t n = 0; n < swap.first->size(); ++n) {
            std::swap(permutation[(*swap.first)[n]], permutation[(*swap.second)[n]]);
        }
    }
    return relation.permute(permutation);
}

class Saturation {
public:
    Saturation(const RPDS& rpds, const RA& input) :
        v(rpds.k, input.states.size()), dd(v.dd),
        states(input.states.begin(), input.states.end()),
        pop(dd.zero()), replace(dd.zero()), push(dd.zero()), initial(dd.zero()),
        cubeR(dd.cube(v.r)), cubeS(dd.cube(v.s)), cubeI(dd.cube(v.i)), cubeJ(dd.cube(v.j)) {
        std::map<int, std::size_t> ids;
        for (std::size_t n = 0; n < states.size(); ++n) ids.emplace(states[n], n);
        for (const auto& t : input.delta) {
            initial = initial | (dd.number(v.p, ids.at(t.from)) & dd.number(v.q, ids.at(t.to))
                & encodeGuard(dd, v.E, input.getPhi(t.phi)));
        }
        for (const Rule& rule : rpds.rules) {
            Bdd tuple = dd.number(v.p, ids.at(rule.q1)) & dd.number(v.r, ids.at(rule.q2))
                & encodeGuard(dd, v.A, rpds.getPhi(rule.phi));
            switch (rule.kind()) {
            case RuleKind::Pop: pop = pop | tuple; break;
            case RuleKind::Replace:
                replace = replace | (tuple & dd.number(v.i, rule.gamma[0]));
                break;
            case RuleKind::Push:
                push = push | (tuple & dd.number(v.i, rule.gamma[0]) & dd.number(v.j, rule.gamma[1]));
                break;
            }
        }
    }

    template<bool collectDetails = false>
    Bdd run(BDDMetrics& metrics, BDDDetails* details = nullptr) {
        Bdd all = initial | rename(dd, pop, {{&v.r, &v.q}, {&v.A.bits, &v.E.bits}});
        Bdd delta = all;
        if constexpr (collectDetails) details->initialTransitions = countTransitions(all);
        while (!delta.empty()) {
            Clock::time_point roundStart;
            if constexpr (collectDetails) roundStart = Clock::now();
            ++metrics.rounds;
            Bdd candidates = replacements(delta);
            if (!push.empty()) {
                const auto start = Clock::now();
                const Bdd old = all & !delta;
                candidates = candidates | pushes(delta, all) | pushes(old, delta);
                metrics.pushMs += milliseconds(start, Clock::now());
            }
            delta = candidates & !all;
            all = all | delta;
            if constexpr (collectDetails) {
                const auto elapsed = milliseconds(roundStart, Clock::now());
                const auto& rounds = details->rounds;
                const auto before = rounds.empty() ? details->initialTransitions : rounds.back().totalTransitions;
                const auto incoming = rounds.empty() ? details->initialTransitions : rounds.back().addedTransitions;
                // delta は直前の all と素。初期集合と各差分を1回ずつ数えればよい。
                const auto added = countTransitions(delta);
                details->rounds.push_back({incoming, added, before + added, nodeCount(all), elapsed});
            }
        }
        if constexpr (collectDetails) details->finalNodes = nodeCount(all);
        return all;
    }

    RA restore(const RA& input, const Bdd& all) const {
        RA result = input;
        const Bits fields = transitionFields();
        forEachAssignment(dd, all & !initial, fields, [&](const Bits& values) {
            const int from = states.at(decodeNumber(v.p, values));
            const int to = states.at(decodeNumber(v.q, values));
            result.addTransition({from, result.addPhi(decodeGuard(v.E, values)), to});
        });
        return result;
    }
    long peakNodes() const { return Cudd_ReadPeakNodeCount(dd.get()); }

private:
    Layout v;
    const Manager& dd;
    std::vector<int> states;
    Bdd pop, replace, push, initial;
    Bdd cubeR, cubeS, cubeI, cubeJ;
    std::optional<Composition> abToE, bcToM, amToE;

    Bits transitionFields() const {
        Bits fields = v.E.bits;
        fields.insert(fields.end(), v.p.begin(), v.p.end());
        fields.insert(fields.end(), v.q.begin(), v.q.end());
        return fields;
    }

    std::size_t countTransitions(const Bdd& relation) const {
        // 復元と同じ (p,E,q) のみを列挙。省略されたビットは両値をたどり、
        // 補助変数が未消去なら forEachAssignment がエラーにする。
        std::size_t count = 0;
        forEachAssignment(dd, relation, transitionFields(), [&](const Bits&) { ++count; });
        return count;
    }

    static int nodeCount(const Bdd& relation) {
        const int nodes = Cudd_DagSize(relation.get());
        if (nodes <= 0) throw std::runtime_error("Cudd_DagSize failed");
        return nodes;
    }

    // Read an edge whose left endpoint is selected by rule field i or j.
    Bdd selected(const Bits& selector, const Guard& guard, int right) const {
        Bdd result = dd.zero();
        for (int index = 0; index < v.k; ++index) {
            result = result | (dd.number(selector, index) & dd.var(guard.edge(index, right)));
        }
        return result;
    }

    Bdd compose(std::optional<Composition>& plan, const Bdd& rows,
                const Guard& left, const Guard& right, const Guard& output) {
        if (rows.empty()) return rows;
        if (!plan) plan.emplace(dd, v.k, left, right, output);
        return plan->apply(rows);
    }

    Bdd matchFirst(const Bdd& rules, const Bdd& first, bool intermediateTarget) const {
        const Bdd premise = intermediateTarget
            ? rename(dd, first, {{&v.p, &v.r}, {&v.E.bits, &v.B.bits}, {&v.q, &v.s}})
            : rename(dd, first, {{&v.p, &v.r}, {&v.E.bits, &v.B.bits}});
        Bdd rows = rules.joinProject(premise, cubeR);
        if (rows.empty()) return rows;
        return rows.joinProject(selected(v.i, v.B, 2 * v.k), cubeI);
    }

    Bdd replacements(const Bdd& first) {
        if (replace.empty()) return dd.zero();
        return compose(abToE, matchFirst(replace, first, false), v.A, v.B, v.E);
    }

    Bdd pushes(const Bdd& first, const Bdd& second) {
        if (first.empty() || second.empty()) return dd.zero();
        Bdd rows = matchFirst(push, first, true);
        if (rows.empty()) return rows;
        for (int u = 0; u < v.k; ++u) {
            for (int w = u + 1; w < v.k; ++w) {
                rows = rows & dd.var(v.A.edge(v.k + u, v.k + w)).equals(dd.var(v.B.edge(u,w)));
            }
        }
        const Bdd continuation = rename(dd, second, {{&v.p, &v.s}, {&v.E.bits, &v.C.bits}});
        rows = rows.joinProject(continuation, cubeS);
        if (rows.empty()) return rows;
        const int top = 2 * v.k;
        for (int h = 0; h < v.k; ++h) {
            rows = rows & selected(v.j, v.B, v.k + h).equals(dd.var(v.C.edge(h, top)));
            // Conjoin the condition on M *before* Comp(B,C,M) projects C.
            // Both tests then refer to exactly the same second transition.
            rows = rows & selected(v.j, v.M, v.k + h).equals(dd.var(v.C.edge(top, v.k + h)));
        }
        rows = compose(bcToM, rows.project(cubeJ), v.B, v.C, v.M);
        return compose(amToE, rows, v.A, v.M, v.E);
    }
};
} // namespace

RA preStarBDD(const RPDS& rpds, const RA& input, bool requireNoIncomingInitialTransitions,
              BDDMetrics* metrics) {
    BDDMetrics measured;
    const auto start = Clock::now();
    validateInputs(rpds, input, requireNoIncomingInitialTransitions);
    Saturation engine(rpds, input);
    const auto initialized = Clock::now();
    const Bdd all = engine.run(measured);
    const auto saturated = Clock::now();
    RA result = engine.restore(input, all);
    const auto restored = Clock::now();
    measured.initializationMs = milliseconds(start, initialized);
    measured.saturationMs = milliseconds(initialized, saturated);
    measured.restorationMs = milliseconds(saturated, restored);
    measured.peakNodes = engine.peakNodes();
    if (metrics) *metrics = measured;
    return result;
}

RA preStarBDDDetailed(const RPDS& rpds, const RA& input, bool requireNoIncomingInitialTransitions,
                      BDDDetails& details) {
    details = {};
    validateInputs(rpds, input, requireNoIncomingInitialTransitions);
    Saturation engine(rpds, input);
    BDDMetrics auxiliary;
    const Bdd all = engine.run<true>(auxiliary, &details);
    RA result = engine.restore(input, all);
    details.peakNodes = engine.peakNodes();
    return result;
}

std::vector<Phi> composePreBDD(const Phi& first, const Phi& second) {
    const int k = first.registerCount();
    if (k != second.registerCount()) throw std::invalid_argument("Phi operands have different register counts");
    Layout v(k, 0);
    Composition plan(v.dd, k, v.A, v.B, v.E);
    const Bdd relation = plan.apply(encodeGuard(v.dd, v.A, first) & encodeGuard(v.dd, v.B, second));
    std::vector<Phi> outputs;
    forEachAssignment(v.dd, relation, v.E.bits, [&](const Bits& values) {
        outputs.push_back(decodeGuard(v.E, values));
    });
    return outputs;
}
