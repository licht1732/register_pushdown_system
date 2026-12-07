#pragma once

#include "RA.h"
#include "RPDS.h"

// 卒論実験2の2段階の合成候補を、生成順・重複込みでRAへ格納する。
// 対応する入力はk=5、push規則1個、replace規則1個、およびpush先から
// 始まるRAの2遷移の経路。replace先はpush元に一致しなければならない。
// 状態ID・Phi ID・規則や入力遷移の格納順に依存せず、入力RAの情報を引き継ぐ。
//
// pushのPhi_new追加条件とreplaceのtop条件を掛ける前の候補を列挙する。
// 入力2本、push候補、各push候補からのreplace候補の順にdeltaへ格納する。
// 提供された実験2入力では529本と18,844本の候補を含み、計19,375行になる。
RA reconstructThesisExperiment2Candidates(const RPDS& rpds, const RA& input);
