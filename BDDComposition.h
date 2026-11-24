#pragma once

#include "CuddBDD.h"

#include <optional>

namespace symbolic {

// One variable per unordered pair of distinct symbols, in lexicographic order.
struct Guard {
    int symbols;
    Bits bits;
    int edge(int a, int b) const {
        if (a > b) std::swap(a, b);
        return bits.at(static_cast<std::size_t>(a) * (2 * symbols - a - 1) / 2 + b - a - 1);
    }
};

// A partitioned relational product. Apply each local constraint to the
// actual candidate relation and abstract each operand bit at its last use.
class Composition {
public:
    Composition(const Manager& dd, int k, const Guard& first, const Guard& second,
                const Guard& out) : initialCube_(dd.one()) {
        const int top = 2 * k;
        // -2: keep the variable; -1: quantify it before the first factor.
        std::vector<int> last(dd.size(), -2);
        for (int v : first.bits) last[v] = -1;
        for (int v : second.bits) last[v] = -1;
        auto add = [&](Bdd constraint, std::initializer_list<int> reads) {
            for (int v : reads) {
                if (last[v] != -2) last[v] = static_cast<int>(steps_.size());
            }
            steps_.push_back({std::move(constraint), std::nullopt});
        };
        auto equal = [&](int a, int b) { add(dd.var(a).equals(dd.var(b)), {a,b}); };
        // Ban exactly two true edges. In composition this is Definition 3.3:
        // 11 forces equality, 01/10 force inequality, 00 leaves c free.
        auto triangle = [&](int a, int b, int c) {
            const Bdd bv = dd.var(b), cv = dd.var(c);
            add(dd.var(a).ite(bv.equals(cv), !(bv & cv)), {a,b,c});
        };
        for (int u = 0; u < k; ++u) {
            for (int v = u + 1; v < k; ++v) {
                equal(first.edge(k + u, k + v), second.edge(u, v));
                equal(out.edge(u, v), first.edge(u, v));
                equal(out.edge(k + u, k + v), second.edge(k + u, k + v));
            }
            equal(out.edge(u, top), first.edge(u, top));
        }
        // The two within-side restrictions of the output are copies of valid
        // inputs. The remaining validity triangles each have two cross edges.
        // Apply a triangle as soon as its second cross edge is constrained.
        for (int row = 0; row <= k; ++row) {
            const int left = row == k ? top : row;
            for (int v = 0; v < k; ++v) {
                const int right = k + v;
                const int cross = out.edge(left, right);
                for (int h = 0; h < k; ++h) {
                    triangle(first.edge(left, k + h), second.edge(h, right), cross);
                }
                for (int u = 0; u < row; ++u) {
                    triangle(out.edge(u, left), out.edge(u, right), cross);
                }
                for (int w = 0; w < v; ++w) {
                    triangle(out.edge(k + w, right), out.edge(left, k + w), cross);
                }
            }
        }
        Bits unused;
        std::vector<Bits> expire(steps_.size());
        for (int v = 0; v < dd.size(); ++v) {
            if (last[v] == -1) unused.push_back(v);
            if (last[v] >= 0) expire[last[v]].push_back(v);
        }
        initialCube_ = dd.cube(unused);
        for (std::size_t n = 0; n < steps_.size(); ++n) {
            if (!expire[n].empty()) steps_[n].cube = dd.cube(expire[n]);
        }
    }

    Bdd apply(const Bdd& inputs) const {
        Bdd result = inputs.project(initialCube_);
        for (const Step& step : steps_) {
            if (result.empty()) break;
            result = step.cube ? result.joinProject(step.constraint, *step.cube)
                               : result & step.constraint;
        }
        return result;
    }
private:
    struct Step {
        Bdd constraint;
        std::optional<Bdd> cube;
    };
    Bdd initialCube_;
    std::vector<Step> steps_;
};

} // namespace symbolic
