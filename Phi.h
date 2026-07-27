#pragma once

#include <iosfwd>
#include <string>
#include <utility>
#include <vector>

// k個のレジスタ間の等値関係だけを表すクラス。
// post*アルゴリズムの受理条件 (状態, レジスタ等値関係) に使用する。
class RegisterRelation {
public:
    RegisterRelation();

    static RegisterRelation fromClasses(
        int registerCount,
        const std::vector<std::vector<int>>& classes);

    static RegisterRelation fromSuccessors(
        int registerCount,
        const std::vector<int>& successors);

    int registerCount() const;
    bool sameClass(int left, int right) const;
    std::vector<int> successors(int indexBase = 0) const;
    std::string key() const;

    bool operator==(const RegisterRelation& other) const;
    bool operator!=(const RegisterRelation& other) const;

private:
    int registerCount_ = 0;
    std::vector<int> classOf_;
};

// Phi_k の1要素を表すクラス。
// 対象記号は x_1,...,x_k,x'_1,...,x'_k,top の合計2k+1個。
// 内部添字は0始まりで、x_i=i, x'_i=k+i, top=2k とする。
class Phi {
public:
    int id = -1;

    Phi();
    Phi(int identifier, int registerCount);

    void init(const std::vector<std::vector<int>>& classes);

    static Phi fromClasses(
        int registerCount,
        const std::vector<std::vector<int>>& classes,
        int identifier = -1);

    static Phi fromSuccessors(
        int registerCount,
        const std::vector<int>& successors,
        int identifier = -1);

    int registerCount() const;
    int symbolCount() const;
    int topIndex() const;

    bool sameClass(int left, int right) const;
    std::vector<int> getClass(int symbol) const;
    std::vector<int> successors(int indexBase = 0) const;
    std::string key() const;

    Phi inverse() const;
    RegisterRelation latter() const;

    bool operator==(const Phi& other) const;
    bool operator!=(const Phi& other) const;

    void print(std::ostream& output) const;

    static std::vector<Phi> composePre(const Phi& first, const Phi& second);

    static std::vector<Phi> composeMiddle(const Phi& first, const Phi& second);
    static std::vector<Phi> composeRight(const Phi& first, const Phi& second);

    static std::vector<Phi> enumerateAllPhi(int registerCount);

    // 指定された「同値」「非同値」制約を満たすPhiだけを列挙する。
    // 制約されていない同値類同士は結合してもよいため、結果は複数になり得る。
    static std::vector<Phi> satisfying(
        int registerCount,
        const std::vector<std::pair<int, int>>& equalPairs,
        const std::vector<std::pair<int, int>>& differentPairs = {});

private:
    int registerCount_ = 0;
    std::vector<int> classOf_;

    static void checkSameRegisterCount(const Phi& first, const Phi& second);
};
