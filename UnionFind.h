#pragma once

#include <numeric>
#include <stdexcept>
#include <vector>

class UnionFind {
public:
    // Phi合成時に「必ず等しい」と指定された記号を高速にまとめるための
    explicit UnionFind(int size) : parent_(static_cast<std::size_t>(size)), rank_(static_cast<std::size_t>(size), 0) {
        if (size < 0) {
            throw std::invalid_argument("UnionFind size cannot be negative");
        }
        std::iota(parent_.begin(), parent_.end(), 0);
    }

    int root(int value) {
        checkIndex(value);
        if (parent_[static_cast<std::size_t>(value)] != value) {
            parent_[static_cast<std::size_t>(value)] = root(parent_[static_cast<std::size_t>(value)]);
        }
        return parent_[static_cast<std::size_t>(value)];
    }

    bool same(int left, int right) {
        return root(left) == root(right);
    }

    void unite(int left, int right) {
        left = root(left);
        right = root(right);
        if (left == right) {
            return;
        }
        if (rank_[static_cast<std::size_t>(left)] < rank_[static_cast<std::size_t>(right)]) {
            std::swap(left, right);
        }
        parent_[static_cast<std::size_t>(right)] = left;
        if (rank_[static_cast<std::size_t>(left)] == rank_[static_cast<std::size_t>(right)]) {
            ++rank_[static_cast<std::size_t>(left)];
        }
    }

    int size() const {
        return static_cast<int>(parent_.size());
    }

private:
    std::vector<int> parent_;
    std::vector<unsigned char> rank_;

    void checkIndex(int value) const {
        if (value < 0 || value >= size()) {
            throw std::out_of_range("UnionFind index is out of range");
        }
    }
};
