# Hypha サラウンド化 — 取込容量の分解と allocation lifecycle

Status: サラウンドの方式選定は調査のみ。本文第0～17章は取込の実装・定数・予算を変更しない。DRUM・PSR G1のTIME metadata変更と容量再算定は第18章。

Date: 2026-09-18 / rev.2

2026-10-08追記: DRUM・PSR G1のTIME metadataによる現行サイズと論理容量は[第18章](#18-drumpsr-g1のtime-metadata再算定2026-10-08)を参照する。以下の344 B・344.0 MiBはG1前の形であり、現候補の容量やRSS合格へ流用しない。

Branch: `claude/eager-pascal-edacak` / 確認 commit `d701e55`

計画は `@docs/hypha_surround_implementation_plan_20260918.md`（B-925）、
棚卸しは `@docs/hypha_surround_p0_inventory_20260918.md`（B-928）。

## 0. 設問の立て方

**「メモリ予算をいくらにするか」を先に決めない。**
先に決めるのは、**サラウンド時にも現行の保証をすべて同時に維持する必要があるか**である。

問題は「サラウンドはメモリを食う」ではない。
**「262,144-frame 保証 × チャンネル数 × 最大 24 インスタンス」という現在の保証モデル**にある。

したがって次の 3 層は必ず分離する。

```
ABI capacity = 16
  ≠  対応レイアウト = 16ch
  ≠  24 インスタンスすべてに 16ch 相当の音声 buffer を常時保証
```

**16ch という ABI のスロット容量を、audio retention の設計思想へ持ち込まない。**

### 0.1 削ってよいものと、削ってはいけないもの

**音響測定の精度を削ってメモリを節約する案は採らない。**

ただし、次の 2 つを混同しない。

| | 意味 | 4 領域との関係 |
|---|---|---|
| **measurement fidelity** | 測定アルゴリズム自体の数値精度 | **4 領域はこれを定義していない** |
| **observation completeness** | 観測結果の完全性 | **4 領域は直接これに効く** |

§2 で見るとおり、**4 領域はいずれも測定アルゴリズム自体の数値精度を定義する領域ではない。**
すべて delivery（届ける保証）である。

**しかし buffer 不足で drop すれば測定区間が欠落し、
LUFS-I、LRA、最大値、履歴などの最終的な観測結果そのものは変わり得る。**

```
DSP アルゴリズムの精度を落とすわけではない
  ≠
観測結果の完全性に影響しない
```

削る候補になるのは fidelity ではなく、**completeness（drop の有無）** と
**RT safety** と **製品保証の範囲**である。**completeness を削ることも軽い決定ではない。**

## 1. メモリを 4 つに分類する

容量を議論する前に、各バイトが何のためにあるかで分ける。

| 分類 | 意味 |
|---|---|
| **必須 working set** | 現在処理するため絶対必要 |
| **RT headroom** | Audio Thread で allocation しないための余裕 |
| **burst absorption** | Measure Thread が一時的に遅れたときの吸収 |
| **product guarantee** | 最大 block、pre-roll、12 pair 等を保証するための予約 |

**ここまで分ければ、どこを削ると精度が落ちるのか、測定機会だけが減るのか、
RT safety を壊すのか、製品保証だけが変わるのかが分かる。**

## 2. 現行 4 領域を分類する [A]

根拠はコード自身のコメントである（`ingest_contract.rs:1-27`、`PluginProcessor.cpp:105-108`）。

| 領域 | コードが書いている目的 | 分類 |
|---|---|---|
| interleave scratch | 「processBlock が allocate しないように事前確保（RT-safe）」。`max(declared block, 262144)` | **ホスト宣言分 = 現行方式の working set + RT headroom（§5.1）。<br>262,144 への上乗せ = product guarantee** |
| Watch ring | 「One Watch lane only has to retain one complete host callback」 | **burst absorption（1 callback）。<br>その 1 callback が 262,144 であること = product guarantee** |
| Record burst ×3 | 「Maximum number of complete Record callbacks that may remain unconsumed」 | **burst absorption（3 callback）。<br>「3 つまで」の公表契約 = product guarantee** |
| raw pre-roll 1 秒 | 「bounded Record notification/ACK handoff をカバーする。Watch metrics から Record データを導出しないため」 | **product guarantee**（用途が明示されている） |

module doc（`ingest_contract.rs:1-7`）が契約を明言している。

> every supported instance accepts three complete maximum-sized callbacks
> before the Measure Thread has to reclaim a slot.

**精度に関わる領域は 1 つも無い。** これが §0.1 の根拠である。

## 3. 現行 384 MiB の内訳 [A]

`ingest_contract.rs:68 max_generation_ingest_bytes()`。`MAX_CAPTURE_PAIRS = 12` → 24 インスタンス。
すべて最大条件（block 262,144 / rate 192 kHz）。

| 領域 | stereo | 5.1 | 7.1.4 | 割合 |
|---|---:|---:|---:|---:|
| Watch ring | 48.0 MiB | 144.0 | 288.0 | 14.9% |
| Record burst ×3 | 144.0 MiB | 432.0 | 864.0 | 44.6% |
| interleave scratch | 48.0 MiB | 144.0 | 288.0 | 14.9% |
| raw pre-roll | 83.2 MiB | 249.5 | 498.9 | 25.7% |
| **合計** | **323.2 MiB** | **969.5** | **1,938.9** | |

C=2 の 338,853,888 bytes は既存テスト `ingest_contract.rs:115` の期待値と一致する。

`max_generation_known_pipeline_bytes()` は 349,372,416（`:116`）。
**予算 384 MiB（402,653,184）の 86.8% を消費し、残りは約 50.8 MiB。**

### 3.1 1,938.9 MiB を「7.1.4 対応時の必要 RAM」として扱わない

> **1,938.9 MiB は 7.1.4 の最終 worst-case memory ceiling ではない。**
> これは現行 4 保持領域のみを 12ch へ線形拡張した contract-model 上の中間値であり、
> **Phase D、MeasureEngine、resampler、worker workspace、history、UI / FFI 等の
> Nch 増分を含まない。**

Phase D は 1 チャンネルにつき `PhaseDStream` を 1 本作り、さらにチャンネル別 buffer を持つ
（`phase_d/channels.rs:30-37`）。**Nch 化すると DSP state 自体も増える。**
音声 retention だけの話ではない。

## 4. allocation lifecycle [A]

**「常駐」という語は使わない。** `Vec::with_capacity` や ring の確保は**論理的な確保容量**であり、
OS が観測する RSS / physical residency と同じではない。
「24 インスタンス分がプロセス起動から常に物理 RAM に resident」という意味にしない。

正しくは **engine lifecycle 上の事前確保 / Record 時遅延確保** である。

| 領域 | 確保箇所 | 確保される期間 |
|---|---|---|
| Watch ring | `kirin_hypha_ffi/src/lib.rs:990-991` `rtrb::RingBuffer::new` | **engine 生成〜破棄** |
| interleave scratch | `PluginProcessor.cpp:109-110` `interleaveScratch.assign` | **`prepareToPlay` 〜次の prepare** |
| raw pre-roll | `measure_thread.rs:320-323` → `raw_pre_roll.rs:31` `VecDeque::with_capacity` | **measure thread 起動〜終了** |
| **Record burst** | **`record_ingress.rs:466` `install_fresh_lane`** | **Record lane 設置〜解放（`:292` / `:318`）** |

`RecordIngress::new`（`:56-66`）は ring を確保しない。1 要素の bootstrap ring と
`allocated: false` を持つだけである。

| | engine lifecycle 事前確保 | Record 時遅延確保 | 合計 |
|---|---:|---:|---:|
| stereo | 179.2 MiB | 144.0 MiB | 323.2 MiB |
| 5.1 | 537.5 MiB | 432.0 MiB | 969.5 MiB |
| 7.1.4 | 1,074.9 MiB | 864.0 MiB | 1,938.9 MiB |

**Record burst を仮に完全にゼロにしても、7.1.4 の事前確保分 1,074.9 MiB は
現行 384 MiB には戻らない。**

したがって調査の優先順位は「Record burst 削減 → その他」ではない。
**「事前確保が本当にすべて最大容量を必要とするのか」と「Record burst 3 の根拠」を並列で調べる。**

## 5. interleave scratch — 必要分と保険が分離できる可能性 [A]

```
PluginProcessor.cpp:109  const int maxFrames = jmax (jmax (0, samplesPerBlock), kOversizeHeadroomFrames);
PluginProcessor.cpp:32   constexpr int kOversizeHeadroomFrames = 262144;
```

**`prepareToPlay` はホストの `samplesPerBlock` を既に知っている。**
それでも 262,144 を下限に取る。したがって
**「実際に必要な容量」と「異常に大きい callback への保険」が明確に分離できる可能性がある。**

stereo・24 インスタンスでの内訳（式からの算出）:

| ホスト宣言 block | 現行方式の working set | 確保 | 保険が占める割合 |
|---:|---:|---:|---:|
| 128 | 0.023 MiB | 48.0 MiB | 99.95% |
| 512 | 0.094 MiB | 48.0 MiB | 99.80% |
| 1024 | 0.188 MiB | 48.0 MiB | 99.61% |
| 4096 | 0.750 MiB | 48.0 MiB | 98.44% |

**この領域は、ほぼ全部が product guarantee である。** 調査価値が高い。

### 5.1 「必須」の定義を厳密にする

上表の「現行方式の working set」を **必須 working set と同一視しない。**
正確には

> **少なくとも、現在の planar→interleaved 方式でその callback を drop せず処理するために
> 必要な scratch 容量**

である。**処理方式そのものを変えれば、同じ block サイズでも必要な scratch 量は変わり得る。**

```
現在の実装上必要   ≠   アルゴリズム上絶対必要
```

この区別を残しておくと、(a) の検討で「方式を変える」案が
「必須を削る案」と誤認されずに済む。

超過時の経路も既にある。

```
PluginProcessor.cpp:428-429
if (numCh > 0 && needed > scratchCapacitySamples)
    kirin_hypha_note_oversized_drop (hyphaHandle, (uint64_t) needed);
```

`PluginProcessor.cpp:31` のコメントどおり、**oversized drop を記録したうえで音声は通過する。**
計測機会は落ちるが無言ではなく、R-12 の A 通過は維持される。

## 6. 検討の順序（決定ではない）

**利用条件の縮小は 設計担当 の承認なしに行わない。**

### (a) 現行保証を維持したまま保持構造を変更する

最初に調べる価値が高い。現行は
**「最大 block × channels × instances」をかなり保守的に事前確保する**設計で、
サラウンド化で初めてその設計コストが表面化した。

**調査対象（解決策ではない）**:

1. **262,144 frames という現在の callback 保証を、サラウンドでも維持すべき製品保証なのか検証する。**
   これは最適化ではなく**保証の検証**である。§6.1 参照。
2. **interleave scratch の「必要分」と「保険」を分離できるか**（§5）。
   ホスト宣言 block は既知であり、保険部分は 98〜99.9% を占める。
3. **Record burst 3 blocks の根拠を確認する。** 何を保証するための 3 なのか。
   チャンネル数に比例させる必要があるのか。
4. **事前確保 3 領域を遅延確保へ移せるか。** Record ring は既に遅延確保なので、
   同じ仕組みが他へ適用できるかを見る。
5. **24 インスタンスが同時に最大条件を満たす前提の妥当性。**
   `install_fresh_lane` は per-instance なので、実際の同時確保数を追う。
6. **384 MiB という数字そのものが、現在どのように導出されたか。**
   昔の安全マージンなのか、12 pair 実測から決めた hard ceiling なのか、
   特定環境の実 RSS から逆算したのか。**由来によって 384 MiB を維持する意味が変わる。**
7. **`remaining reserve`（約 50.8 MiB）の実体。**
   `max_generation_known_pipeline_bytes()` のコメントは
   「DSP engine internals and control state use the remaining reserve」としている。
   §3.1 のとおり、その DSP state 自体が Nch で増える。

### 6.1 262,144 の縮小は「解決策」ではなく「保証変更の候補」である

bytes 一定になるようチャンネル数で割る案は、メモリは一定になるが、
**対応可能な callback 長がレイアウトによって変わるという新しい製品契約を作る。**

| | frames | @48 kHz | @192 kHz |
|---|---:|---:|---:|
| stereo | 262,144 | 5.46 秒 | 1.37 秒 |
| 5.1 | 87,381 | 1.82 秒 | 0.46 秒 |
| 7.1.4 | 43,690 | 0.91 秒 | 0.23 秒 |

技術的には成立しても、
**「Hypha はチャンネル数が増えるほど許容 block が短くなる」という仕様の導入**になる。
最適化ではなく保証変更なので、**P-0 では候補の一つに留める。**

### (b) RSS 予算を変更する

最も単純だが、**現在の保持構造をそのまま N 倍する設計を固定する危険**がある。
5.1 のために 384 MiB → 約 1 GiB としても、7.1.4 で再び突き当たる。

**5.1 だけを見て決めない。** 2ch→6ch で約 3 倍、2ch→12ch で約 6 倍。
ここで「予算を増やせば解決」とすると、P-6 で同じ設計問題にもう一度ぶつかる。

### (c) 製品上の同時利用条件を変更する

`MAX_CAPTURE_PAIRS` を減らす等。**まだ早い。**
これをすると **Hypha の機能仕様がチャンネル構成によって変わる。**
(a) を尽くしてから、明示的な承認事項として扱う。

## 7. 計画へ反映済みの文言（B-925 §5.5.1）

> 取込容量は ABI 容量とは独立した P-0 の設計課題とする。
> 現行の 384 MiB 契約を単純に Nch へ線形拡張することは、まだ採用しない。
> まず現行容量を構成する各保持領域と allocation lifecycle を実測・分類し、
> 5.1 および 7.1.4 で現行の同時 pair 数・burst・pre-roll 保証を維持した場合の上限を算出する。
> その結果を基に、(a) 現行保証を維持したまま保持構造を変更、(b) RSS 予算を変更、
> (c) 明示的に同時利用条件を変更、の順で検討する。
> **利用条件の縮小は 設計担当 の承認なしに行わない。**

## 8. 調査結果 — 384 MiB と burst=3 の由来 [A]

§6 (a) 6 / 7 の最優先項目を追った。

`ingest_contract.rs` は `49e6118 [B-409] Make Record generations sample-exact and monotonic`
（2026-07-16）で**完成した形で導入されている**。導入時点で既に

- `CAPTURE_GENERATION_RSS_BUDGET_BYTES = 384 * 1024 * 1024`
- `RECORD_UNCONSUMED_BURST_BLOCKS = 3`
- `MAX_AUDIO_BLOCK_FRAMES = 262_144`

がこの値であり、コメントも現行と同じである。commit 本文は 1 行で、導出の記述は無い。

**リポジトリ内に 384 MiB と 3 blocks の導出根拠は記録されていない。**

- `docs/` `AGENTS.md` `README.md` を全走査したが、384 MiB / RSS 予算 / 3 blocks の
  根拠に触れる記述は**本サラウンド 3 文書以外に存在しない。**
- コメントが述べるのは**何を保証するか**（hard RSS allocation envelope /
  three complete maximum-sized callbacks）であって、**なぜその値か**ではない。

**含意**: 384 MiB は「12 pair 実測から決めた hard ceiling」として**リポジトリからは裏付けられない。**
昔の安全マージンなのか、特定環境の実 RSS から逆算したのかも不明である。

したがって 384 MiB は、target でも絶対上限でもなく、
**scope が未解決のまま文書化された legacy budget** として扱う。
**384 MiB を維持すべき根拠は、現時点のリポジトリから復元できない。**
値そのものを不可変更の要件とは扱わず、**外部根拠または実測を確認した上で 設計担当 が決定する。**
由来が 設計担当 の記憶または外部資料にある場合は、それが唯一の一次情報になる。

## 9. 調査結果 — 4 領域に含まれていない allocation の列挙 [A]

§10-3（旧 §9-3）の結果。**これは中間結果であり、列挙は完了していない。**

### 9.1 `known_pipeline_bytes` が実際に数えているもの

```rust
ingest_contract.rs:86-95
max_generation_ingest_bytes()                                   // 4 領域
  + instances * record_spool::memory_bytes_per_instance()       // spool
  + instances * measure_chunk_capacity_samples(192_000, 2) * 8  // chunk_f64 のみ
```

**measure thread が持つ 4 つのバッファのうち、計上されているのは `chunk_f64` だけである。**
`record_spool` は `DRAIN_SAMPLES = 16_384` 固定で **チャンネル非依存**（`record_spool.rs:16-21`）。

### 9.2 未計上の measure thread バッファ

| 確保 | 行 | stereo | 5.1 | 7.1.4 |
|---|---|---:|---:|---:|
| `phase_d_slot_pending` | `measure_thread.rs:302` | 3.5 MiB | 10.5 | 21.1 |
| `record_alignment_silence` | `:315` | 3.5 MiB | 10.5 | 21.1 |
| `resampled_buf` | `:328` | 4.4 MiB | 13.2 | 26.4 |
| **小計** | | **11.4 MiB** | **34.3** | **68.6** |

`remaining reserve` は約 50.8 MiB。**7.1.4 ではこの 3 本だけで reserve の 1.35 倍になる。**

### 9.3 ebur128 の内部バッファ — 最大の未計上項目

`MeasureEngine::new`（`engine.rs:135-138`）は `Mode::M | S | I | LRA | TRUE_PEAK` を使う。
`Mode::S` があるので `EbuR128` の window は **3000 ms**（`vendor/ebur128/src/ebur128.rs:308-310`）。
`allocate_audio_data`（`:269-283`）は `vec![0.0; frames * channels]` を確保する。

**1 インスタンスにつき MeasureEngine は 3 本**（`measure_thread.rs:245 / 252 / 262`。
いずれも無条件生成で、失敗時は早期 return）。
Watch は 48 kHz 固定、Record TRACE と summary は入力 native rate。

measure thread は `kirin_hypha_ffi/src/lib.rs:1046` で **engine 生成時に無条件で起動**する。
したがって 24 インスタンスなら **MeasureEngine は 72 本**同時に存在する。

| native rate | stereo | 5.1 | 7.1.4 |
|---|---:|---:|---:|
| 48 kHz | **158.2 MiB** | 474.6 | 949.2 |
| 192 kHz | **474.6 MiB** | 1,423.8 | 2,847.7 |

**stereo・48 kHz でも 158.2 MiB。** 契約が「DSP engine internals は remaining reserve
（約 50.8 MiB）で賄う」としている前提と、**3.1 倍の開きがある。**

### 9.4 部分合計（列挙は未完）

| native | stereo | 5.1 | 7.1.4 |
|---|---:|---:|---:|
| 48 kHz | **502.8 MiB（1.31×）** | 1,502.4（3.91×） | 3,001.9（7.82×） |
| 192 kHz | **819.2 MiB（2.13×）** | 2,451.7（6.38×） | 4,900.3（12.76×） |

括弧内は 384 MiB 予算比。

**現在列挙した論理的確保容量を単純合算すると、stereo でも 384 MiB を超える。
したがって、384 MiB 契約の算定対象と実装上の allocation 集合が一致しているか未確認である。**

`CAPTURE_GENERATION_RSS_BUDGET_BYTES` が**プロセス全体の全 DSP allocation を含む
hard ceiling** なのか、**「capture generation」に帰属する追加 allocation だけを対象にした
budget** なのかは、変数名とコメントだけでは確定できない。
ここを確定する前に「既存契約違反」とは言わない。

### 9.5 この数字の読み方 — 重要な留保

**すべて式からの算出であり、実 RSS ではない。** 特に確保方法によって physical residency が違う。

| 確保 | 挙動 | RSS への寄与 |
|---|---|---|
| `vec![0.0; n]`（ebur128 `audio_data`） | 論理的に初期化済み領域を要求する | **断定しない。§10 で実測**（結果: zero page のまま resident にならない） |
| `Vec::with_capacity(n)`（measure thread の 4 本） | 予約のみ。触らない | **使われるまで resident とは限らない** |
| `rtrb::RingBuffer::new(n)` | 未確認 [C] | 未確認 |

したがって §9.4 の部分合計は **論理的確保容量の上限**であり、
**実測 RSS はこれより小さい可能性が高い。**

`vec![0.0; n]` は論理的に初期化済み領域を要求するが、**OS・allocator・zero-page・
page-fault 挙動により、論理容量と観測 RSS が一致するとは事前に断定しない。**

→ **§10 で実測した。断定していたら誤りだった。**

**§10-5 の実 RSS 測定が、この節の結論を確定させる唯一の方法である。**

### 9.6 まだ列挙していないもの [C]

Phase D stream 内部、StereoMeter、`ResamplerTo48k` 内部（FFT workspace）、
SpectrumRuntime、AttackRuntime、Perceptual、`MeterSession` 自身の MeasureEngine、
~~meter history、delta history~~（→ §17 で実測。exact 5.1 の現行形は
**24 インスタンスで最大 344.0 MiB**）、
UI / FFI frame、control state。

**§9.4 は下限であって上限ではない。**

## 10. 実測 — EbuR128 allocation audit と最小 RSS 実験 [A]

### 10.1 allocation audit

一本ずつ確認した。

| 検証 | 結果 |
|---|---|
| `MeasureEngine::new` → `EbuR128::new` | `engine.rs:136` ✓ |
| Mode に `S` が含まれる | `engine.rs:135` `Mode::M \| S \| I \| LRA \| TRUE_PEAK` ✓ |
| `Mode::S` → window = 3000 ms | `vendor/ebur128/src/ebur128.rs:308-310` ✓ |
| 確保実体 | `vec![0.0; frames * channels].into_boxed_slice()`、要素は `f64`（`:281-287`）✓ |
| 3 engine が同一 Mode | 3 本とも `MeasureEngine::new` 経由。分岐なし ✓ |
| 3 engine が同時生存 | 同一スコープ内。drop なし（`measure_thread.rs:245-266`）✓ |
| 24 インスタンスで同時生存 | measure thread は `ffi/lib.rs:1046` で engine 生成時に無条件起動 ✓ |

**チェーンの前提はすべて成立している。** ただし §10.2 が示すとおり、
**それは RSS を予測しない。**

### 10.2 最小 RSS 実験

`crates/kirin_measure/examples/memory_contract_probe.rs`（本 commit で追加）。
`/proc/self/statm` を読み、engine を段階的に作って差分を見る。
**1 ケース 1 プロセスで実行する**（連続実行すると allocator がページを再利用して過少報告する）。

```bash
cargo run -p kirin_measure --example memory_contract_probe --release -- touched 48000 2 24
```

Linux コンテナ、cgroup 上限なし（16 GB 中 14.9 GB 空き）。4 秒の非無音を全 engine へ push。

| native / ch / インスタンス | 確保のみ | **push 後** | 式（audio_data のみ） | 実測 / 式 |
|---|---:|---:|---:|---:|
| 48k / 2 / 1 | +0.41 MiB | **+9.27** | 6.59 | 1.41 |
| 48k / 6 / 1 | +0.51 MiB | **+23.87** | 19.78 | 1.21 |
| 48k / 12 / 1 | +0.69 MiB | **+30.95** | 39.55 | 0.78 |
| 48k / 2 / 24 | +3.71 MiB | **+214.57** | 158.20 | 1.36 |
| 192k / 2 / 24 | +6.16 MiB | **+646.05** | 474.61 | 1.36 |
| 48k / 6 / 24 | +6.20 MiB | **+561.54** | 474.61 | 1.18 |
| 48k / 12 / 24 | +10.37 MiB | **+725.51** | 949.22 | 0.76 |

### 10.3 結論

**(1) 確保しただけでは、ほぼ resident にならない。**
24 インスタンス分の 72 engine を作っても +3.71 MiB（48k/2ch）。
`vec![0.0; n]` は `alloc_zeroed` になり、**zero page のまま**である。
**§9.5 で「commit される」と書いていたのは誤りだった。**

**(2) 音声が流れた時点で、式と同じ桁に達する。**
48k / stereo / 24 インスタンスで **+214.57 MiB**。
契約が DSP engine internals に割り当てている remaining reserve は約 50.8 MiB。
**実測で 4.2 倍**である。これは式ではなく測定値である。

**(3) チャンネル数の効きも実測できた。**
48k / 24 インスタンスで stereo 214.57 → 5.1 561.54 → 7.1.4 725.51 MiB。
**5.1 の時点で、3 engine 分だけで 384 MiB 予算の 1.46 倍。7.1.4 で 1.89 倍。**

**(4) 式は予測子ではない。** 実測 / 式は 0.76〜1.41 に散る。
低チャンネル数では式が過小（audio_data 以外を数えていない）、
12ch では過大になる。**12ch の過大の原因は未特定** [C]。
push を 8 秒・16 秒に延ばしても +30.98 MiB で飽和するので、ring は触り切れている。

**式は桁の見積りとしては有効だが、確定値には使えない。**

### 10.4 この実測が変えること

- 「確保容量 = 危険」ではない。**危険なのは稼働中の instance 数 × チャンネル数**である。
- したがって (a) の検討でも、**未使用時の予約を削ることの効果は小さい。**
  効くのは engine の構成そのもの（3 本必要か、window 3000 ms が必要か、
  Record engine を遅延生成できるか）である。
- **stereo の現行製品でも、24 インスタンスが同時に測定していれば
  engine だけで 214.57 MiB を使う。** 契約の scope 次第では既に整合しない。

## 11. 実測 — サブシステム census [A]

`memory_contract_probe census <rate> <ch> <instances>`。24 インスタンス分を構築 → 4 秒 push。
構築を拒否するサブシステムは `rejected` と記録する（**落とさない。拒否も結果である**）。

### 11.1 48 kHz / 24 インスタンス

| サブシステム | 2ch 確保 | 2ch push 後 | 6ch push 後 | 12ch push 後 |
|---|---:|---:|---:|---:|
| `StereoMeter` | +1.76 | **+15.39** | **rejected** | **rejected** |
| `PhaseDChannelStream` | +0.38 | +1.20 | +13.14 | **+25.96** |
| `SharpnessContinuousAnalyzer` | +2.25 | +2.25 | **rejected** | **rejected** |
| `SpectrumRuntime` | +12.18 | +13.44 | +12.47 | +16.05 |
| `AttackRuntime` | +12.82 | **+33.61** | **rejected** | **rejected** |
| **小計（2ch）** | | **+65.89 MiB** | | |

### 11.2 192 kHz / stereo / 24 インスタンス

| サブシステム | 確保 | push 後 |
|---|---:|---:|
| `StereoMeter` | +1.72 | **+55.80** |
| `PhaseDChannelStream` | +0.10 | +3.80 |
| `SharpnessContinuousAnalyzer` | +2.96 | +2.96 |
| `SpectrumRuntime` | +8.24 | +12.47 |
| **`AttackRuntime`** | **+44.07** | **+134.32** |
| `ResamplerTo48k` | +2.27 | +20.00 |
| **小計** | | **+229.35 MiB** |

### 11.3 個別 probe の RSS 増分の算術合計（**製品 RSS ではない**）

| 条件 | MeasureEngine ×3（§10） | サブシステム（§11） | **合計** |
|---|---:|---:|---:|
| 48 kHz / stereo / 24 | 214.57 | 65.89 | **280.46 MiB** |
| 192 kHz / stereo / 24 | 646.05 | 229.35 | **875.40 MiB** |

**4 領域（Watch ring / Record burst / scratch / pre-roll）は含まない。**
それらは §10 の結果から、使われるまでほぼ resident にならないと見てよい（未測定 [C]）。

**この合計は別々の probe の RSS 差分を足したものであり、かつ
「24 インスタンス全部が Record 中」の前提を含む**（§14）。
1 プロセスで全部を同時稼働させた RSS とは必ずしも一致しない
（allocator の再利用、共有コード / データ、thread stack、ページ再利用がある）。
**「現製品が 875 MiB 使う」とは言わない。**

### 11.4 読み取れること

**(1) `AttackRuntime` が最大の未計上項目だった。**
192 kHz で 134.32 MiB。§9 の列挙には入っていなかった。
`SpectrumRuntime` も 12〜16 MiB あり、チャンネル数にほぼ依存しない。

**(2) `StereoMeter` は sample rate に強く依存する。** 15.39（48k）→ 55.80（192k）。

**(3) 構築を拒否するのは 3 つ。**
`StereoMeter` / `SharpnessContinuousAnalyzer` / `AttackRuntime` は 2ch を超えると
**構築できない**（§2 のガード）。サラウンドで最初に当たる壁はメモリではなく**ここ**である。

**(4) `SpectrumRuntime` は 6ch / 12ch でも構築できる。** ただし push 後の増分がほぼゼロ
（+0.02 / +0.01 MiB）なので、**投入が受理されていない可能性が高い** [C]。
「構築できる = 動く」ではない。

**(5) `PhaseDChannelStream` だけがチャンネル数に素直に比例する。**
1.20 → 13.14 → 25.96 MiB。§5 のとおり機構が総称だからである。

**(6) 測定のばらつき。** 同一条件の再実行で `StereoMeter` 確保が +0.95 / +1.76 と振れる。
allocator 挙動によるもので、**小さい値ほど有効数字は落ちる。**

## 12. 実測 — 12ch が式の 0.76 倍になる理由 [A]

### 12.1 測定自体の校正

まず probe の測定精度を確かめた（`calibrate` モード）。
ゼロ確保した f64 バッファに **1 ページあたり 1 回だけ書き込む**。

| 目標 | 確保時 | 1 ページ 1 書込後 | 比 |
|---:|---:|---:|---:|
| 64 MiB | +0.00 | +64.06 MiB | 1.001 |
| 256 MiB | +0.00 | +256.00 MiB | 1.000 |
| 949 MiB | +0.00 | +949.00 MiB | 1.000 |

**測定は正確である。** 差は被測定コード側にある。
（確保時 +0.00 は §10.3 (1) の裏付けでもある。）

### 12.2 原因 — 書き込みは planar で、`Unused` チャンネルは書かれない

```rust
vendor/ebur128/src/filter.rs:200-208
let dest_stride = dest.len() / self.channels as usize;
for (c, (channel_map, dest)) in
    Iterator::zip(channel_map.iter(), dest.chunks_exact_mut(dest_stride)).enumerate()
{
    if *channel_map == crate::ebur128::Channel::Unused {
        continue;
    }
```

`chunks_exact_mut(dest_stride)` — **`audio_data` への書き込みは planar である。**
各チャンネルが連続ブロックを占める。

したがって **`Channel::Unused` のチャンネルは、そのブロックが丸ごと書かれない。**
zero page のまま残り、resident にならない。

default channel map（findings §3）で実際に使われるチャンネル数:

| ch | map | 非 Unused |
|---:|---|---:|
| 2 | `[Left, Right]` | 2 / 2 |
| 6 | `[L, R, C, Unused, LS, RS]` | 5 / 6 |
| 12 | 先頭 6 と同じ + index 6〜11 が `Unused` | **5 / 12** |

### 12.3 モデルの検証

`resident ≈ (非 Unused 比 × audio_data) + 28.0 MiB/ch`

| ch | audio_data 実書込 | その他（差） | ch 当たり | 予測 | 実測 | 誤差 |
|---:|---:|---:|---:|---:|---:|---:|
| 2 | 158.2 | 56.4 | 28.2 | 214.2 | 214.57 | **0.2%** |
| 6 | 395.5 | 166.0 | 27.7 | 563.5 | 561.54 | **0.4%** |
| 12 | 395.5 | 330.0 | 27.5 | 731.5 | 725.51 | **0.8%** |

**3 ケースとも誤差 1% 以内で一致する。** 0.76 倍は完全に説明できた。

「その他」約 28 MiB/ch は `Mode::TRUE_PEAK` の補間バッファなど、
`audio_data` 以外の per-channel state と見られる（内訳は未確認 [C]）。

### 12.4 この結果が意味すること

**findings §3 の default channel map の欠陥が、メモリ側からも観測された。**

7 チャンネル以上でチャンネルが loudness に寄与しないことは、
**そのチャンネルのフィルタ出力バッファが一度も書かれない**という形でも現れる。
**「測っていない」ことがメモリ使用量に見えている。**

逆に言えば、**明示 channel map を入れて全チャンネルを使うようにすると、
12ch の audio_data は 395.5 MiB から 949.2 MiB へ増える。**
サラウンドを正しく測ると、メモリはさらに増える。

## 13. 実測 — `SpectrumRuntime` は 6/12ch を受け付けていない [A]

`accept` モード。構築し、`set_enabled(true)`、40 ブロック push して runtime 自身の counter を読む。
**RSS ではなく戻り値と counter を見る。**

| 指標 | 2ch | 6ch | 12ch |
|---|---:|---:|---:|
| `push_block_from_audio` が true | 1 / 40 | **0 / 40** | **0 / 40** |
| `stats().channels` | 2 | **2** | **2** |
| `pushed_blocks / dropped_blocks` | 1 / 39 | **0 / 40** | **0 / 40** |
| `analyzed_frames` | 0 | 0 | 0 |

**`stats().channels` が 6ch / 12ch でも 2 を返す。**

```rust
crates/kirin_measure/src/spectrum_runtime.rs:91
let num_channels = num_channels.clamp(1, 2);
```

**3 つ目の無言 2ch 化である。** しかも `match _ =>` ではなく `clamp` なので、
§2 で挙げた検索候補のうち `.clamp(1, 2)` を入れていなければ見落としていた。

結果として `push_block_from_audio` の `num_channels != self.num_channels` で**全ブロックが drop される**。

> **構築できる ≠ 動く。** §11.4 (4) の推定が実測で確定した。

2ch で 1/40 しか受理されないのは probe 側の事情である
（1 ブロック 4,800 frame が ring 容量を超え、worker の消費が追いつかない）。
**サラウンドの判定には影響しない。**

### 13.1 無言 2ch 化は 3 か所

| 場所 | 形 |
|---|---|
| `crates/kirin_hypha_ffi/src/lib.rs:189` | `match { 1 \| 2 => n, _ => N_CHANNELS }` |
| `crates/kirin_measure/src/measure_thread.rs:240` | 同上 |
| `crates/kirin_measure/src/spectrum_runtime.rs:91` | **`.clamp(1, 2)`** |

## 14. 実測 — 3 MeasureEngine は同時にフル稼働しない [A]

### 14.1 production routing

```rust
measure_thread.rs:1022   let _ = engine.push_observed(chunk_48k, ...);      // Watch。毎回
measure_thread.rs:1046   if is_recording {
measure_thread.rs:1051       let _ = record_trace_engine.push_observed(&chunk_f64, ...);
measure_thread.rs:1100       let _ = record_summary_engine.push(&chunk_f64);
                         }
```

- **Watch engine は常に 48 kHz。毎イテレーション push される。**
- **Record TRACE と summary は `is_recording` の中でしか push されない。** native rate。

したがって §10.2 の「4 秒を全 engine へ push」は、
**24 インスタンス全部が Record 中**という状態に対応する。

### 14.2 実測

| native | Watch のみ（非 Record） | Watch + Record ×2 |
|---|---:|---:|
| 48 kHz / stereo / 24 | **+74.30 MiB** | +229.53 MiB |
| 192 kHz / stereo / 24 | **+76.99 MiB** | +665.27 MiB |

**通常の計測時は約 74 MiB。Record 中は最大 665 MiB。9 倍近い差がある。**

### 14.3 これが変えること

**(1) Watch のみのコストは sample rate にほぼ依存しない**（74.30 → 76.99）。
Watch engine が常に 48 kHz だからである。**host rate が効くのは Record 中だけ。**

**(2) §10 / §11 の大きい数値は「全インスタンスが Record 中」の値である。**
§11.3 の 875.40 MiB も同じ前提を含む。**通常計測時の値ではない。**

**(3) 384 MiB 予算が問題になるのは、まさに契約が想定している最悪ケースだけである。**
「12 pair 全部が 192 kHz で Record 中」。通常の計測では余裕がある。

**(4) したがって (a) の検討対象は「Record engine の構成」に絞れる。**
Watch engine は 24 インスタンスで 74 MiB しか使っていない。

## 15. 次の調査の優先順位

**最適化案を考える段階ではない。§10 の未確認を潰して、
現在の 384 MiB 契約そのものを再構築する段階である。**

0. ~~12ch が 0.76 倍になる理由~~ → §12 完了。**planar 書込 + `Unused` スキップ。**
0. ~~`SpectrumRuntime` の 6/12ch 受理~~ → §13 完了。**受理していない。3 つ目の無言 clamp。**
0. ~~3 MeasureEngine と production routing の同値性~~ → §14 完了。**Record 中のみ 3 本稼働。**
1. ~~384 MiB の由来~~ → §8。**リポジトリには記録が無い**と確定。外部情報が要る。
2. ~~Record burst = 3 の由来~~ → §8。同じく記録が無い。
3. ~~EbuR128 allocation audit~~ → §10.1 完了。
4. ~~最小 RSS 実験~~ → §10.2 完了。**式は予測子にならないことが判明。**
5. ~~残り全 allocation の census~~ → §11 完了。**`AttackRuntime` が最大の見落としだった。**
5b. ~~meter history / delta history~~ → §17 完了。exact 5.1 の現行形は
**24 インスタンスで最大 344.0 MiB。**
   `AttackRuntime` を超える最大の未計上項目だった。**
6. **4 領域（Watch ring / Record burst / scratch / pre-roll）の実測。** §10 の結果から
   「使うまで resident にならない」と推定しているが、**未測定** [C]。
7. **`SpectrumRuntime` が 6ch / 12ch で投入を受理しているかの確認**（§11.4 (4)）。
8. **完全な 2 / 6 / 12ch モデル。** 実測を土台にする。
9. **DAW 条件を含む実 RSS。** 実機。JUCE 側 scratch と Record lane を含む。
10. **保証モデルの候補比較。** ここで初めて、設計担当 が判断すべき選択肢を
   **数値と失う保証をセットで**並べる。例:「384 MiB を維持する案」「保証を完全維持する案」「中間案」。

**現段階では、384 MiB を増やす / 262,144 を減らす / 12 pair を減らす /
Record burst を減らす、のどれも決定しない。**

## 16. 未確認 [C]

- **DAW 実機上の製品 RSS。** §10 / §11 は Linux コンテナ上の probe による **RSS 実測**であり、
  **JUCE plugin を DAW へ 24 インスタンス挿した製品実測ではない。**
  §3 / §9 は式からの算出である（この区別を混ぜない）。
- **384 MiB と burst=3 の導出根拠。** §8 のとおりリポジトリには無い。**外部情報が要る。**
- **`remaining reserve` 約 50.8 MiB の実体**（§6 (a) 7）。
- 同時に Record 中となるインスタンス数の実際の分布。
- spool と f32→f64 workspace の内訳（約 10 MiB の詳細）。
- `record_alignment_silence` / `chunk_f64` / `resampled_buf`（`measure_thread.rs:314-328`）など、
  measure thread 内の他の `with_capacity` の合計。**§3 の 4 領域に含まれていない。**
- **Phase D / MeasureEngine / resampler の Nch 増分** → §10 / §11 で **部分実測済み**。
  **製品経路全体（JUCE scratch、Record lane、UI / FFI、control state）は未確認。**
  history は §17 で実測済み。
- **24 インスタンスが history ring を 2 本とも同時に埋めるか**（§17.3）。
  `DeltaHistoryState` 側は POST 結合が無ければ押されない。**分布が未確認。**

## 17. 実測 — TIME history は最大の未計上項目である [A]（B-967 / 2026-09-19）

§9.6 と §16 が「未列挙」として挙げていた **meter history / delta history** を測った。

### 17.1 構造

`MeterHistory::with_config`（`meter_history.rs:321-339`）は 3 tier すべてを
`VecDeque::with_capacity` で **engine 生成時に満杯分だけ先に確保する**。
実測した確保数は要求値そのままで、丸め上げは無い。

| tier | 解像度 | 要求 capacity | 実 capacity | bytes |
|---|---|---:|---:|---:|
| exact | 10 Hz / 10 分 | 6,000 | 6,001 | 2,064,344 |
| one_second | 1 Hz / 2 時間 | 7,200 | 7,201 | 2,477,144 |
| ten_seconds | 0.1 Hz / 24 時間 | 8,640 | 8,641 | 2,972,504 |
| **合計** | | | **21,843** | **7,513,992（7.17 MiB）** |

`MeterHistoryEntry` は exact 5.1 の6役割分のclip countを持つ現行形で **344 B**。
16-slot ABIの将来余白は履歴へ先行確保せず、7.1.4等を有効にする際は改めて製品・容量契約を定める。
1 バイトの増加が 21,843 倍で効く。`meter_history_tests.rs`
`the_preallocated_history_cost_is_measured_not_assumed` がこの数字を固定する。

**engine 1 台は MeterHistory を 2 本持つ。**
`meter_session.rs:117`（`MeterSession::history`）と
`meter_delta_history.rs:99`（`DeltaHistoryState::history`、`Default` 経由で同じ既定 capacity）。
後者は `KirinHyphaEngine::new` が `MeterDeltaHistoryExchange::new` を呼ぶ時点で確保される
（`kirin_hypha_ffi/src/lib.rs:1008-1010`）。POST 結合が起きなくても確保は起きる。

### 17.2 B-967時点のRSS実測（`memory_contract_probe census`、24 インスタンス）

次表はentry 328 BだったB-967時点の実測であり、現行344 BのRSS実測へ流用しない。

| 条件 | 確保直後 | 全 tier を埋めたあと |
|---|---:|---:|
| 48 kHz / 2ch | **+0.29 MiB** | **+164.21 MiB** |
| 192 kHz / 2ch | +0.64 | +164.34 |
| 48 kHz / 6ch | +0.28 | +163.86 |

**(1) 確保だけでは resident にならない。** 24 インスタンス分の論理確保は
24 × 6.83 = 164.0 MiB だったが、確保直後の RSS 増分は 0.29 MiB である。§4 / §10 の
「使うまで resident にならない」が history にも当てはまる。

**(2) 埋め切ると論理確保とほぼ一致する。** 164.21 / 24 = 6.84 MiB。算術値 164.0 MiB との差は 0.2% 未満。
**ring は 1 ページも余らせずに使い切る。**

**(3) sample rate にもチャンネル数にも依存しない。** history の押下は観測（0.1 s）単位であり、
当時の`MeterHistoryEntry`は固定形（`clip_event_count: [u32; 2]`、range は集約済みスカラ）だった。
現行はexact 5.1の6役割分まで固定形で保持する。**これは7.1.4まで安いという意味ではない**（§17.4）。

### 17.3 製品としての量 — 現行算術で未計上の 344.0 MiB

engine 1 台 = 2 本 = 14.33 MiB。`MAX_CAPTURE_PAIRS = 12` → 24 インスタンスで
**344.0 MiB。384 MiB 予算の89.6%に相当する量が §3 の4領域モデルに入っていない。**

ただし §17.2 (1) のとおり、これは時間をかけて resident 化する。埋まる速さは tier ごとに違う:

| 経過 | 埋まる tier | ring 1 本あたり | 24 インスタンス × 2 本 |
|---|---|---:|---:|
| 10 分 | exact | 1.97 MiB | 94.5 MiB |
| 2 時間 | + one_second | 4.33 | 207.9 |
| 24 時間 | + ten_seconds | 7.17 | 344.0 |

（10 分 / 2 時間 / 24 時間の行は算術。24 時間の終点だけが §17.2 の実測である。）

**Record burst との違いはここである。** Record burst は Record 中だけ、
history は **Watch を開いているだけで、作業時間に比例して埋まる。**
2 時間のセッションで 198.2 MiB は、`known_pipeline_bytes` が数えている 349 MiB と同じ桁である。

`DeltaHistoryState` 側の ring は POST 結合が起きなければ押されないので、
実際の 24 インスタンスがこの 2 倍を同時に埋めるかは **未確認** [C]。
片側だけなら 24 時間で 172.0 MiB。

### 17.4 Nch 化したときの増分（仮定を明示した算術。設計の提案ではない）

現在historyは集約値を共有し、clip countだけをexact 5.1の6役割分保持する。
**D-6「集約を発明しない」により、6chを超えるhistoryをどう持つかは決まっていない。**
以下は「もしこう持つなら」という仮定に対する算術であり、候補の提示ではない。

| 仮定 | entry | ring 1 本 | 24 × 2 本 |
|---|---:|---:|---:|
| B-967（stereo形） | 328 B | 6.83 MiB | 328.0 MiB |
| 現状（clip countをexact 5.1化） | 344 B | 7.17 | 344.0 |
| `clip_event_count` を12ch化 | 368 B | 7.67 | 368.0 |
| 5 range すべてを 12ch 分持つ | 3,008 B | 62.66 | 3,007.7 |

`MeterHistoryRange` は `Option<f64>` × 3 = **48 B**（実測）。5 個で 240 B が
entry 344 B のうちを占める。12ch 分持てば 2,880 B になる。

**3 行目は 384 MiB 予算の 7.8 倍である。** D-14 の (a)(b)(c) を判断するとき、
history を Nch でどう持つかは Record burst と同じ桁の材料になる。

### 17.5 付随して確認できたこと — `SpectrumRuntime` の 6ch 確保が消えた

§11.1 では 6ch の `SpectrumRuntime` が +12.47 MiB を確保していた（投入は受理されていなかった。
§13 の「3 つ目の無言 clamp」）。B-965 で `set_enabled` が
「その layout で解析できる view が無いなら enable しない」を返すようになったため、
今回の 6ch 実測は **確保 +0.18 MiB / 投入後も +0.18 MiB** になった。
**無言 clamp を消したことが、確保量としても出ている。**

### 17.6 `MeterSession` は 6ch を拒否する

census に `MeterSession` 行を追加した。48 kHz / 6ch で **rejected**。
`StereoMeter::new` が mono / stereo 以外を拒否し（`stereo_meter.rs:108-113`）、
`MeterSession::new_in_epoch` がそれを伝播するためである。
FFI は `.ok()` で握って `meter_session = None` とし、
`kirin_hypha_poll_meter_session` は **false を返す**（`lib.rs:4795-4809`）。
値を捏造しないという意味では D-13 の C / G ではなく R（構築拒否）である。

**現時点でこの経路は利用者に届かない。** `isBusesLayoutSupported`
（`PluginProcessor.cpp:120-130`）が mono / stereo しか受理しないため、
surround が engine に到達するのは FFI を直接叩く経路だけである。
**したがって §17.6 は出荷済みの欠陥ではなく、P-3 / P-4 の前提条件である。**
Nch を bus として受理した時点で、Meter が黙って空になる状態は R-28 の
「利用者が明示意図した操作の失敗」に当たるので、拒否を UI へ出す設計が要る。

## 18. DRUM・PSR G1のTIME metadata再算定（2026-10-08）

G1は各指標の有効観測数とTIME segment／接続情報を内部historyへ保持する。旧10／100観測bucketの区切りと観測数は維持し、新TIME exportで欠測・gapを分ける。新たな全容量ringを重複確保しない。公開C ABIの旧layoutは維持する。

`MeterHistoryEntry`の実測サイズは360 B（旧344 Bから+16 B）、`MeterHistoryRange`は48 Bのまま。`the_preallocated_history_cost_is_measured_not_assumed`のサイズ・実capacityと独立した期待byte数を更新して検証する。capacityと対応チャンネルは変更しない。

| tier | 実capacity | G1の論理bytes |
| --- | ---: | ---: |
| exact | 6,001 | 2,160,360 |
| one_second | 7,201 | 2,592,360 |
| ten_seconds | 8,641 | 3,110,760 |
| 合計 | 21,843 | 7,863,480（7.499 MiB） |

1 historyの増分は349,488 B。engineあたり2本、24 instanceで377,447,040 B（359.962 MiB）、G1前の48 historyに対する増分は16,775,424 B（15.998 MiB）。これはlogical capacityの算術であり、RSSではない。raw64件、control／export vector、allocatorの付加分を含めず、384 MiBの4領域モデルへhistoryを含めた数字でもない。旧RSS実測を360 B形のPASSへ移さない。

新版exportの欠測境界で旧bucketを切り直さない。mixed bucketは保持済みexact factsからsegment別に再集約し、必要factsが残っていない場合は欠測とする。元のgapを保持喪失と混同しない。clipした範囲へfuture suffixのmean／maxを持ち込まず、有効件数を分母に使う。G1の回帰fixtureと容量再算定を合わせて受入する。
