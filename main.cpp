#include "Algorithm.h"
#include "ThesisCandidates.h"
#include "parser.h"
#ifdef RPDS_WITH_CUDD
#include "PreStarBDD.h"
#endif

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

void printUsage(const char* program) {
    std::cerr
        << "Usage: " << program << " MODE [--allow-incoming-initial] <rpds.txt> <ra.txt> [output-ra.txt]\n"
        << "  pre  : construct an RA for pre*(L(A)) (thesis Algorithm 1)\n"
        << "  pre-with-duplicates : save explicit pre* candidates including duplicates\n"
        << "  pre-thesis-candidates : reproduce Experiment 2 candidate counts with duplicates\n"
#ifdef RPDS_WITH_CUDD
        << "  pre-bdd : compute pre*(L(A)) using CUDD\n"
#endif
        << "  --allow-incoming-initial : relax the pre* input check for thesis experiment 1\n"
        << "  post : construct an RA for post*(L(A)) (IEICE Algorithm 2)\n";
}

RA saturate(const std::string& mode, const RPDS& rpds, const RA& input, bool strict) {
    if (mode == "pre") {
        return Algorithm{}.preStar(rpds, input, strict);
    }
    if (mode == "pre-with-duplicates") {
        return Algorithm{}.preStarWithOccurrences(rpds, input, strict);
    }
    if (mode == "pre-thesis-candidates") {
        return reconstructThesisExperiment2Candidates(rpds, input);
    }
#ifdef RPDS_WITH_CUDD
    if (mode == "pre-bdd") {
        return preStarBDD(rpds, input, strict);
    }
#endif
    return Algorithm{}.postStar(rpds, input);
}

} // namespace

int main(int argc, char* argv[]) {
    try {
        // コマンドラインは「方向、RPDS、入力RA、出力RA」の順。
        if (argc < 4) {
            printUsage(argv[0]);
            return 2;
        }

        const std::string mode = argv[1];
        bool preMode = mode == "pre" || mode == "pre-with-duplicates" || mode == "pre-thesis-candidates";
#ifdef RPDS_WITH_CUDD
        preMode = preMode || mode == "pre-bdd";
#endif
        const bool relaxed = std::string(argv[2]) == "--allow-incoming-initial";
        const int firstPath = relaxed ? 3 : 2;
        if ((!preMode && mode != "post") || (!preMode && relaxed)
            || argc < firstPath + 2 || argc > firstPath + 3) {
            printUsage(argv[0]);
            return 2;
        }

        const std::filesystem::path rpdsPath = argv[firstPath];
        const std::filesystem::path raPath = argv[firstPath + 1];
        const std::filesystem::path outputPath = argc == firstPath + 3
            ? std::filesystem::path(argv[firstPath + 2])
            : std::filesystem::path(mode + "_star_ra.txt");

        // 1. テキスト入力を検証しながらRPDS/RAへ変換する。
        const Parser parser;
        const RPDS rpds = parser.loadRPDS(rpdsPath);
        const RA input = parser.loadRA(raPath);

        // 2. 指定された方向の飽和アルゴリズムを実行する。
        const RA result = saturate(mode, rpds, input, !relaxed);

        // 3. 構成されたRAを再利用可能なテキスト形式で保存する。
        parser.saveRA(result, outputPath);
        input.printSummary(std::cout);
        result.printSummary(std::cout);
        std::cout << "Wrote " << outputPath.string() << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << '\n';
        return 1;
    }
}
