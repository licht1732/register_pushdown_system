# register_pushdown_system

### pre* の計測区間と一括実行

`rpds_pre_compare` は同じ読み込み済みの入力で両実装を1回ずつウォームアップし、
奇数回は逐次版、偶数回はBDD版から実行します。各回の両結果について、始点、ガードの等値型、
終点の組と、状態集合・受理条件を照合します。計測には `std::chrono::steady_clock` を使います。
総時間は各関数を呼んでから結果RAが返るまでです。入力ファイルの読込、照合、重複込み候補の再計算、
保存処理はすべて計測外です。

| 区間 | 逐次版 | BDD版 |
|---|---|---|
| 初期化 | 入力検査、RAのコピー、遷移・規則の索引、キャッシュなどの準備。前提が不要なpopの作業登録も規則走査時に行う | 入力検査、CUDDマネージャー、変数、規則・入力RAの符号化 |
| 飽和 | 入力遷移に基づく作業生成の直前からキューが空になるまで。pop・replace・push、合成とキャッシュ、重複判定、RAへの登録、差分更新を含む | popの和集合から固定点まで。replace・push、合成制約の初回構築、論理演算、存在量化、差分更新を含む |
| 復元 | 新規遷移は飽和中にRAへ登録 | 入力RAのコピー、差分の列挙、等値型への変換、ガード・遷移の登録 |
| その他 | 総時間から初期化と飽和を引いた差 | 総時間から初期化・飽和・復元を引いた差 |

その他には一時オブジェクトの解放などが含まれます。`bdd_push_ms` は `bdd_saturation_ms` の内数です。
主指標の `saturation_speedup` は飽和時間、補助指標の `total_speedup` は総時間について、それぞれ
逐次版の中央値をBDD版の中央値で割ります。1超はBDD版、1未満は逐次版が高速です。分母が0なら `N/A` と表示します。

プロジェクト直下での実行例です。一括計測にはPython 3の標準ライブラリを使います。

```bash
cmake -S . -B build-local -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_STANDARD=17 \
  -DBUILD_TESTING=ON -DRPDS_WITH_CUDD=ON -DCUDD_ROOT="$HOME/.local/opt/cudd-3.0.0"
cmake --build build-local -j4
ctest --test-dir build-local --output-on-failure
./build-local/rpds_pre_compare testdata/thesis_experiment2/rpds.txt testdata/thesis_experiment2/ra.txt 9 \
  --output-dir "$(mktemp -d ./experiment2-XXXXXXXX)"
python3 compare_pre_cases.py --repetitions 9
```

一括計測は `test-output/pre_compare_phases/<実行日時>/` を新規作成し、全25入力の比較を
`summary.txt` に、個別の計測値とRAを `<ケース名>/ra/` に保存します。
`--output-dir` で未作成の一括出力先も指定できます。実験1と `delta_pre_late_second` だけが緩和モードです。
単独実行では保存先を従来どおり指定できます。過去の測定と区別するには新しい `--output-dir` を使います。

`timing.txt` は実験条件、各回の計測値、10項目の中央値・最小値・最大値、2種類の倍率を順に出力します。
時間の単位はミリ秒です。旧形式の `explicit_ms` と `bdd_ms` は、それぞれ
`explicit_total_ms` と `bdd_total_ms` に対応し、従来のBDD内訳には `bdd_` が付きます。
集計時は `[Individual Measurements]` 直後のヘッダを使って列名で読み取ってください。
