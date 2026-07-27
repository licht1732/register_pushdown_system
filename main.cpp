#include "Algorithm.h"
#include "parser.h"

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

void printUsage(const char* program) {
    std::cerr
        << "Usage: " << program << " <pre|post> <rpds.txt> <ra.txt> [output-ra.txt]\n"
        << "  pre  : construct an RA for pre*(L(A)) (thesis Algorithm 1)\n"
        << "  post : construct an RA for post*(L(A)) (IEICE Algorithm 2)\n";
}

} // namespace

int main(int argc, char* argv[]) {
    try {
        // コマンドラインは「方向、RPDS、入力RA、出力RA」の順。
        if (argc < 4 || argc > 5) {
            printUsage(argv[0]);
            return 2;
        }

        const std::string mode = argv[1];
        if (mode != "pre" && mode != "post") {
            printUsage(argv[0]);
            return 2;
        }

        const std::filesystem::path rpdsPath = argv[2];
        const std::filesystem::path raPath = argv[3];
        const std::filesystem::path outputPath = argc == 5
            ? std::filesystem::path(argv[4])
            : std::filesystem::path(mode + "_star_ra.txt");

        // 1. テキスト入力を検証しながらRPDS/RAへ変換する。
        const Parser parser;
        const RPDS rpds = parser.loadRPDS(rpdsPath);
        const RA input = parser.loadRA(raPath);

        // 2. 指定された方向の飽和アルゴリズムを実行する。
        const Algorithm algorithm;
        const RA result = mode == "pre"
            ? algorithm.preStar(rpds, input)
            : algorithm.postStar(rpds, input);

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
