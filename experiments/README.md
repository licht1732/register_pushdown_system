# RPDS の pre* 飽和計算の比較

実行場所は WSL / Ubuntu のプロジェクト直下。C++17、CUDD 3.0.0、Python 3.12 を使用した。
[今回の分析](results/20261220-083726-367842/analysis.md) と [全件一覧](results/20261220-083726-367842/overview.md) を参照。

## ビルドと再現

```bash
cd ~/register_pushdown_system
cmake -S . -B build-local -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_CXX_STANDARD=17 -DBUILD_TESTING=ON -DRPDS_WITH_CUDD=ON \
  -DCUDD_ROOT="$HOME/.local/opt/cudd-3.0.0"
cmake --build build-local -j4
ctest --test-dir build-local --output-on-failure

python3 -m venv experiments/.venv
py=experiments/.venv/bin/python
"$py" -m pip install -r experiments/requirements.txt

seed=20261116
tag=$(date +%Y%m%d-%H%M%S-%N)
inputs="experiments/generated_cases-$tag"
out="experiments/results/$tag"
python3 experiments/generate_cases.py --seed "$seed" --registers 1 2 3 4 5 6 --output-dir "$inputs"
python3 experiments/run_experiments.py --generated "$inputs" --output-dir "$out" \
  --repetitions 21 --seed "$seed" --timeout 120 --memory-mib 2048
python3 experiments/check_design.py "$out" --generated "$inputs"
"$py" experiments/analyze_results.py "$out"
"$py" experiments/summarize.py "$out" --seed "$seed" --draws 4000
"$py" experiments/plot_results.py "$out"
```

既にある `experiments/generated_cases` を使う場合は生成を省き、`inputs=experiments/generated_cases` とする。
生成対象の k を限定しても、比較の基準である既存25件はすべて実行する。
入力生成と測定の保存先には新しいディレクトリを指定する。`--output-dir` を省くと、測定時は実行開始日時を使った名前になる。

- 中断後は `python3 experiments/run_experiments.py --resume "$out"` で再開する。記録済みの設定、バイナリの SHA-256、入力のハッシュと実行順を確認する。処理途中のファイルを保持し、未完了分は新しい attempt で実行する。完了したエラーとタイムアウトも記録に残す。再試行する場合は別の実験にする。
- `--timeout` は1ケース全体の秒数、`--memory-mib` は子プロセスの仮想アドレス空間上限。既定は120秒と2048 MiB。タイムアウトは `timeout`、異常終了は `error` で、標準エラーと終了コードを保存する。完了しなかった入力は `summary.csv` に残し、回帰と図には成功分を使う。
- 再集計には `"$py" experiments/analyze_results.py "$out" --output-dir "$out-reanalysis"` が使える。続いて `summarize.py` と `plot_results.py` に再集計先を渡す。`overview.md` は自動生成し、個別の実験の解釈は `analysis.md` に執筆した。
- 単体例は `./build-local/rpds_pre_compare testdata/thesis_experiment2/rpds.txt testdata/thesis_experiment2/ra.txt 21 --diagnostics --output-dir "$(mktemp -d)"`。`--diagnostics` を省けば既存の出力だけになる。従来どおり `--allow-incoming-initial` と `--thesis-candidates` を指定できる。

## 入力設計

|系列|条件と操作|標準件数|
|---|---|---:|
|A|k=2、push 1本、終点8個。中間状態 m=4,8,16,32,64。成立数を 8,10,…,32 の m/4 倍とし、各水準5配置、全成立のみ1配置|305|
|B|k=1、replace n=16,32,64,128,256。各 n の深さを1から n まで2倍ずつ変え、各層の幅 n/深さ とする|35|
|C_push|m=6、N=8,12,…,48。各水準で配置を共有し、k=2…6|55|
|C_replace|n=24、深さは24の全正約数。k=1…6|48|
|D|k=3…6。push と1本目のRA遷移で末尾 f=0…k−2 個の値を新しくし、replace では保持|14|
|D_update|D の f≥1 について、replace でも末尾の1個を新しくする。最終RAを保ったまま重複を変える|10|

A の各配置で終点ごとに必ず1経路を先に選び、残りはシード付きで並べて成立数を増やす。C では追加レジスタが互いに異なる値を保持する。D の異なる push 出力は f 個の入力と出力の部分マッチングに対応し、j 個の対応の数は Kⱼ = comb(f,j)² j!。予想追加数は 2ΣKⱼ。D_update での予想候補数はこれに Σ(f−j)Kⱼ を加えた値。予想と実測は別欄で照合する。

既存の入力選択と検証モードは `compare_pre_cases.py` を再利用する。`delta_pre_late_second` と `thesis_experiment1` だけ初期状態に入る遷移を許可する。`check_design.py` は入力のハッシュ、経路被覆、深さと層幅、k変更時の接続とレジスタ保持、重複入力を検査する。`controls.csv` には系列内で一定とした実測項目と、異なる値が現れた項目を記載。始点、正規化したガードの循環表現、終点の組をソートして遷移集合の署名を作る。

## 計測と定義

`rpds_pre_compare` は両実装を1回ずつウォームアップし、奇数回は逐次版、偶数回はBDD版を先に測る。`std::chrono::steady_clock` で測った経過時間をミリ秒で記録する。各回のRAは状態、受理条件、遷移の始点・Phi::key()・終点を比較する。読み書き、照合、重複込みRAの生成、詳細情報の収集はすべて時間外。

- 逐次版の初期化は入力検証、RAのコピー、キャッシュと索引の準備、popの初回登録まで。飽和は入力遷移を使う作業の登録からキューが空になるまで。規則適用、合成とキャッシュ、重複判定、RA追加、依存先の登録を含む。
- BDD版の初期化は検証、マネージャーと変数の作成、入力の符号化まで。飽和は入力とpopの和集合から差分が空になるまで。合成計画の遅延生成、論理演算、存在量化を含む。push は飽和の内数。復元は入力のコピーと新規遷移の列挙・ガード変換・RA登録。総時間は両実装とも関数呼び出しからRA返却まで。区間外の時間は総時間から各区間を引く。
- `--diagnostics` のときだけ、本計測後に詳細用の別実行を行う。通常実行には `if constexpr` で履歴保存や遷移数の列挙を含めない。`checked` は処理項目数、`Winitial/Wmax/Wavg` は作業待ち数の初期値、最大値、各取出し直前の算術平均。`matched` は pop または replace・push の規則条件が成立した項目数。push の中間合成後に候補をさらに絞る。`productive` は新規遷移を実際に追加した作業項目数。
- `composition_requests` はキャッシュへの合成要求で両段の push を含む。キャッシュは毎回空から始まり、各ミスで1件登録し、途中削除がない。`compose_calls = cache_misses` は実際の Phi::composePre の実行回数、`cache_hits` は要求数との差。
- `N` は insertAndSchedule に渡す直前に数えた累計。入力遷移と卒論実験2の再帰的な中間候補再展開は含まない。`U` は一意な追加数、`M` は最終遷移数。`input_guards/final_guards` は遷移で使われた異なる同値関係数。
- `R` は入力とpopの和集合を最初の差分とし、追加0本の最終反復まで数える。最初の差分が空なら0。`rounds.csv` の各回の入力差分・追加差分・累計は遷移本数。p・E・q だけを列挙し、省略ビットは両値へ分岐。補助変数が残る場合はエラー。`nodes/final_nodes` は累計遷移集合の Cudd_DagSize（終端込み）。`peak_nodes` は最後の本計測でのマネージャー全体の Cudd_ReadPeakNodeCount。各反復の時間は別実行で取得した参考値で、遷移列挙・ノード計数を区間から外す。
- いずれかの飽和が1回でも2 µs未満なら、本計測とは別に32呼出しをまとめて7組測る。外側の wall_ms は結果の移動・計測記録も含む。飽和は毎回の境界計測を保ちバッチ内平均を取る。`clock_gap_median_ns` は連続4097区間の時計読取り間隔の中央値で、理論上の刻みとは異なる。

## 集計ファイル

|ファイル|内容|
|---|---|
|environment.json、order.json|ビルド、CPU、制限、入力順序とハッシュ|
|raw/ケース名/status.json、attempt-1/|終了状態、timing.txt、3種のRA、details.csv、worklist.csv、rounds.csv、短い場合は batches.csv と batch_phases.csv|
|measurements.csv、summary.csv|全回の各区間、各入力の中央値・最小・最大・Q1・Q3・IQR。四分位は両端を含む線形補間。時間列の無接尾辞が中央値|
|design.csv、controls.csv|入力設計と固定条件の検査|
|statistics.csv、models.csv|単回帰、相関、4モデルの係数と評価|
|coefficients_by_k.csv、proportionality.csv、residuals.csv|k別の比例係数、S/Dの変動、実測−予測の残差と交差検証の結果|
|intervals.csv、overview.md|入力内での比のばらつき、全ケースの一覧|
|plots/|全体12図と実験別4図のPNG・PDF|

D=N/R、D_unique=U/R、重複率=(N−U)/N。S と S_total は、それぞれ飽和と総時間で、逐次版の中央値をBDD版の中央値で割る。1超でBDD優位。a=S/D。C_explicit、C_bdd は各飽和中央値を N、R で割った平均的な費用。分母0は N/A。各候補や反復を直接計時した値とは区別する。

分析では1入力を1標本とする。全体・k別・規則種別では既存と同一の生成入力を除き既存側を使う。各実験では実際に測った全入力を使う。`subset=without_thesis2` は卒論実験2を含む集団から同入力を除いた結果。`group` は全体、k、実験、系列、規則種別、kと系列または規則種別の組み合わせ。混在は mixed。べき乗は正の D と S を対数変換して最小二乗。R² は全モデルで元の S の平均からの偏差平方和を基準に再計算する。

`cv_group` を1組ずつ除く交差検証で A の同一 (m,N)、C の同一構造・水準の全 k、D の同一 (k,f) の2条件を一緒に外す。B は各入力単位。`cv_n` はモデル別、`common_n` は比較対象が共通して予測できた件数。RMSE と MAE は小さいほど良い。係数区間は3組以上で全再推定が可能なときの削除ジャックナイフと自由度「組数−1」の t 近似。入力別倍率の区間は実行順ごとにペアを復元抽出したパーセンタイル区間。どちらも探索的な目安である。
