#pragma once

#include "RA.h"
#include "RPDS.h"

#include <cstddef>
#include <vector>

// 総時間は呼び出し側で、結果RAが返り一時オブジェクトが解放されるまで測る。
struct ExplicitMetrics {
    double initializationMs = 0;
    double saturationMs = 0;
};

// 論文の1反復で実際に新しい事実を追加したときの記録。
// premiseTransitionIndices は、pre* では0/1/2本、post* では
// Algorithm 2 Line 5で選んだ1本目のRA遷移を保持する。
struct SaturationStep {
    std::size_t ruleIndex = 0;
    RuleKind ruleKind = RuleKind::Pop;
    std::vector<std::size_t> premiseTransitionIndices;
    std::size_t addedTransitions = 0;
    std::size_t addedAcceptingConditions = 0;
};

// 差分更新がどの作業項目を処理し、どこで不動点に達したかを確認するための記録。
// checkedWorkItems には条件不成立・重複候補も含み、productiveSteps には
// δまたはAccを本当に拡張した論文上の反復だけを格納する。
struct SaturationTrace {
    std::size_t inputTransitions = 0;
    std::size_t initialTransitions = 0;
    std::size_t inputAcceptingConditions = 0;
    std::size_t initialAcceptingConditions = 0;
    std::size_t checkedWorkItems = 0;
    std::size_t maximumPendingWorkItems = 0;
    std::vector<SaturationStep> productiveSteps;
};

// 時間計測とは別の pre* 実行で収集する。productiveSteps は追加に成功した項目のみ。
struct ExplicitDetails {
    SaturationTrace trace;
    std::vector<std::size_t> pendingSizes; // FIFOから1項目を取り出す直前のサイズ
    std::size_t matchedWorkItems = 0;     // pop全件、replace・pushの規則条件が成立した項目
    std::size_t compositionRequests = 0; // キャッシュを介した合成要求（pushの両段階を含む）
    std::size_t cacheHits = 0;
    std::size_t cacheMisses = 0;         // Phi::composePre 自体の実行回数
    std::size_t candidates = 0;          // insertAndSchedule に渡された件数（入力遷移を除く）
};

class Algorithm {
public:
    // 卒業論文 Algorithm 1:
    // 入力RAが受理する集合 C から pre*(C) を受理するRAを構成する。
    // 通常は論文の入力前提どおり初期状態へ入る遷移を拒否する。
    // 卒論第6章の実験1を再現するときだけ、第3引数をfalseにする。
    RA preStar(
        const RPDS& rpds,
        const RA& input,
        SaturationTrace* trace = nullptr) const;

    RA preStar(
        const RPDS& rpds,
        const RA& input,
        bool requireNoIncomingInitialTransitions,
        SaturationTrace* trace = nullptr) const;

    RA preStar(
        const RPDS& rpds,
        const RA& input,
        bool requireNoIncomingInitialTransitions,
        SaturationTrace* trace,
        ExplicitMetrics* metrics) const;

    RA preStarDetailed(
        const RPDS& rpds,
        const RA& input,
        bool requireNoIncomingInitialTransitions,
        ExplicitDetails& details) const;

    // 出力用の再実行。入力遷移と、逐次版が生成した候補を重複込みで残す。
    // 作業項目は通常版と同じ一意な遷移で管理し、循環があっても停止する。
    // ベンチマークの計測がすべて終わってから呼び出す。
    RA preStarWithOccurrences(
        const RPDS& rpds,
        const RA& input,
        bool requireNoIncomingInitialTransitions = true) const;

    // IEICE論文 Algorithm 2:
    // 入力RAが受理する集合 C から post*(C) を受理するRAを構成する。
    RA postStar(
        const RPDS& rpds,
        const RA& input,
        SaturationTrace* trace = nullptr) const;
};
