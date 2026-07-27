#pragma once

#include "RA.h"
#include "RPDS.h"

#include <filesystem>

class Parser {
public:
    // テキスト形式のRPDS/RAを読み込み、構造・添字・参照先を検証する。
    RPDS loadRPDS(const std::filesystem::path& filename) const;
    RA loadRA(const std::filesystem::path& filename) const;

    // 内部では0始まりだが、保存時は論文と同じ1始まりの形式へ戻す。
    void saveRPDS(const RPDS& rpds, const std::filesystem::path& filename) const;
    void saveRA(const RA& automaton, const std::filesystem::path& filename) const;
};
