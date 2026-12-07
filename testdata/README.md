# 卒論形式のテスト入出力

卒業論文4.2節「ファイルの入出力形式」（本文13–15ページ）のエンコーディングを使います。
入力はこのディレクトリのテキストファイルが原本です。テスト実行時にはファイルを読み込み、
C++の `addRule` や `fromClasses` で入力を作り直しません。
結果の期待値を確認するアサーションと、不正な同値類を拒否する単体テストはC++に残しています。

## ファイルの場所

各飽和ケースには次の2ファイルがあります。

- `testdata/<ケース名>/rpds.txt`：入力RPDS。
- `testdata/<ケース名>/ra.txt`：入力RA。

実行後は、構成時に指定したビルドディレクトリに次の2ファイルができます。
WSLで `build-wsl` を使用する場合：

- `build-wsl/test-output/<ケース名>/result.ra.txt`：入力遷移を含む最終RA全体。
- `build-wsl/test-output/<ケース名>/added.ra.txt`：新しく追加された遷移と受理条件のみ。

`added.ra.txt` の `F:` は空です。Fは飽和処理中に増えず、入力RAが持つものだからです。
このファイルは差分の確認用であり、それ単独で最終的な受理集合を表すものではありません。
post*で最初に作るpush用補助遷移も、入力RAにはなかったため追加分に含めます。

ΦのIDは**ファイルごと**に1から連番を振ります。
したがって、RPDS・入力RA・結果RA・追加分RAの同じ番号が同じΦを指すとは限りません。
同値関係を比較する際は、必ずそれぞれの `Phi:` 表を参照してください。
状態IDは入出力を通じて維持します。名前との対応は各入力ファイルの `# States:` コメントを参照してください。

実験2の既存の解説レポート `thesis_experiment2_added_transitions.txt` も引き続き出力します。
こちらは読み物用です。再入力には新しい `result.ra.txt` を使用します。

## RPDSの書き方

たとえばレジスタ数1のpop規則を次のように書きます。

```text
number of registers:
1

P:
0 1

Delta:
0 1 1 0 0

Phi:
1 2 3 1
```

- `number of registers:`：レジスタ数k。
- `P:`：RPDSの状態IDの一覧。状態IDは単なる識別番号なので0も使えます。
- `Delta:`：1行が `始点 ΦのID 終点 j1 j2`。
- `Phi:`：1行が `ΦのID f(1) f(2) ... f(2k+1)`。

上の `0 1 1 0 0` は「状態0から、Φ1を条件に、popして状態1へ進む」です。
j1とj2はレジスタ番号で、次の規則を使います。

| 操作 | j1 j2 |
|---|---|
| pop | `0 0` |
| replaceでレジスタiの値を積む | `i 0` |
| pushでレジスタi,jの値を積む | `i j` |

レジスタ番号は1始まりです。`0` は「積まない」を表す特別な値です。

## RAの書き方

```text
number of registers:
1

Q:
0 1 2

P:
0 1

F:
2

Delta:
1 1 2

Phi:
1 2 3 1
```

- `Q:`：RAの全状態。
- `P:`：RAの初期状態。入力RPDSのPと同じ状態IDを記載します。
- `F:`：レジスタの同値関係によらず受理する状態。
- `Delta:`：1行が `始点 ΦのID 終点`。RPDSの末尾2列はありません。
- `Phi:`：RPDSと同じ循環写像形式です。

空集合は、見出しの下に何も書かず、次の見出しへ進みます。
古いファイルの `I:` は互換性のため読み込めますが、新しい入出力では `P:` を使います。

## Φの数字の意味

k=3なら、Φが扱う記号の番号は次のとおりです。

```text
記号:  x1 x2 x3 x'1 x'2 x'3 top
番号:   1  2  3   4   5   6   7
```

たとえば

```text
1 4 5 6 7 2 3 1
```

という行は、最初の1がΦのID、その後が `f(1),...,f(7)` です。
矢印をたどると

```text
1 → 4 → 7 → 1
2 → 5 → 2
3 → 6 → 3
```

となるため、同値類は `{{x1,x'1,top},{x2,x'2},{x3,x'3}}` です。
1つの同値類を1つの循環で表し、単独の記号は自分自身を指します。
循環内の順番は同値関係に影響しません。保存時には記号番号の昇順の循環に統一します。

## post*の受理条件

卒論のFだけではIEICE論文の「レジスタ同値関係を指定する受理」を表せません。
その場合だけ、`Accept:` 拡張を追加します。

```text
Accept:
4 2 1
```

k=2のとき、これは「状態4で、x1=x2なら受理する」という意味です。
行は `状態ID f(1) ... f(k)` で、ここにはx'やtopが入りません。
条件付き受理がない出力には `Accept:` を書きません。

## ケースの対応表

性能比較では、同じ系列の入力を増やした回数と、異なる種類の入力を区別します。
以下は実験2のガード変更系列とは別に、規則のつなぎ方やpushの成立率を変える合成入力です。

| CTest | 入力フォルダ | 比較条件と期待値 |
|---|---|---|
| replace_depth | k1_replace_chain / k1_replace_fanin | 同じ16本のreplace、同じガード、同じ最終17遷移。鎖では16段、合流型では16状態から1段で同じ状態に達する |
| push_selectivity | k2_push_all / k2_push_quarter / k2_push_none | 入力RAは各36遷移。状態がつながる32経路のうち、2個目の値を読める経路が32 / 8 / 0。重複を除いた追加遷移は8 / 8 / 0本 |
| pop_replace_cycle | k3_pop_replace_cycle | popとreplaceの閉路により既知の遷移が再び得られる。入力1本から最終4本で停止 |

WSLのプロジェクト直下で次のように比較できます。各入力を21回測定し、同じ入力で両実装の結果を照合します。

```bash
for d in testdata/k1_replace_{chain,fanin} testdata/k2_push_{all,quarter,none} testdata/k3_pop_replace_cycle; do
    echo "$d"
    ./build-local/rpds_pre_compare "$d/rpds.txt" "$d/ra.txt" 21 || break
done
```

| CTestの名前 | 入力フォルダ |
|---|---|
| pre_pop | pre_pop |
| pre_replace_push | pre_replace / pre_push |
| post_replace_pop | post_replace / post_pop |
| post_paper_example | post_paper_example |
| thesis_experiment1 | thesis_experiment1 |
| thesis_experiment2 | thesis_experiment2 |
| k5_guard_variants | k5_guard_free0 / k5_guard_free1 / k5_guard_free2 / k5_guard_free3 |
| k3_multi_round_replace | k3_multi_round_replace |
| k3_chain_before_fix | k3_chain_before_fix / k3_chain_partial_fix |
| k3_chain_after_fix | k3_chain_after_fix |
| differential_saturation | delta_pre_late_first / delta_pre_late_second / delta_post_late_second / delta_post_late_first |
| bdd_saturation | pre_mixed / pre_two_new / pre_push_two_guards / pre_zero_registers |

CUDDを有効にしたビルドでは、各pre\*テストで明示版とBDD版に同じ入力を渡し、
始点・ガードの等値関係・終点、状態集合、受理条件、登録済みガードを照合します。
`bdd_saturation` は、popとreplaceの結果をつなぐpush、同じ周回のpop同士をつなぐpush、
同じ区間に異なる2本目のガードがあるpush、レジスタ0個のpopを検証します。
`bdd_compositions` はレジスタ数0・1・2の全ガード対で合成結果の集合を比較します。
`paper_compositions` は `compositions/ieice_phis.txt` と
`compositions/thesis_phis.txt` のΦ表を読み込みます。
`k3_partition_enumeration` は同名フォルダの `ra.txt` からkを取得します。
これらの出力はQ/P/F/Deltaが空のRAファイルのPhi表に保存します。
`thesis_encoding_io` は形式・ID再採番・旧入力互換性を確認する追加テストです。

## 実験2と同じ遷移構造でガードの数を比較する

`k5_guard_free0` から `k5_guard_free3` はすべてレジスタ5個、RPDS規則2本、入力RA遷移2本です。
pushとその直後に読むRA遷移で、末尾の `f` 個のレジスタを、そのステップの入力レジスタのどれとも異なる値に更新します。
同じステップで更新された値は互いに異なります。ほかのレジスタは値を保ちます。
2段階を通すと、更新対象の最後の値が最初のどの値と一致するかに複数の可能性があります。
たとえば `f=1` なら、5番目のレジスタが元の値に戻る場合と別の値になる場合の2通りです。

| フォルダ | 更新対象の個数 | 0→4のガード数 | 1→4のガード数 | 最終RA遷移数（入力2本込み） |
|---|---:|---:|---:|---:|
| k5_guard_free0 | 0 | 1 | 1 | 4 |
| k5_guard_free1 | 1 | 2 | 2 | 6 |
| k5_guard_free2 | 2 | 7 | 7 | 16 |
| k5_guard_free3 | 3 | 34 | 34 | 70 |

たとえば更新対象が2個なら、最初と最後で一致する組が0個のとき1通り、1個のとき4通り、2個のとき2通りです。
表の件数は重複を取り除いた出力ガード数です。WSLのプロジェクト直下から次のコマンドで、両実装の結果を照合しながら実行時間を比較できます。

```bash
for f in 0 1 2 3; do
    d="testdata/k5_guard_free$f"
    echo "$d"
    ./build-local/rpds_pre_compare "$d/rpds.txt" "$d/ra.txt" 21 || break
done
```

## WSLで実行する

プロジェクトのディレクトリで実行します。CUDD の導入手順は
[プロジェクトの README](../README.md) にあります。標準の探索先以外に配置した場合は、
`cmake -S` の行で `-DCUDD_ROOT=/path/to/prefix` も指定します。

```bash
cmake -S . -B build-wsl -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON
cmake --build build-wsl
ctest --test-dir build-wsl --output-on-failure
```

実験1の詳細と出力を確認する場合：

```bash
./build-wsl/rpds_tests thesis_experiment1
cat build-wsl/test-output/thesis_experiment1/result.ra.txt
cat build-wsl/test-output/thesis_experiment1/added.ra.txt
```

入力と出力の場所はCMakeで設定されるので、実行時のカレントディレクトリによって変わりません。
これはCMakeビルドの場合です。CMakeを使わず直接コンパイルした場合は、
`tests.cpp` 内の既定値により、実行場所の `testdata` から読み込み、
`test-output` に出力します。その場合はプロジェクト直下で実行してください。
`RPDS_TEST_DATA_DIR` と `RPDS_TEST_OUTPUT_DIR` はプリプロセッサのマクロで、
OSの環境変数を設定する必要はありません。
WindowsとWSLで別々のソースを持っている場合は、`testdata` フォルダも含めて同期してください。

## ケースを編集・追加する

既存の入力だけを変更する場合、対応する `rpds.txt` と `ra.txt` を編集して再実行します。
入力ファイルだけの変更には再コンパイルは不要です。
ただし既存テストは現在のケースに対する期待値を持つので、意味を変えた場合はテスト失敗になり得ます。

自由な入力を試すだけなら、新しいRPDS/RAファイルを作って次のように実行できます。

```bash
./build-wsl/rpds_tool pre testdata/k3_multi_round_replace/rpds.txt testdata/k3_multi_round_replace/ra.txt my_result.ra.txt
```

自動テストを追加する場合は、新しい入力フォルダを作り、`tests.cpp` に
`loadTestInput` と `runPreTest` または `runPostTest` を使った期待値検証を追加し、
CTestにも登録してください。

卒論実験1と `delta_pre_late_second` は「初期状態へ入る遷移がない」という
通常の入力条件を満たさないため、専用テスト内で明示的に緩和モードを使っています。
通常の `rpds_tool pre` と `rpds_tool pre-bdd` はこの入力を拒否します。
専用テストでは両方式の緩和モードの結果を照合します。
