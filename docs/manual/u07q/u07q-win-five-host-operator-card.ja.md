# Windows U07Q：5 DAW 回覧用（個別の実機合否とは別）

同一候補・同一DAW版・同一試行の資料だけを使う。このカードの初版基点は v33z42 `70376d723789f2cb6cba3de3e683484607e697c7`。当日の対象SHA・受領状況と7試行の控えは[別紙の実行表](u07q-win-v33z99-run-sheet.ja.md)で確認し、この初版SHAを新しい実体の証拠にしない。
操作は既存権限で現地担当が行う。通常製品、公開、保護、認定表は変更しない。
DAWの表示名は `PRE Kirin Hypha` / `POST Kirin Hypha`。A/Bは別のPREをその役として選ぶ。表示・配置・実ロードは別々に確かめる。

| DAW | 形式・通常の検索先（書き込み先ではない） | 画面の入口（言語・版で異なる） | 準備と控え | 既存Stageトークン |
|---|---|---|---|---|
| REAPER | VST3 `%ProgramFiles%\Common Files\VST3` | FX Chain → VST3 → PRE/POST | 専用ステレオAudioトラック。Audio Device・FX停止時処理・anticipative、マスター/子フォルダ経路を分ける | `REAPER` |
| Cubase | VST3 `%ProgramFiles%\Common Files\VST3` | Audio Inserts → VST3 → PRE/POST | 専用ステレオAudioトラック。Audio System、ASIO-Guard、同トラックの監視／先読み状態を記録 | `Cubase` |
| Sonar/Cakewalk | VST3 `%ProgramFiles%\Common Files\VST3` | Audio Track → FX Rack → PRE/POST | 専用ステレオAudioトラック。Audio/Driverの設定、エンジン作動とtransport停止、正確な実行名を別記 | `Sonar` |
| Studio Pro | VST3 `%ProgramFiles%\Common Files\VST3` | Effects/Inserts → PRE/POST | 専用ステレオAudioトラック。Audio Setup、Device BlockとDropout Protectionを分け、停止時処理を別に記録 | `StudioPro` |
| Pro Tools | AAX `%ProgramFiles%\Common Files\Avid\Audio\Plug-Ins` | ステレオAudio Track → Inserts → PRE/POST | Playback EngineとNative AAXロード、既承認のSDK/PACE/ライセンス、同一版のAAX本体を別受領 | **対象外**。4 VST3のStage/Collectを流用しない |

専用の空プロジェクト。外部・物理出力、マスター送り、分岐、録音、監視を切り離せることを現地で確認し、条件不明では発音させない。
無出力の同一経路で Source PRE → Passive A → 対象 → POST → Passive B。両方の対照、独立の静音、停止位置と時計、押下、実PRE、POST収録、解除後の静音と復帰は別の根拠。
設定buffer、実コールバック長、DAWが表示するサンプルレート、OS・DAW版、実ロードのPRE/POST/各bridgeパスとSHAを記録する。
AAXは既存の正規運用からのみ。同じ版名・未署名バイナリ・別PCの受領で補わない。この回覧は認証・署名・ライセンスを変更しない。

v33z42の書き手は、その検証ユーザーのDocumentsの `Kirin Hypha U07Q\<UUID>` に保存する。リダイレクト先は確認済みの実パスを使う。
原本5点は `evidence.json` / `A.f32` / `B.f32` / `M.f32` / `callbacks.csv`。VST3私的控えの行先は `<TrialDir>\<Stageトークン>\<TrialId>\evidence`。
Stageの `<TrialId>` は保管ラベルであり、プラグインの試行UUIDの代用ではない。Collectの提案は原本フォルダのUUIDとJSONを照合し、コピー5点はSHAを再照合。
受領できない／中断だけ／機材が合わない場合は理由と原本を保持し、別の準備済み作業へ。Collectは承認ではない。
Pro Toolsの別受領も各試行の同じ5点と原本UUIDを保ち、独立して監督が照らす。PowerShell Reviewは担当確定済み判定票と実体SHAのみを読み、登録案しか出さない。
