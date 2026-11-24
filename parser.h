#pragma once

#include "RA.h"
#include "RPDS.h"

#include <filesystem>

class Parser {
public:
    // テキスト形式のRPDS/RAを読み込み、構造・添字・参照先を検証する。
    RPDS loadRPDS(const std::filesystem::path& filename) const;
    RA loadRA(const std::filesystem::path& filename) const;

    // 卒論4.2節の形式で保存する。PhiのIDは各出力内で1..|Phi|へ再採番し、
    // successorsとレジスタ番号は1始まり、RAの初期状態集合はP:で出力する。
    // post*の条件付き受理がある場合のみAccept:拡張を追加する。
    void saveRPDS(const RPDS& rpds, const std::filesystem::path& filename) const;
    void saveRA(const RA& automaton, const std::filesystem::path& filename) const;
};
