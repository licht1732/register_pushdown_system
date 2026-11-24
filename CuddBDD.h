#pragma once

#include <cstddef>
#include <cstdio>
#include <cudd.h>

#include <memory>
#include <numeric>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace symbolic {

using Bits = std::vector<int>;

// Owning reference to a possibly complemented CUDD edge. Logical false is
// a perfectly valid edge; nullptr from a CUDD operation signals failure.
class Bdd {
public:
    Bdd(DdManager* dd, DdNode* edge) : dd_(dd), edge_(edge) {
        if (!edge) {
            throw std::runtime_error("CUDD operation failed (error "
                + std::to_string(Cudd_ReadErrorCode(dd)) + ")");
        }
        Cudd_Ref(edge_);
    }
    Bdd(const Bdd& other) : Bdd(other.dd_, other.edge_) {}
    Bdd(Bdd&& other) noexcept : dd_(other.dd_), edge_(std::exchange(other.edge_, nullptr)) {}
    ~Bdd() { if (edge_) Cudd_RecursiveDeref(dd_, edge_); }
    Bdd& operator=(Bdd other) noexcept {
        std::swap(dd_, other.dd_);
        std::swap(edge_, other.edge_);
        return *this;
    }

    DdNode* get() const { return edge_; }
    bool empty() const { return edge_ == Cudd_ReadLogicZero(dd_); }
    Bdd operator!() const { return {dd_, Cudd_Not(edge_)}; }
    Bdd operator&(const Bdd& b) const { return {dd_, Cudd_bddAnd(dd_, edge_, b.edge_)}; }
    Bdd operator|(const Bdd& b) const { return {dd_, Cudd_bddOr(dd_, edge_, b.edge_)}; }
    Bdd equals(const Bdd& b) const { return {dd_, Cudd_bddXnor(dd_, edge_, b.edge_)}; }
    Bdd ite(const Bdd& yes, const Bdd& no) const {
        return {dd_, Cudd_bddIte(dd_, edge_, yes.edge_, no.edge_)};
    }
    Bdd project(const Bdd& cube) const {
        return {dd_, Cudd_bddExistAbstract(dd_, edge_, cube.edge_)};
    }
    Bdd joinProject(const Bdd& b, const Bdd& cube) const {
        return {dd_, Cudd_bddAndAbstract(dd_, edge_, b.edge_, cube.edge_)};
    }
    Bdd permute(std::vector<int>& permutation) const {
        if (permutation.empty()) return *this;
        return {dd_, Cudd_bddPermute(dd_, edge_, permutation.data())};
    }
private:
    DdManager* dd_;
    DdNode* edge_;
};

class Manager {
public:
    Manager() : dd_(Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, 4096, 0), Cudd_Quit) {
        if (!dd_) throw std::runtime_error("CUDD initialization failed");
        Cudd_AutodynDisable(dd_.get());
    }
    DdManager* get() const { return dd_.get(); }
    int size() const { return Cudd_ReadSize(get()); }
    int newIndex() const {
        Bdd variable(get(), Cudd_bddNewVar(get()));
        return static_cast<int>(Cudd_NodeReadIndex(variable.get()));
    }
    Bdd one() const { return {get(), Cudd_ReadOne(get())}; }
    Bdd zero() const { return {get(), Cudd_ReadLogicZero(get())}; }
    Bdd var(int index) const { return {get(), Cudd_bddIthVar(get(), index)}; }
    Bdd cube(const Bits& bits) const {
        Bdd value = one();
        for (auto it = bits.rbegin(); it != bits.rend(); ++it) value = value & var(*it);
        return value;
    }
    Bdd number(const Bits& bits, std::size_t number) const {
        Bdd value = one();
        for (std::size_t n = bits.size(); n-- > 0;) {
            const Bdd bit = var(bits[n]);
            value = value & (((number >> n) & 1U) ? bit : !bit);
        }
        return value;
    }
private:
    std::unique_ptr<DdManager, decltype(&Cudd_Quit)> dd_;
};

} // namespace symbolic
