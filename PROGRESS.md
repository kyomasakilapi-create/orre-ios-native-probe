# Orre iPhone 移植の進捗

**現在の `main` は 0.1.2 / build 53（戦闘音の修正版）に対応。** 配布ソースは `c4f0497`。新規作業は `main` からブランチを切り、検証済みの変更を `main` に取り込んでから IPA を作る。 [ブランチ一覧](docs/build34-branches.md)

## build 53の戦闘音の修正

- 実機のbuild 52は戦闘中に合成がDMAより126ブロック少なく、技の直後に効果音ボイス0の区間があった。補充無音・目標割れ・BGM補充待ちは0。固定版では、4枚のPCMをAIが順に消費し、MusyXがCPU合成後のDSP完了を待って次の合成を始める。移植側では完了が通常の通知列に入り、描画待ちの音声専用経路はDMAだけを進めていた。ここではDSPが既に合成済みでも次のコールバックが保留され、次の巡回で未更新のPCMを読み直せた。
- 完了通知をゲスト所有スレッド上の音声専用経路に分け、DMA通知のコールバックが戻った直後に処理する。描画待ち中でも処理し、DVDなど他の通知は通常経路を使う。原作の声部数・合成周期・AIバッファーの順序は維持する。登録済み4枚の書込みを個別に照合し、未更新時だけ先頭約1msを直前の出力から無音へ、復帰時は無音から更新済みPCMへフェードする。初回3枚は原作の初期化済みバッファー。
- 起動報告の毎秒欄とタイムラインに合成不足・未更新の件数、DSP完了待ち、FIFO・DVD・ARAM・効果音読込などの処理、ゲストスレッドを加えた。効果音は要求、原作の確保結果とその理由、DSPへの実際の出現と終了を記録する。技ID・演出番号との対応には要求時刻前5秒の直近の技を使う。詳細は診断モードで件数を制限し、報告の書き出しは従来の書き込みキューから行う。
- PCM範囲内では固定の約−1dB。実際の範囲超過にだけ同じ5ms内の先読みと、左右共通で最大約3msの標本単位のゲイン変化を使う。ブロック直前に予見できないピークは上限を優先する。変換後の上限値と制限前後のRMS・ピークを報告する。ブロック内の跳びの発生源は実機の新しい診断行で確認する。
- 同じ処理を使う自作PCM検査で、描画待ち中のDSP通知、意図的な合成不足1回と未更新PCM1回のフェード、ループ・終端・横取り・補助バスの切り分け、通常レベルの固定ゲインと範囲超過時の滑らかな回復を確認した。次はbuild 52と同じ条件で実機の戦闘を通す。 [実機確認](cloud/実機再試験_日本語.md#build-53の戦闘音の実機確認)

- Macの先行検査はAudioQueueのイベント初期化で不足フィールドを検出した。既存の補充無音イベントも指定初期化にそろえた。 [先行Mac検査](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49490943839)

- `c4f0497` は無料Mac Actionsで原作552単位と固定Metalの厳格リンク未解決0件・その他エラー0件。合成DMA、PCMフェード、効果音と跳びの記録、固定余裕とリミッター、44.1/48kHzへの合成変換、描画の画素比較、無ディスク90秒、合成日本語、保存枠、未署名IPAの検査に合格した。同じソースをmainへ取り込んだ。
- 非公開のIPAを再取得し、版・CRC・未署名arm64・ソースと実行ファイルの照合値を確認した。4,790,828バイト、IPA SHA-256 `7b856058f0412e6dc728311a83098a7a133fb1da77946173a8ee6a582c2c32c2`。次は実機で技の発音、BGMの飛び、跳び、ゲーム時計とfpsを比較する。 [Mac検証と配布](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49491716045) [build 53修正版IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/bb822e75cabf482d226d1ba0fbd4f3af0e3e2a55/builds/expanded-retail/0.1.2-b53-c4f0497fc2e2-7b856058f041/OrreAssetFreeProbe-0.1.2-b53-unsigned.ipa)

## build 53の戦闘音の調査

- build 51の実行 `9A479F8F` では、戦闘中にPCMの跳び209回と制限478ブロックを記録した。跳びの大半は5msブロックの内部にあり、補充無音・目標割れ・BGM補充待ちは0。現行リミッターはブロック内で共通の一定ゲインを使うため、ブロック内の隣接標本の差は拡大しない。ブロックをまたぐゲイン変化は別に調べる。既存の実機報告から個々のボイスや補助バスの原因は特定できていない。
- 診断モードで、ボイスのドライ出力、補助バスの戻り、最終ミックス、制限後を比較する。半スケール以上の跳びを1秒最大3件検出し、前後各8標本とボイス情報を起動報告に残す。各ボイスに元のPCM形式、ARAM位置、音程、開始からの経過と終端までの見積もり、ループ・停止・再割当を記録する。戦闘の技IDは時刻で関連づけ、鳴き声は鳴き声要求と効果音開始IDの一致で識別する。制限前後のRMS・ピークと既存の出力変換後の上限値も確認できる。
- 直近16件を保持し、取りこぼした件数も表示する。標本とボイスの数値は端末の起動報告で確認する。出力は報告の書き込みキューへ渡す。ホストの合成データでループ・終端・ボイス再割当・補助バス、ブロックをまたぐ17標本を確認した。固定版への計測箇所の適用を確認済み。
- 次はbuild 51と同じ音量・戦闘で雑音が出たときの報告を取得し、最初に跳んだ段階と音源を確かめる。原因が確認できた経路を直し、リミッターの変更と変換後のクリップ検査を続ける。 [戦闘音の実機確認](cloud/実機再試験_日本語.md#build-53の戦闘音の実機確認)
- `b155fdb` を基準にした診断候補 `436ab3b` は、Macで原作552単位と固定Metalの厳格リンク未解決0件、跳びの合成試験、まとめ描きの画素比較、無ディスク90秒、合成日本語、保存枠、IPA検査に合格した。本人専用のリポジトリに保存し、再取得して版・未署名arm64・ZIP CRC・ソースと実行ファイルの照合値を確認した。4,786,546バイト、IPA SHA-256 `ed32194998f98179629e73addb6a6cd5e67f4ebc1e3ff599af2b1123a3bb30a9`。診断候補のコードは作業ブランチ `codex/xd-build53-battle-audio` にある。 [Mac検証と非公開配布](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49475567165) [本人専用のbuild 53診断IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/8ad58e9a3705c75df511f96d6b4b50d0750cc1df/builds/expanded-retail/0.1.2-b53-436ab3bebcd4-ed32194998f9/OrreAssetFreeProbe-0.1.2-b53-unsigned.ipa)

## build 52の作業記録

- build 51の実機では638秒で目標割れ5回、無音補充0、巻戻し0。2→1倍への自動調整を確認。フィールドはGXバッチ/primitiveがほぼ1、FIFOが570〜700ms/秒。
- 固定GXでは、使われないテクスチャ設定や行列への書込みにもバッチ境界があった。使用中のテクスチャ、明示的な頂点行列、照明、効果の書込みや依存するGX状態は境界を保つ。同じFIFO内で既に末尾まで通知を保留する同期トークンでは、途中の強制フラッシュを省く。アリーナ内の同一状態・同一頂点形式の連続描画は、同じ頂点バッファーへのインデックスを発行順の1本に詰める。深度処理に個別順序が要る描画は従来経路を使う。
- キャッシュから再生したプリミティブも数え、GXバッチ・バックエンド呼出とMetal発行を分ける。地点141付近と戦闘の30秒の前後比較を記録する。実機で何が主因か、FIFO 350ms/秒以下と2倍30fpsが達成できるかは測定待ち。軽量化オフに戻せる。
- 「おすすめ設定に戻す」で保存済みの倍率・異方性・MSAA・軽量化・自動調整を更新する。1倍/2倍 × MSAAなし/2xの4通りの比較表は、異方性4x・軽量化オンの計測を貼り合わせて起動報告へ自動で付ける。倍率を下げてから戻す二方向を合成試験で確認する。
- 従来のストリーム差は「ストリーム消費」と表示し、BGMの遅れは補充期限超過で確認する。31950〜31975 f/sのDMAだけを原因と見なすと、32kHzとの差を埋めるには+782〜+1565ppmの伸長が必要で、観測した−1500ppmとは向きが逆。現行の補正は待機が厚い／未変換PCMがたまる方向で負に動く。補正上限と実際のキュー不足を同じ行に出す。build 51の実機結果では上限張り付き中に明確な枯渇は確認されなかったため、上限は維持。 [実機試験手順](cloud/実機再試験_日本語.md#build-52の実機試験)
- 2026-12-14、`b377e88` は共通検査、固定ソースへの差分適用、GX・FIFO・テクスチャと合成検査コードの構文検査を通過。標準無料Mac Actionsで厳格リンク・合成画素比較・iPhone用IPAを検証する。次はMac検証の結果を確認し、通過したソースをmainへ取り込んで非公開配布を行う。 [macOS 26の検証](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49350926854) [macOS 15の検証](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49352011292)
- 初回のMac画素比較で、原作が主に使うFIFO命令0x40がAPI側の検証付きキャッシュを通らず、毎回解析していることを確認した。軽量化オンではFIFOからも同じキャッシュを使う。オフでは既存のAPI経路で蓄積した2範囲を個別発行し、オンでは同じリストを原作と同じFIFO経路で1回に結合する合成試験にした。実機での寄与率は次の30秒比較で確認する。
- 修正版 `532682e` はFIFOリストと参照する頂点データを再利用のたびに照合し、ローカルで固定ソースへの差分適用とC++構文検査を通過した。macOS 26・15は各2回とも、GitHubのARM64ランナー容量不足で実行前に終了した。build 52の変更は `codex/xd-build52-batching` に保存。次は修正版のMac検証から再開する。合成画素比較とiPhone用IPA検査に合格後、mainに取り込んで非公開配布する。 [修正版のmacOS 26](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49356653938) [修正版のmacOS 15](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49357850989)
- 2026-12-15、macOS 26の再試行で発行数2→1を確認したが、アリーナの絶対インデックスを使う試行は画素比較に不合格。結合対象の頂点と相対インデックスを通常のバッチ用バッファーに詰める方式へ切り替えた。未使用のテクスチャ設定を挟む同じFIFO命令を、オン・オフの両方で実行して画素と発行数を比較する。

- `b155fdb` は無料Mac Actionsで原作552単位と固定Metalの厳格リンク未解決0件、まとめ描きの合成画素一致とMetal発行2回→1回、無ディスク90秒、合成日本語と保存枠、IPA検査に合格した。検証済みの同じコミットをmainに取り込んだ。 [作業ブランチのMac検証](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49473165054)
- mainの再検査に合格し、未署名IPAを本人専用リポジトリへ保存した。再取得して版・未署名arm64・ZIP CRC・ソースと実行ファイルの照合値を確認した。4,778,678バイト、IPA SHA-256 `6db97853d6a8b576bc5031f55f570d7ea3d14153153dca1ad88df9e19bea2364`。次は地点141付近と戦闘でまとめ描きの前後比較と表示を確認する。 [mainのMac検証と配布](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49474905666) [本人専用のbuild 52 IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/8b7def8c35a4e0ead322065ef26abdad5284bd77/builds/expanded-retail/0.1.2-b52-b155fdb66653-6db97853d6a8/OrreAssetFreeProbe-0.1.2-b52-unsigned.ipa)

## build 51の作業記録

- build 50の実機で、枠読込6.8秒・全一致、タイトル絵21枚、日本語のトレーナー名を確認した。最高画質では21〜26fps。2倍の試行はほぼ30fpsでも目標割れが約40回/秒増えた。画質試作前のbuild 48でも同じ傾向を確認した。
- 音の切り分け。目標深さをちょうど1個割った回数は20msごとの正常な返却でも増える。MusyXの従来のストリーム差は補充前の消費位置で、原作は各チャンネルが半分を消費してから両chを更新する。実機の最大57,400標本はADPCMの半分32,768バイトに相当する57,344標本に近い。従来値と、実際に半分を超えて両chの準備を待った時間を分けた。起動報告の「音声原因」にDMA供給率・iOS返却・変換比・補正ppm・無音補充・転送待ちを並べる。現時点の材料で聞こえたノイズの発生段階は未特定。
- iOSではPCMの転送キュー、変換とAudioQueueへの供給を高優先度のスレッドに移した。ゲームから渡すPCMはコピーし、従来のキュー容量の範囲で目標より2バッファー分（約40ms）多い実PCMを用意して開始する。出力深さとPCMの滞留を見て±1,500ppmで調整する。完全に枯渇したときだけ短いフェードをかけて無音へつなぎ、古いPCMは再生しない。原作のMusyX、DVD/ARAM補充通知、DMA割り込みはゲスト所有スレッドに残した。合成そのものを独立させるにはゲスト音声状態の所有権の分離が必要。
- 画質の未設定時は2倍・異方性4x・MSAAなし・軽量化オン・自動調整オン。28.5fps未満が3区間続いたら1段下げ、安定した期間が30区間を超えたら指定値まで段階的に戻す。EFBの切替は表示用コピーの境界で行う。30秒比較中は倍率を固定する。組み合わせ表の未測定欄は実機で各構成を計測すると埋まる。
- build 50の範囲結合とキャッシュを活かし、同じXF書込命令内の再設定を1回のバッチ区切りにまとめた。軽量化オンではXFB読出しをMetalに予約して次のVIで確認する。GPUが遅れた場合は同期経路へ復帰する。描画の分割をXF・BP・深度追加・範囲単位で分ける。実機で4.3万回/秒の主因とFIFO 350ms/秒以下を確認する。 [build 51の試験手順](cloud/実機再試験_日本語.md#build-51の実機試験)
- 2026-12-14、`73c11b6` は無料Mac Actionsで原作552単位と固定Metalの厳格リンク未解決0件、その他のエラー0件。合成PCMの5分相当の補正、スレッドへの受け渡し、非同期XFBの画素一致、EFB倍率の切替、無ディスク90秒、合成日本語、保存枠、iPhone用IPA検査に合格してmainに取り込んだ。 [作業ブランチの検証](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49262400634)
- mainで再検査を通過し、未署名IPAを非公開リポジトリへ保存した。再取得でZIP CRC、版、未署名arm64、ソースコミットと実行ファイルの照合値を確認。4,773,623バイト、IPA SHA-256 `9ed1d3e0178374e03817a3f29ef654ddea1421f1d97ac577b08eb1dec4f7ac1e`。次は片方の音声経路で既定画質を5分、最高画質を60秒測り、目標割れ・補充期限・体感とFIFO時間を確認する。 [mainの検証と配布](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49264567281) [本人専用のbuild 51 IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/a3b4875ea76b766c2963997d1efa7791dc5950f9/builds/expanded-retail/0.1.2-b51-73c11b625927-9ed1d3e01783/OrreAssetFreeProbe-0.1.2-b51-unsigned.ipa)

## build 50の作業記録（build 49の3.4追補）

- 配布済みのbuild 49を元に作業した。build 48のフィールドはFIFO再生400〜670ms/秒、タイトルは80〜120ms/秒。以前の約4.3万回/秒はMetalへの描画発行数。GXの1バッチから複数の描画範囲が発行されるほか、早期深度判定の互換処理では追加の描画がありうる。実機でどの内訳が多いかは未確認。
- 30秒の計測に、GXバッチとMetal描画、GXの状態変更・分割、Metalパイプラインの結合、シェーダーとパイプラインの新規作成、テクスチャの変換・再利用、EFBコピー、頂点処理、原作フレームあたり上位5項目を追加した。同じ状態で連続した小さなストリーム描画の頂点・索引も比較する。この一致だけでは絵の重複とは判断できない。測定中は診断用の同期画素読出しを一時停止する。
- 軽量化スイッチは既定オフ。同じVAOと基準頂点で連続する完全なプリミティブの描画範囲を結合し、コピー専用のクリア設定でバッチを分割しない。頂点レイアウトとMetalパイプラインの直近参照、テクスチャの検証済み寸法に対応するバイト数、FIFO受け渡し用の領域を再利用する。テクスチャと頂点データの検証は従来どおり行う。
- 同じEFB世代・座標・寸法の内容が同じXFB割当に残っているときは、EFB→XFBのブリットを省略できる。VIへの提示、クリア、EFB→テクスチャの書き戻しは従来どおり。合成検査ではコピーを省略しても画素が一致すること、クリア後にコピーが必要になること、オフへ戻すと従来経路に戻ることを確かめる。
- GPをゲームCPUと別のスレッドに移すには、GX状態の所有権に加え、ゲストの頂点・テクスチャの読出し、EFBの書き戻し、GX完了割り込み、待機中の音声DMAの順序を扱う必要がある。今回は既存のMetal／シェーダーの並行経路を使い、GPの移設は保留。地点141付近で目標の250ms/秒に届くか、描画発行数の主因、実機の画素と発熱は30秒の前後比較で確認する。 [実機手順](cloud/実機再試験_日本語.md#build-50の実機試験)
- 作業ブランチの無料Mac Actionsで、原作552単位と固定Metalの厳格リンク未解決0件、合成画素・コピーの省略と復帰、無ディスク90秒、合成日本語と保存枠、iPhone用未署名IPAの検査に合格した。描画負荷4秒と停止14秒を挟む合成試験では、音声DMAを毎秒200回維持した。 [作業ブランチのMac検証](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49249583104)
- `a8c3167` をmainに取り込み、再検査を通過した未署名IPAを非公開リポジトリに保存した。配布先から再取得して、版、未署名arm64、ZIPのCRC、ソースコミットと実行ファイルの照合値を確認した。4,767,038バイト、IPA SHA-256 `df23e99b3099c8b41d9e95551362ef63db11c8de61cf61b54641081a39beca45`。次はiPhoneで地点141付近・戦闘を各30秒測り、タイトルを含む3場面の見た目を比較する。 [mainのMac検証と配布](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49251774952) [本人専用のbuild 50 IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/e73aa3826f73649a0a5fc2600641c70cf399dc4c/builds/expanded-retail/0.1.2-b50-a8c31674e9fd-df23e99b3099/OrreAssetFreeProbe-0.1.2-b50-unsigned.ipa)

## build 49の作業記録

- build 48の実機はタイトルの2行ラベルがともに開始Y274、画像14/21、保存枠3回全一致、日本語の英語戻し・制御不一致0。VR対戦13の勝敗画面では従来のローマ字表記を確認した。
- 制御23/25/26のポインターと59のキーを、元バンク・Hero名欄・解決候補の組と照合する。勝敗文と開始側それぞれで、グリフ発行の完了時に入力・候補・描画のゲストアドレスと、文字範囲内の先頭最大16バイトを端末の報告へ出す。対象キー1991で日本版候補がローマ字しかない場合、カナ表記を端末で生成する。素材本文はリポジトリに保存しない。
- ロゴ時間は原作スレッドの時間待ちに加え、THP再生終了待ちを通る。画面を隠す自動読込中だけ起動用2本の動画・警告の待ち・タイトルの演出待ちを短縮する。カード確認・保存地点での照合は通常経路で行う。段階開始時の加速状態・理由・段階別の倍率を長時間の報告にも保持する。固定版タイトル遷移の合成試験を通過。
- 寸法差のある絵は図形と組、互換性を確認したGSW全体、実行版の寸法へ拡縮の順に試す。拡縮はGXの画像配置で行い、CMPRは4×4ブロック単位。IDごとに方法、または形式・画像領域の拒否理由を記録する。自作の寸法不一致・領域外の合成入力で確認した。
- 画質試作は既定1倍・原作のテクスチャ設定・MSAAなし。起動時のEFB再構成、原作のミップ条件に沿う異方性、端末が対応するMSAAを接続した。試作の組み合わせと場面ごとの30秒負荷、実表示寸法、見た目の異常、温度状態を報告へ記録する。実機で30fpsを維持する組み合わせは測定待ち。
- Macの先行検証 `6aca099` は名前・読込・タイトル絵を含む原作552単位の厳格リンク未解決0件、無ディスク90秒、合成日本語と保存枠、IPA検査に合格した。 [先行Mac検証](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49241427143)
- 画質試作を含む `067941a` は、原作552単位と固定Metalの厳格リンク未解決0件・その他のエラー0件、Macの描画倍率と異方性の切替・既定値への復元、無ディスク90秒、合成日本語、保存枠、起動報告とIPA検査に合格し、mainに取り込んだ。 [Mac検証](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49242356222)
- mainから未署名IPAを本人専用の非公開リポジトリへ保存した。4,763,997バイト、SHA-256 `512967102656b7a9ba1826e9628314c67df6c7e93a0fc1627c2fc6261da157ff`。取得し直してCRC・版・バンドル・ソースコミット・実行ファイルの照合値を確認した。 [本人専用のbuild 49 IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/42bc8f189a843051c75c602066a2c95e7fae5732/builds/expanded-retail/0.1.2-b49-067941a97d21-512967102656/OrreAssetFreeProbe-0.1.2-b49-unsigned.ipa) [mainのMac検証と配布](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49244505851)
- 次にやること。build 49を実機で試し、VR戦の勝利メッセージの日本語表記、保存枠の全一致と約10秒の目標、タイトル絵7枚の採用方式、フィールド・戦闘で30fpsを維持できる画質設定を確認する。 [build 49の実機手順](cloud/実機再試験_日本語.md#build-49の実機試験)

## build 48の作業記録

- build 47の実機では正式文119 ID・英語0・制御不一致0・該当なし2、保存枠の読込は3回ともすべて一致。
- タイトルの `00004449` と `0000444A` は `window.cpp` が各メニュー項目のYを別々のスプライトへ設定し、`winSpriteDraw` がそれぞれを文字枠上端として渡していた。build 47の開始Y 274/286から、共通の中央寄せ余白2pxを引くと入力枠Yは272/284。タイトルの同じ高さの2ボタンだけ、最初のボタンの現在の枠上端を正式文の描画時だけ共用する。報告にはBIOSのY、アニメーション後のY、共通枠上端を出す。枠高43pxで1行は上下12.5px、2行は上下2pxとする合成試験が通過した。実機でBIOSとアニメーションそれぞれの寄与を確認する。
- 戦闘文の直接差し込みはHeroの名前ポインターを使う。一方、制御 `59` の `msgctrlNpc` は `fightTrainerSetNameHearFlag` が設定したキーから `msgFindB` で名前を引く。後者にも、照合したDECK/DTNR行の名前を渡すようにした。日本版で同じ表記の候補は変更として数えず、元の出所以外では同じキーで一意の共有バンク候補を使う。描画時の経路・制御・対戦・行・キーを1戦闘につき1行記録する。固定ソースへの適用とCのコンパイルを確認した。自前パックの名前は従来の検索へ戻す。直接参照とキー参照を同じ行から解決し、同じ対戦に入り直したときに再記録する合成確認も通過した。対象行の日本語表記は実機で確認する。
- build 47はOSスケジューラーに実行可能スレッドがないときだけ次の期限へ進めていた。実行可能な原作スレッドがポーリングを続ける間、OSGetTime・VI・AI/DSP・OSアラームの期限を刻むゲスト時計は通常速だった。目隠し中はこの時計を6倍で進め、待機中は次の期限へ進める。受け渡し・手動切替後は時刻を飛ばさず通常速へ戻す。段階ごとに倍率、VI回数、待機から期限へ進めた回数を出す。実行可能な原作を模した合成時計は6倍と通常速への連続切替を確認済み。起動から操作可能までの時間は実機で測る。
- タイトル `1FE03000` は内部IDを先に照合する。同じID・形式・寸法では個別の画像領域を検査し、日本版の画像をコピーする。寸法が違う場合は同じ番号の塗り図形との組を優先し、収まらなければ、同じタイトル進行・ラベル・アクションを保てる日本版GSW全体が既存の読込領域に収まる場合に丸ごと使う。どちらも成立しないときは内部IDと理由を報告する。合成試験で別の画像オフセット、寸法の異なる絵・図形の組、GSW全体の採用、進行条件に差がある場合の拒否を確認した。
- Macの先行検査は30・60・120fpsの再走査・早送りを通過した。固定ソース変換を登録するPythonの構文エラーで中断したため修正し、再検査する。 [先行Mac検査](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49228287145)
- 次のMac検査では、ボタン配置の計算をアプリ用の日本語計測ファイルへ置いたため、単独Metalの厳格リンクで参照が未解決になった。原作コードと合成試験が直接共有する小さなヘッダーへ移し、固定フロントエンドと合成試験を再確認した。 [単独Metalの検査](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49228730103)
- `c192f88` は、Macで原作552単位と固定Metalの厳格リンクが未解決0件・その他のエラー0件。無ディスク90秒、30・60・120fpsの再走査、合成日本語と保存枠、起動報告74項目、iPhone用未署名IPAの生成と検査に合格し、mainへ取り込んだ。 [Mac検証](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49229907226)
- mainから未署名IPAを非公開リポジトリへ保存した。4,752,170バイト、SHA-256 `40ff4b18b7327281d7a1abccad8e80ce10e57c6bf5fd0c62d195884755d133f1`。取得し直したIPAのCRC・ビルド番号・バンドル・ソースコミット・実行ファイルの照合値を確認した。 [本人専用のbuild 48 IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/63b56d19cd62db333556454bfe866bdf91b10d85/builds/expanded-retail/0.1.2-b48-c192f88d61f9-40ff4b18b732/OrreAssetFreeProbe-0.1.2-b48-unsigned.ipa) [mainのMac検証と配布](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49231565262)
- 実機ではタイトルの2行ラベルと日本版ロゴ、戦闘文のトレーナー名、保存枠の照合と操作可能まで約10秒・ロゴからタイトルまで各4倍以上を確認する。次のコロシアム作業は `codex/gc6e01-after-build47` のタイトル表示（G1）から再開する。 [build 48の実機手順](cloud/実機再試験_日本語.md#build-48の実機試験)

## build 47の作業記録

- 実機の基準は build 46。枠1・地点139で照合はすべて一致。操作可能まで24.039秒、うちロゴ・警告13.903秒とカード5.025秒。別の回は81.680秒、うちカード58.826秒。
- 保存枠を隠して読み込む間だけ、原作スレッドが待機に入ったときに次のゲスト期限へ進める。VI・AI/DSP・カードのイベントとタイトル演出の更新を通常の順序で処理する。ホストの描画バッチ・画面向けEFBコピー・VI提示・PCM投入を止める。描画の状態やテクスチャコピーは維持する。枠の受け渡し、手動操作、失敗時に通常速度へ切り替え、次のPCMから音声キューを作る。
- 操作可能までの区間別時間、原作時間と実時間の倍率、カードの同じ段階で5秒進展がない場合の待ち先と押下回数を記録する。カード入力の受付判定・750msの再試行・15秒の手動切替は継続する。
- 合成のタイトル・カード入力試験は通過。最初のMac検証では単独Metalターゲットの厳格リンクで失敗したため、再生抑制の状態を原作セッションから明示的に登録する方式へ変更。Macで30・60・120fpsの待機中にゲスト時刻だけが進み、VI提示の停止と再開を確認する検査を追加。操作可能まで約10秒の目標は実機で測定する。
- タイトルの `winSpriteDraw → GSmsgPrintRect → _msgMainSub` にID・スプライト・枠と行高・開始Yの記録を追加。正式文の複数行は、改行のたびに収まる行送りと描画Yを設定し、日本版の字幅で行ごとに中央揃えする。実機のタイトル画面で、ボタン名ごとのIDと配置を照合する。
- タイトル画像は図形のテクスチャ参照と配置を照合して、番号が違う場合にも一意のペアを差し替える。描画サイズ・縦横比が同じで対応形式なら実行版のテクスチャ寸法へ変換する。英日両方の内部ID・形式・寸法・参照図形と、英語画像が残った理由を報告に加えた。合成試験で内部ID変更、等比拡縮、配置が異なるペアの拒否を確認済み。
- バーチャルトレーナーの戦闘文の経路は、`fightTrainerGetNamePtr` がHeroの名前欄を返し、戦闘の差し込み0x23/0x25へ渡す。現在登録中のDECK/DTNRを初期化時と差し込み時に確認し、同じ行の種別・モデル・英版キーが合えば、名前欄に収まる日本版の名前を返す。プレイヤーの名前はHeroの欄を使う。対戦番号・行・キー、名前表の出所と切替結果を記録する。実機の対象行・名前は次回確認する。
- `00004F6D/f0` は原作の `fightMenuWazaOutMsg` が技タイプの文字を差し込み0Dに入れて開く。このキーで0Dが1個だけ増え、ほかの制御が一致し、技タイプの差し込みが準備済みの場合に限り許可する。正式文の照会回数と項目ID数を出所別に併記した。
- Macで厳格リンク・無ディスク90秒・合成日本語・保存枠が通過した後、iPhoneアプリ生成で正式文のID集計の変数を範囲外から参照していることを検出し、修正した。再検証の対象には、名前バンクが後から開いた場合の再照合、図形から用途を確定できる絵だけの差し替えも含む。 [修正前のMac結果](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49127082887)
- `83d9cd8` はMacのiPhone SDK 26.5で552単位、厳格リンクの未解決0件、無ディスク90秒、合成日本語、合成保存枠、起動報告74項目、iPhone向け未署名IPAの生成・検査を通過。mainへ取り込んだ。 [Mac検証](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49128523458)
- mainの同じソースから未署名IPAを非公開リポジトリへ保存した。4,750,020バイト、SHA-256 `a49f0e40b824c6ccb7ff16db1abe4e5987ee9643bc54cc1d04cab9754b045983`。保存後のIPAを再取得し、CRC、版、バンドル、ソースコミットと実行ファイルの照合値を確認した。 [本人専用のbuild 47 IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/ee5d7a14efba6f5a264b774015fe78e98c4a9967/builds/expanded-retail/0.1.2-b47-83d9cd8113d3-a49f0e40b824/OrreAssetFreeProbe-0.1.2-b47-unsigned.ipa) [mainのMac検査と配布](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49129944574)
- iPhoneでは読込時間と保存枠の一致、タイトルのラベル・ロゴ、バーチャルトレーナー名を確認する。 [build 47の実機手順](cloud/実機再試験_日本語.md#build-47の実機試験)
- 次の再開位置。コロシアムのG1は別ブランチ `codex/gc6e01-after-build47` で、固定1,633単位の起動入口・REL入口は未解決0件、タイトル描画を含む範囲は63件、起動セッション全体は1,846件。統合ブランチでもXDの無ディスク90秒・日本語・保存枠は合格した。次はG1の63件を型照合し、起動選択を製品向けセッションへ接続する。 [GC6E01のMac検査](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49129793941) [統合ブランチのXD再検査](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49129616553)

## コロシアム G1の準備（build 47の配布と別ブランチ）

- 作業ブランチ `codex/gc6e01-after-build47`。build 47のXDと `codex/gc6e01-retail-entry` の検証済み基盤を合わせた。実行用のGC6E01 disc 0 rev 0と素材用のGC6J01を別で管理する。原作の選択と固定ディスクの照合は、既存の選択画面を使う。
- 既存のMac検査 `80cffa7` はGC6E01の1,633単位、原作入口・入口＋RELで未解決0件、起動セッション＋RELで1,846件、全体1,911件。 `OSSetErrorHandler` はGC6E01の呼出規約で解決済み。起動セッションの残件はOS 14、GX/GD/VI 7、DVD/CARD 25、AI/AR/DSP 6、PAD/SI/EXI 0、行列・ベクトル52、その他1,742。 [既存のMac検査](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47473638974)
- MEM1、関数登録、DVD、VI、ゲストスレッドとFIFOを共有。XDの保存枠、音声、文字、フレーム計測のフックの適用先はXDのみにした。GC6E01は固定版のRELアドレス変換・例外登録・描画完了を使う。共通の固定MetalへのパッチはXD・GC6E01ともに固定ハッシュの作業用コピーで適用を確認した。
- 共有ランタイムで両作品の例外登録を扱えるよう、固定版GC6E01の登録呼び出しを型照合したうえで専用入口へ向ける。登録ごとの呼出規約を保存し、XDの引数固定とGC6E01の可変引数の双方を同じ合成セッションで検査した。最初の統合Mac検査で検出した振動試験の入力API差も修正した。 [初回統合検査](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49128747821)
- G1用の厳格リンク観測として、固定版のタイトル描画 `fn_80020618` とタイトルメニュー `titleMenuMain` を起動・RELと合わせた検査を追加。固定版の静的オブジェクトで両関数の定義を照合した。G1の実機到達時刻は、原作がその画面を実際に提示した時点で記録する。
- 統合後の `f666aca` をiPhone SDK 26.5で再検査。固定版1,633単位で、起動入口0件、入口＋REL 0件、タイトル描画・メニューを含むG1の検査63件、起動セッション＋REL 1,846件、全体1,911件。全範囲で重複0件。合成ディスクで黒表示からのXFB切替・VI通知・終了処理も通過。 [GC6E01のMac検査](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49129793941)
- `dc01a0b` のMacログでG1の63件を分類した。関数内宣言の別名40件、行列・ベクトル16件、移植側フック7件。行列・ベクトルは共有のビッグエンディアン橋渡しから、GC6E01の宣言と一致する16個を照合する。フックはフレーム処理、協調スレッド、文章制御、効果音の選択、主人公の名前入力を分けて調べる。 [G1のシンボル一覧を出したMac検査](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49130662433)
- 統合と例外登録調整後のXDは、厳格リンク・無ディスク90秒・保存枠・合成日本語・IPAの生成を再検査して合格した。 [XDのMac回帰](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49129616553)
- 次の再開位置。G1の63件を、追加したMacログの関数名で分類し、固定版と型が一致する提供元から接続する。起動に必要な範囲を閉じてから `startRetail` のGC6E01分岐を製品向け起動セッションへつなぐ。G1では原作タイトルが実際に提示された時刻を作品ID付きで報告する。G2（最初の操作）、G3（最初の戦闘）、G4（通常SAVE・再起動後の読込）はその後に確認する。GC6J01からの日本語差し替えは、英語版の起動を確認してから接続する。

## 2026年12月1日（日本時間）

- コミット `985f4aa070a81b709cc9aadf58087cf9bcfb0163`
- 未解決件数 **335件**。原作552単位と固定 Metal を含む全体厳格リンク。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46603621916)
- 分類別内訳は戦闘拡張108、行列・ベクトル39、通信対戦34、OS・CPU・キャッシュ29、描画・映像・描画計測27、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、入力・シリアル14、原作C++・ランタイムABI 14、リソース・文字・モデル8、FIFO 1、DVD 0。
- **次にやること**。戦闘拡張108件の固定版提供元を特定し、iPhone arm64 で原作呼び出しのABIと照合して接続する。全体厳格リンクを再生成する。

## 2026年12月1日（日本時間） — TM・経験値の接続

- コミット `167fd6fdbfbf370bd87c97aff3b6612cacb944ea`
- 未解決件数 **326件**（335件から9件減）。原作552単位と固定 Metal で実測。TM・経験値8件、キャッシュ1件、描画互換2件、ポインターABI 1件が解決し、経験値パネルの開始・登録・表示3件が新たに現れた。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46608669149)
- 分類別内訳は戦闘拡張103、行列・ベクトル39、通信対戦34、OS・CPU・キャッシュ28、描画・映像・描画計測25、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、入力・シリアル14、原作C++・ランタイムABI 13、リソース・文字・モデル8、FIFO 1、DVD 0。
- **次にやること**。行列・ベクトル32件の候補 `0b230d153563ac501f27d10e8ca98a4cc078cbb7` を Mac で照合し、残件を再集計する。並行して、戦闘拡張の世代設定・技分類を固定版の実装に接続する。経験値パネルは原作のポケモン・リソース呼出しに加え、入力状態とフォントの提供元を接続する。 [検証中の Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46609975804)

## 2026年12月1日（日本時間） — 行列・ベクトルの接続

- コミット `0b230d153563ac501f27d10e8ca98a4cc078cbb7`
- 未解決件数 **294件**（326件から32件減）。原作552単位と固定 Metal で実測。新規の未解決シンボルとその他のリンクエラーはともに0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46609975804)
- 分類別内訳は戦闘拡張103、通信対戦34、OS・CPU・キャッシュ28、描画・映像・描画計測25、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、入力・シリアル14、原作C++・ランタイムABI 13、リソース・文字・モデル8、行列・ベクトル7、FIFO 1、DVD 0。
- **次にやること**。世代ルールと技分類14件の候補 `bf8a163b0060d22db43463ad18fde74f078faa79` を Mac で照合し、残件を再集計する。残る戦闘拡張は、原作の天候・特性・状態変更のコールバックを型照合して順次接続する。 [検証中の Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46610596381)

## 2026年12月1日（日本時間） — 世代ルールと技分類の接続

- コミット `bf8a163b0060d22db43463ad18fde74f078faa79`
- 未解決件数 **280件**（294件から14件減）。原作552単位と固定 Metal で実測。固定版の戦闘ルール14件を接続し、原作のコールバック4件の型も照合した。新規の未解決シンボルとその他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46610596381)
- 分類別内訳は戦闘拡張89、通信対戦34、OS・CPU・キャッシュ28、描画・映像・描画計測25、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、入力・シリアル14、原作C++・ランタイムABI 13、リソース・文字・モデル8、行列・ベクトル7、FIFO 1、DVD 0。
- **次にやること**。特性・天候・状態の7件を、原作コールバックの型を確認して接続する。

## 2026年12月1日（日本時間） — 特性・天候・状態の接続

- コミット `6d7def715a47abea85cea69c46e0e94f6d7499fb`
- 未解決件数 **273件**（280件から7件減）。原作552単位と固定 Metal で実測。特性、技のタイプ、天候、自己暗示、重さによる技威力の処理を接続した。新規の未解決シンボルとその他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46611056326)
- 分類別内訳は戦闘拡張82、通信対戦34、OS・CPU・キャッシュ28、描画・映像・描画計測25、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、入力・シリアル14、原作C++・ランタイムABI 13、リソース・文字・モデル8、行列・ベクトル7、FIFO 1、DVD 0。
- **次にやること**。四元数・レイヤーFIFO容量、キャッシュ・文字列互換、逆行列・回転軸の3候補の Mac 診断を結果ごとに記録する。戦闘の残件は原作ポインターとゲストアドレスが交差するコールバックの用途・型を照合して接続する。 [四元数とFIFO](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46611521732) [キャッシュと文字列](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46611790129) [逆行列と回転軸](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46612201045)

## 2026年12月1日（日本時間） — 四元数とレイヤーFIFO容量の接続

- コミット `5ad35789bb5fa18802ebf4bd0fd2b8bc11918d47`
- 未解決件数 **269件**（273件から4件減）。原作552単位と固定 Metal で実測。四元数3件とFIFO容量1件を接続し、診断JSONに分類別件数を追加した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46611521732)
- 分類別内訳は戦闘拡張82、通信対戦34、OS・CPU・キャッシュ28、描画・映像・描画計測25、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、入力・シリアル14、原作C++・ランタイムABI 13、リソース・文字・モデル8、行列・ベクトル4、FIFO 0、DVD 0、未分類0。
- **次にやること**。データキャッシュ処理と大文字・小文字を区別しない文字列比較を接続する。

## 2026年12月1日（日本時間） — キャッシュと文字列互換

- コミット `164035dd918e13ecf6aeb32480f50550e86e956d`
- 未解決件数 **264件**（269件から5件減）。原作552単位と固定 Metal で実測。キャッシュ4件と文字列比較1件を接続した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46611790129)
- 分類別内訳は戦闘拡張82、通信対戦34、描画・映像・描画計測25、OS・CPU・キャッシュ24、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、入力・シリアル14、原作C++・ランタイムABI 12、リソース・文字・モデル8、行列・ベクトル4、FIFO 0、DVD 0、未分類0。
- **次にやること**。逆行列の戻り値を破棄する呼出しと、回転軸を32ビットで渡す呼出しを型付きにする。

## 2026年12月1日（日本時間） — 逆行列と回転軸のABI

- コミット `a2e81d97a6ba2e1f88be7c94f942287f6e431c57`
- 未解決件数 **261件**（264件から3件減）。原作552単位と固定 Metal で実測。逆行列2件と回転軸1件を接続した。新規の未解決シンボルとその他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46612201045)
- 分類別内訳は戦闘拡張82、通信対戦34、描画・映像・描画計測25、OS・CPU・キャッシュ24、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、入力・シリアル14、原作C++・ランタイムABI 12、リソース・文字・モデル8、行列・ベクトル1、FIFO 0、DVD 0、未分類0。
- **次にやること**。透視投影と任意リソースのバンドル検索、凍結・特性・ダメージ処理を順次 Mac で照合する。新しい未解決参照があれば、実処理の提供元を確認する。 [カメラとバンドル](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46612768570) [戦闘の追加処理](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46613114784)

## 2026年12月1日（日本時間） — カメラ投影とバンドル検索

- コミット `b6e01e9dfa4ba94a42e52d0b39fe367499502e2f`
- 未解決件数 **257件**（261件から4件減）。原作552単位と固定 Metal で実測。原作カメラ3入口で投影範囲を保持するようにして透視投影1件を接続し、固定版のバンドル検索・一覧・読み取り3件を接続した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46612768570)
- 分類別内訳は戦闘拡張82、通信対戦34、描画・映像・描画計測25、OS・CPU・キャッシュ24、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、入力・シリアル14、原作C++・ランタイムABI 12、リソース・文字・モデル5、行列・ベクトル0、FIFO 0、DVD 0、未分類0。
- **次にやること**。凍結・特性・ダメージとアイテム処理5件を照合する。

## 2026年12月1日（日本時間） — 凍結・特性・ダメージの接続

- コミット `9c94ece34ddb84de7d17435078d9b9ee8d05bcb7`
- 未解決件数 **252件**（257件から5件減）。原作552単位と固定 Metal で実測。凍結解除、特性、ダメージ記録、きのみ、アイテム移動拒否の5件を接続した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46613114784)
- 分類別内訳は戦闘拡張77、通信対戦34、描画・映像・描画計測25、OS・CPU・キャッシュ24、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、入力・シリアル14、原作C++・ランタイムABI 12、リソース・文字・モデル5、行列・ベクトル0、FIFO 0、DVD 0、未分類0。
- **次にやること**。PPC同期とOSログの候補 `6776a744fa4a409dda636c3cc0cf57ff1e8cb223` の Mac 診断を確認する。戦闘拡張では `read_battler` が使う原作のポケモン参照・装備・ステータスのABIを照合し、戦闘の選択とダメージ計算に必要な実処理を接続する。 [同期とログ](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46613577484)

## 2026年12月1日（日本時間） — 同期命令とOSログ

- コミット `6776a744fa4a409dda636c3cc0cf57ff1e8cb223`
- 未解決件数 **250件**（252件から2件減）。原作552単位と固定 Metal で実測。PPCの同期要求をホストのメモリーバリアへ接続し、可変引数のOSログをApple arm64の呼出型で照合した。ログは既存の `colo_log` を通じて標準エラー出力へ送る。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46613577484)
- 分類別内訳は戦闘拡張77、通信対戦34、描画・映像・描画計測25、OS・CPU・キャッシュ22、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、入力・シリアル14、原作C++・ランタイムABI 12、リソース・文字・モデル5、FIFO 0、行列・ベクトル0、DVD 0、未分類0。
- **次にやること**。戦闘メンバー参照と装備・命中処理11件、命中率・タイプ判定2件、暦と再スケジュール各1件の Mac 診断を順に記録する。その後、戦闘スクリプトの書込みに使う低位ゲスト領域、戦闘乱数、原作の技・戦闘状態参照を接続する。 [装備と命中](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46614108197) [命中率とタイプ](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46614379836) [暦](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46614731736) [再スケジュール](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46615003834)

## 2026年12月1日（日本時間） — 戦闘メンバー・装備・命中条件

- コミット `ae987d2a1edbc4c405d2874226a92b506118c82b`
- 未解決件数 **239件**（250件から11件減）。原作552単位と固定 Metal で実測。戦闘メンバーとポケモンデータの相互参照を型照合し、連続技、装備、命中条件など11件を接続した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46614108197)
- 分類別内訳は戦闘拡張66、通信対戦34、描画・映像・描画計測25、OS・CPU・キャッシュ22、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、入力・シリアル14、原作C++・ランタイムABI 12、リソース・文字・モデル5、FIFO 0、行列・ベクトル0、DVD 0、未分類0。
- **次にやること**。命中率補正と戦闘中のタイプ選択を接続する。

## 2026年12月1日（日本時間） — 命中率とタイプ判定

- コミット `03a8364c6d0e8b24b605f97fcd004e68c6db971c`
- 未解決件数 **237件**（239件から2件減）。原作552単位と固定 Metal で実測。命中率補正とタイプの判定を接続した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46614379836)
- 分類別内訳は戦闘拡張64、通信対戦34、描画・映像・描画計測25、OS・CPU・キャッシュ22、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、入力・シリアル14、原作C++・ランタイムABI 12、リソース・文字・モデル5、FIFO 0、行列・ベクトル0、DVD 0、未分類0。
- **次にやること**。ローカル暦の40バイト出力を原作構造体につなぐ。

## 2026年12月1日（日本時間） — ローカル暦

- コミット `79107f6076877ef12f3d7eb8f0329388c401fe52`
- 未解決件数 **236件**（237件から1件減）。原作552単位と固定 Metal で実測。固定版と同じく本体のローカル時刻から暦を作り、原作構造体の各フィールドにビッグエンディアンで格納する。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46614731736)
- 分類別内訳は戦闘拡張64、通信対戦34、描画・映像・描画計測25、OS・CPU・キャッシュ21、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、入力・シリアル14、原作C++・ランタイムABI 12、リソース・文字・モデル5、FIFO 0、行列・ベクトル0、DVD 0、未分類0。
- **次にやること**。原作が再スケジュールを明示的に要求したとき、既存の協調スレッド切替を呼ぶ。

## 2026年12月1日（日本時間） — 協調再スケジュール

- コミット `ea4d3ad297ce07eceb57b0ddff5fdb30085c0f1e`
- 未解決件数 **235件**（236件から1件減）。原作552単位と固定 Metal で実測。割り込み中の切替を保留し、既存の安全な切替点へ接続した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46615003834)
- 分類別内訳は戦闘拡張64、通信対戦34、描画・映像・描画計測25、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、OS・CPU・キャッシュ20、入力・シリアル14、原作C++・ランタイムABI 12、リソース・文字・モデル5、FIFO 0、行列・ベクトル0、DVD 0、未分類0。
- 公開CIのIPA・バイナリー保存を止めた `4b29ecd` を反映し、Mac の合成データ、静的変換、協調スレッドの回帰検査と未署名アプリのビルドが成功した。公開保存は診断JSONのみ。 [Mac 回帰検査](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46615437753)
- **次にやること**。ヒープ診断 `2dec2de` と低位ゲスト領域・特性データ表 `eb86422` の実測件数を順に記録する。特性表の次はアイテム表の原作ABIとゲスト領域への書込みを確認し、戦闘スクリプトの確保、原作の戦闘対象選択と乱数へ進む。 [ヒープ診断](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46615819904) [特性データ表](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46616215398)

## 2026年12月1日（日本時間） — ヒープの確保失敗診断

- コミット `2dec2def4afcfb7db87d1d53ea88b137589e5805`
- 未解決件数 **234件**（235件から1件減）。原作552単位と固定 Metal で実測。確保失敗時に空きヒープを調べ、範囲外の参照で集計を打ち切る診断を接続した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46615819904)
- 分類別内訳は戦闘拡張64、通信対戦34、描画・映像・描画計測25、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、OS・CPU・キャッシュ19、入力・シリアル14、原作C++・ランタイムABI 12、リソース・文字・モデル5、FIFO 0、行列・ベクトル0、DVD 0、未分類0。
- **次にやること**。特性データ表に使う低位ゲストアドレスを、読み書き境界と再初期化を確認して接続する。

## 2026年12月1日（日本時間） — 低位ゲスト領域と特性データ表

- コミット `eb86422a23654aa9175ab49ebdbed132fabe0340`
- 未解決件数 **233件**（234件から1件減）。原作552単位と固定 Metal で実測。低位ゲスト領域にガードを置き、固定版の特性表を生成する。クラウドで範囲、過大確保の拒否、別のゲスト窓を開いた後の表の再確保を確認した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46616215398)
- 分類別内訳は戦闘拡張63、通信対戦34、描画・映像・描画計測25、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、OS・CPU・キャッシュ19、入力・シリアル14、原作C++・ランタイムABI 12、リソース・文字・モデル5、FIFO 0、行列・ベクトル0、DVD 0、未分類0。
- **次にやること**。アイテム表 `1443491`、技効果スクリプトの配置 `39185a0`、攻撃側の選択と技進行 `4aa3bb1` の Mac 診断結果を確認し、順に件数を記録する。その後、原作の戦闘乱数と通信対戦の乱数の入口を特定し、拡張戦闘スクリプトの実行を接続する。 [アイテム表](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46616586175) [技効果スクリプト](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46616928576)

## 2026年12月1日（日本時間） — アイテム表

- コミット `1443491e46d817bdd50b998a5b42ce4b894cee58`
- 未解決件数 **232件**（233件から1件減）。原作552単位と固定 Metal で実測。原作のアイテム行をひな形として使い、原作の検索と拡張行の生成が再入しないようにした。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46616586175)
- 分類別内訳は戦闘拡張62、通信対戦34、描画・映像・描画計測25、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、OS・CPU・キャッシュ19、入力・シリアル14、原作C++・ランタイムABI 12、リソース・文字・モデル5、FIFO 0、行列・ベクトル0、DVD 0、未分類0。
- **次にやること**。原作の技効果表を読み、拡張スクリプトをゲスト領域へ配置する。

## 2026年12月1日（日本時間） — アイテム表と技効果スクリプト

- コミット `39185a03f66c6d2aabc3c091fe89c1116023bf85`
- 未解決件数 **231件**（232件から1件減）。原作552単位と固定 Metal で実測。原作のひな形を参照するアイテム表と、技効果表・拡張スクリプトの配置を接続した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46616928576)
- 分類別内訳は戦闘拡張61、通信対戦34、描画・映像・描画計測25、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、OS・CPU・キャッシュ19、入力・シリアル14、原作C++・ランタイムABI 12、リソース・文字・モデル5、FIFO 0、行列・ベクトル0、DVD 0、未分類0。
- **次にやること**。原作が指定する攻撃側を取り出し、技開始・告知・進行・身代わりの連携を接続する。

## 2026年12月1日（日本時間） — 攻撃側の選択と技進行

- コミット `4aa3bb15a06d5968c0f431e23474fa3e1f12b19a`
- 未解決件数 **227件**（231件から4件減）。原作552単位と固定 Metal で実測。攻撃側を取得する原作呼出しの種別 `0x11` と、技開始・告知・進行・身代わりの関数を接続した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46617254485)
- 分類別内訳は戦闘拡張57、通信対戦34、描画・映像・描画計測25、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、OS・CPU・キャッシュ19、入力・シリアル14、原作C++・ランタイムABI 12、リソース・文字・モデル5、FIFO 0、行列・ベクトル0、DVD 0、未分類0。
- `2de1947` の Apple arm64 回帰で、低位ゲストページ・実スタック切替・可変引数26項目と協調OSスレッド62項目が成功した。公開保存された成果物は診断JSON1点。 [Mac 回帰検査](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46617651042)
- **次にやること**。技終了時の命中・装備処理 `fcb589a`、拘束・交代制限 `8b65ba8`、技吸収・ひるみ後の処理 `921260f` の Mac 診断結果を順に照合する。3候補はクラウドで型照合と合成実行を終え、`codex/xd-battle-host` に保存済み。次の実装は `colo_ws_extended` の原作コールバック。対象選択は種別 `0x11` に加えて `0x12` を使い、どちらも第2引数が0であることを確認した。戦闘乱数では生成済みの `HSD_Rand` の定義を確認した。固定版の対戦・協力プレイの乱数状態と選択順を含めて接続する。 [技終了時の処理](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46617926342) [拘束と交代](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46618651772) [技吸収とひるみ](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46618956186)

## 2026年12月1日（日本時間） — 技終了時の命中と装備処理

- コミット `fcb589ab50e7450d850588cfc6268130376153d5`
- 未解決件数 **225件**（227件から2件減）。原作552単位と固定 Metal で実測。技終了時の命中記録と装備の処理を接続した。最初のジョブはMacランナーを取得せずに終了し、同じコミットの再実行で確定した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46620717237)
- 分類別内訳は戦闘拡張55、通信対戦34、描画・映像・描画計測25、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、OS・CPU・キャッシュ19、入力・シリアル14、原作C++・ランタイムABI 12、リソース・文字・モデル5、FIFO 0、行列・ベクトル0、DVD 0、未分類0。
- **次にやること**。拘束と交代制限、技吸収とひるみ後の特性を接続する。

## 2026年12月1日（日本時間） — 拘束ターンのABI修正と再検証

- 修正コミット `999e7c9c107eedec0858b847e8233f9f3da2f5c9`、続く防御側接続 `58c49da1a7e08c70aec2d218d4484f3a049ab2f2`。両方とも `codex/xd-battle-host` に保存した。
- Macの修正前2候補は、`orre_rules_fightOutPokemonSetKaisuuJoutaiDataId` のABI照合で停止した。固定版から渡す条件IDは16ビット、ターン数は8ビット。橋渡しの宣言と定義の両方向をクラウドで照合し、拘束・交代・特性の合成実行も再確認した。 [修正前の拘束候補](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46618651772) [修正前の技吸収候補](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46618956186)
- 最新の実測は **227件**。分類別内訳は戦闘拡張57、通信対戦34、描画・映像・描画計測25、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、OS・CPU・キャッシュ19、入力・シリアル14、原作C++・ランタイムABI 12、リソース・文字・モデル5、FIFO 0、行列・ベクトル0、DVD 0、未分類0。 [全体厳格リンクの実測](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46617254485)
- **次にやること**。技終了処理 `fcb589a` と修正版 `999e7c9`、防御側接続 `58c49da` の Mac 実測を確認する。確定した改善を `main` に反映する。続いて、`colo_ws_extended` の原作コールバックを型照合する。対象選択の種別 `0x11` と `0x12` は現在の修正版で型と合成実行を確認済み。原作 `HSD_Rand` と、固定版の対戦・協力プレイが持つ乱数状態の入口を実処理につなぐ。 [技終了](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46617926342) [ABI修正版](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46619303623) [防御側接続](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46619487592)

## 2026年12月1日（日本時間） — 拘束ABI修正後の再生成

- コミット `999e7c9c107eedec0858b847e8233f9f3da2f5c9`
- 未解決件数 **221件**（225件から4件減、作業開始時の335件から114件減）。原作552単位と固定 Metal で実測。技終了、拘束・交代制限、技吸収・ひるみ後の各2件を接続し、拘束ターンのABI照合も通過した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46619303623)
- 分類別内訳は戦闘拡張51、通信対戦34、描画・映像・描画計測25、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、OS・CPU・キャッシュ19、入力・シリアル14、原作C++・ランタイムABI 12、リソース・文字・モデル5、FIFO 0、行列・ベクトル0、DVD 0、未分類0。
- **次にやること**。技終了のみの独立検証 `fcb589a` と、防御側の検索・急所後の特性 `58c49da` の Mac 診断結果を記録する。狭い整数引数の再発防止テストは `cd7d17f` に保存し、クラウドで型付き接続の13項目が合格した。続いて、`colo_ws_extended` に必要な原作コールバックのABIを照合し、原作 `HSD_Rand` と対戦・協力プレイの固定版乱数を接続する。 [技終了の独立検証](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46617926342) [防御側接続](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46619487592)

## 2026年12月1日（日本時間） — 防御側の検索と急所後の特性

- コミット `58c49da1a7e08c70aec2d218d4484f3a049ab2f2`
- 未解決件数 **220件**（221件から1件減、作業開始時の335件から115件減）。原作552単位と固定 Metal で実測。防御側を取得する種別 `0x12` を照合し、急所後の攻撃段階とスクリプトを接続した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46619487592)
- 分類別内訳は戦闘拡張50、通信対戦34、描画・映像・描画計測25、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、OS・CPU・キャッシュ19、入力・シリアル14、原作C++・ランタイムABI 12、リソース・文字・モデル5、FIFO 0、行列・ベクトル0、DVD 0、未分類0。
- **次にやること**。`colo_ws_extended` に必要な原作コールバックのABIと動的ゲストアドレスを照合する。対象選択 `0x11` と `0x12` は接続済み。戦闘乱数は原作の `HSD_Rand` と固定版の対戦・協力プレイの状態を接続する。一区切りごとに原作552単位と固定 Metal で全体厳格リンクを再実行する。全体厳格リンク0件と原作起動試験は未達。

## 2026年12月1日（日本時間） — 戦闘スクリプト参照とゲスト読み出し

- コミット `1fdcd18b185c64ec74fee45c48e7add748427eb8`
- 未解決件数 **213件**（220件から7件減、作業開始時の335件から122件減）。原作552単位と固定 Metal で実測。動的に確保したゲストメモリーから8・16ビット値を読み、戦闘スクリプトの特性、天候、技の選択、回復封じに関わる入口7件を接続した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46622407916)
- 分類別内訳は戦闘拡張43、通信対戦34、描画・映像・描画計測25、XD固有連携21、音声・ARAM/DSP 20、メモリーカード20、OS・CPU・キャッシュ19、入力・シリアル14、原作C++・ランタイムABI 12、リソース・文字・モデル5、FIFO 0、行列・ベクトル0、DVD 0、未分類0。
- **次にやること**。拡張戦闘命令と原作乱数 `908e379` の Mac 厳格リンクを確認する。続いてターン終了・状態異常・交代時の設置技を接続する。 [拡張戦闘命令の Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46623013327)

## 2026年12月1日（日本時間） — 拡張戦闘命令と戦闘乱数

- コミット `908e379633735dae92d293c52373e6a1822425b2`
- 未解決件数 **211件**（213件から2件減、作業開始時の335件から124件減）。原作552単位と固定 Metal で実測。拡張戦闘命令の入口と原作 `HSD_Rand` に対戦チーム作成時の乱数の入口を接続した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46623013327)
- 分類別内訳は戦闘拡張43、通信対戦33、描画・映像・描画計測25、音声・ARAM/DSP 20、メモリーカード20、XD固有連携20、OS・CPU・キャッシュ19、入力・シリアル14、原作C++・ランタイムABI 12、リソース・文字・モデル5、FIFO 0、行列・ベクトル0、DVD 0、未分類0。
- Mac の回帰検査は、協力・対戦・戦闘専用シード・原作の順と再初期化を通過した。クラウドの合成試験で、回復封じを実行し、適用前後で技と回復のスクリプトが切り替わることを確認した。通信のセッション状態を管理する固定版の対戦・協力モジュールの接続は残る。
- **次にやること**。ターン終了・状態異常・設置技の接続 `0d8c492` の Mac 診断を記録する。続いて、所属側と相方を指定する原作の対象検索を接続し、ゲスト窓の再作成時に一時ポインターを再確保できる状態で、技のダメージ判定も再検証する。 [ターン終了の Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46623510399)

## 2026年12月1日（日本時間） — ターン終了・状態異常・設置技

- コミット `0d8c492cfd529b748360b2929063ed5703b93d0a`
- 未解決件数 **197件**（211件から14件減）。原作552単位と固定 Metal で実測。ターン終了、天候と状態異常の残り時間、設置技、素早さ、一撃必殺と混乱の処理を接続した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46623510399)
- 分類別内訳は通信対戦33、戦闘拡張29、描画・映像・描画計測25、音声・ARAM/DSP 20、メモリーカード20、XD固有連携20、OS・CPU・キャッシュ19、入力・シリアル14、原作C++・ランタイムABI 12、リソース・文字・モデル5、FIFO 0、行列・ベクトル0、DVD 0、未分類0。
- **次にやること**。ターン終了時の所属側の指定を修正し、ダメージ判定とともに再検証する。

## 2026年12月1日（日本時間） — ダメージ判定と戦闘対象

- コミット `a1dd318`
- 未解決件数 **186件**（197件から11件減）。原作552単位と固定 Metal で実測。対象検索の種別2、0xC、0xD、0xEでゲストポインターを受け渡し、ゲスト窓の再作成で技の一時領域を初期化する。クラウドの合成試験でダメージ計算と追い風の終了通知を確認した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46624404492)
- 分類別内訳は通信対戦33、描画・映像・描画計測25、音声・ARAM/DSP 20、メモリーカード20、XD固有連携20、OS・CPU・キャッシュ19、戦闘拡張18、入力・シリアル14、原作C++・ランタイムABI 12、リソース・文字・モデル5、FIFO 0、行列・ベクトル0、DVD 0、未分類0。
- **次にやること**。接触時の特性と攻撃後の持ち物を接続する。

## 2026年12月1日（日本時間） — 命中後の特性と持ち物

- コミット `377f0ce7b46e9d8cb3a2663945de7d879fe25fe0`
- 未解決件数 **182件**（186件から4件減、作業開始時の335件から153件減）。原作552単位と固定 Metal で実測。接触時の特性、命中後と攻撃終了時の持ち物を接続した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46624908753)
- 分類別内訳は通信対戦33、描画・映像・描画計測25、音声・ARAM/DSP 20、メモリーカード20、XD固有連携20、OS・CPU・キャッシュ19、戦闘拡張14、入力・シリアル14、原作C++・ランタイムABI 12、リソース・文字・モデル5、FIFO 0、行列・ベクトル0、DVD 0、未分類0。
- クラウドで回復封じの解除、追い風の終了、ダメージ計算、接触時の反動を合成実行した。固定版の協力プレイの UDP 実装は、127.0.0.1 上で参加と双方向の信頼配送を確認した。
- **次にやること**。最大の分類である通信対戦を進める。起動条件 `0c25478` の Mac 診断を確認し、次に固定版の対戦セッション初期化、チームと協力セッションの乱数を接続する。全体厳格リンク0件と原作起動試験は未達。 [起動条件の Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46625691144)

## 2026年12月1日（日本時間） — 通信対戦と協力参加の候補

- コミット `0c254789dc78d8e039b1562d5714ba93031ab4ef`、`4b973da35c30c0e17ccfc7b4aef8751a2f93822f`、`bfedbcc23e5ba660618172f7288ebd15537e21cc`、Apple SDK 対応 `9e2bdbe8c02de7163e108f3ad3729db056c7eb6b` を作業ブランチに保存した。
- 確定している未解決件数は **182件**。分類別内訳は通信対戦33、描画・映像・描画計測25、音声・ARAM/DSP 20、メモリーカード20、XD固有連携20、OS・CPU・キャッシュ19、戦闘拡張14、入力・シリアル14、原作C++・ランタイムABI 12、リソース・文字・モデル5、FIFO 0、行列・ベクトル0、DVD 0、未分類0。
- クラウドで、固定版の協力 UDP の参加と往復、対戦ロビー TCP の初期設定、対戦ルールの反映、受信したシードでの戦闘乱数を確認した。Mac でのロビー単独試験は Apple SDK の `__memcpy_chk` を許容する前の依存照合で停止した。 [ロビー単独](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46626362399)
- **次にやること**。起動条件と Apple SDK 修正後の Mac 実測を照合する。固定版の VS モード、対戦オブジェクトとチーム作成を接続し、原作のチーム生成と協力プレイ開始から同じ乱数状態を使うことを確認する。 [起動条件](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46625691144) [Apple SDK 修正版](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46627065249)

## 2026年12月1日（日本時間） — 対戦ロビーと戦闘の開始時刻・シード

- コミット `9e2bdbe8c02de7163e108f3ad3729db056c7eb6b`
- 未解決件数 **173件**（182件から9件減、作業開始時の335件から162件減）。原作552単位と固定 Metal で実測。ロビー・対戦ルール・戦闘開始時刻・乱数の通信対戦10件を接続し、新たに通知描画の `GXPC_ExtOverlaySet` が1件残った。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46627065249)
- 分類別内訳は描画・映像・描画計測26、通信対戦23、音声・ARAM/DSP 20、メモリーカード20、XD固有連携20、OS・CPU・キャッシュ19、戦闘拡張14、入力・シリアル14、原作C++・ランタイムABI 12、リソース・文字・モデル5、FIFO 0、行列・ベクトル0、DVD 0、未分類0。
- 起動条件の単独診断はランナーを取得できなかったため、件数はこの同変更を含むコミットで確認した。 [起動条件の単独診断](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46625691144)
- **次にやること**。描画・映像の `GXPC_ExtOverlaySet` を iOS の描画経路へ接続する。VSモードのチーム生成・HP表示・残り時間はクラウド検査を終え、Mac では `crossplay.c` の Apple 固有 `memset_pattern16` を追加して再実行する。原作の起動試験は未実施。 [VSモードの修正前診断](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46627602209)

## 2026年12月1日（日本時間） — VSモードのチームと対戦表示

- コミット `e4e0945`
- 未解決件数 **168件**（173件から5件減、作業開始時の335件から167件減）。原作552単位と固定 Metal で実測。VSモードのチーム生成、ルール表、HPの数値表示、対戦残り時間、同点時の引き分けを接続した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46628404120)
- 分類別内訳は描画・映像・描画計測26、音声・ARAM/DSP 20、メモリーカード20、XD固有連携20、OS・CPU・キャッシュ19、通信対戦18、戦闘拡張14、入力・シリアル14、原作C++・ランタイムABI 12、リソース・文字・モデル5、FIFO 0、行列・ベクトル0、DVD 0、未分類0。
- クラウドのロビー試験で、チーム作成中の固定版乱数、対戦時へのシード切替、25秒ルール表、残り時間、両チームのHP数値表示を確認した。Mac は Apple SDK 固有の `memset_pattern16` を照合対象に加えて再試行した。
- **次にやること**。描画通知、THP、FIFO待機切れ、描画時間、ARAMの診断結果を確認し、Mac で確定した件数と内訳を追記する。原作起動までには通信の行動同期、描画計測、音声出力・DSP、メモリーカードなどの接続が残る。

## 2026年12月1日（日本時間） — 描画通知、THP、描画時間・計測とARAM

- コミット `16441ad9aec6baa1bcfb08459654f71ce8f13ed1`
- 未解決件数 **140件**（168件から28件減、作業開始時の335件から195件減）。原作552単位と固定 Metal で実測。描画・映像・描画計測19件、音声・ARAM/DSP 9件が解消し、その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46631501582)
- 分類別内訳はメモリーカード20、XD固有連携20、OS・CPU・キャッシュ19、通信対戦18、戦闘拡張14、入力・シリアル14、原作C++・ランタイムABI 12、音声・ARAM/DSP 11、描画・映像・描画計測7、リソース・文字・モデル5、FIFO 0、行列・ベクトル0、DVD 0、未分類0。
- UIKit 描画通知の Foundation／ARC のコンパイルエラーと、THP の C コンパイル時の SDK ヘッダー不足を修正したうえで合算の件数を確認した。クラウドの合成試験で THP の映像と音声、再走査の丸め、FIFO 待機切れの診断ABI、ARAMの往復転送と優先通知、CPU時間とGXカウンターの表示を確認した。描画計測はネイティブの CPU 時間と実測 GX カウンターを表示する。描画時間は現行の再走査単位の動作を対象とする。
- **次にやること**。メモリーカードの読み出し13関数を接続した `dcfb8f1fbe65db06f937708275b14bc679eb4f6e` の Mac 実測を確認する。クラウドでは合成カード、範囲末尾のゼロ埋め、非同期通知を確認済み。次にXD固有連携とメモリーカードの書き込みを進める。原作起動試験は未実施。 [メモリーカードの Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46632222088)

## 2026年12月1日（日本時間） — メモリーカードの非同期読み出し

- コミット `dcfb8f1fbe65db06f937708275b14bc679eb4f6e`
- 未解決件数 **127件**（140件から13件減、作業開始時の335件から208件減）。原作552単位と固定 Metal で実測。メモリーカードの検出・マウント・状態照会・非同期読み出しを接続し、その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46632222088)
- 分類別内訳はXD固有連携20、OS・CPU・キャッシュ19、通信対戦18、戦闘拡張14、入力・シリアル14、原作C++・ランタイムABI 12、音声・ARAM/DSP 11、メモリーカード7、描画・映像・描画計測7、リソース・文字・モデル5、FIFO 0、行列・ベクトル0、DVD 0、未分類0。
- クラウドの合成カードでファイル読み出し、終端のゼロ埋め、マウントと読み出しの非同期通知を確認した。
- **次にやること**。TM名・描画タブと初期経験値を接続した `7f3185c523b7041f575edd7e90fe869910be6eb3` のMac実測を照合する。続いてOS・CPU・キャッシュのロックドキャッシュとGS協調スレッドを進める。メモリーカードの残りは既存セーブとPCボックスの両方を保存する書き込み経路を確認する。 [TM・初期経験値の Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46632961235)

## 2026年12月1日（日本時間） — TMの名称・描画タブと初期経験値

- コミット `7f3185c523b7041f575edd7e90fe869910be6eb3`
- 未解決件数 **123件**（127件から4件減、作業開始時の335件から212件減）。原作552単位・固定 Metal で再生成し、TMの名称・描画タブと成長テーブルに基づく初期経験値4関数の接続を照合した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46632961235)
- 分類別内訳はOS・CPU・キャッシュ19、通信対戦18、XD固有連携16、戦闘拡張14、入力・シリアル14、原作C++・ランタイムABI 12、音声・ARAM/DSP 11、メモリーカード7、描画・映像・描画計測7、リソース・文字・モデル5、FIFO 0、行列・ベクトル0、DVD 0、未分類0。
- **次にやること**。ロックドキャッシュの専用アドレスと往復転送4関数を接続した `e40be71ec443319905ecd7dc02729bdb4f490941` の Mac 実測を照合する。クラウドでは原作ABI、4KiB単位の転送数、境界、窓の解放と再作成を確認済み。GS協調スレッドは原作の可変引数で渡るゲストポインターを調査し、既存の関数表へ型情報を接続する。 [ロックドキャッシュの Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46633444264)

## 2026年12月1日（日本時間） — ロックドキャッシュとGS協調スレッド

- コミット `5dd9ed7be40d224ea11b986b730cd489d5df9410`
- 未解決件数 **114件**（123件から9件減、作業開始時の335件から221件減）。原作552単位と固定 Metal の全体厳格リンクで実測した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46634407372)
- 分類別内訳は通信対戦18、XD固有連携16、戦闘拡張14、入力・シリアル14、原作C++・ランタイムABI 12、音声・ARAM/DSP 11、OS・CPU・キャッシュ10、メモリーカード7、描画・映像・描画計測7、リソース・文字・モデル5、FIFO 0、行列・ベクトル0、DVD 0、未分類0。
- Apple arm64 の合成検査で、ロックドキャッシュの16KiB窓・4KiB単位の往復転送と、GS協調スレッドのスタック切替・再開・再利用・終了通知を確認した。原作の静的関数表11624件と追加関数の登録を再生成し、GSへ渡す整数とゲストポインターの型情報を接続した。
- **次にやること**。通信対戦の選出・制限時間・眠り判定を再実行する。中間診断で通信対戦は18件から7件になった。旧検査が15関数を前提に停止したため、現在の26関数へ更新し、固定 Metal を含む再診断で確定する。次いで原作C++のアロケーター分離とABI接続、コントローラー入力を検証する。 [通信対戦の修正前 Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46634621282)

## 2026年12月1日（日本時間） — ロックドキャッシュの単独確認と次の候補

- 単独診断のコミット `e40be71ec443319905ecd7dc02729bdb4f490941` は **119件**。123件からキャッシュ4件が解決し、その他のリンクエラーは0件。分類別内訳は通信対戦18、XD固有連携16、OS・CPU・キャッシュ15、戦闘拡張14、入力・シリアル14、原作C++・ランタイムABI 12、音声・ARAM/DSP 11、メモリーカード7、描画・映像・描画計測7、リソース・文字・モデル5、FIFO 0、行列・ベクトル0、DVD 0、未分類0。GSを含む最新の実測は前項の114件。 [ロックドキャッシュの単独 Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46633444264)
- **次にやること**。通信対戦11関数の再実行 `5a22553`、原作C++のヒープとABI接続 `331b00b`、入力とSI検出 `4d5e9aa` の全体厳格リンクを確認する。クラウドでは対戦の25秒制限・眠り、C++の原作関数表再生成、合成コントローラーの較正・バイト配置・非同期通知を確認した。DSPのタスクと原作ミキサーを接続した `14e29c5` は原作ABIと合成試験を確認済み。次はAudio InterfaceのDMAとAppleの音声出力を接続する。 [通信対戦](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46635545151) [原作C++](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46635575908) [コントローラー](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46635694650)

## 2026年12月1日（日本時間） — 通信対戦の選出、時計と眠り

- コミット `5a22553143f77b02bf4c613720fb19870f3d3c7d`
- 未解決件数 **103件**（114件から11件減）。旧CIの15関数前提を更新し、通信対戦26関数のABIと原作552単位・固定 Metal の全体厳格リンクを確認した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46635545151)
- 分類別内訳はXD固有連携16、戦闘拡張14、入力・シリアル14、原作C++・ランタイムABI 12、音声・ARAM/DSP 11、OS・CPU・キャッシュ10、通信対戦7、メモリーカード7、描画・映像・描画計測7、リソース・文字・モデル5、FIFO 0、行列・ベクトル0、DVD 0、未分類0。
- **次にやること**。原作C++のアロケーター、コンストラクター、デストラクターと旧ABIの接続を検証する。

## 2026年12月1日（日本時間） — 原作C++のヒープとABI

- コミット `331b00b1878e65cf5d6fdbad1317dfb3a2e6d2c0`
- 未解決件数 **93件**（103件から10件減）。原作専用のC++アロケーターに独立した名前を付け、Metal・ホストC++のメモリー解放が原作ヒープに入らないようにした。残っていたコンストラクター・デストラクター、人物の判定、メモリーコピーを接続した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46635575908)
- 分類別内訳はXD固有連携16、戦闘拡張14、入力・シリアル14、音声・ARAM/DSP 11、OS・CPU・キャッシュ10、通信対戦7、メモリーカード7、描画・映像・描画計測7、リソース・文字・モデル5、原作C++・ランタイムABI 2、FIFO 0、行列・ベクトル0、DVD 0、未分類0。
- **次にやること**。GameControllerとPAD・SIの検出を含む再生成と全体厳格リンクを照合する。

## 2026年12月1日（日本時間） — コントローラー入力とSI検出

- コミット `4d5e9aae9842d20d0652a0abc66241e6e16063c9`
- 未解決件数 **84件**（93件から9件減、作業開始時の335件から251件減）。原作552単位と固定 Metal で実測。GameControllerによる入力と振動、原作のPAD状態・較正・通知とSIの非同期検出を接続した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46635694650)
- 分類別内訳はXD固有連携16、戦闘拡張14、音声・ARAM/DSP 11、OS・CPU・キャッシュ10、通信対戦7、メモリーカード7、描画・映像・描画計測7、入力・シリアル5、リソース・文字・モデル5、原作C++・ランタイムABI 2、FIFO 0、行列・ベクトル0、DVD 0、未分類0。
- クラウドの合成入力でビッグエンディアンのPAD状態、アナログモード、再較正、振動指示、非同期通知を確認した。Apple側はiPhone SDKでコンパイル・リンク済み。コントローラー実機での操作は未試験。
- **次にやること**。DSPのタスクと原作MusyX、音量設定を接続した `14e29c5` のMac実測を照合する。続いてAudio InterfaceのDMAとAppleの音声出力、XD固有のスナッチ・色違い判定を検証する。全体厳格リンク0件と原作起動試験は未達。 [DSPの Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46636033708)

## 2026年12月1日（日本時間） — DSPと原作MusyXミキサー

- コミット `14e29c57f8f425c07c63af270ae36897f07eb919`
- 未解決件数 **78件**（84件から6件減）。DSPのタスク登録・キャンセル・メールボックスの5件と固定版の音量設定1件が解決した。CPUミキサーの出力先を原作の関数から取得し、競合するタスク通知は世代で無効にする。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46636033708)
- 分類別内訳はXD固有連携16、戦闘拡張14、OS・CPU・キャッシュ10、通信対戦7、メモリーカード7、描画・映像・描画計測7、音声・ARAM/DSP 5、入力・シリアル5、リソース・文字・モデル5、原作C++・ランタイムABI 2、FIFO 0、行列・ベクトル0、DVD 0、未分類0。
- **次にやること**。Audio InterfaceとAppleの音声出力まで含めたリンク診断を照合する。

## 2026年12月1日（日本時間） — Audio InterfaceのDMAとAppleの音声出力

- コミット `b8944bd17285ad84476a221464fcf06e7a5617d3`
- 未解決件数 **73件**（78件から5件減、作業開始時の335件から262件減）。原作552単位・固定 Metal の厳格リンクで、音声・ARAM/DSPの未解決は0件。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46636470680)
- 分類別内訳はXD固有連携16、戦闘拡張14、OS・CPU・キャッシュ10、通信対戦7、メモリーカード7、描画・映像・描画計測7、入力・シリアル5、リソース・文字・モデル5、原作C++・ランタイムABI 2、音声・ARAM/DSP 0、FIFO 0、行列・ベクトル0、DVD 0、未分類0。
- クラウドで32kHzステレオの5ミリ秒DMA、PCMのエンディアンと音量の変換、アドレス変更、停止後の通知停止を確認した。Apple AudioQueueはiPhone SDKでコンパイル・リンク済み。原作の音声再生とゲーム全体起動は未試験。
- **次にやること**。スナッチ・色違いとダーク記録の `281a113`、HSDクラス解放と継承の `1a15965` をMacで照合する。その後、戦闘側の半減きのみ、ダメージ診断と原作メッセージ表を接続する。 [スナッチと色違い](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46636801507) [HSDクラス](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46637292985)

## 2026年12月1日（日本時間） — スナッチ、色違いとダーク記録

- コミット `281a113c34dad014ea4589c42070182cd931abc8`
- 未解決件数 **67件**（73件から6件減、作業開始時の335件から268件減）。原作552単位・固定 Metal の全体厳格リンクで、スナッチ・色違い・ダーク記録の6関数を確認した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46636801507)
- 分類別内訳は戦闘拡張12、XD固有連携12、OS・CPU・キャッシュ10、通信対戦7、メモリーカード7、描画・映像・描画計測7、入力・シリアル5、リソース・文字・モデル5、原作C++・ランタイムABI 2、FIFO 0、行列・ベクトル0、音声・ARAM/DSP 0、DVD 0、未分類0。
- クラウドの合成記録で色違い判定、通信対戦時の設定抑止、交換済み記録の継承、拡張記録の範囲とランタイム再初期化を確認した。
- **次にやること**。HSDクラスの2関数 `1a15965` と、半減きのみ・ダメージ診断および拡張メッセージ表の全体厳格リンクを確認する。描画側は30/60/120fpsで、描画用の半周期通知とゲームの再走査通知を区別して接続する。0件と原作起動試験は未達。 [HSDクラスの Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46637292985)

## 2026年12月1日（日本時間） — HSDの継承判定とクラスライブラリーの解放

- コミット `1a159656a7cab88893c820b0638e91f69cb41272`
- 未解決件数 **65件**（67件から2件減）。HSDの基底クラスを原作の判定へ渡し、指定ライブラリーの解放通知と初期化フラグを処理する。原作552単位・固定 Metal で実測し、その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46637292985)
- 分類別内訳は戦闘拡張12、XD固有連携12、OS・CPU・キャッシュ10、通信対戦7、メモリーカード7、描画・映像・描画計測7、入力・シリアル5、リソース・文字・モデル5、原作C++・ランタイムABI 0、FIFO 0、行列・ベクトル0、音声・ARAM/DSP 0、DVD 0、未分類0。
- **次にやること**。半減きのみと戦闘メッセージの診断を照合する。

## 2026年12月1日（日本時間） — 半減きのみと戦闘メッセージ

- コミット `30c88ff349c5562f9a445457b1347f0a230f4d9c`
- 未解決件数 **63件**（65件から2件減）。半減きのみの計算とXDのダメージログを接続した。原作の型に合わせ、拡張メッセージ表は原作のメッセージ管理に登録する。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46637790391)
- 分類別内訳は戦闘拡張11、XD固有連携11、OS・CPU・キャッシュ10、通信対戦7、メモリーカード7、描画・映像・描画計測7、入力・シリアル5、リソース・文字・モデル5、原作C++・ランタイムABI 0、FIFO 0、行列・ベクトル0、音声・ARAM/DSP 0、DVD 0、未分類0。
- **次にやること**。30/60/120fpsの半周期・全周期と入力の検査、全体厳格リンクを確認する。

## 2026年12月1日（日本時間） — 30/60/120fpsと描画・入力の周期

- コミット `5479167592bab49065e6304e2a28edba27cdba43`
- 未解決件数 **56件**（63件から7件減、作業開始時の335件から279件減）。原作552単位と固定 Metal で実測した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46638122612)
- 分類別内訳は戦闘拡張11、XD固有連携10、OS・CPU・キャッシュ9、通信対戦7、メモリーカード7、入力・シリアル5、リソース・文字・モデル5、描画・映像・描画計測2、原作C++・ランタイムABI 0、FIFO 0、行列・ベクトル0、音声・ARAM/DSP 0、DVD 0、未分類0。
- Apple arm64の合成検査で、120fps時の半周期は描画通知を出し、再走査カウントと入力サンプリングは全周期だけで進むことを確認した。
- **次にやること**。カードの書込み・属性・削除7関数 `7154672` のMac実測を照合する。クラウドでは別プロセスからの再読込、書込み失敗時の旧データ保持、削除と初期化を確認した。続いて戦闘演出の速度と時間換算、原作の切替時処理を進める。0件と原作起動試験は未達。 [カードの Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46638813853)

## 2026年12月1日（日本時間） — メモリーカードの書込み・属性・削除

- コミット `7154672c98f81f1118b39e4d4549b5670658cf91`
- 未解決件数 **49件**（56件から7件減、作業開始時の335件から286件減）。原作552単位と固定 Metal の全体厳格リンクで計測し、メモリーカードとその他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46638813853)
- 分類別内訳は戦闘拡張11、XD固有連携10、OS・CPU・キャッシュ9、通信対戦7、入力・シリアル5、リソース・文字・モデル5、描画・映像・描画計測2、FIFO 0、行列・ベクトル0、音声・ARAM/DSP 0、メモリーカード0、DVD 0、原作C++・ランタイムABI 0、未分類0。
- クラウドで合成カードを別プロセスから再読込し、属性の保持、書込み失敗時の旧データ保持、削除、初期化を確認した。
- **次にやること**。戦闘演出の時間換算とOSのリセット通知をMacで照合する。通信対戦では行動・交代と戦闘状態の照合を原作の関数へつなぐ。0件と原作起動試験は未達。 [戦闘演出](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46639242730) [OS](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46639520788)

## 2026年12月1日（日本時間） — 戦闘演出と早送りの時間換算

- コミット `d80809f2a6c57ba914192c16288ea996ce1b8633`
- 未解決件数 **45件**（49件から4件減）。原作552単位と固定 Metal の全体厳格リンクで計測した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46639242730)
- 分類別内訳はXD固有連携10、OS・CPU・キャッシュ9、戦闘拡張8、通信対戦7、入力・シリアル5、リソース・文字・モデル5、描画・映像・描画計測1、FIFO 0、行列・ベクトル0、音声・ARAM/DSP 0、メモリーカード0、DVD 0、原作C++・ランタイムABI 0、未分類0。
- クラウドの合成検査で、演出の時間換算、メッセージ待ち、戦闘スキップ中の描画と効果音、早送りの有効・解除を確認した。
- **次にやること**。OSのリセット通知・エラーハンドラーをMacで照合する。通信対戦の行動・交代は原作側の引数と照合し、合成ロビーで送受信を検査してからMacの全体厳格リンクを回す。0件と原作起動試験は未達。 [OSの Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46639520788)

## 2026年12月1日（日本時間） — OSのリセット状態と通知

- コミット `fac822dc6849d6df7be9c3377ed0caa9d8fe1cfe`
- 未解決件数 **40件**（45件から5件減）。原作552単位と固定 Metal の全体厳格リンクで、リセット状態、リセット通知の登録、エラーハンドラー、デバッガー検出を確認した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46639520788)
- 分類別内訳はXD固有連携10、戦闘拡張8、通信対戦7、入力・シリアル5、リソース・文字・モデル5、OS・CPU・キャッシュ4、描画・映像・描画計測1、FIFO 0、行列・ベクトル0、音声・ARAM/DSP 0、メモリーカード0、DVD 0、原作C++・ランタイムABI 0、未分類0。
- **次にやること**。通信対戦の行動・交代を照合する。実際のOS再起動と待機フックは残っている。

## 2026年12月1日（日本時間） — 通信対戦の行動・交代と戦闘状態の照合

- コミット `e1eb5b751b5e55f3caffcf56588ac6a103dc4ea0`
- 未解決件数 **33件**（40件から7件減、作業開始時の335件から302件減）。原作552単位と固定 Metal の全体厳格リンクで、OSのリセット状態・通知・エラーハンドラー5関数と、通信対戦7関数を確認した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46640633276)
- 分類別内訳はXD固有連携10、戦闘拡張8、入力・シリアル5、リソース・文字・モデル5、OS・CPU・キャッシュ4、描画・映像・描画計測1、FIFO 0、通信対戦0、行列・ベクトル0、音声・ARAM/DSP 0、メモリーカード0、DVD 0、原作C++・ランタイムABI 0、未分類0。
- クラウド内の合成ロビーで、技と交代の送受信、戦闘状態ハッシュの一致、技のデータアドレスと対象・技枠の受渡しを確認した。実機同士の対戦、協力プレイ、ゲーム全体起動は未試験。
- **次にやること**。原作が展開するRELモジュールを登録し、起動・終了フックから原作の関数表を呼べるようにする。原作の静的オブジェクトを再生成してMacで再計測する。0件と原作起動試験は未達。

## 2026年12月1日（日本時間） — RELの再配置と起動・終了フック

- コミット `4f1c66d5b6ead71f52599953854c2c15cac4e8e2`
- 未解決件数 **31件**（33件から2件減、作業開始時の335件から304件減）。原作552単位と固定 Metal の全体厳格リンクで、OSLinkFixedとOSUnlink、GSfsysの起動・終了フックを照合した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46641700343)
- 分類別内訳はXD固有連携10、戦闘拡張8、入力・シリアル5、リソース・文字・モデル5、OS・CPU・キャッシュ2、描画・映像・描画計測1、FIFO 0、通信対戦0、行列・ベクトル0、音声・ARAM/DSP 0、メモリーカード0、DVD 0、原作C++・ランタイムABI 0、未分類0。
- クラウドの合成RELで、不正な再配置時の未反映、BSSの初期化、DOL側の型付き関数への分岐、起動・終了、モジュール解放を確認した。原作アーカイブのREL実行は未試験。
- **次にやること**。カードの拡張印 `3d92a1d` と対戦メニュー `679a914` のMac実測を照合する。XDの追加モデルを原作のDVD APIで読めるようにし、ポケスポットとモデル表を接続する。0件と原作起動試験は未達。 [カードの拡張印](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46642143447) [対戦メニュー](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46642580803)

## 2026年12月1日（日本時間） — カード拡張印の書出しと読込み

- コミット `3d92a1d6ac6fd675483565e1843f0fbc3a568519`
- 未解決件数 **29件**（31件から2件減、作業開始時の335件から306件減）。原作552単位と固定 Metal の全体厳格リンクで、カード拡張印を出し入れする2関数を照合した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46642143447)
- 分類別内訳は戦闘拡張8、XD固有連携8、入力・シリアル5、リソース・文字・モデル5、OS・CPU・キャッシュ2、描画・映像・描画計測1、FIFO 0、通信対戦0、行列・ベクトル0、音声・ARAM/DSP 0、メモリーカード0、DVD 0、原作C++・ランタイムABI 0、未分類0。
- 合成カードでランダマイザー、主人公、ダーク記録の拡張印が往復し、不正な印を無効と判定することを確認した。既存データ互換性の検査には合成セーブを使用した。
- **次にやること**。原作の対戦メニュー周期を含む選択カーソル、早技、ボタン画像5関数をMacで照合する。ポケスポットと追加モデル向けにDVD上の仮想アーカイブの読み出しを進める。0件と原作起動試験は未達。 [対戦メニューの Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46642580803)

## 2026年12月1日（日本時間） — 対戦メニューの入力とボタン画像

- コミット `679a91452174510142a330998a033bd99e8fdfab`
- 未解決件数 **24件**（29件から5件減、作業開始時の335件から311件減）。原作552単位と固定 Metal の全体厳格リンクで、選択カーソル、スティック、早技ボタン、ボタン画像、メニュー周期を確認した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46642580803)
- 分類別内訳はXD固有連携8、戦闘拡張7、リソース・文字・モデル5、OS・CPU・キャッシュ2、入力・シリアル2、FIFO 0、通信対戦0、行列・ベクトル0、音声・ARAM/DSP 0、メモリーカード0、描画・映像・描画計測0、DVD 0、原作C++・ランタイムABI 0、未分類0。
- 合成検査ではスティックの負方向、4匹を選ぶカーソル、GX形式のボタン画像と再利用、同じメニュー周期内の入力の重複処理抑止を確認した。
- **次にやること**。DVD仮想アーカイブ `73192b2` を次のMac全体リンクで再確認する。合成ディスクでは同期・非同期の新規読込みと、差し替え前のファイルハンドルを確認済み。戦闘経験値の表示と音声を原作の待機処理へつなぎ、その後XDのモデル表とポケスポットを進める。0件と原作起動試験は未達。

## 2026年12月1日（日本時間） — 経験値パネルとXD追加アーカイブ

- コミット `bb662474ef15017997efb4e3d0450e529f1a2db6`
- 未解決件数 **17件**（24件から7件減、作業開始時の335件から318件減）。原作552単位と固定 Metal の全体厳格リンクで、経験値パネル3関数、モデル表とポケスポット4関数を確認した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46645146609)
- 分類別内訳はXD固有連携5、戦闘拡張4、リソース・文字・モデル4、OS・CPU・キャッシュ2、入力・シリアル2、FIFO 0、通信対戦0、行列・ベクトル0、音声・ARAM/DSP 0、メモリーカード0、描画・映像・描画計測0、DVD 0、原作C++・ランタイムABI 0、未分類0。
- 最初の経験値パネル試行では、固定版の3描画関数がSDL依存で24件のままだった。SDLなしのMetal表示経路に固定版のパネルを接続し、Apple Clangのmemcmpを追加資源の依存照合に含めて再計測した。
- クラウドで合成ディスクのDVDを含む231項目を同一プロセスで2回実行した。追加モデルとGSfsys.toc、ポケスポットの抽選・フィールド表示、経験値パネルの遅延顔画像、レベルアップ音、Aによる待機短縮を合成データで確認した。
- **次にやること**。開始時の特性とフォルム切替 `7202958` のMac実測を照合する。その後、主人公の選択・カメラ・モデルと通信対戦のトレーナーモデルを原作の名前入力と保存処理に接続する。0件と原作起動試験は未達。 [戦闘開始の Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46645966627)

## 2026年12月1日（日本時間） — 戦闘開始と主人公の選択・保存

- コミット `f3fbfa94c7f2ee1a006bcfb05bba4c77b07256f5`
- 未解決件数 **8件**（17件から9件減）。原作552単位と固定Metalを再生成した。その他のリンクエラーは0件。戦闘開始だけを検査する実行はランナー側でキャンセルされたため、主人公との合計を記録した。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46647128045)
- 分類別内訳はリソース・文字・モデル3、OS・CPU・キャッシュ2、入力・シリアル2、XD固有連携1。他の分類は各0。
- **次にやること**。フォント帳の開閉と文字描画を接続し、Macで再計測する。

## 2026年12月1日（日本時間） — 戦闘開始・主人公・文字描画の全体リンク

- コミット `f8715da17a448e483195d2d9c00b25ee4dcfc322`
- 未解決件数 **6件**（17件から11件減、作業開始時の335件から329件減）。原作552単位と固定Metalを再生成し、戦闘開始の特性とフォルム変更4件、主人公選択とモデル5件、文字描画2件の接続を確認した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46647461788)
- 分類別内訳はOS・CPU・キャッシュ2、入力・シリアル2、リソース・文字・モデル1、XD固有連携1、戦闘拡張0、FIFO 0、通信対戦0、行列・ベクトル0、音声・ARAM/DSP 0、メモリーカード0、描画・映像・描画計測0、DVD 0、原作C++・ランタイムABI 0、未分類0。
- 合成データで、交代時の特性の二重適用防止と天候フォルム、名前入力後の主人公選択・セーブ記録・モデル・カメラ、フォント帳の開閉と文字テクスチャの更新を確認した。`b3e8195` の言語パック依存にApple Clangが出力するatoiを含めた。 [修正前の実行](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46646530006)
- **次にやること**。シリアル `fd44ec0` とOSアイドル・リセット `40068d2` のMac実測を照合する。その後、原作のデッキ登録と初期ポケモン選択を固定版の実処理へ接続する。0件と原作起動試験は未達。 [シリアル](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46647807768) [OSアイドル・リセット](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46648286237)

## 2026年12月1日（日本時間） — シリアル転送と入力のサンプリング

- コミット `fd44ec0c18331a5ed36a21c72c5e61f197603b03`
- 未解決件数 **4件**（6件から2件減、335件から331件減）。原作552単位と固定Metalを再生成し、SITransferとSISetSamplingRateの接続を確認した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46647807768)
- 分類別内訳はOS・CPU・キャッシュ2、リソース・文字・モデル1、XD固有連携1。入力・シリアル、FIFO、戦闘拡張、通信対戦、行列・ベクトル、音声・ARAM/DSP、メモリーカード、描画・映像・描画計測、DVD、原作C++・ランタイムABI、未分類は各0。
- 合成アクセサリーで、複数ポートの転送順、再転送間隔、応答データと未接続通知、NTSCとPALの入力ポーリングを確認した。実機のGBA接続は未検証。
- **次にやること**。OSアイドル・リセット `40068d2` のMac実測を照合し、デッキ登録と初期ポケモン選択を接続する。0件と原作起動試験は未達。 [OSアイドル・リセット](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46648286237)

## 2026年12月1日（日本時間） — OSのアイドルスレッドとリセット準備

- コミット `40068d2be28377b650565e736bdab39b0b4da5f6`
- 未解決件数 **2件**（4件から2件減、335件から333件減）。原作552単位と固定Metalを再生成し、OSSetIdleFunctionとOSResetSystemの接続を確認した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46648286237)
- 分類別内訳はリソース・文字・モデル1、XD固有連携1。OS・CPU・キャッシュ、入力・シリアル、FIFO、戦闘拡張、通信対戦、行列・ベクトル、音声・ARAM/DSP、メモリーカード、描画・映像・描画計測、DVD、原作C++・ランタイムABI、未分類は各0。
- クラウドで、アイドルの優先度と起床、2種類の引数、解除・再登録を検証した。リセットは優先度順の終了準備、準備中の再試行、終了後に起動側へ一度だけ要求を渡すことを確認した。原作の再起動は未試験。
- **次にやること**。ストーリーデッキ登録 `3a963cf` の全体リンクを照合し、初期ポケモン選択を原作のセーブ作成とメニュー描画へ接続する。0件と原作起動試験は未達。 [デッキ登録](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46649053097)

## 2026年12月1日（日本時間） — ストーリーデッキの展開・登録と解除

- コミット `3a963cf35042c18c17586aa19ce822a601f93552`
- 未解決件数 **1件**（2件から1件減、335件から334件減）。原作552単位と固定Metalを再生成し、デッキ行の型、登録、解除の接続を確認した。その他のリンクエラーは0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46649053097)
- 分類別内訳はXD固有連携1（`colo_starters_species`）。他の分類は各0。
- クラウドの合成デッキで、条件に応じたストーリーデッキの拡張行、元の行を保持したレベル補正、登録解除、2世代目のゲストメモリーでの再作成を確認した。
- **次にやること**。初期ポケモン選択 `945dcbd` の全体リンクを照合する。GXを再初期化する際の分離FIFOと通知の扱いも実行検証する。0件と原作起動試験は未達。 [初期ポケモン選択](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46649600100)

## 2026年12月1日（日本時間） — 全体厳格リンクの未解決0件

- コミット `a242ccf0ddb15ee86aae53865832ef30bd480c39`
- 未解決件数 **0件**（1件から1件減、作業開始時の335件から335件減）。AppleのiPhone SDKで原作552単位と固定Metalをリンクした。終了コード0、その他のリンクエラー0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46650256409)
- 分類別内訳はFIFO、戦闘拡張、通信対戦、行列・ベクトル、音声・ARAM/DSP、メモリーカード、OS・CPU・キャッシュ、入力・シリアル、描画・映像・描画計測、DVD、リソース・文字・モデル、原作C++・ランタイムABI、XD固有連携、未分類が各0。
- 合成データで初期ポケモンの既定種、別種の選択、ランダマイザー優先、保存後の選択状態の解除を確認した。先行実行で重複した原作文面アダプターを検出し、既存の実装を共有した。 [先行実行](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46649600100)
- **次にやること**。分離FIFOとMMIOのMac実行検証 `436bcde` と、固定版のディスク・全関数表を起動入口へつなぐMac向け検証 `dcec651` を確認する。引き継ぎ規則ではROMは本人のiPhone上に保持するため、Mac CIでの実ROM起動は未実施。 [FIFO実行検証](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46650355154) [Mac向け起動準備](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46650987637)

## 2026年12月1日（日本時間） — GX再初期化・MMIOのMac実行検証

- コミット `436bcde4e8447d08e63b416b0c7c660dbae9521b`
- 未解決件数の最新の全体実測は `a242ccf` の **0件**（全分類0件）。`436bcde` はMacでFIFO SDK 298項目、通知・保存128項目、XD FIFO 374項目が成功した。実GPUでGXInitとGXAbortFrame、分離CPU/GP FIFOからの再初期化、未配信通知の取消、CP（0xCC000000）とPI（0xCC003014）の読出し、32ビットBE出力を確認した。 [全体厳格リンク](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46650256409) [MacのFIFO実行検証](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46650355154)
- 全ゲームの起動用接続で、固定版ディスクの照合後にOS、DVD、VI、GXが同じ関数表を使う。クラウド合成検査では版不一致の拒否、初期化順、関数表の共有、終了後の解放を確認した。
- **次にやること**。Mac起動検証プログラムの生成・リンク・Metal初期化 `dcec651` と、頂点配列・表示リスト追加後のiPhone厳格リンク `e847d1f` を確認する。原作のISO/RVZは引き継ぎ規則で本人のiPhoneに保持するため、実ROMを使ったMac CI起動は未実施。 [Mac向け起動準備](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46650987637) [頂点配列と表示リスト](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46651363350)

## 2026年12月1日（日本時間） — Mac起動プログラムの初回生成検証

- コミット `dcec651056cf11b7c72c591d6bd1fd4294433c6f`
- 未解決件数 **0件**（全分類0件）。この候補でも原作552単位と固定MetalのiPhone向け厳格リンクは終了コード0、その他のリンクエラー0件。後続のMac起動用ジョブはワークフローから渡した引数の誤記で生成前に停止した。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46650987637)
- **次にやること**。誤記を修正した `4ba7db7` で全体厳格リンク、Mac起動用の再生成とリンク、ヘッドレスMetal初期化を照合する。頂点配列と表示リストは、原作関数表からMetalへ接続し、クラウドで原作552単位の生成と11,626件の静的登録を確認した。複数の実装候補が同じ原作アドレスを共用する36か所は、デストラクター等のABIを区別するまで推測で登録しない。 [修正版のMac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46652051804)

## 2026年12月1日（日本時間） — Macの原作起動検証プログラムとMetal初期化

- コミット `4ba7db7ebc23a8fb7450928f1fdebd4ab07dfe66`
- 未解決件数 **0件**（全分類0件、その他のリンクエラー0件）。原作552単位と固定MetalをiPhone SDKでリンクし、同じ552単位をMac向けにも再生成して厳格リンクした。MacのヘッドレスMetal初期化は終了コード0。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46652051804)
- 原作の頂点配列と表示リストを実Metalへ接続し、11,626件の静的関数表を生成した。原作データでの実行と画面表示は未実施。引き継ぎ規則でROMは本人のiPhone上に保持するため、Mac CIの入力ディスクは提供されていない。 [頂点配列・表示リストのリンク検証](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46651363350)
- **次にやること**。デストラクターの型を別々に保持する `a4674e3` のMac全体厳格リンクと起動準備を再確認する。実ROMを使った起動試験は、本人が検証先を確定した後に行う。 [デストラクターのMac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46653261983)

## 2026年12月1日（日本時間） — C++のデストラクター参照を型ごとに保持

- コミット `a4674e35b99446b5819e912157a9a40d7c9f8571`
- 未解決件数 **0件**（全分類0件、その他のリンクエラー0件）。原作552単位と固定MetalのiPhone向け全体厳格リンク、Mac向け再生成と厳格リンク、MacのヘッドレスMetal初期化が成功した。実ROMでの起動試験は未実施。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46653261983)
- 原作の同一アドレスに対応するD0/D1/D2について、新しく生成した仮想関数表は型ごとに独自IDへ登録する。クラウドで `FloorManager` の2枠を照合し、対象68定義がARM64オブジェクトに存在することを確認した。11,626件の静的関数表に加え、再配置用の独自IDを100件生成した。複数の候補を持つ36個の原作アドレスを直接呼ぶ経路は実ROMで未確認。
- **次にやること**。Objective-Cランタイムを明示した `4a29d7b` の再検証を確認する。実ROMの起動試験は、iPhone上のROMで行うか、Mac CI用の非公開入力方法を決めるか、本人の方針確定後に進める。 [再検証](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46654146902)

## 2026年12月1日（日本時間） — 最終候補の再検証と実ROM起動の引き継ぎ

- コミット `4a29d7bce85f95a3ea38f1fb4e29b69558d496ad`
- 未解決件数 **0件**（全分類0件、その他のリンクエラー0件）。原作552単位と固定MetalのiPhone向け厳格リンク、Mac向け再生成・厳格リンク、ヘッドレスMetal初期化が再度成功した。 [最終のMac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46654146902)
- Macの実GPUで確認した項目はGXInit、GXAbortFrame、CPU/GP FIFOの再初期化、CP/PIの読み出し、未配信通知の取消。起動処理は11,626件の静的関数表と独自IDの追加関数をOS・DVD・VI・GXで共有する。 [FIFO実行検証](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46650355154)
- **次にやること**。実ROMの起動試験の実施先を本人が確定したら、その検証へ進む。現行の引き継ぎでは原作ディスクは本人のiPhoneに保持され、Mac CIの入力がない。実ROMでの起動、初回画面、iPhone実機の動作は未確認。Mac CIで続ける場合は本人が非公開での入力方法を指定する。

## 2026年12月2日（日本時間） — Orre Expanded JPのiPhone原作起動候補

- 検証したエンジンコミットは `168dc5aaf5c8ba2e2e95d8416e0ae2ad6b959396`。事前承認と担当・停止条件を更新したコミットは `2acdde6fc0834a88983b175ac29586ab009a3aba`。仕様は Orre Expanded JP の `8944a9a41b2e76a11c4cb59c5582805663f8d412` にある `MASTER_SPEC.md` と `docs/DECISIONS.md`。build4 の取り込み実装 `ed0d19660a4dccf3876a3cf1561e37ee44adf079` から公開承認済みの10ファイルを照合した。
- クラウド実行環境の `uname -a` は `Linux 6723bf030234 6.18.64 #1 SMP Fri Nov 20 00:21:14 UTC 2026 x86_64 GNU/Linux`。作業場所は `/workspace/work/orre-ios-retail`、確認時のHEADは上記の検証コミット。起点の `main` と検証コミットが指定の `b62f083e8f0135b1681b88d07faba29c7d653a1e` を含むことを確認した。 `python3 scripts/cloud_bootstrap.py --cache /tmp/orre-cloud --assets language` は固定依存3件と日本語パック2件の整合性を確認し、`/tmp/orre-cloud/復元結果.json` に `complete: true` を記録した。 `python3 scripts/cloud_check.py` は18件合格。
- 原作552単位のiPhone向け厳格リンクは **未解決0件**。分類別はFIFO・GX・OS・DVD・オーディオを含む全分類0件、その他のリンクエラー0件。Mac向け再生成・厳格リンクとヘッドレスMetal初期化も成功した。Macでは自作の合成ディスクを使い、取り込みの27項目と起動時のディスク選択・エラー文言の14項目を確認した。 [標準無料Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46861629810)
- `DiscInbox` → 検査 → `active.json` の切り替えに続いて、使用中のディスクを読み取り専用で開く。`OrreDiscReader` で北米版XD（GXXE01、rev0、固定DOLハッシュ）を照合し、`orre_xd_boot_retail` へ渡す。アプリIDは既存の `dev.orre.assetfreeprobe`。ディスクと初回描画の進捗をアプリに表示する。
- 未署名のiPhone実機用IPA **0.1.1 / build 5** はMach-Oの対象、接続シンボル、同梱ファイル、CRCの検査に合格した。本人専用の非公開リポジトリのコミット `c340188b061fad7ac3cf4a15045f6839a00e3a7c` に保存し、IPAのサイズ4,536,779バイトと検証記録を照合した。IPA SHA-256は `924ea1018385ff3b3a52b2b3ec2c0723ec31a13f52d9b15adbe871882632e291`。実ROMの入力とiPhoneでの原作起動試験は未実施。 [本人専用の配置コミット](https://github.com/kyomasakilapi-create/orre-ios-device-builds/commit/c340188b061fad7ac3cf4a15045f6839a00e3a7c)
- **次にやること**。本人のiPhoneで、SideStoreから既存のOrreAssetFreeProbeをbuild 5へ更新する。ファイルAppの「このiPhone内」→「OrreAssetFreeProbe」→「DiscInbox」へ手元の北米版XD rev0のISOまたは対応するRVZをコピーし、取り込む。「原作を起動」で実際の初回画面を確認する。アプリを完全終了して開き直し、使用中のディスクの保持と再起動を確認したあと、機内モードかつWi-Fiオフで再度開いて起動する。途中で止まった場合は手順の番号とアプリの最後の表示文言を確認する。 [本人専用IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/c340188b061fad7ac3cf4a15045f6839a00e3a7c/builds/expanded-retail/0.1.1-b5-168dc5aaf5c8-924ea1018385/OrreAssetFreeProbe-0.1.1-b5-unsigned.ipa)

## 2026年12月2日（日本時間） — iPhoneのファイルAppに取り込み案内を統一

- 検証したエンジンコミットは `f58d7f1c6400ffa12ddd2d3940b188c2b3598b66`。build4確定版の公開コミット `91838253f8883b9a3ea5685df60216e46446cc0b` と統合元の取り込み処理を照合した。確定版IPAの版は独立検査記録で **0.1.0 / build 4** と確認した。統合候補は同じアプリID `dev.orre.assetfreeprobe` を使い、取り込み・読み取り・原作起動を同じアプリ内で行う。 [build4のMac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46861782796)
- iPhone上の案内を「ファイル」Appの「このiPhone内」→「OrreAssetFreeProbe」→「DiscInbox」に揃えた。すでにiPhoneに保存済みのISO/RVZをここへコピーする。取り込みは元ファイルを保持し、検査後に `active.json` を切り替える。起動時は `OrreDiscReader` が北米版XDのID、disc 0、rev0、固定DOLハッシュを照合する。
- 原作552単位の厳格リンクは **未解決0件**（FIFO・GX・OS・DVD・オーディオを含む全分類0件、その他のリンクエラー0件）。MacのヘッドレスMetal初期化、合成ディスク取り込み28項目、起動時のディスク選択とエラー文言15項目が合格した。共通検査18件も合格。 [build 6のMac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46863616289)
- 実機用 **0.1.1 / build 6** のIPA検査は合格。本人専用の非公開コミット `0c605781349a3d68d58b88e4b155b87624b51034` に保存した。4,537,265バイト、SHA-256 `11d3e75800c929fa99b2791da4f9dd891e9c3e1fff3eb90e81281bf638e3963e`。実ROMの入力とiPhoneでの原作起動は未実施。 [本人専用の検証記録](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/0c605781349a3d68d58b88e4b155b87624b51034/builds/expanded-retail/0.1.1-b6-f58d7f1c6400-11d3e75800c9/build-report.json)
- **次にやること**。本人のiPhoneでSideStoreから既存アプリをbuild 6へ更新する。ファイルAppで端末に保存済みの北米版XD（GXXE01、rev0）のISO/RVZを「このiPhone内」→「OrreAssetFreeProbe」→「DiscInbox」へコピーする。アプリで取り込み、「原作を起動」から初回のゲーム画面を確認する。アプリを完全終了して開き直し、保持したディスクで再度起動する。続けて機内モード・Wi-Fiオフで起動を確認する。途中で止まった場合は最後に表示された文言を記録する。 [本人専用IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/0c605781349a3d68d58b88e4b155b87624b51034/builds/expanded-retail/0.1.1-b6-f58d7f1c6400-11d3e75800c9/OrreAssetFreeProbe-0.1.1-b6-unsigned.ipa)

## 2026年12月2日（日本時間） — 正本のCloud引き継ぎとbuild 6を照合

- Orre Expanded JPの非公開 `main` で `f549d520d0c3823dc447bb05969c262bae584265` を取得し、`docs/CLOUD_HANDOFF.md`、`docs/p1/CLOUD_DISC_IMPORT_CONTRACT.md`、build4のビルド結果とIPA検査記録を確認した。方針D-016に沿って端末内のFilesから取り込む。build4の公開ソース `91838253f8883b9a3ea5685df60216e46446cc0b` とMac Actionsの合格、IPA検査の版・サイズ・SHA-256も記録と一致した。 [build4のMac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46861782796)
- build 6（検証コミット `f58d7f1c6400ffa12ddd2d3940b188c2b3598b66`）は同一アプリ内の保存、取り込み取消、`active.json` の切り替え、読み取り専用fdの保持とDOLハッシュ再照合を契約どおり実装している。readerのSHA-256とZstandardの固定コミットはbuild4と一致した。Macの実測は原作552単位で **未解決0件**（FIFO・GX・OS・DVD・オーディオを含む全分類0件、その他のリンクエラー0件）。取り込み28項目、ディスク選択とエラー文言15項目、ヘッドレスMetal初期化とIPA検査が通った。 [build 6のMac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46863616289)
- 正本側のCloud検査は62件合格。外部ネイティブライブラリーを設定する4件はスキップ。ビルド補助の10件は全件合格。公開前検査129ファイル、全Gitオブジェクトの履歴監査とも指摘0件、`git fsck` は合格。契約との照合結果から、実機試験には検証済みの同じIPAを使う。
- **次にやること**。iPhoneでSideStoreから既存のOrreAssetFreeProbeを **0.1.1 / build 6** に更新する。端末に保存済みの北米版XD（GXXE01、rev0）のISO/RVZをファイルAppから「このiPhone内」→「OrreAssetFreeProbe」→「DiscInbox」へコピーし、アプリで取り込む。中断時の旧ディスク保持、原作の初回画面、終了・再起動後のディスク・自作pack/save保持、機内モード・Wi-Fiオフでの再起動を一度に確認する。画面、音、入力、起動段階の結果やエラー文言をテキストで受け取る。実ROMでの起動は未確認。 [本人専用IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/0c605781349a3d68d58b88e4b155b87624b51034/builds/expanded-retail/0.1.1-b6-f58d7f1c6400-11d3e75800c9/OrreAssetFreeProbe-0.1.1-b6-unsigned.ipa)

## 2026年12月2日（日本時間） — 取り込みボタンの案内とエラーを表示

- 検証コミットは `7e7612721bd8af294b89c21cc687efac3452521f`。本人のiPhoneで「端末内DiscInboxからディスクを取り込む」を押して反応が見えないとの報告。build 6のコードでは候補が空のときは画面内の文言だけを更新し、初回の保存領域確認に失敗するとボタンを無効化していた。build 7は押すたびに候補を確認し、空の場合はコピー先、準備や一覧取得に失敗した場合はエラーをポップアップで表示する。
- 原作552単位の厳格リンクは **未解決0件**（FIFO・GX・OS・DVD・オーディオを含む全分類0件、その他のリンクエラー0件）。Macで取り込み31項目、起動時のディスク選択とエラー文言15項目、ヘッドレスMetal初期化、IPA検査が合格した。空の一覧、準備エラー、再確認後の候補表示に使う一覧を合成試験で確認した。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46874060011)
- 実機用 **0.1.1 / build 7** のIPAを本人専用の非公開コミット `265893942a8ea8555518172963e7a129af6d15a9` に保存。4,537,323バイト、SHA-256 `9415b984dde52e246620b7c0123f03c39b849ece00b5d4aeca83312c54a28224`。実機上の表示と原作起動は未確認。
- **次にやること**。iPhoneでSideStoreから既存のOrreAssetFreeProbeをbuild 7へ更新し、「端末内DiscInboxからディスクを取り込む」を押す。候補が表示されたら選んで取り込む。ポップアップが表示された場合は見出しを確認する。ディスクを取り込めたら原作の初回画面、再起動後の保持、機内モードでの起動を確認する。 [本人専用IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/265893942a8ea8555518172963e7a129af6d15a9/builds/expanded-retail/0.1.1-b7-7e7612721bd8-9415b984dde5/OrreAssetFreeProbe-0.1.1-b7-unsigned.ipa)

## 2026年12月3日（日本時間） — iPhoneでの原作起動時の終了を調査

- 本人のiPhoneでbuild 7のディスク取り込みを確認。「原作を起動」を押すとアプリが終了し、再度開いたときの「前回の原作起動」は「原作を実行中／初回画面を待っています」だった。ディスク照合、OS・DVD・描画の初期化、初期化関数を通って原作の入口まで到達した。実機の解析データに該当アプリのクラッシュ記録は見つからず、終了原因の確定は保留。
- 検証コミット `504ccc500e1ce7ac536caceb89d6cad4c105ff42`。固定移植版の `COLO_XD_ARENA_HI` と同じ `0x81c00000` を原作実行時のアリーナ上限に使用する。旧上限 `0x81700000` との差は5MiB。DOLの検査・配置範囲と公称の物理メモリーは24MiB。描画・FIFO・音声・ゲーム初期化の24か所（100〜123）で番号と短い段階名を端末内へ記録する。
- 原作552単位の厳格リンクは **未解決0件**（FIFO・GX・OS・DVD・オーディオを含む全分類0件、その他のリンクエラー0件）。Macで合成データによるアリーナ配置と段階通知、ヘッドレスMetal初期化、取り込み31項目、起動時のディスク選択15項目、IPA検査が合格した。実ROMは本人のiPhoneでのみ試験する。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47011434790)
- **0.1.1 / build 8** を本人専用の非公開コミット `ee625c2d83672b2ac6b1b6b1f548aedbb3553e40` に保存。4,538,470バイト、SHA-256 `2ff4d70379e46da5a5a108e96253e974289d4cd9ce0ce23f2d50d9413b274637`。実機での原作起動と最初の画面は未確認。
- **次にやること**。本人のiPhoneで既存アプリをSideStoreからbuild 8へ更新し、取り込み済みのディスクで「原作を起動」を押す。終了する場合はアプリを開き直し、「前回の原作起動」の番号と文言を確認して次の調査を絞る。初回画面が出たら、アプリを開き直したときのディスク保持と機内モードでの起動を確認する。 [本人専用IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/ee625c2d83672b2ac6b1b6b1f548aedbb3553e40/builds/expanded-retail/0.1.1-b8-504ccc500e1c-2ff4d70379e4/OrreAssetFreeProbe-0.1.1-b8-unsigned.ipa)

## 2026年12月3日（日本時間） — GSgfxHaltInitのクラッシュ修正と起動ログの共有

- 検証コミットは `bc11c8736f58f61a272e317e5546fab49d3b10b2`。iPhoneのbuild 7で起きた `EXC_BAD_ACCESS` は、`GSgfxHaltInit` から呼ばれたコピー処理がゲーム内アドレス `0x802adcc8` をホストポインターとして読み取ったため。変換前の同関数に同じ問題が3件あった。コピー命令に渡すMEM1範囲の32ビット定数をホストのゲスト領域へ変換し、SDKのコールバックIDは32ビットのまま扱う。
- Mac CIでは本番と同じ変換済みの `GSgfxHaltInit` を原作ROMなしで実行し、自作データの3件のベクターコピー（116・52・52バイト）を照合した。iPhone向け原作552単位の厳格リンクは **未解決0件**（FIFO・GX・OS・DVD・オーディオを含む全分類0件、その他のリンクエラー0件）。IR回帰13件、無ディスクでの固定メモリー配置とMetal初期化、取り込み31件、ディスク選択15件、起動ログの保存・再表示・書き出し12件、IPA検査が通った。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47013438902)
- 追加照合では固定版の552単位を修正版の変換器で再生成した。libcとLLVM命令を合わせた直接呼び出し4,417件（`memcpy` 1,712、`memmove` 9、`memset` 2,696）で、明示的な未変換ゲストアドレス定数は修正前の `GSgfxHaltInit` の3件から修正後は0件。クラッシュログのコピー先は `0x7080000300`（ゲスト `0x80000300`）で、異常は116バイトを読むコピー元。例外ベクターを設置する処理は維持し、読み取り元のアドレスをゲストメモリーへ変換した。
- 起動の25か所と主要な結果を、各段階での経過秒とともに端末内へ記録する。ホームと原作画面の「起動ログ」で直近の1回を表示し、「共有」でテキストの写しを作る。アプリがログに書くのは版・ビルド番号、経過秒、定型の段階名と結果。端末、ファイル名、ROM、セーブ、署名情報は項目に持たない。
- 修正版は **0.1.2 / build 8**。本人専用の非公開コミット `d9c91483e4e4a2549579e92f8ae3561212bd1652` に保存した。4,544,329バイト、IPA SHA-256 `a22b079f462c515b2ff3f4c9a6b80b5a2f5def4923cf3de473c9cb06f4575bdb`。iPhoneの実ROMによる最初の画面、画面からの共有操作は未確認。
- **次にやること**。SideStoreで **0.1.2 / build 8** に更新し、取り込み済みのディスクで「原作を起動」。止まったらアプリを開き直し、「起動ログ」→「共有」で `Orre-startup-log.txt` を受け取る。初回画面に到達したら、音・入力、再起動後の保持と機内モードでの起動を確認する。 [本人専用IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/d9c91483e4e4a2549579e92f8ae3561212bd1652/builds/expanded-retail/0.1.2-b8-bc11c8736f58-a22b079f462c/OrreAssetFreeProbe-0.1.2-b8-unsigned.ipa)

## 2026年12月3日（日本時間） — iPhone build 8のXFB用FIFO初期化停止を修正

- iPhoneの **0.1.2 / build 8** では最後の起動ログが「124　例外ベクターを準備」だった。後から届いたbuild 8自身の解析ログで、例外ベクターの処理を通過後、`GSgfxRenderInit` → `orre_xd_GXInitFifoPtrs` → `rejected` で `SIGABRT` と特定した。原作はこのFIFOを独自の初期化関数で準備するため、移植側に記述子が登録されていなかった。
- 実装修正は `054671cda594eb86d47e237c2b0ebb3d17d49d9a`。合成試験にホストを渡す修正を含む最終検証コミットは `39cc92ad91f55723440cadc005158b48dcbc9cd5`。原作が作ったビッグエンディアンの記述子を検証して登録する。XFB向けの一回分のコマンドは原作の公称値64KiBを維持し、実際の描画側の読み出しは96バイトに制限する。別記述子からも同じ範囲で実行し、GP側を接続した時点で確定済みのコマンドを処理する。通常の循環FIFOの折り返しと合わせて確認した。
- iPhone向けの原作552単位の全体厳格リンクは **未解決0件**（FIFO・GX・OS・DVD・オーディオを含む全分類0件、その他のリンクエラー0件）。Macで原作のFIFO初期化関数と同じ経路を使い、96バイトの処理、範囲外の拒否、完了通知、通常リングの折り返しを合成データで確認。既存回帰のFIFO 374項目、SDK 298項目、通知・保存128項目が合格した。初回のMac起動試験は各段階の通知先を試験へ渡しておらず失敗した。通知先を用意した再実行で、例外ベクター試験、FIFO接続試験、ログ12項目、IPA検査が合格。 [修正版のMac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47018532523) [既存のMetal・FIFO回帰](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47017448753)
- **0.1.2 / build 9** を本人専用の非公開コミット `aa674d7e0ca5aa962d1a56ea34846adfd86f255b` に保存。4,545,353バイト、IPA SHA-256 `77780e84e44c56a2c2bcf04750a7ea349f40894a3932fa44c56b823c83a4e5ef`。例外ベクターと後続の描画初期化を分け、起動の38か所をログに記録する。実機での初回画面は未確認。
- **次にやること**。SideStoreからbuild 9に更新し、取り込み済みのディスクで「原作を起動」。初回画面が出れば入力・音、再起動後の保持、機内モードでの起動を確認する。閉じる・止まる場合は、アプリの「起動ログ」からbuild 9のテキストを取得し、最後の段階を調べる。 [本人専用IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/aa674d7e0ca5aa962d1a56ea34846adfd86f255b/builds/expanded-retail/0.1.2-b9-39cc92ad91f5-77780e84e44c/OrreAssetFreeProbe-0.1.2-b9-unsigned.ipa)

## 2026年12月3日（日本時間） — iPhone build 9の描画計測初期化停止を修正

- iPhoneの **0.1.2 / build 9** はXFB用FIFOの初期化を通過し、「134　描画計測を初期化」の直後に終了した。実機の解析ログで `GSgfxPerfbarInit` → `GSgfxTokenSetDrawSyncCBFunc` → `colo_fn` の `SIGABRT` を確認した。固定版の `PERFSetDrawSyncCallback`（`0x800d033c`）は原作から関数アドレスで参照されるため、直接参照だけを扱うリンク診断の未解決一覧には出なかった。
- 修正コミットは `56679bbb8251d165123a9a94151dede70d7a5f43`。固定アドレスに描画同期の設定関数を登録し、既存の原作GPU経路を通じて完了トークンを届ける。起動ログに計測処理の初期化（138）と通知先の登録（139）を追加した。
- Cloudの合成試験では、変換済みの原作初期化処理で該当アドレスを抜いた場合に `SIGABRT` を再現した。登録後にGPUの完了トークンを原作が受け取り、追加した2つの起動段階を記録した。関数表の検査40項目、接続生成の13項目、共通検査18項目が合格した。
- 初回のMac Actionsは、Metal追加前のリンク診断でbuild 9と同じ133件（描画・映像・描画計測119、FIFO4、未分類10、他の分類0件）とその他のエラー0件を確認した後、描画計測の関数数を9件とするCI条件で停止した。再検証コミット `55a252c88e1676f7315c6737f335c7c14fd70d8d` で同期設定を含む10件を照合するよう更新した。 [初回のMac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47025223073)
- GitHubのmacOS arm64ランナー不足でジョブが実行前に取り消されたため、同じコミットで再試行した。iPhone向け原作552単位の全体厳格リンクは **未解決0件**（FIFO・GX・OS・DVD・オーディオを含む全分類0件、その他のエラー0件）。Macで合成トークンが描画計測初期化後に原作へ届くことを確認した。ヘッドレスMetal初期化、ディスク取り込み31項目、ディスク選択15項目、起動ログ12項目、IPA検査が合格。 [合格したMac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47026363715/attempts/2)
- **0.1.2 / build 10** を本人専用の非公開コミット `641284d3d9c37320cc8d9c7c2c1c35daf8fdc4a0` に保存した。4,545,389バイト、IPA SHA-256 `27b381f323f43b8f4ceaf402c384c008ed950a58d8ea3aebd145484322abebf9`。iPhone上の初回画面は未確認。 [本人専用の検証記録](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/641284d3d9c37320cc8d9c7c2c1c35daf8fdc4a0/builds/expanded-retail/0.1.2-b10-55a252c88e16-27b381f323f4/build-report.json)
- **次にやること**。SideStoreでbuild 10へ上書き更新し、取り込み済みのディスクで「原作を起動」を押す。初回画面が出たら、音と操作、アプリ再起動、機内モードかつWi-Fiオフでの再起動を確認する。途中で止まった場合はアプリを開き直し、「起動ログ」→「共有」でbuild 10のログを取得する。 [本人専用IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/641284d3d9c37320cc8d9c7c2c1c35daf8fdc4a0/builds/expanded-retail/0.1.2-b10-55a252c88e16-27b381f323f4/OrreAssetFreeProbe-0.1.2-b10-unsigned.ipa)

## 2026年12月3日（日本時間） — iPhone build 10の材質クラス初期化停止を修正

- iPhoneの **0.1.2 / build 10** は描画計測を通過して原作メイン処理に入り、起動ログは「115　協調スレッドを初期化」まで記録された。端末の解析ログでは `HSD_MObjSetDefaultClass` → `hsdIsDescendantOf` → 材質クラス初期化 → `hsdInitClassInfo` → `colo_fn` で `SIGABRT`。親クラス `hsdMObj` の初期化関数 `MObjInfoInit`（`0x80255eb8`）の登録が欠けていた。
- 修正コミットは `81dca379d7894fc952e058bf62c0682cecb7d826`。固定版のシンボル表でコード領域と関数種別を照合し、同じソースに定義された原作ローカル関数を関数表へ21件追加した。一時停止処理からパーティクル初期化まで9段階を起動ログに追加した。
- Cloudの合成試験では、変換済みの材質クラス初期化で該当関数を外すと `SIGABRT` が再現し、登録後は材質クラスが既定値として登録されることを確認した。静的関数表検査40項目、接続生成13項目、共通検査18項目が合格。
- iPhone向けの原作552単位の全体厳格リンクは **未解決0件**（FIFO・GX・OS・DVD・オーディオを含む全分類0件、その他のエラー0件）。Macで合成クラスヘッダーを入力し、原作の材質クラスの継承初期化と既定クラスへの登録を確認した。ヘッドレスMetal初期化、ディスク取り込み31項目、ディスク選択15項目、起動ログ12項目、IPA検査が合格。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47037311464)
- **0.1.2 / build 11** を本人専用の非公開コミット `a1b14443a34a74bde09ef93245c528cb7eff7be9` に保存。4,546,328バイト、IPA SHA-256 `f26bdeb71bede3dd96404ffa16669b668b2cdf2f0a32e51b4b0b406d22ed712f`。iPhoneの実ディスクでの初回画面は未確認。 [本人専用の検証記録](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/a1b14443a34a74bde09ef93245c528cb7eff7be9/builds/expanded-retail/0.1.2-b11-81dca379d789-f26bdeb71bed/build-report.json)
- **次にやること**。SideStoreでbuild 11へ上書き更新し、取り込み済みのディスクで「原作を起動」を押す。初回画面が出れば、音と操作、アプリの再起動、機内モードかつWi-Fiオフでの起動を確認する。途中で止まった場合は「起動ログ」→「共有」のbuild 11のログで、最後の段階を確認する。 [本人専用IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/a1b14443a34a74bde09ef93245c528cb7eff7be9/builds/expanded-retail/0.1.2-b11-81dca379d789-f26bdeb71bed/OrreAssetFreeProbe-0.1.2-b11-unsigned.ipa)

## 2026年12月3日（日本時間） — 最初の描画で使うFIFOをまとめて検証

- 実機の **0.1.2 / build 11** は材質、入力、リソース、文字、ムービー、メニュー、デッキの初期化を経て最初の描画へ到達した。端末の解析ログではレイヤーを描画リストに積む途中で `GSgfxGPUSetFifoWritePtr` → `orre_xd_GXInitFifoPtrs` が `SIGABRT`。旧コードはCPUが選択中のFIFOの書き込み位置を確定後に戻す操作を拒否していた。Cloudで旧コードの拒否を再現した。
- 実装コミット `c0413c564f2554bdadf5471199da942250954714` と `5bdaaf2336c387dc1b37062a3eb5c866f6765fa7`。書き込み確定後のCPU記録位置の変更、同じリングを指すGP別記述子の同期実行、96バイトのXFB用FIFOの完了位置を元記述子へ戻す処理を接続した。未確定書き込み、範囲外、未読領域への書き込み、非同期での共有は禁止のまま検査する。
- Cloudの合成試験では、旧版で拒否された操作が修正版で成功し、その後に通常リング・折り返し・共有リング・XFBの完了通知を含む3サイクルを通過した。アプリの共有用起動ログに最初の描画リスト、GPU起動、XFB完了の段階と、FIFOの拒否理由を追加した。iPhone試験の前にMacで連続転送と既存の描画回帰をまとめて確認する。
- iPhone向けの原作552単位の全体厳格リンクは **未解決0件**（FIFO・GX・OS・DVD・オーディオを含む全分類0件、その他のエラー0件）。Macで原作のレイヤー送信、GP転送、ブレークポイント処理を実行し、空の描画パスとレイヤー・XFBの連続3サイクルを確認した。取り込み31項目、ディスク選択15項目、起動ログ12項目、IPA検査も合格。 [起動とIPAのMac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47043366939)
- 既存のMetal描画42項目、GX行列214項目、合成データによるGX描画とEFB/XFB 188項目、FIFO 374項目、FIFO SDK 298項目、通知・保存128項目、拒否条件10種類が合格。 [既存描画のMac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47043366922)
- **0.1.2 / build 12** を本人専用の非公開コミット `e2ee731f91ddce3037d7499ad0c7ab58fcc2044d` に保存した。4,547,930バイト、IPA SHA-256 `ccc798ae7c0416675a6cf91570c39f83a6dfff6810d16404a47de9eff33c5dcf`。実ディスクによる初回画面はiPhoneでの確認待ち。 [本人専用の検証記録](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/e2ee731f91ddce3037d7499ad0c7ab58fcc2044d/builds/expanded-retail/0.1.2-b12-5bdaaf2336c3-ccc798ae7c04/build-report.json)
- **次にやること**。SideStoreでbuild 12へ上書き更新し、取り込み済みのディスクで「原作を起動」。初回画面が出れば、音と操作、アプリの再起動、機内モードかつWi-Fiオフでの起動まで一度に確認する。途中で止まった場合はアプリを開き直し、「起動ログ」→「共有」でbuild 12のログを取得する。 [本人専用IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/e2ee731f91ddce3037d7499ad0c7ab58fcc2044d/builds/expanded-retail/0.1.2-b12-5bdaaf2336c3-ccc798ae7c04/OrreAssetFreeProbe-0.1.2-b12-unsigned.ipa)

## 2026年12月3日（日本時間） — build 12の実機で最初の描画完了通知へ到達

- 本人のiPhoneで **0.1.2 / build 12** は初めて強制終了せず、最初の描画リスト（経過0.223秒）、GPU処理（0.224秒）、画面バッファーの描画完了通知（0.225秒）まで到達した。その後は黒画面が続いた。音、操作、再起動と機内モードは確認待ち。
- 検証コミット `d81b643e10eeec5617279af06cf3bb9f6a1ee85c`。原作関数が生成したEFB→XFBコピーをFIFOに送り、原作の再走査コールバックによるVIのバッファー切り替えを通して、Metalから640×480の合成色を読み出せることを無ディスクで確認した。原作552単位のiPhone向け全体厳格リンクは**未解決0件**。FIFO、描画・GX、OS、DVD、音声を含む全14分類が0件、その他のリンクエラーも0件。Cloudの共通検査は18件合格。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47058138586)
- 原作の描画待ちが呼ぶ `OSYieldThread` で、実行可能な別スレッドがなくても、期限が来た再走査や描画完了の通知を先に処理するよう変更した。合成時計を使い、build 12の実装で期限後も再走査が進まないことを再現した。修正後は30・60・120fpsで再走査が進み、割り込みを無効にした場合は通知が保留されることを確認した。iPhoneで観察した黒画面との因果関係は実機で確認する。
- build 13の起動ログに、原作の描画後処理、再走査でのバッファー選択、最初の黒画面、Metalの画素取得、ロゴ表示などの段階を追加した。
- build 13の検証コミット `0304f9034ca2ec9fbba4426b31ad13db2dba759d`。原作552単位のiPhone向け全体厳格リンクは**未解決0件**。FIFO、描画・GX、OS、DVD、音声を含む全14分類が0件、その他のリンクエラーも0件。標準無料Mac Actionsで30・60・120fpsの再走査、FIFOの連続転送、VIからMetalへの合成画面の受け渡し、ディスク取り込み31項目、ディスク選択15項目、起動ログ12項目、iPhone用IPA検査が合格。別ジョブでOSスレッド62項目とアラーム60項目も合格。 [厳格リンク・起動・IPA](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47060066009) [OS基盤](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47060188486)
- **0.1.2 / build 13** を本人専用の非公開コミット `dcb113ff702cf311e63b2ad8ce55b12eee906d3f` に保存した。4,549,336バイト、IPA SHA-256 `1a3ac6e969ad1893a1d2269957c9ccd2ee930977c5d96d5037795dd8a7f57b33`。実ディスクで初回画面が表示されるかはiPhoneで確認する。 [本人専用の検証記録](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/dcb113ff702cf311e63b2ad8ce55b12eee906d3f/builds/expanded-retail/0.1.2-b13-0304f9034ca2-1a3ac6e969ad/build-report.json)
- **次にやること**。本人のiPhoneでSideStoreから既存アプリをbuild 13に上書きし、取り込み済みのディスクで「原作を起動」する。初回画面が出れば、音、操作、アプリ再起動、機内モードかつWi-Fiオフでの再起動まで一度に確認する。黒画面や強制終了が続く場合は、「起動ログ」→「共有」でbuild 13のログを1回確認する。 [本人専用IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/dcb113ff702cf311e63b2ad8ce55b12eee906d3f/builds/expanded-retail/0.1.2-b13-0304f9034ca2-1a3ac6e969ad/OrreAssetFreeProbe-0.1.2-b13-unsigned.ipa)

## 2026年12月3日（日本時間） — build 13の実機で原作のロゴ処理とバッファー切り替えへ到達

- **0.1.2 / build 13** の実機ログは、初期の黒い画素の取得（0.403秒）、原作のロゴ処理の開始（0.461秒）、描画後処理（0.510秒）、描画完了の通知（0.525秒）、再走査時の表示先切り替え（0.540秒）まで記録した。切り替え後にロゴの画素が得られたかは実機ログから確認できない。
- 初回の色付きフレームが得られるまで奇数・偶数両方の再走査を読み取り、初期の黒い画面はUIKitへ繰り返し送らないよう変更した。表示バッファーの画素をMetalから直接読む。切り替え後の最初の読み出し、3秒・15秒時点の映像通知と画素取得の回数、再走査・フェード・警告画面・ディスク読み込みの段階を起動ログに追加した。
- build 14の検証コミット `edaac3faa1b3d7bedfd1d9d4e5af453640ef0e23`。Macで黒→緑→紫→緑を二つの画面バッファーで切り替え、Metalから全4画面の画素を期待順に取得した。原作552単位のiPhone向け全体厳格リンクは**未解決0件**。FIFO、描画・GX、OS、DVD、音声を含む全14分類が0件、その他のリンクエラーも0件。取り込み31項目、ディスク選択15項目、起動ログ12項目、iPhone用IPA検査に合格。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47063183447)
- **0.1.2 / build 14** を本人専用の非公開コミット `5309c5529a1e94df93f238ec79379af31cb6ac10` に保存した。4,550,393バイト、IPA SHA-256 `909d4b2577917b05e9ea82f68f0b152df2ea99e145b8d7675f05bd90cc1130c2`。実ディスクからの画面表示はiPhoneで確認する。 [本人専用の検証記録](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/5309c5529a1e94df93f238ec79379af31cb6ac10/builds/expanded-retail/0.1.2-b14-edaac3faa1b3-909d4b257791/build-report.json)
- **次にやること**。本人のiPhoneでSideStoreからbuild 14に上書きして、取り込み済みディスクで「原作を起動」する。黒画面が続く場合は20秒ほど待ち、「起動ログ」→「共有」からbuild 14のログを1回取得する。ロゴや警告画面が出た場合は表示内容を確認する。 [本人専用IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/5309c5529a1e94df93f238ec79379af31cb6ac10/builds/expanded-retail/0.1.2-b14-edaac3faa1b3-909d4b257791/OrreAssetFreeProbe-0.1.2-b14-unsigned.ipa)

## 2026年12月3日（日本時間） — 音声読み込みと並行する再走査のFIFO拒否を修正

- **0.1.2 / build 14** のiPhoneログでは、最初の黒画面の後も15秒時点まで映像通知929回、画素取得927回が続いた。警告画面の処理を抜け、63.371秒にロゴを開く処理、63.471秒に音声再生の準備に達し、63.555秒に終了した。
- 実機のクラッシュでは音声読み込みの補助スレッドが割り込みを復帰した際、再走査の後処理からXFBコピーに入り、`GXGetFifoSize` がFIFOの借用を拒否した。描画を初期化したネイティブスレッドに借用を限定していた箇所を、原作のスケジューラーが実行権を渡しているスレッドにも対応させた。メモリーの取得と解放は初期化したスレッドが行う。黒画面の切り分け用に、65秒までの待機状況と直近フレームの描画回数を記録する。
- build 15の検証コミット `06fd3f79ce677010cafed1abcaca9d3bd2936894`。Cloudでは旧版の借用拒否と、修正後の補助スレッドからのFIFO照会成功を再現した。Macでは原作の再走査コールバック、XFBコピーとFIFO完了通知を補助スレッドで通し、Metalで5画面目の合成色を確認した。原作552単位のiPhone向け全体厳格リンクは**未解決0件**。FIFO、描画・GX、OS、DVD、音声を含む全14分類と、その他のリンクエラーとも0件。取り込み31項目、ディスク選択15項目、起動ログ12項目、IPA検査も合格。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47074200061)
- 補助のMac検証でOSスレッド62項目、アラーム60項目、GX描画188項目、FIFO374項目、SDK298項目、通知・保存128項目、未登録スレッドを含む拒否条件を確認した。旧検証アプリの梱包は、実行結果のSDK298項目と梱包設定の274項目が一致せず停止した。 [OS・アラーム](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47074458917) [GX・FIFO](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47073636800)
- **0.1.2 / build 15** を本人専用の非公開コミット `2b27f79c52832a9d399aa7735922c7d91f2635a9` に保存した。4,551,116バイト、IPA SHA-256 `67ff448dfb146ff141a8aa9e316334a6950488bbe6896df39f2eb6463e5ad9cd`。実機でクラッシュ箇所を通過することと、黒画面の解消は確認待ち。 [本人専用の検証記録](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/2b27f79c52832a9d399aa7735922c7d91f2635a9/builds/expanded-retail/0.1.2-b15-06fd3f79ce67-67ff448dfb14/build-report.json)
- build 15の実機試験依頼は取り消し。実機試験はbuild 18に集約する。

## 2026年12月3日（日本時間） — 警告・ディスク・フェード・音声をまとめて検証

- build 14の63秒台の終了は、build 15の再走査中のFIFO修正で対処した。配布済みのbuild 15を保持し、今回の検証と診断はbuild 16にまとめる。原作の警告は入力がない場合に約60秒で先へ進む。
- 警告の時間切れ・フェード・無音から非ゼロPCMへの変化を合成状態で検査する。DVDは合成ディスクで存在しないファイルと非同期読み込みを検査する。15・30・60・70秒時点にゲームの到達段階、画面、音声の最新段階を記録する。音声キューの開始に失敗したときはバッファーに空きがなくても再試行する。
- build 16の検証コミット `308d991a25e20f6fc10bcde13db8326a6be89964`。標準無料Mac Actionsで原作552単位を再生成し、iPhone向けの全体厳格リンクは**未解決0件**。FIFO、描画・GX、OS、DVD、音声を含む全14分類とその他のリンクエラーが0件だった。警告の時間切れ、ロゴのフェード完了、合成PCMの音声DMA、MetalとXFB画素の受け渡し、ディスク取り込み31項目、ディスク選択15項目、DVDなど234項目を2周、起動ログ16項目、IPA検査に合格した。Cloudの疑似AudioQueueでも開始失敗後に6バッファーが埋まるケースを再現し、再試行と停止後の再開を確認した。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47076051849)
- **0.1.2 / build 16** を本人専用の非公開コミット `8995ee91c989fb82e8d7f91bd8b1527d0aa86976` に保存した。4,551,860バイト、IPA SHA-256 `19d2c49fc3eacf62d69d1443ad507868c0486e71a92e96f535b4704638b0d821`。実ディスクの画面とBGM・効果音の出力はiPhoneで確認する。 [本人専用の検証記録](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/8995ee91c989fb82e8d7f91bd8b1527d0aa86976/builds/expanded-retail/0.1.2-b16-308d991a25e2-19d2c49fc3ea/build-report.json)
- build 16の実機試験依頼は取り消し。実機試験はbuild 18に集約する。

## 2026年12月3日（日本時間） — 起動後の描画レイヤー変更とFIFOの再利用

- build 16のiPhoneでは63.673秒にiOS音声キューが開始し、63.763秒に音声サンプル読み込み、64.208秒にロゴのフェードアウト待ちを通過した。64.225秒に `GXInitFifoPtrs` が記述子を拒否して終了した。黒以外の映像、BGM・効果音の出力に到達した記録はない。
- 解放済みの描画レイヤーのFIFOを、別の大きさのFIFOとして再利用すると、以前の登録と重複しbuild 16と同じメッセージになることを合成状態で再現した。旧版の実機ログでは拒否条件の内訳は得られていない。変換した原作のレイヤー破棄処理から解放直前に呼び出し、元の記述子と同じ領域を参照するGPU・保存記述子をまとめて外す。Cloudでは読み取り・完了通知が残る場合の拒否と、完了後の再利用、別FIFOと固定のXFB用FIFOの維持を確認した。
- build 17の検証コミット `34ab3eaa2b93653ab5b645672237a7a06418eba8`。標準無料Mac Actionsで552単位を再生成し、iPhone向け厳格リンクで**未解決0件**。FIFO、GX・描画、OS、DVD、音声を含む全14分類とその他のリンクエラーが0件。FIFOの解放・再利用後のGPU転送、MetalとXFBの画面転送、警告とフェード、合成PCM、取り込み31項目、ディスク選択15項目、DVDなど234項目を2周、起動ログ16項目、IPA検査に合格した。Cloudでは変換済みデストラクターの2か所で、元の解放処理より前にFIFOが登録から外れ、両方の領域を再利用できることも確認した。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47086391728)
- **0.1.2 / build 17** を本人専用の非公開コミット `576181b8e237d3b36c241ad82194181641811be0` に保存した。4,552,104バイト、IPA SHA-256 `a30654e09934c1770e94bf8c474e785f7d9297bea7d7c1d45cc91410540cee3c`。 [本人専用の検証記録](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/576181b8e237d3b36c241ad82194181641811be0/builds/expanded-retail/0.1.2-b17-34ab3eaa2b93-a30654e09934/build-report.json)
- build 17の実機試験依頼は取り消し。実機試験はbuild 18に集約する。

## 2026年12月3日（日本時間） — build 18の統合診断

- iPhoneの再試験はbuild 18の1回に集約する。build 16では警告・ロゴの表示経路が動いても黒画面が続いた。音声キューの開始とロゴのフェード完了後、`GXInitFifoPtrs` が記述子を拒否して終了した。build 17の実機試験は未実施。
- 診断の既定はON。設定のスイッチは次回起動から反映する。FIFO/GXの拒否と描画待ちタイムアウトの最初の10件は、経過時刻、呼出し元（シンボル名または実行イメージ内の位置）、読み取れるFIFO記述子の項目、判定理由を起動ログに保存する。
- `GXInitFifoLimits` は既に一致する記述子のwatermarkだけを保持する。失敗時は値を書き換えていない。`GXInitFifoPtrs` は登録済みで未接続かつ未読のないFIFOに、同じ読取・書込位置が不正に渡った場合だけ、旧位置の空リングを保持する。描画待ちタイムアウトは既存の`GXAbortFrame`を通して破棄する。
- FIFOの所有権が失われた場合、使用中・未読あり・未登録の記述子、出力先や保存先の範囲違反、描画状態の再初期化の失敗、接続・通知処理の失敗は終了する。返す値や読み始める位置を安全に決められないため。FIFOの破棄に失敗した場合も終了する。GX描画部が頂点の解釈やコマンド領域の確保で終了する場合は、継続できない理由を同じログに保存する。診断OFFでは従来の失敗時の終了を維持する。
- VIの再走査ごとの機会に、約1秒単位でフレーム総数、1フレーム当たり描画数の範囲、描画合計、TEVの書込回数・有効段数・設定ハッシュ、テクスチャ読込指示と変換不可数・アップロードを記録する。各区間の最初の表示コピーでクリア前のEFBとコピー後のRGBA8 XFBを測り、VIが選んだアドレス・黒指定・表示先XFBの色画素数と比較する。保存するのは数値だけ。
- 画面のタップは、警告の入力処理があとから1回だけAボタンとして消費する。そのときに実際の入力到達を記録する。
- Codex CloudのLinuxで共通検査とIR・シンボル接続の検査が合格した。合成のFIFOで旧状態の保持と10件の上限、固定版の生成IRで警告画面へのA入力を確認した。OpenGLの無ディスク試験で、黒・有色のEFB→XFB、TEVで合成したテクスチャの期待色2016画素、未登録XFBの判別を確認した。
- エンジンコミット `43c4864578ab2abb7bd31323dc14452e0ece8e0e`。原作552単位をMacで再生成し、iPhone向け厳格リンクは**未解決0件**。FIFO、GX・描画、OS、DVD、音声を含む全14分類が0件。 [標準無料Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47111701245)
- ディスクなしのMacで、空の未接続FIFOの位置・watermarkの保持、11件目以降の診断の抑制、接続中FIFOとGX描画部の安全な停止、診断OFF時の挙動を確認した。合成の黒・有色画素のEFB→XFBコピー、2つのXFBのVI切替、TEV書込とテクスチャの範囲内・範囲外、警告画面のA入力も合格。原作の初回画面と音は実機で確認する。
- **0.1.2 / build 18** を本人専用非公開コミット `16faf63625d71da9df0ab5ef95200c1c6894e3b9` に保存し、検査済みIPAの版・ハッシュ・バイト数を確認した。4,553,673バイト。SHA-256 `2f5d465b82fe1f01e6f704e4b7547c601fa1771431808ca0354fb755b37d56e4`。 [本人専用IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/16faf63625d71da9df0ab5ef95200c1c6894e3b9/builds/expanded-retail/0.1.2-b18-43c4864578ab-2f5d465b82fe/OrreAssetFreeProbe-0.1.2-b18-unsigned.ipa)
- build 18の実機試験を実施した。共有ログの観測を次の記録に反映した。

## 2026年12月4日（日本時間） — build 18の実機結果とbuild 19の修正

- build 18のiPhoneでは黒画面と無音が続き、72.927秒のストリーム音声要求の直後にログが途切れた。64.350秒のBGM要求と64.922秒の非ゼロPCM生成までは確認した。警告のA入力の受け付け記録がなく、約63秒で警告の時間切れを通過した。
- 警告中はテクスチャ指示120件/秒すべて物理アドレス0でアップロード0件、警告後も同じ状態が続いた。EFBは0/337,920色画素。VIは黒指定なしでコピー先のXFBを選択し、画素取得まで進んでいた。
- 固定版のGX状態ライターはテクスチャ記述子の12バイト位置をGPUの画像ベースとして読む。ホスト描画部の記述子ではそこがTLUT番号だった。原作からの8種類のGX呼び出しを、ビッグエンディアンの原作形式とネイティブ描画部の間で変換する。Macでは合成RGBA8とパレット記述子の配置を確認し、記述子のBPワードをFIFOへ渡してXFBの期待色を検査する。
- 明示的なiOS音声セッション、AudioQueueの事前バッファーと再開確認、非ゼロPCMのバッファー返却を記録する。ストリーム要求の前後を記録し、間接呼出し拒否時には関数アドレスとアプリ内の呼出し位置を残す。実機の終了原因と音声の聴取は未確認。
- Cloudで追加の合成試験に合格した。原作形式の記述子からBPの画像アドレスを送り、XFBから期待色2,016画素を取得した。音声キューは事前バッファー、非ゼロPCM返却、停止後の再開を確認した。固定版のストリーム要求は既開リソースの合成データで左右チャネル割当と非同期要求の復帰まで通った。
- 検証対象のコミットは f1dbbf10c6c69d9ae1ab1808d1165a09eb185e16。標準macOS 15のランナーを割り当てられず、ジョブ開始前に終了した。標準macOS 26でも検証を再試行する。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47184199087)
- 標準macOS 26で再生成とiPhone向け厳格リンク（全分類0件）を確認した。Mac合成試験用のObjective-C++コードでGX SDKの型名が衝突したため、試験本体をC++に分離した。修正版はmacOS 15のランナーが先に割り当てられたため、待機中のmacOS 26ジョブは取り消した。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47188935203)
- エンジンコミット 3c798c27a832c097b80805e937bf0f253c0f9afe。標準無料のMac Actionsで原作552単位を再生成し、iPhone向け厳格リンクは**未解決0件**（FIFO、GX、OS、DVD、音声を含む全14分類）。Macの無ディスク試験で原作形式のテクスチャ記述子からFIFOを経由して期待色を描画できることを確認した。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47189627555)
- **0.1.2 / build 19** を本人専用非公開コミット 9454d157f73cde72c7d615e3733dd0c79a9c8d76 に保存した。4,555,396バイト、SHA-256 6ad59cb995a5d7b39bb83a9e6fea48cfb95b548b0c0316f30073ff6672c93306。 [本人専用IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/9454d157f73cde72c7d615e3733dd0c79a9c8d76/builds/expanded-retail/0.1.2-b19-3c798c27a832-6ad59cb995a5/OrreAssetFreeProbe-0.1.2-b19-unsigned.ipa)
- build 19の実機試験は完了した。画面は黒、BGM・効果音は聞こえず、アプリは強制終了した。

## build 19の実機結果

- 6.708秒に警告画面がA入力を受け取り、7.259秒には次の起動処理へ進んだ。警告中のテクスチャは非ゼロのアドレスへ変換され、アップロードも記録された。計測したEFBは引き続き色画素0/337,920、XFBとVIの表示バッファーも色画素0件だった。
- 従来のMac試験は合成三角形を描画する。Cloudで追加した無ディスクのOpenGL試験では、警告画面に近い2D投影・深度・アルファ合成を使い、合成テクスチャを貼った四角形が期待どおり1,024画素を描画した。固定版の警告画面の描画リストを経由したiOS Metalでの描画は未確認。
- 8.544秒にiOS音声キューが非ゼロPCMを含むバッファーを返却した。音量と継続的な音声出力はこの記録から確定できない。最後の16.536秒にはストリーム音声のサンプル転送要求から復帰した。非同期完了処理の実行と強制終了の直接原因は未確認。
- build 19の最後の起動記録は16.536秒のストリーム音声転送要求からの復帰。その後に受領した解析データで、原作スレッドの `_sndStreamGetDataCallback_START` → `sndStreamARAMUpdate` の読み取りで発生した `EXC_BAD_ACCESS / SIGSEGV` を特定した。
- クラッシュ命令はベースアドレスに `0x40000000` を加え、マップ済みの32 MiBを外れた番地から読み取っていた。固定版MusyXではストリーム種別1の予測値を読む際、キャッシュ済みアドレスを同じ差分で非キャッシュ別名へ変換する。既存のビルド20の変更にこの経路の修正は含まれていない。この一件は音声更新中の終了原因として記録し、黒画面や聴取不能の原因は引き続き未確認。

## 2026年12月4日（日本時間） — 初回映像と一括報告

- build 19では、警告画面の入力とテクスチャ転送が通った一方、計測したEFBが黒のままだった。最初の確認点は、GXのバッチと実際にMetalでエンコード・完了した描画の間。
- GXBegin、FIFO記録と再生、リスト、primitive、頂点、バッチ、Metalエンコード、拒否理由、提出と完了を計測する。GXの画面コピーでフレーム番号を付け、Metalのシリアル、画素採取先、VIの再走査、UIKitへの反映を照合する。各段階の単位が異なり、複数のprimitiveを一つのバッチにまとめる場合がある。現在のiPhone表示はUIImageView経由。
- 警告画面に近い自作2Dリストに、原作形式のGXテクスチャ記述子、正射影、頂点色、TEV、アルファ合成、深度、カリング設定、シザーを組み合わせる。CloudのOpenGLでは期待色1024画素を確認済み。MacはGPU完了番号とEFB、XFB、VIの一致も検査する。 [先行Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47234841032)
- Cloudで色書き込み無効と完全透明テクスチャの両方を試し、アップロードと描画命令があってもEFBが黒になることを再現した。色書き込み、テクスチャの色とαの標本、TEV順、シザー、深度と合成の設定を追加した。自作2Dの3条件でVIが同じXFBを選ぶところまで確認した。build 19の黒画面の直接原因は未確認。
- 取り込み済みの固定版ディスクで自動起動し、同一buildの実行中・中断記録が残っていれば報告を開く。報告はバックアップ対象外に原子的に保存する。自作のMac試験では報告の再読込、前回の実行ID・段階、書き込み拒否、画素の縮小・画像欠落、90秒計測と既存saveの保存形式を確認する。
- 報告は本人が共有する1つのHTML。縮小画像はゲーム画素のみで最大7枚、音声はRMS・ピーク・非ゼロ率とキューの数値を含める。Mac試験は標準の無料Actionsと自作素材で実行する。
- エンジンコミット `03d8b82e9312dde1a15f37608bfa83ce37fa0440` のMacで、原作552単位のiPhone向け厳格リンクは未解決0件。自作2Dの3条件のMetal完了、EFB・XFB・VI、ディスク取り込み31件、起動ディスク選択15件、DVDと実行基盤234件、既存保存25件は合格した。90秒タイマーの検査は97秒の待機内に通知が届かず、IPA生成へ進まなかった。経過時刻を一つの開始点から算出し、タイマーの許容遅延を100ミリ秒に指定して再検証する。 [Mac結果](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47237033656)
- 最終エンジンコミット `87c97bf873fbfab603cab80876f18afb50f6478f`。標準無料のMac Actionsで合格。警告画面相当の自作2DリストはFIFO、Metalの描画完了、EFB、XFB、VIを通過した。色書き込み無効と完全透明の試験では黒の原因を個別に記録した。90秒時点と中断後の再読込を含む起動報告35項目、取り込み31項目、ディスク選択15項目、DVD・実行基盤234項目、保存25項目、IPA検査に合格した。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47238259671)
- 原作552単位のiPhone向け厳格リンクは未解決0件。内訳はFIFO、戦闘拡張、通信対戦、行列・ベクトル、音声・ARAM/DSP、メモリーカード、OS・CPU・キャッシュ、入力・シリアル、描画・映像・描画計測、DVD、リソース・文字・モデル、原作C++・ランタイムABI、XD固有連携、未分類の全14分類が各0件。
- **0.1.2 / build 20** を本人専用非公開コミット `edaab9bfb930dffcc9ff3c5b76c93032f3d512d6` に保存した。4,572,216バイト。SHA-256 `d80ba7d8365a80a515933e58fbac9d8261348ef9f1dbc25aaa6a31c47719fc32`。保存されたIPAのハッシュ、ZIP CRC、版、バンドルID、固定版の情報、実行ファイルのハッシュを照合した。原作の初回画面、聴取できる音、実機での終了原因は確認待ち。 [本人専用の検証記録](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/edaab9bfb930dffcc9ff3c5b76c93032f3d512d6/builds/expanded-retail/0.1.2-b20-87c97bf873fb-d80ba7d8365a/build-report.json)
- build 20のiPhone試験は実施済み。受領した単一報告の結果は下記「build 20の実機結果とbuild 21候補」を参照する。 [本人専用IPAの履歴](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/edaab9bfb930dffcc9ff3c5b76c93032f3d512d6/builds/expanded-retail/0.1.2-b20-87c97bf873fb-d80ba7d8365a/OrreAssetFreeProbe-0.1.2-b20-unsigned.ipa)

## 2026年12月4日（日本時間） — ストリーム音声更新の回帰検査

- build 19で `sndStreamARAMUpdate` の参照がデータ窓を外れ、表示の観測が途中で終わった。`streamHandle` と `sndStreamARAMUpdate` のADPCMヘッダー読み取りが、すでにホストのデータ窓へ変換されたアドレスに `0x40000000` を足していた。固定版のこの2命令で同じバッファーを読み、ビッグエンディアンと予測係数・スケールの抽出を維持する。DMAのアドレス変換とフラグ演算は従来の経路を使う。
- 無ディスクのLinuxで、変換済み `sndStreamARAMUpdate` を既存のゲストメモリーに接続した。修正前は `SIGSEGV` を再現。修正後は合成ADPCMヘッダーを `0x57`、書き換え後に `0x61` と読み、バッファーのないPCMではADPCMヘッダーを参照せず復帰した。共通検査18件とIR変換14件が合格。
- 無ディスクの標準macOS 15で、同じストリームのADPCMヘッダー読み取り、合成PCMの音声DMA、警告画面相当の自作2DリストのMetal描画完了とVI出力が合格。原作552単位のiPhone向け厳格リンクは全14分類で未解決0件。対象は `631d30263568e05df66e090e64d2285b021c77ff`。 [標準無料Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47265021776)
- このMac検査ではIPAを生成せず、既存build 20の実機結果を待った。

## 2026年12月4日（日本時間） — build 20の実機結果とbuild 21候補

- build 20の復元された単一報告を受領。30.813秒に警告画面でA入力を確認し、40.674秒・起動193（ストリーム音声のサンプル転送の呼出しから戻った）が最後の記録。build 19の終了直前と同じ段階で、上のADPCM修正を含むソースより前の版。今回の終了命令は解析データ未確認。60秒・90秒には未到達。
- 警告画面の安定時は頂点1,200/1,200、描画300、GPU完了63、GPUエラー0を約1秒窓で記録。テクスチャーには非ゼロの色とアルファがあり、選ばれたXFBでVI黒指定なし。採取したEFB・XFB・表示先の色画素は0で、UIKitに画像が渡った回数も0。音声は32.623秒に非ゼロPCMを送信し、34.035秒にRMS 0.093818・非ゼロ99.94%・キューエラー0。スピーカーからの聴取は未確認。
- 原作レイヤーが位置行列27番に渡すビッグエンディアンの単位行列を、ネイティブGXがホスト形式で読んでいた。単位成分がほぼ0になり、四角形の頂点が同じ位置に集まる。固定版の原作呼出し7種類に対して、位置・法線・テクスチャー・投影の入力と、投影・ビューポート・座標の出力をゲスト形式との境界で変換する。ホストで生成した行列は既存GX経路を使う。
- Linuxの固定描画部で、原作と同じ行列番号27とXF投影、640×480、自作I4の四角形を使い、旧経路ではアップロードがあっても色画素0、修正後はEFBとXFBで各83,424色画素とVI出力を確認した。既存3ケースも合格。原作552単位から生成した静的接続で7種類の切替を確認し、入出力8呼出しの合成検査で2×4の読込境界と出力の隣接領域を確認した。
- エンジンコミット `8f5e98e37ce4b456b085819df7a2dee12cbc123d` の標準無料macOS 15で、原作552単位のiPhone向け厳格リンクは**全14分類で未解決0件**。自作I4でのMetal描画完了・EFB・XFB・VI、ADPCMヘッダー読み取り、合成ディスク、90秒報告の35項目が合格した。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47268392681)
- **0.1.2 / build 21** を本人専用非公開コミット `946b6a7f13ac60ce17ea7dfa71c9a329ed32d772` に保存した。4,573,354バイト。SHA-256 `3cf35c0c2b2f52d9dedd72470e3392cfd503e36b01d1cba98f147af939f20b8d`。配置されたIPAの版・ID・同梱ファイル・ZIP CRCと実行ファイルのハッシュを照合した。 [本人専用の検証記録](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/946b6a7f13ac60ce17ea7dfa71c9a329ed32d772/builds/expanded-retail/0.1.2-b21-8f5e98e37ce4-3cf35c0c2b2f/build-report.json)
- build 21の実機試験を実施済み。結果は下記を参照。 [本人専用IPAの履歴](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/946b6a7f13ac60ce17ea7dfa71c9a329ed32d772/builds/expanded-retail/0.1.2-b21-8f5e98e37ce4-3cf35c0c2b2f/OrreAssetFreeProbe-0.1.2-b21-unsigned.ipa)

## 2026年12月4日（日本時間） — build 21で原作初回表示と音を実機確認

- **D-018の初回表示条件に到達**。iPhoneで手元の北米版XD（GXXE01 rev0）を起動し、本人が原作の画面表示と音を確認した。2.333秒に初回画面を受信し、3.001秒にVI表示先で黒以外の画素27,060件、UIKitへの反映21回を記録。4.003秒の計測でもEFB・XFB・VIの各段階で27,060件を記録した。6.102秒に原作の警告画面がA入力を受け取った。
- 7.554秒にBGMを要求し、7.909秒に非ゼロPCMを音声キューへ送信した。15.930秒に、前回の最後の記録だったストリーム音声のサンプル転送呼出し（起動193）から復帰。その後も表示リストの処理、画面更新、音声出力を継続した。30.346秒にUIKit反映824回、VI表示先の黒以外の画素282,082件、直近のMetalエラー0件。30.347秒に非ゼロPCM 99.98%・音声キューエラー0件を記録した。
- 報告の範囲は30.347秒までで、共有時点の状態は実行中。60秒・90秒までの継続、通常のゲーム操作、セーブと再起動後の復帰、オフライン動作は実機未確認。ソース `8f5e98e37ce4b456b085819df7a2dee12cbc123d` の厳格リンクは552単位、全14分類で未解決0件。 [同じソースのMac検査](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47268392681)
- D-017の実験ブランチをbuild 21のソースと照合した。現行の生成処理は実行用の参照がGC6E01であることを要求し、XDの起動はGXXE01を参照する。実行用の参照を共有したまま切り替えるとXDの自動起動に影響する。
- 上記の実機結果を比較基準とする。現在の作業順と試験状況は下記を参照。

## 2026年12月4日（日本時間） — XDの通常操作と2タイトルの実行準備

- 本人の指示で、XDの90秒継続・通常操作・セーブ復帰・機内モード、北米版コロシアム（GC6E01）の起動、D-017の順に進める。iPhoneでの確認はXDとコロシアムの検査項目が揃ってから1回。
- XDのタッチスティック、十字キー、決定・取り消し・Start・補助ボタンと、外部コントローラーの入力を原作のPAD経路へ接続した。合成試験では短い押下、保持、座標入力、切断・中断時の解除を確認。複数回のPAD読み取りで失われていた短いタップを、原作がフレームの入力を取り込むまで保持する修正を `4960993` に含めた。カード保存は別プロセスで再読込し、ローカル同期・失敗時の保全を含む109項目が合格。報告はタイトル、メニュー選択、主人公の入力処理、カード転送、起動時の端末の通信経路と前回までの要点を保存する。ゲームのセーブ完了は、実機で再起動して保存地点に戻る操作で確認する。 [統合ソース](https://github.com/kyomasakilapi-create/orre-ios-native-probe/tree/4960993)
- 統合候補 `4960993` の標準Mac無ディスク試験は90.011秒を完走した。Metal完了639フレーム、非ゼロPCM 1,402,560サンプルが一致し、通知の最長間隔は映像0.250秒、音声0.226秒だった。起動報告47項目、iPhone向け厳格リンク552単位で未解決0件、検査用IPAにも合格。Linuxでは90.001秒、896フレーム、非ゼロPCM 5,710,720サンプル、入力の押下・解放それぞれ448回を確認した。最初のMac試験は処理件数が下限に届かなかったため、各観測区間の出力内容と通知間隔を測定し、2.150秒の合成停止を検出することも確認した。 [統合ソースのMac検査](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47276401896)
- 同じ統合候補のMac合成試験で、取り込み・切替・パック生成146項目、選択したディスクの版照合21項目、DVDとOSの起動基盤234項目をタイトルごとに確認した。XDの資源を解放した同じプロセスでコロシアムの合成ディスクへ切り替えた。D-017の比較用GC6E01と素材用GC6J01を分離し、比較用の変更・中断時にも実行タイトルと既存データを保持した。 [ディスクとパックの標準Mac検査](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47274639319)
- 固定版GC6E01の公開ソースから無ディスクで1,633個のiOS arm64オブジェクトを生成し、型が一致する別名566件と、VI・PAD・SI・キャッシュ・日時の共有実装を厳格リンク診断に接続した。起動入口が直接参照する未解決は0件、重複定義0件。Apple SDKライブラリーを含まない診断では、入口から到達する未解決79件、全体2,040件。入口から参照するGX 39件のうち16件に既存描画実装との呼出し型の差がある。DOLの関数7,491件とRELの入口候補75件を照合し、全25モジュールの固定ハッシュ、配置、再配置列の境界を検査する処理が合成試験に合格した。GXと原作コールバックの接続、RELの再配置と有効化、同じアプリ内での両タイトルのリンク、MacでのGC6E01原作起動が残る。 [GC6E01の静的検証コード](https://github.com/kyomasakilapi-create/orre-ios-native-probe/tree/d75ebfa)
- **次にやること**。コロシアム側のGX関数とRELの実行接続を進め、両タイトルの起動を同じアプリの入口で検査する。合格後の本人専用候補に、GC6E01の取り込みとXDの通常操作・セーブ復帰・機内モードを一つの報告にまとめる手順を添える。

## 2026年12月4日（日本時間） — GC6E01のiPhone SDKリンクとRELの接続

- 標準無料Mac Actionsで、北米版コロシアムの固定公開ソース1,633単位をiPhone実機SDK 26.5で厳格リンクした。Appleの`ld`で重複定義0件、原作入口の直接参照で未解決0件、起動経路から到達する未解決50件、全体1,982件。診断ジョブは完了し、原作の実行ファイルはリンク未完了。Macの合成試験19件が合格し、公開成果物は診断JSONのみ。対象コードは `efc253e`。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47288386368)
- 実行ファイル（DOL）の版照合と読み込み範囲を、追加モジュール（REL）の再配置へ渡す。RELは固定ハッシュと依存先の範囲を確認し、再配置がすべて成功した時点で静的変換済みの入口を有効にする。固定版25モジュールの75入口の登録コードと、原作のリソース管理から呼ぶ読み込み3か所・解放1か所のiPhone向けオブジェクトを生成した。Cloudの合成試験で、失敗時の入口公開の抑止、依存中の解放拒否、解放後の元ヘッダー復元と再読み込みを確認した。原作ディスクからの読み込みと同じアプリへの組み込みは未検証。 [検証済みソース](https://github.com/kyomasakilapi-create/orre-ios-native-probe/tree/0906d4c3fced3c10380a1391228068e12504c7d5)
- GXはビッグエンディアン投影3関数と整数の幅が異なる9関数を型照合した。固定FIFOの追加診断では既存描画ライブラリーが提供する依存が見えた。共有Metalアーカイブへ渡す9件の変換オブジェクトを生成済み。
- 別の標準無料Mac Actionsで、同じ1,633単位に固定Metalアーカイブを追加した。合成試験33件が合格し、原作入口の直接参照の未解決0件、起動経路から到達する未解決は50件から36件、全体は1,982件から1,968件、重複定義0件。原作の実行ファイルのリンクは未完了。原作から共有GXに直接渡す17種類は引数型を照合し、型またはポインターの扱いを未確認の63種類は厳格リンクで検出できるようにした。`OSReport` 40件と `DCFlushRange` 49件を既存実装へ接続。検証対象は `fd3cdbf` で、実ディスク入力はなく、公開保存は診断JSONのみ。 [固定Metalを含むMac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47290692892)
- Mac検査後の修正には、表示コピーの寸法・Y倍率・クランプの4関数、振動の4ポート分コマンド、任意バンドルの3操作、主音量・MusyXの音量を含む。固定版1,633単位で呼出し型を照合し、Cloudの合成試験38件が合格。修正を含むMacの全体厳格リンク、実機の振動・音量は未確認。 [検証済みの追加ソース](https://github.com/kyomasakilapi-create/orre-ios-native-probe/tree/2fd68e11e1bb547b7417ed7ed7239e3704d2e6c3)
- **次にやること**。FIFO初期化、テクスチャー記述子、描画コールバックを共有Metalへ接続し、OS・DVDを含む残りの参照を確認する。REL読み込みを同じアプリの起動経路へ入れ、MacでXDとコロシアムの起動を確認した後にiPhoneの試験を1回にまとめる。D-017は既存の無ディスク試験結果を使い、2タイトルの検証後に進める。

## 2026年12月4日（日本時間） — XD単独の実機試験を先行

- 本人の指示で、GC6E01の接続を進めながらXD単独のiPhone検証を1回先行する。タイトルからの新規開始、初めて主人公を操作できる場面のタッチ入力、90秒以上の連続動作、セーブ完了と通常再起動後の復帰、機内モードとWi-Fiオフでの再起動を確認する。複数の起動履歴を含むテキストの報告を最後に一度共有する。
- **0.1.2 / build 22** は無ディスクのMac統合検査に合格済みの `4960993` を基に版を上げ、共有ボタンは `Orre-boot-report.txt` を出力する。`a33bed6` の標準無料Mac Actionsで厳格リンク552単位・未解決0件、合成PAD、合成カードの再読込、無ディスク連続90.001秒、取り込み146件、起動ディスク21件、起動報告47件、IPA検査に合格。本人専用非公開コミット `582d08c` に保存し、ZIP CRC、版、アプリID、同梱ファイル、実行ファイルとIPAのハッシュを照合した。IPAは4,593,925バイト、SHA-256 `cd88dfab634c1a3e148f0b1a2615bd6c7cb46a6964c495f86cae0ee543024606`。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47323775334) · [本人専用IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/582d08c53bbd267019caeeaf86c79bc2555e1019/builds/expanded-retail/0.1.2-b22-a33bed60c2ba-cd88dfab634c/OrreAssetFreeProbe-0.1.2-b22-unsigned.ipa)
- 実機手順は、SideStoreで上書き→取り込み済みXDを開く→タイトルから新規開始し最初に歩ける場面でタッチ操作とセーブを確認→初回起動から90秒以上を前面で経過させて終了→通常再起動の「つづきから」で復帰→再度終了して機内モード・Wi-Fiオフで起動→通信を戻して `Orre-boot-report.txt` を1回共有。詰まった場合は同じ報告で止まった段階を共有する。
- 並行するGC6E01では、表示コピー先とクリア色、照明記述子5関数、行列42呼び出し、OSメッセージキュー10呼び出し、RELの読み込み・解放と登録表を接続した。CloudのGC合成試験47件が合格。固定レンダラーを使うCloud試験でXFBの合成色4,096画素と照明レジスターの値を確認。標準無料MacのiPhone SDK 26.5で固定Metalを含む1,633単位の厳格リンクを実施し、起動経路から到達する未解決は36件から16件、REL入口を加えても16件、全体は1,944件、重複定義0件。実行ファイルのリンクは未完了。 [ソース](https://github.com/kyomasakilapi-create/orre-ios-native-probe/tree/21cb5e535afa967ca34f48e4309cf5fc769687f7) · [GC6E01専用Mac検査](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47324940284)
- XDの実機案内を出した後も、GC6E01の `GXPixModeSync` を作業した。固定レンダラーのFIFOに画素モードのBP `0x43` を再送し、合成リストで深度比較の2設定と記録バイトを照合。Cloud回帰48件が合格。これは上のMac検査より後の変更。 [画素モード同期](https://github.com/kyomasakilapi-create/orre-ios-native-probe/commit/27a8093d75a171583011e161fdcafd8c8325970d)
- **次にやること**。XDの報告を受領したら、90秒到達、原作内の操作・カード保存、通常復帰、オフライン起動を照合する。GC6E01では、DOL内の初期FIFO記述子と原作の関数表を共有FIFOへつなぐ。描画完了のコールバック、テクスチャー記述子、OS・DVDの起動参照を続けて接続する。垂直コピーフィルターは固定版の係数と、現行XFB転送での実際の画素への適用を別々に確認する。

## 2026年12月4日（日本時間） — XD build 22の名前選択とオフライン起動

- iPhoneのbuild 22で端末の通信経路が利用不可の状態から、ディスク照合、初回表示2.297秒、タイトル処理16.844秒、ローカルカード読み込み21.715秒、タイトルメニューの入力処理24.071秒までを確認した。本人の操作は名前選択まで進んだ。前回の実行に部分書き込みも含むカード転送の記録がある。ゲーム内セーブの完了、再起動後の保存地点への復帰、主人公の歩行、前面で90秒以上の継続は未確認。
- 本人は名前選択後の強制終了と音のノイズを報告した。クラッシュ解析と該当版の実行ファイルの照合で、背景読み込みが破棄対象のデータに対して長さのある `DCFlushRange` を呼び、空の宛先を検出した移植側が停止したと特定した。名前入力の終了時に画面資源を片付ける経路で発生しうる。音声キューにはPCMの転送と返却が記録されており、聴取したノイズは音声転送とは別途確認する。
- `dad524b` は背景読み込みの該当呼び出しだけで宛先のないキャッシュ更新を省く。実際の変換済み関数と自作のゲストメモリーを使ったCloud検査で、修正前の停止を再現した。修正後は破棄とコピーの双方で処理が完了し、ブロックが解放された。コピー時はデータとキャッシュ更新の長さも一致した。
- `0819c7d` は40ミリ秒以内の音声DMAの遅れを後続のポーリングで取り戻し、iOSの音声キューへ20ミリ秒単位で送り、開始時に60ミリ秒分を確保する。実機の共有報告にはキューが空になった回数、廃棄したフレーム数、DMAの予定時刻の再設定回数を追加した。ホスト処理の遅れを入れた合成再生1秒では、build 22で起きた349ミリ秒のキュー空きを、修正後は0ミリ秒にできた。本人が聴取したノイズへの効果はiPhone確認待ち。
- 最終候補 `027cee9` はMusyXの線形補間で符号付き32ビットを超える積を64ビットで計算する。実際の固定版IRと自作の標本10万組で、参照式と異なる値が修正前の5,714件から0件になった。Cloudで共通18件、接続14件、IR変換16件が合格。音声DMAと描画・入力の無ディスク試験は再試験で90.003秒まで継続した。映像とPCMの通知の最大間隔はそれぞれ0.421秒と0.297秒だった。最終候補は待機中だった先行ジョブを取り消して標準macOS 26で検証する。 [最終候補のMac検査](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47336002171)
- 並行するGC6E01の `1b8371d` は、描画BPへの垂直フィルター係数の設定、HSDの深度用テクスチャー1件、共有スケジューラーへの呼び出し、ログ初期化用の型が一致するメモリー確保関数を接続した。Cloudの51検査は50件合格、Apple専用の1件はスキップした。固定OpenGLを使う合成試験で係数の転送と、深度用テクスチャーの受け渡し、通常のテクスチャーのアドレス範囲の維持を確認した。フィルターの係数が実画素へ反映されるかは未確認。 [GC6E01のMac診断](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47336009692)
- GC6E01の同コミットをApple ldとiPhoneOS SDK 18.5で検証し、1,633単位、重複0件、起動入口から到達する未解決10件、REL入口を含めても10件、全体1,931件。SDK 26.5で検証した前回の起動経路16件とシンボル単位で比較し、画素モード同期、垂直フィルター、スレッドの3関数、ログ用のメモリー確保の6件が解決したことを確認した。Macの診断ジョブは完了し、原作の起動は未確認。 [診断結果](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47336009692)
- GC6E01の次の接続は、ゲストのDOL・REL関数表を保持する起動セッションと、FIFOが完了命令を消費した後のMetal描画完了を接続する。固定レンダラーの合成FIFOではBPの完了命令の記録中に通知が出て、再生時には出ないことを再現した。原作の描画待機を通すには、実際の描画完了を待ち、ゲスト処理を実行できるスレッドで登録先を呼び出す必要がある。通常のテクスチャー・パレット記述子、GXの初期化、DVDとOSの残りも接続する。
- **0.1.2 / build 23** を本人専用の非公開コミット `12a792218341f769dd167a4755c7db654b85b25e` に保存した。最終候補 `027cee9` は標準macOS 26で、固定版552単位のiPhone厳格リンク未解決0件、無ディスク90.005秒の連続動作、合成カードの保存と別プロセスでの読み込み、起動報告47件に合格した。保存済みIPAの版、アプリID、同梱物、ZIP CRC、署名がない実機arm64実行ファイル、実行ファイルとIPAのSHA-256を照合した。4,608,975バイト、SHA-256 `d99707c9388fe4cec0aea48efa56aa971d9f04840d38b0e9f3682d3bb74dfbe9`。 [Mac検査](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47336002171) · [本人専用IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/12a792218341f769dd167a4755c7db654b85b25e/builds/expanded-retail/0.1.2-b23-027cee9d11f7-d99707c9388f/OrreAssetFreeProbe-0.1.2-b23-unsigned.ipa)
- **次にやること**。XDは既存アプリへの上書きインストール後、タイトルから名前を決め、最初に歩ける場面のタッチ操作、音のノイズ、ゲーム内セーブ、90秒以上の前面動作、再起動後の復帰、機内モードでの起動を同じ実機試験で確認する。報告は1回共有する。GC6E01は並行して起動セッションとGXの描画完了通知をつなぐ。

## 2026年12月5日（日本時間） — build 23の新規ゲームと描画リスト記録

- iPhoneのbuild 23で通信経路が利用不可の状態から、初回画面2.289秒、タイトル処理15.050秒、ローカルカード読み込み20.004秒、タイトルメニュー21.927秒に到達した。名前確定後の新規ゲーム状態作成（起動196）を33.135秒に記録した。37.622秒で形状の描画リスト作成中に停止し、通信利用可能だった別試行も82.802秒に同じ診断を記録した。最初の移動、ゲーム内セーブと復帰、90秒の継続は実機未確認。
- 音声の計測では再生中にキュー枯渇・廃棄フレーム・キューエラーを記録しなかった。起動時のDMA時刻再設定は1回。スピーカーで聴いたノイズの有無はこの報告から確認できない。
- 配布済み実行ファイルと同じ固定版の変換コードを照合した。形状リストの先頭で書込先が直線のバッファーに切り替わった後も、移植側が外側のCPU FIFOの書込位置と比較していた。固定レンダラーの合成試験で、外側のFIFOを記録中に同じ停止を再現した。
- 修正版は描画リスト用の書込範囲と容量を個別に検証し、終了時に外側のFIFOへ戻る。固定版の形状描画関数に合成データを渡し、外側のCPU・GP FIFOを共有する場合と分ける場合で、リスト作成後も外側の記録が続くことを確認した。固定OpenGLの合成試験で1・2・4バイトの書込み、リスト内の `GXFlush`、リストの再生、容量超過時の境界、既存のテクスチャー4件を確認した。合成の映像・音声DMA・PAD入力・ADPCMの検査は90.002秒まで継続した。 [XD修正版](https://github.com/kyomasakilapi-create/orre-ios-native-probe/tree/1c6b4090e377f1c8027a24f1b1b57ddc465a368b)
- **0.1.2 / build 24** を本人専用リポジトリへ保存した。Macの無ディスク試験は90.012秒まで映像・音声DMA・PAD・ADPCMが継続し、固定版552単位のiPhone向け厳格リンクは未解決0件。合成カードの保存と再読込、起動報告47件も通過した。4,609,718バイト、SHA-256 `2996f80f9d34872e68bf3b0bfc99695eb26218d0be2769406ae32d8c6fba9284`。ZIPと署名なし実機arm64実行ファイルの内容を照合済み。 [Mac検査](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47381071352) · [本人専用IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/6b416921e8a0b1c0fd0bebf04b85bba46a7bc3e1/builds/expanded-retail/0.1.2-b24-1c6b4090e377-2996f80f9d34/OrreAssetFreeProbe-0.1.2-b24-unsigned.ipa)
- build 24 をXD単独実機試験の差し替え版とする。前面で90秒以上の継続、名前決定後のタッチ操作と最初の移動、ゲーム内セーブ、終了・再起動後の「つづきから」、機内モードでの起動を同じ試験で確認し、報告を一度共有する。音のノイズは実機で確認する。

## 2026年12月5日（日本時間） — GC6E01の起動セッションと描画通知

- 版照合済みの起動セッションが、DVDとRELに同じ関数表を渡し、固定位置のゲストFIFO記述子をGX初期化で返す。描画完了と同期トークンはFIFOが命令を消費し、対応するGPUフェンスが完了した順にゲスト側へ通知する。合成ディスクとMesaの描画部で、GXの初期化、完了待機、DVD通知の取り消し、接続解除と別のバッファーでの再初期化を確認した。固定描画部の合成リストで同期トークンの再生とゲストの割り込みコンテキストも確認した。
- 固定版の `DVDInit` と、起動時に読み書きを許可する2件の `OSProtectRange` を型照合した。GSのテクスチャー・パレットと、THP映像の3面をゲストの記述子から描画部へ接続した。合成と静的照合の計62件が通過した。
- Apple ldとiPhoneOS SDK 18.5で固定版1,633単位を診断した。原作入口の未解決は10件から4件、REL入口を含めても4件。以前の10件のうち7件を解消し、共有FIFOが使う `port_ptr32_trap` が新たに1件残った。ゲスト関数表を含む起動セッションの検査は1,854件、全体は1,921件、重複は各0件だった。Macで合成ディスクの接続と解除を確認済み。原作ディスクの起動は未確認。 [統合ソース](https://github.com/kyomasakilapi-create/orre-ios-native-probe/tree/99237a2f76b7dbaaf843d4a7659961bc4811b82e) · [GC6E01のMac診断](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47384010270)
- `port_ptr32_trap` の型を照合し、32ビットの領域に格納できないポインターを検出して停止する既存実装を接続した。Apple ldでの再計測は1,633単位で重複0件。原作入口とREL入口を含む検査はそれぞれ未解決3件で、`OSGetStackPointer`、`OSSetErrorHandler`、GPU計測を設定する `fn_800BD91C` が残った。ゲスト関数表を含む起動セッションでは1,853件、全体では1,920件。 [接続ソース](https://github.com/kyomasakilapi-create/orre-ios-native-probe/tree/08c84d69fdbe7ab22c7866c28d4e89855b5f6638) · [再計測](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47385419053)

## 2026年12月5日（日本時間） — XD build 24の実機結果

- iPhoneのbuild 24では、2.344秒に原作の初回画面を受信し、19.996秒にローカルカードを読み込み、20.529秒にタイトルメニューの入力処理へ移行した。42.265秒に「はじめから」のゲーム状態作成処理（起動196）へ入り、48秒台に3D描画へ進んだ。60秒時点でUIKitの画面更新を確認し、77.570秒の映像計測でも画面更新を記録した。共有範囲では、build 23で描画リスト作成を止めたFIFOエラーは再発していない。 [build 24のソース](https://github.com/kyomasakilapi-create/orre-ios-native-probe/tree/1c6b4090e377f1c8027a24f1b1b57ddc465a368b)
- 通常時は毎秒およそ64,000サンプル（32 kHzステレオ）を生成した。「空になった回数」はアプリ側の最後のAudioQueueバッファーが返った回数。3D移行時の約2.49秒間では生成量が約0.44秒分に下がり、DMA時刻の再設定を合計8回記録した。音声キューのエラーと廃棄フレームは0件で、廃棄フレームの集計にはDMA時刻の再設定で飛ばした分が含まれない。49秒台に生成量が通常の水準へ戻った。聴感と処理遅延の発生箇所は未確認。 [Appleのバッファー返却仕様](https://developer.apple.com/documentation/audiotoolbox/audioqueueoutputcallback)
- 共有範囲の最後は77.572秒の音声計測。90秒到達、最初の操作可能場面での入力、ゲーム内セーブと再起動後の復帰、build 24の機内モード起動は未確認。起動196はゲーム状態作成処理の入口を記録する。

## 2026年12月5日（日本時間） — GC6E01起動経路の未解決を1件まで縮小

- Apple ARM64のスタックフレームを境界検査し、`OSGetStackPointer` の固定版の呼び出しに、原作の診断が読める最大32件のレコードを返す。戻り先はネイティブ実行ファイル内のオフセットで記録する。GPU計測の `fn_800BD91C` は、GX初期化後のクロック選択を既存のFIFOへ送る。固定版の呼び出し1箇所をABI照合し、合成FIFOで再選択の順序まで確認した。GPUクロックの実測値は未検証。 [接続ソース](https://github.com/kyomasakilapi-create/orre-ios-native-probe/tree/ff54255bb9c6b9559615b1bb39dd4f9988dadebf)
- Apple ldとiPhoneOS SDK 18.5で1,633単位を再診断した。原作入口からの未解決は10件から4件、3件を経て1件。REL入口を含む診断でも1件で、新規の未解決と重複は0件。ゲスト関数表を含む起動セッションは1,851件、全体は1,918件。標準Macでは66件中65件が通過し、固定ソースを別途指定する1件をスキップした。合成ディスクの起動セッションの接続・解除とiPhone向けMetalのビルドも通過した。実ディスクの起動は未確認。 [Macの検査とApple ldの診断](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47449968426)
- 原作入口に残るのは `OSSetErrorHandler`。固定版の浮動小数点例外はスレッドごとの設定と可変引数のコールバックを使い、処理後にゲストの実行状態を復帰する。次はこの例外処理に必要なコールバックのABIとコンテキスト復帰を接続する。

## 2026年12月5日（日本時間） — XD build 24の終了解析

- 本人は名前を決めて約10秒後、ゲーム本編に入る前の3D表示中に終了したと報告した。共有ログの最後は77.572秒の音声計測で、追加の解析データではプロセス起動から約78.714秒後に前面で終了した。実行ファイルのUUIDと命令列を配布済みbuild 24に照合した。終了は `EXC_BAD_ACCESS / SIGSEGV` で、`emitCorner` がパーティクルの頂点バッファーへ最初の座標を書き込んだ際、書き込み先が未割り当てだった。この終了の分類はJetsamではない。別のJetsamEventや終了直前の物理メモリー使用量は共有資料から未確認。
- 固定版は、粒子・軌跡・歪み表現で共有するバッファーにGameCubeの非キャッシュ別名を設定する。移植側では同じRAMをCPUと描画処理で共有するため、単一・二重バッファーの両方で元のMEM1アドレスを保持し、解放前の逆変換も対で取り除く。
- 3D移行時の約2.49秒間は画面コピーが26フレームに減り、PCMの生成は約0.44秒分、DMA時刻の再設定は8回だった。映像進行と音声の供給が同じ時間帯に落ち込んだ記録はある。各処理の所要時間と、聴取した音への影響はbuild 24では計測できていない。
- build 25では、アプリの物理フットプリント・プロセス最大値・取得可能な割当余裕を起動前、3D移行前、移動入力到達時と診断中の定期採取に記録する。iOSのメモリー警告、移行前後のメモリー計測と、「はじめから」または「つづきから」後の30秒間にPCMの供給率が最も低かった区間も再起動後の報告に残す。描画前更新（パーティクル更新を含む）、GP FIFO再生、DVD読込、VI提示、音声DMAの遅延と処理時間を同じ計測区間で照合する。 [build 25のソース](https://github.com/kyomasakilapi-create/orre-ios-native-probe/tree/83d6b5440ac55b29b5d87502337f66314aad17e7)
- Cloudでは、固定版の変換コードを使い、単一・二重バッファーで頂点の書込みと解放までを自作データで確認した。IR回帰18件と素材不要の共通検査18件が通過した。端末上の実際のメモリー使用量、聴感、初回に歩ける地点までの到達は実機未確認。
- PC側の原作先行試験では固定上流portの `build.cmd` と `tools/regress/regress.py` が参照先。XDのWindowsビルドは `COLO_GAME=xd` と固定版decompを指定して `build/xd.exe` を使う。上流はWindows x64の別の実行経路を使い、Macの `OrreRetailStart` はApple ARM64のゲストスタックとMetalに依存する。PC先行確認の後、iPhoneでは初回移動、セーブ、再起動して「つづきから」、機内モードでの再起動・復帰を同じ試験にまとめる。
- **0.1.2 / build 25** を本人専用リポジトリのコミット `b57bbec252ad8fd575ca83f2eab48dc1e0dbb78c` に保存した。標準Macでは固定版552単位のiPhone向け厳格リンクが未解決0件、無ディスクの合成試験が90.004秒まで継続し、合成カードの保存・再読込と起動報告54項目が通過した。配布済みIPAは4,612,012バイト、SHA-256 `d46f02860949c04fb70e9bdb09d6dbec2080881aa455da56b34f8183250f39f0`。IPA本体を取得し、同梱物、ZIP CRC、版、実機arm64と実行ファイルのハッシュを照合した。 [Mac検査](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47464118812) · [本人専用IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/b57bbec252ad8fd575ca83f2eab48dc1e0dbb78c/builds/expanded-retail/0.1.2-b25-83d6b5440ac5-d46f02860949/OrreAssetFreeProbe-0.1.2-b25-unsigned.ipa)

## 2026年12月5日（日本時間） — MEM1共有マッピングと両作品の互換性点検

- build 24の名前確定後の終了は、`emitCorner` のMEM1非キャッシュ側への無効アドレス書込みによる `SIGSEGV`。同じ実メモリーを参照する32 MiBの2ビューをApple、Linux、Windowsで使う。Linuxの変換済みXDパーティクルの書込みと解放、コロシアムのADPCMヘッダーの読み取り、Windows x64のWine上でのMEM1検査と独立5試験が合格。MacのMEM1共有とXD既存起動検証も合格した。 [共有マッピングのMac診断](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47467529501)
- 固定版のXD 552単位とコロシアム1,633単位を対象に、アドレス別名・MMIO、バイト順、語幅と算術、関数登録の再実行手順を追加した。コロシアムには合成セッション用の間接呼出し診断と、PCM補間の積を64ビットに広げる修正を適用した。 [点検の結果一覧](cloud/実機前の互換性点検_日本語.md)
- 比較基準はXD `83d6b54` のApple厳格リンクで未解決0件、コロシアム `ff54255` で起動入口から1件、登録とセッションを含む範囲1,851件、全オブジェクト1,918件。残る入口の `OSSetErrorHandler` と可変引数の例外コールバックは同じ処理系。コロシアムの合成起動セッションと描画完了の通知経路を既存検証で確認した。 [XDの比較基準](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47464118812) [コロシアムの比較基準](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47449968426)
- GXの別名照合を含むXD `6e223ef` は、Appleの552単位の厳格リンクで未解決0件。標準macOSで共有マッピング、90秒の合成Metal描画・音声DMA・入力・ADPCMと、合成カードの再読込みが合格した。 [XDのMac検証](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47468393749)
- コロシアムの更新版 `40db7dc` は、Apple SDK 26.5で共有マッピング、合成起動セッション、固定Metalの構築が合格。厳格リンクの未解決は入口1件、入口とRELで1件、起動セッションと登録で1,851件、全オブジェクトで1,918件。各範囲で重複0件。 [コロシアムのMac検証](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47469176910)
- **次にやること**。用途未確定のバイト順・算術、変数から計算するアドレス、コロシアムの例外ABIを起動範囲と照合し、実機向け候補を確定する。本人の試験は最初の歩行、保存、再起動、保存の読込み、機内モードを1回にまとめる。 [実機の順序](cloud/実機再試験_日本語.md)

## 2026年12月5日（日本時間） — XD build 25の実機報告

- 12:18の解析データと同じUUIDの実行ファイルを照合した。GS協調スレッドの開始呼出しからワードディスパッチの明示的な `abort()` に到達している。解析データには要求先番地がなく、関数未登録とABI不一致のどちらで拒否されたかは記録されていない。要求先、呼出し元、署名と拒否理由を起動報告に保存する経路を追加した。
- 音声セッションの出力変更と中断を検知し、ルートの標本化率に合わせてキューを作成する。32 kHzと異なる場合はAudioConverterを使用する。MusyXの補間・ゲイン・加算を広げ、PCM化の前に左右共通のゲインで約1 dBの余裕を確保する。音声供給が低下した窓では、市販ディスクの描画・読込み等の既存計測だけで約2.3秒の最大間隔の原因までは判定できなかった。
- 原作からネイティブGXへの照明、材質、環境光などの色の受け渡しで、RGBA成分の順が逆転する問題をPC参考版のソースと照合した。固定GXの合成シーンでは、修正前の照明面RGB `250/64/58` に対し、修正後は `33/58/64`、背面の環境光は `14/20/18`。人物と船の元のカットがどの描画経路を使うかは、ディスクを使った同場面の比較が必要。
- build 26候補 `5d695c8ea805ef38fe080ae7bee8a150b580ad46` は、Apple SDKで原作552単位と固定Metalの厳格リンク未解決0件。Macで合成カードの保存・再読込、90秒の無ディスク試験、iPhone用IPAの生成と検査まで合格した。大音量の合成ミックス320標本は混合後・PCM化前の16ビット範囲超過160、PCM化後のピーク29,203、最終クリップ0。AudioConverterの32→48 kHzでは2波形各57,600標本で正負の上限到達が各0だった。Metalの照明面RGB `33/58/64`、背面 `14/20/18` とBP・XFの値を確認した。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47479430255)
- XDとコロシアムの一括点検を再実行した。間接呼出しのDOL登録と実行時の候補、MMIOと共有別名、バイト順と幅の結果を点検表に記録した。 [点検表](cloud/実機前の互換性点検_日本語.md)
- **次にやること**。実ディスクの起動環境があるPCで、固定上流の参考版と現象が出たカットを照合する。間接呼出しが拒否された際は、追加した診断で要求先番地と拒否理由を確認する。必要な確認がそろった後、音声経路切替、初回歩行、保存、再起動、つづきから、機内モードを一度の実機試験で確認する。build 26候補は実機に配布していない。 [実機とPCの照合手順](cloud/実機再試験_日本語.md)

## 2026年12月5日（日本時間） — XDの船の場面の照明比較

- 固定版Windows/OpenGLで、船のカットの表示補正前XFBと、そのコピーに対応する描画設定を照合した。比較資料の状態IDと描画数を結合し、色0の照明が有効な全バッチでTEVがその色を参照することを確認した。build 25相当のバイト順を同じ値に適用すると、環境色と少なくとも1灯のRGBが各バッチで変わる。対象の実際のiPhone画素と照明入力の記録は未取得。 [PCの比較資料](https://github.com/kyomasakilapi-create/orre-expanded-jp/blob/aef8636d43ac26b1e8f87f2e8fa5e092d8cf6e2d/docs/research/XD_OPENING_LIGHTING.md)
- `4517641` は合成画面で、色0のスポット減衰・拡散、色1の鏡面反射、レジスターと頂点の材質、TEV 1〜4段の24画素を検査する。Mesa OpenGLとMac Metalで期待値と一致し、Mesaで色1を色0に誤接続した試験では差を検出した。Apple SDKの原作552単位と固定Metalの厳格リンクは未解決0件で、Macの無ディスク90秒試験も合格した。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47481849177)
- **次にやること**。既存の1回分のiPhone試験でPCと同じカットの明暗を確認する。 [比較と実機試験手順](cloud/実機再試験_日本語.md)

## 2026年12月5日（日本時間） — D-023のXD独自訳取り込み

- 専用ブランチ `codex/xd-d023-text-import` の `22ba7069d5f73d70c51a01fda2d134868d201cf4` を検証した。Macの自作JSON試験55項目、原作起動ディスクの選択27項目、合成ディスクの取り込み146項目、自作プレビューJSONと保存25項目が合格。自作字形バンク、iPhone SDKのコンパイル、無ディスク90秒の回帰試験も合格した。原作552単位と固定Metalの厳格リンクは全分類で未解決0件。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47495048473)
- D-023の次工程では、PC側の形式を自作の契約サンプルで照合し、原作バンクの読み込み元と変換前のバイト列をネイティブ検索に渡す。GC6J01からの字形読込みとXD向けの組み込みを端末内で検証する。エンジン安定化と作業を分け、原稿・字体・画像の追加提出や新しいiPhone操作は依頼していない。 [D-023の接続と残り](cloud/XD言語パック引き継ぎ_日本語.md)

## 2026年12月7日（日本時間） — XD独自訳の原文照合と字形生成

- 日本語表示専用の `codex/xd-native-japanese` で、固定0.1.2を基準に、バンク内の原文一致時に訳文を原作形式へ変換する入口と、素材用の指定字形だけを組み立てる処理を実装した。フォント切替03・04の16件は元文を維持。原作の検索接続と実際の字形登録の2系統は未接続。 [照合条件と実装の引き継ぎ](cloud/XD言語パック引き継ぎ_日本語.md#原作検索と字形の接続状況)
- 日本語表示側のコード `a457270` はMacで原作552単位の厳格リンク未解決0件、合成翻訳62項目、字形バンク、合成ディスク取り込み146項目、無ディスク90秒、iPhone向けIPA検査に合格。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47752078515)
- **次にやること**。DOL、REL、FSYSの原文の出所を保持し、元バンクを選択する三つの検索に接続する。GC6J01の収録位置・セル寸法・必要字形の有無を確かめて、素材用のディスクからXDのフォント表に接続する。

## 2026年12月7日（日本時間） — XD build 26の統合と非公開配布

- build 26候補とD-023を統合した `ddb1a0c1dbcf0fb322edae548cb82cfa2e1cd683` を標準macOSで検証。原作552単位と固定Metalの厳格リンクは全分類で未解決0件。無ディスク90秒、合成カード保存・再読込、XD独自訳の合成JSON55項目と合成字形、起動報告58項目、iPhone用IPAの生成・検査が合格。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47738323707)
- 配布先から取得し直したIPAは4,623,971バイト、SHA-256 `02448aa7e1f98803707a0af3c5bf4760838bcf48bafa179f4822dde79ca894b4`。配布記録との版、ZIP CRC、実機arm64、実行ファイルとIPAのハッシュの一致を確認した。 [本人専用IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/94ea7329abaf7c387831146ee3b0921614a1d37e/builds/expanded-retail/0.1.2-b26-ddb1a0c1dbcf-02448aa7e1f9/OrreAssetFreeProbe-0.1.2-b26-unsigned.ipa)
- **次にやること**。PC比較と並行し、iPhoneでパックなしの起動、音声、歩行、セーブ、復帰、Dolphinでの同場面の色比較を一度の報告で確認する。配布先にXD用JSONは未確認。ゲーム画面への訳文適用とGC6J01の字形読み込みは未接続のため、日本語表示の判定は保留。 [実機試験手順](cloud/実機再試験_日本語.md)

## 2026年12月7日（日本時間） — XD独自訳0.1.1の配布確認

- 本人専用の非公開配布先で固定版0.1.1のSHA-256、263,224バイト、対象版、1,298件・2,316照合条件を照合した。フォント切替の引数が03または04の原作16件はPC側で保留。build 26の一括実機票にダウンロードと取り込みの結果欄を更新した。新しいIPAは発行していない。 [固定パックと原作検索の接続条件](cloud/XD言語パック引き継ぎ_日本語.md#2026年12月7日の固定パック) [実機試験手順](cloud/実機再試験_日本語.md)
- PCから、同じ合成条件でOpenGLの照明面 `33/58/64`・背面 `14/20/18` がMetalと画素差0と報告を受けた。原作の船は確定25画像・描画8,982回で、照明が有効な6,249回すべてで成分の逆順が環境色またはライトRGBを変えた。iPhoneでの同場面の明暗は既存の同端末Dolphin手順で比較する。
- **次にやること**。既存のbuild 26実機試験に0.1.1の取り込みを含め、結果を同じ報告で受け取る。原作表示は元バンクの出所と変換前の原文を検索に接続し、端末内の字形取り込みを検証してから判定する。

## 2026年12月7日（日本時間） — XD独自訳の試験基準を0.1.2へ更新

- 本人専用の非公開配布先で固定0.1.2のSHA-256、293,174バイト、1,394件・2,412照合条件を確認した。0.1.1から96条件追加、既存の条件と訳文の変更0件。版を固定したまま、未実施の取り込み試験だけを0.1.2へ更新した。 [固定パックと検証範囲](cloud/XD言語パック引き継ぎ_日本語.md#2026年12月7日の固定パック)
- **次にやること**。既存の一括票で取り込み結果を受け取る。0.1.1ですでに確認した場合はその結果を使用する。原作検索と端末内字形の接続後は固定0.1.2で日本語表示を判定する。 [実機試験手順](cloud/実機再試験_日本語.md)

## 2026年12月7日（日本時間） — build 26の初回実機報告と安定化

- 初回表示2.354秒、90秒時点の映像更新あり。警告中に出力経路が48 kHz本体→44.1 kHz Bluetooth→48 kHz本体に変わった。その間のPCM生成は0。警告を閉じる処理は62.798秒、音声DMA開始は63.501秒、最初の非無音PCMのキュー返却は64.674秒。本体出力で32→48 kHz変換が動作し、提示された再生区間で最終クリップ・出力上限到達・キューエラーは0件。聴感は未確認。
- タイトル処理72.573秒、ローカルカード読込91.614秒、新規状態作成102.602秒。再生中のBluetooth切替後の区間はDMA供給68.5%、最大間隔192.36 ms、PCM送信処理369.34 ms。236.819秒に復帰を記録。報告に終了診断と色の比較結果はない。最初の歩行、ゲーム内セーブ完了、「つづきから」での復帰は未確認。
- 長い警告待ちで報告の定期映像欄が上限に達し、再生中の出力切替後の詳細な音声状態が残らなかった。安定化ブランチで最新の音声・負荷計測を別に保存し、再起動後の報告にも表示する。音声経路の切替ではキューの破棄前の重複停止を除き、破棄・準備・開始の時間を別々に測る。計測中のキュー再構築も外した。 [実機試験手順](cloud/実機再試験_日本語.md)
- 固定版の生成物でXD 552単位を再点検した。DOL登録11,673件、ローカル関数21件。固定の関数アドレス参照77件、追加データの再配置89件、変換で生成した関数ポインター444件はすべて登録済み。候補が曖昧な36件と実際にロードされたRELの呼出しは、この点検で解決済みと扱わない。build 26の報告に拒否先や終了理由の記録がないため、追加登録は行っていない。Linuxの合成カード保存・再読込は109項目合格。 [点検範囲と手順](cloud/実機前の互換性点検_日本語.md)
- 固定PC OpenGLとbuild 26のMac Metalで、同じ合成照明の照明面・背面ともRGB成分差0を確認した。PCの原作カットの記録と、iPhone・Dolphinの同じカットの目視比較は区別する。後者の比較結果は未取得。 [PCの比較結果](https://github.com/kyomasakilapi-create/orre-expanded-jp/blob/b6c61bd8715ea051e60ddf743430367b6a0517aa/docs/research/XD_BUILD26_LIGHTING_COMPARISON.md)
- 安定化コード `ff6b52b` はMacで厳格リンク未解決0件、無ディスク90秒、起動報告61項目、合成カード109項目、iPhone向けIPA検査に合格。合成MusyX混合の最終クリップは0件、32→48 kHz変換の2波形は各57,600標本で正負とも上限到達0件。実機の切替所要時間と聴感は未確認。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47751945876)
- **次にやること**。Macで統合検証し、ゲーム内の歩行・保存・再起動後の復帰、再生中の音声切替、Dolphinとの色、接続後の固定0.1.2でのオープニング表示を一度の実機試験にまとめる。 [手順と報告項目](cloud/実機再試験_日本語.md)

## 2026年12月7日（日本時間） — XD最初のバトルと日本語パックの状態表示

- build 26ではオープニング完走、音声の切替とノイズ低下、Dolphinと船の色の一致を実機で確認。最初のバトルで描画トークンの設定時にSIGABRT。安定化コード `34bd3ed` はMetalの完了を実FIFOのトークンと結び、後続の `df50fad` は1回のFIFO再生中のトークン列をOS通知1件で配送する。Linuxの合成GX試験66項目で、256トークンの一括配送も合格した。SDKの停止条件は直接構文の一括走査まで。 [SDK停止点](docs/XD-SDK停止点.md)
- 計測の時間上限を外し、音声経路とは独立して映像通知の累計と時刻を保存する。日本語側 `478b861` は取り込みの検証内容、起動時のパックと字形の状態、設定で保持する表示の希望を追加。実際の検索・表示の接続は準備中。
- **次にやること**。統合候補のMac検証後に、トークン通知を使う実機のバトル・歩行・保存・復帰を一括で確認できる状態にする。SDK停止一覧は戦闘、フィールド、保存からの到達性の照合を継続する。 [実機試験手順](cloud/実機再試験_日本語.md)

- 統合先行版 `9b72ad7` のMacでは、厳格リンク未解決0件、無ディスク90秒、合成パック62項目、iPhone向けIPA検査が合格。FIFOを同じ記述子で共有すると記録を迂回するため、新しい順序の回帰試験は記録用と描画用の記述子を分けた。 [先行Mac検証](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47775288989)

- build 27の配布版 `e087513` はMacの原作552単位の厳格リンクで未解決0件、FIFOトークン順、無ディスク90秒、合成カード109項目、合成パック62項目、起動報告63項目とIPA検査に合格。非公開で取得し直したIPAは4,627,054バイト、SHA-256 `27da2244867eb46fe4df658ad242987d41b8bb07d93e6df35bd0c3245c69f7fd`、ZIP CRC一致。次は本人のiPhoneで一括試験。 [Mac検証と配布](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/47777035116) [一括試験](cloud/実機再試験_日本語.md#build-27の一括試験)

## 2026年12月8日（日本時間） — XD build 27の実機結果とbuild 28候補

- build 27で、最初のバトル、歩行、セーブ、「つづきから」が実機で通った。別の試行では、音声キューが浅いまま再生し、フィールドの負荷が跳ねた後に空の状態が続いた。フィールドではFIFO再生が毎秒約720 ms、Metal描画が毎フレーム約700回。添付の計測でキューの枯渇とPCM上限到達を分けて確認した。
- コード `f5f81c1`。起動・再構築時は20 msのPCMを6個蓄えてから再生する。4個未満に落ちた後は次のDMA供給で、必要に応じて無音を入れて6個まで戻す。実測最少、目標未満への遷移、再充填、無音補充を実行全体で集計する。ゲーム側のPCM生成自体が休止している間の音は補えない。
- 旧形式は詳細欄が112,000文字に達すると毎秒の行を追加しない。毎秒の短い記録を直近360件の別枠に保存し、古い行を外した数と計測の欠落も記録する。書き込みは専用キューへ渡し、書き込み中は描画側を待たせない。
- FIFOの同値書き込みと同一状態のバッチ化は固定GXに既存。コピーやパレット転送の準備レジスターの更新で描画を分割しないようにした。コピー実行とパレット転送では従来どおり順序を保つ。実機のフィールドでの負荷差と同場面の画素比較は未確認。
- build 28は原作552単位と固定MetalのiPhone厳格リンクで全分類の未解決0件。Macで合成カード109項目、音声キューの枯渇と再充填、合成画素、起動報告65項目、90秒の無ディスク試験に合格した。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/48073617536)
- 非公開の配布先から再取得したIPAは4,629,661バイト、SHA-256 `b6ce08499d964272d7f24c06aec20ad57ff486ea2ed9bb558a9e699c9bb51e0d`。版、ZIP CRC、実機arm64、実行ファイルのハッシュは配布記録と一致した。 [本人専用のbuild 28 IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/60892438e23a377d0924fa472d0b57d69f781766/builds/expanded-retail/0.1.2-b28-f5f81c171b84-b6ce08499d96/OrreAssetFreeProbe-0.1.2-b28-unsigned.ipa)
- **次にやること**。本人のiPhoneで約5分の移動・バトルと保存を1回で行い、実際の音とキューの深さ、毎秒記録の継続、同じ場面の外観と描画負荷を確認する。 [一括試験](cloud/実機再試験_日本語.md#build-28の一括試験)

## 2026年12月8日（日本時間） — XD build 29の日本語素材用ディスク登録

- build 27の実機で独自訳0.1.2の1,394件を検証できた。GC6J01を選び直した後の起動報告は未選択。build 27のコード上では登録と起動は同じ `language-sources/selected-source.json` を使う。端末の保存情報と登録時の成否を確認できないため、未選択の直接原因は未特定。
- 日本語表示専用ブランチ `codex/xd-japanese-source-registration` の候補 `1a47ea1`。メイン画面にXD日本語設定の節を設け、登録直後と起動時に同じ保存参照のID・版・DOLを照合する。確認画面にIDと取り込み元、起動報告に保存ID・ファイル名・照合結果、画面と起動報告に英語表示の理由を出す。日本語設定がオンで素材用ディスクが未登録または不正なら、メイン画面から登録できる。XDの実行用参照とセーブは既存の経路を使う。
- build 29のXD厳格リンクは原作552単位、未解決は全分類0件。Macでディスク取り込み154項目、起動用ディスク選択27項目、XDパック62項目、起動報告65項目に合格した。合成GC6J01の再読込とDOL不一致の検出を確認した。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/48077548903)
- 非公開配布先から取得し直したIPAは4,631,451バイト、SHA-256 `2d0e1930a7202e7d07935bcbc6d10d1f24cd7f423a9a301fed36717927094626`。版、ZIP CRC、実機arm64、実行ファイルのハッシュが配布記録と一致した。 [本人専用のbuild 29 IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/5e8c4fe21e4a1f2d049824ee6ba79dd7eb0a79a1/builds/expanded-retail/0.1.2-b29-1a47ea146154-2d0e1930a720/OrreAssetFreeProbe-0.1.2-b29-unsigned.ipa)
- **次にやること**。登録結果を実機の一括試験で受け取り、字形の収録位置・寸法と原作の文章検索経路をつなぐ。 [一括試験](cloud/実機再試験_日本語.md#build-29の一括試験)

## 2026年12月8日（日本時間） — XD build 30の縦持ちタッチ操作

- コード `cd8e83b`。build 29を基に、固定中心のUIControlと別々の方向ボタンを、ゲームと入力テストで共通のタッチ画面に置き換えた。画面下半分は左にフローティングスティック、右に大きなA・B、その上に8方向十字キーとL・Z・R・X・Y・START。各ヒット領域は44pt以上。振動は設定からオフにできる。
- スティックは接触位置から相対移動量を求め、半径6ptは中立、54ptで最大。主軸は-127〜+127で、画面上向きはPADで正のY。原作 `_inputPadCallback` はPADのYを画面座標系に戻してから取り込む。タッチはメインスティックだけを上書きし、物理コントローラーのCスティックや較正中心とは独立する。build 27の実機で無反応になった直接の原因は未特定。
- 方向は45度刻み。接触IDごとに追跡し、キャンセル・復帰・回転・離脱時の解除を処理する。短いボタン入力は既存の原作ラッチまで保持する。起動報告に最後のタッチ変化をPADが取得した時刻と、キャンセルなどで強制解除した回数を記録する。Linuxで8方向の範囲と複数指の独立性を合成確認した。
- 初回Mac検査では、原作552単位の厳格リンクは全分類未解決0件。合成PAD・カード・起動報告も通った。iPhone向けIPAの最終リンクでホスト時計がC++名として参照されて失敗した。修正版 `22d1ea4` がCのシンボル名を参照することを確認した。 [初回検証](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/48082113801) [再検証](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/48084435798)
- 修正版の原作552単位・固定Metalの厳格リンクは全分類未解決0件。合成PAD、無ディスク90秒、起動報告65項目、iPhone用IPAの検査に合格。非公開の配布先から取得し直したIPAは4,636,461バイト、SHA-256 `960ee4fce4876bcbf2baf0c977394a3c214e8f478f742563cfe630da1b0988ef`。版、ZIP CRC、実機arm64、実行ファイルのハッシュが配布記録と一致した。 [本人専用のbuild 30 IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/7d14648b7dbc10a40eae9a6e920a2f0c41aa838d/builds/expanded-retail/0.1.2-b30-22d1ea4b5abb-960ee4fce487/OrreAssetFreeProbe-0.1.2-b30-unsigned.ipa)
- **次にやること**。入力テストと実際の縦持ち片手操作を、移動・メニュー・バトル・セーブと同じ実機試験で確認する。 [一括試験](cloud/実機再試験_日本語.md#build-30の一括試験)

## 2026年12月9日（日本時間） — XD build 31の素材用ファイル選択

- build 30までの素材用ボタンは共有DiscInboxの候補一覧を出すアクションシートを使っていた。build 31の `84ff051` はファイルAppを開く専用ボタンと専用取り込み経路を追加した。選択URLのヘッダーからディスクIDを読み、GC6J01のときだけ役割 `language-source` に原子的に登録する。失敗時は選択ファイル名と実読込IDを表示する。
- 合成試験ではXD・コロシアム実行用・比較用を登録した状態を作り、DiscInbox外のGXXE01と読取不可のイメージの拒否、GC6J01の登録と再読込、既存4参照とセーブのバイト一致を確認する。
- build 31は原作552単位と固定Metalの厳格リンク未解決0件。Macではディスク取り込み177項目、起動用ディスク選択27項目、起動報告65項目とiPhone用IPAの検査に合格した。配布先から再取得した4,639,364バイトのIPAは、版、arm64、ZIP CRC、SHA-256 `9bbb9d7cdd50c0401118df11a722561f311d1450ea1bb4d4c509a36168149d8b` を確認した。 [本人専用のbuild 31 IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/6b413e5c4b804e5faaa0b3d5efe14f4bc66ca144/builds/expanded-retail/0.1.2-b31-84ff051ed428-9bbb9d7cdd50/OrreAssetFreeProbe-0.1.2-b31-unsigned.ipa)
- **次にやること**。ファイル選択画面と、素材用の登録結果・次回起動時の再読込を実機で確認する。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/48091890026) [一括試験](cloud/実機再試験_日本語.md#build-31の素材用ディスク試験)

## 2026年12月9日（日本時間） — XD build 32の日本語表示

- 本人のiPhoneでbuild 31のGC6J01素材登録と日本語パック0.1.2・1,394件の検証が成功した。日本語表示専用ブランチ `codex/xd-japanese-display` の `4a221c5` で、素材用ディスクからの字形読み込みと原作の3つの文章検索を接続した。
- 原作と同じ項目ID・フォント・原文ハッシュの訳文を使う。異なる訳文候補、字形不足、制御コード不一致、元文の行幅を超える訳文は英語に戻す。フォント切替03・04の保留16件は英語表示。起動報告にはフォント別の文字数と差し替え・復帰の件数を記録し、画面上部の「日本語診断」で最近の差し替え・復帰IDを確認できる。
- Linuxの合成試験ではDOLとLZSS圧縮FSYSの字形読み込み、原文ハッシュ用のバイト列への変換、差し込みの保持、行幅・制御コード差分・欠字による復帰を確認した。AddressSanitizerとUndefinedBehaviorSanitizerでも同じ試験に合格した。Macでは原作552単位と固定Metalの厳格リンクで未解決0件。無ディスク90秒、合成ディスク取り込み177項目、XDパック62項目、起動報告65項目、合成字形と制御・行幅、実機向けIPAの検査に合格した。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/48196615963)
- 本人専用の非公開配布先から再取得したIPAは4,653,372バイト。版、arm64、ZIP CRCと実行ファイルのハッシュが配布記録と一致した。IPA SHA-256は `19cb1fa15b1bcd15ffda0d14bbdbf9bbbb78a01130b34ecdbe0f1e781df37487`。 [本人専用のbuild 32 IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/6a42df5dbeb3aea6f2f94f99739674138ee23770/builds/expanded-retail/0.1.2-b32-4a221c5e7224-19cb1fa15b1b/OrreAssetFreeProbe-0.1.2-b32-unsigned.ipa)
- **次にやること**。iPhoneでタイトル画面から最初のバトルまで1回で進め、字形の収録、表示と制御、英語に戻った項目IDを確認する。 [一括試験](cloud/実機再試験_日本語.md#build-32の日本語表示試験)

## 2026年12月9日（日本時間） — XD build 33の消音スイッチ対応

- `codex/xd-silent-mode` の `2b9c301`。build 32を基に、既定の音声カテゴリを `soloAmbient` に変更した。「マナーモードでも音を出す」をオンにすると `playback` と従来のミックス設定を使う。原作と自作確認音で同じ設定を参照する。
- 音声経路の行に実際のカテゴリとアプリ内設定を記録する。出力先変更・割り込み・復帰は既存のセッション通知を使い、音声キューと戦闘切り替えの処理は既存の経路を通る。Macでは原作552単位と固定Metalの厳格リンクで未解決0件。合成音声キューの枯渇後の回復、無ディスク90秒、合成日本語、起動報告65項目、IPAの検査に合格した。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/48198507478)
- 配布先から再取得したIPAは4,654,086バイト。版、arm64、ZIP CRC、実行ファイルのハッシュとIPA SHA-256 `13c316dc02bb2390e5242f2b51775eb6f3328c5c92851bb78dfd3a53c23e011d` を照合した。 [本人専用のbuild 33 IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/8efee8fe14a81085c4c6f79c0c64a643fec7b1fa/builds/expanded-retail/0.1.2-b33-2b9c3018361f-13c316dc02bb/OrreAssetFreeProbe-0.1.2-b33-unsigned.ipa)
- **次にやること**。本人のiPhoneで消音時の実際の出力、Bluetooth切り替え、復帰、戦闘の音を日本語表示と同じ試験で確認する。 [一括試験](cloud/実機再試験_日本語.md#build-33の消音と日本語表示の試験)

## 2026年12月9日（日本時間） — XD build 34のBluetooth音声と日本語

- Bluetooth音声 `3c0b5a6`。build 33のBluetooth 44.1kHzでは待機6前後に回復しても枯渇を繰り返した。A2DPは出力遅延とI/Oバッファー長から20ms単位で目標を7〜22に設定し、スピーカーは6を使う。出力が変わると新しい目標で先にPCMを溜める。補充無音はスピーカー、Bluetooth A2DP、その他について回数と初回・最終時刻を記録する。
- 44.1kHzの20msは882フレームで、DMA1回の5msが端数になっても変換器の出力をバッファーへ連続して詰める。実機で安定した1秒の変換結果は88,200サンプル（左右を別に数えた値）。DMA通知は原作スレッドのポーリングで動き、ひとつのFIFO再生が詰まると通知も遅れる。約1秒の描画停止に対する実時間DMAは未解決。バッファーを深くする対策は短い揺れを対象にする。
- 日本語 `3fc0fe0`。iOSの原文と描画のコード順はBEと確認済み。照合と描画へ渡す訳文を修正し、GC6J01の探索対象を拡張した。build 33で共有された不一致の具体的なIDは1件で、実機側のハッシュと制御位置は記録されていなかった。build 34に最大10件の照合診断を追加した。 [PC側と揃える照合規則](cloud/build34_原文照合_日本語.md)
- 試験準備 `3c56989`。補助字形の相対位置のBE返却を `5f1c6f0` と `3b9366d` で確認・修正した。共通検査と合成字形・制御・行幅のローカル検査に合格。Macで原作552単位と固定Metalの厳格リンク未解決0件、無ディスク90秒、44.1kHz変換とキュー回復、合成字形・制御・行幅、XDパック65項目、起動報告65項目に合格した。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/48288194316)
- 非公開配布先から再取得したIPAは4,671,483バイト。版、arm64、ZIP CRC、IPAと実行ファイルのハッシュを照合した。IPA SHA-256は `8c8d9d1efd9800abea842fa2e7605fa73cc52c9414aef3b59ee2d44505523314`。 [本人専用のbuild 34 IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/a8896c2a9c9dc01e276367cf6728aaec587fba30/builds/expanded-retail/0.1.2-b34-6ec14d29d686-8c8d9d1efd98/OrreAssetFreeProbe-0.1.2-b34-unsigned.ipa)
- **次にやること**。入力テスト、スピーカー、Bluetooth切り替え、戦闘、セーブを一度に確認する。 [一括試験](cloud/実機再試験_日本語.md#build-34の一括試験)

## 2026年12月10日（日本時間） — 片手・両手の操作配置

- 片手右持ちを既定にして、左持ちと両手の配置を追加した。操作の設定で不透明度、各操作の位置と大きさを変更できる。保存と初期配置への復帰は配置ごとに行う。
- メインスティックは指を置いた位置を中心にする。C スティックの軸も原作の PAD 入力へ接続した。入力テストは全ボタン・十字キー・両スティックの方向を配置別に記録する。
- 素材不要の共通検査と、既定配置の境界・重なり、両スティック・ボタンの合成入力と解除を Linux で確認した。UIKit の操作感とタッチは iPhone の入力テストで確認する。
- **次にやること**。日本語の字形の読込元、英語に戻る理由、前回の診断を確認する。

## 2026年12月10日（日本時間） — 日本語フォントと診断

- 固定の北米版コロシアムで共有字形の REL の読み込みを確認し、GC6J01の素材探索に追加した。合成データで REL からの採用と不正なデータ境界の除外を確認した。字形の採用元・未取得コード範囲・前回の診断を起動報告に加えた。
- 原文または訳文の欠字、行幅超過を分類する。ITEMS と SAVE の未収録IDをPC側へ渡す文書に記録した。EXIT は候補あり。実機での字形の全数と3件の分類は次の報告で確認する。 [調査と項目ID](docs/build35-japanese-glyphs.md)
- **次にやること**。戦闘の技、音声 DMA、ボイス、ARAM、補充無音を同じ時系列で追えるようにする。

## 2026年12月10日（日本時間） — 技と音声の時系列

- 原作の演出開始と補充無音の実時刻を、前後2秒の FIFO・DMA・音楽／効果音ボイス・DVD・ARAM・ARQ の計測と同じ報告に出す。
- 起動と切替時は経路に応じたPCMを先に溜め、再生中はキューが空に近い場合だけ補充無音を入れる。実機上の効果は未確認。
- build 34 に技の時刻とボイス数がないため、音切れとの因果関係は未確定。描画が長時間止まったときの DMA の独立は未解決。 [実機報告の比較と計測方法](docs/build35-audio-timing.md)
- **次にやること**。build 35 を main に取り込み、Mac 検査を経て本人専用の IPA を生成する。

## 2026年12月10日（日本時間） — build 35のMac検証と非公開配布

- `main` の `d9b4adc` から build 35 を生成した。Mac で原作552単位と固定MetalのiPhone向け厳格リンクは未解決0件。無ディスク90秒、合成PAD・音声キュー、カード保存・再読込、合成の日本語字形と行幅、起動報告68項目が合格した。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/48471735532)
- build 35のXD 552単位とコロシアムの固定基準1,633単位の実機前点検を実施した。XDの固定関数アドレス77件、データ再配置89件、変換で生成した関数参照444件はすべて登録済み。両作品のiOS向け生成IRで定数i32ポインターによる直接読書きは0箇所。 [点検範囲](cloud/実機前の互換性点検_日本語.md)
- 非公開配布先からIPAを再取得し、版、arm64、署名なし、ZIP CRC、IPAと実行ファイルのハッシュを照合した。4,686,019バイト、IPA SHA-256 `9aa35866d998e80cc650e92603b7a3537d114685dc5b9c3f84d05faa52c7b3b2`。 [本人専用のbuild 35 IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/fd0a9db5d02231a83a0d7f28260a1543a9e2d38c/builds/expanded-retail/0.1.2-b35-d9b4adcd6aaa-9aa35866d998/OrreAssetFreeProbe-0.1.2-b35-unsigned.ipa)
- **次にやること**。iPhoneで片手と両手の入力テストから始め、スピーカーで日本語表示と技の音を確認する。Bluetoothに切り替えて戦闘を2〜3回行い、セーブ直後に起動報告を共有する。GC6J01実ディスクでの字形の全数と復帰3件の理由、実機音切れと技の時刻の対応は未確認。 [一括試験](cloud/実機再試験_日本語.md#build-35の一括試験)

## 2026年12月10日（日本時間） — 描画待ち中の音声DMA

- GP FIFOの命令境界とMetal完了待ちで実時間のAI期限を処理する。原作のコールバックとDSPは同じ原作実行権で順に実行する。1秒の合成停止に対しDMA200回とPCM 32,000フレームを検査する。 [方式と試験](docs/build36-audio-dma.md)
- **次にやること**。Macの厳格リンクと合成停止試験を確認し、GC6J01の字形読込元を調べる。

## 2026年12月10日（日本時間） — 日本語字形の出典と行幅

- `common.fsys` 内の共有RELを資源名で探し、採用元の確認情報を起動報告に追加した。原文・訳文の実測行幅と超過量、PC向けの原文ハッシュ比較を記録する。合成の共有字形と測定試験は合格。GC6J01の実ディスクでの網羅と実測再集計は次回の報告で確認する。 [字形と照合](docs/build36-japanese-font-sources.md)
- **次にやること**。縦持ちの入力と音声優先設定を調整する。

## 2026年12月10日（日本時間） — 縦持ちの調整と他アプリの音声優先

- 移動を8方向のフローティング十字キーに切り替えられる。Aの左下にBを配置し、縦に固定した。既定配置の境界と8方向の合成入力を確認した。 [縦持ちと横画面の案](docs/portrait-and-landscape-controls.md)
- 「ほかのアプリの音を優先する」は既定オフ。オンのときはiOSのセカンダリ音声の通知で、AudioQueueの最終音量だけを切り替える。キューの世代とPCM供給は維持する。マナーモードでも音を出す場合は `playback + mixWithOthers`、それ以外は `ambient`。iPhoneのPiP・音楽・経路切替は実機確認が必要。
- **次にやること**。FIFO内の描画時間を分けて計測し、状態変更の繰り返しを軽くする。

## 2026年12月10日（日本時間） — GP FIFOの描画内訳

- 命令・頂点・TEV・素材・Metal・待ち・音声期限の区分を追加した。Metalで未使用テクスチャースロットの走査を省く。実機の内訳と見た目の照合は次回確認する。 [計測範囲](docs/build36-render-timing.md)
- **次にやること**。試験手順と版番号を更新し、mainに統合してMac検査を通す。

## 2026年12月10日（日本時間） — build 36の試験準備

- 描画完了を1秒待つ合成試験でDMA200回とPCM 32,000フレームを確認した。 [音声変更のMac検証](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/48485554314)
- 0.1.6のパック導入、8方向の入力、スピーカーとBluetooth、音楽・PiP、保存直後の報告を試験手順に記録した。
- **次にやること**。統合後のmainでMac検査と非公開IPAの照合を行う。 [実機試験](cloud/実機再試験_日本語.md#build-36の一括試験)

## 2026年12月10日（日本時間） — build 36のMac検証と非公開配布

- `main` の `b3cc0fc` から生成した。原作552単位と固定Metalの厳格リンクは未解決0件。合成の描画停止1秒でDMA200回とPCM 32,000フレーム、AudioQueueのゲイン切替、無ディスク90秒、合成入力と日本語、起動報告68項目が合格した。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/48486820517)
- Linuxの実時間1秒の合成GPU待ちで200回のDMAとDSPコールバックを確認した。別の通知は描画待ち中に実行せず、通常のポーリングで処理した。
- XD 552単位とコロシアムの固定基準1,633単位について、MEM1の別名、MMIO、エンディアンと整数幅、関数登録を再点検した。既存の固定版の生成IRを用いた。XDの関数アドレス参照77件、再配置89件、変換で作る関数参照444件はすべて登録済み。 [点検範囲](cloud/実機前の互換性点検_日本語.md)
- 非公開配布先からIPAを再取得して版、縦固定、arm64、ZIP CRC、IPAと実行ファイルのハッシュを照合した。4,691,936バイト、IPA SHA-256 `34e960b05bd11c4fd217da13d14c7e7b74f15b23d128b0c3b30ce330cbaad35b`。 [本人専用のbuild 36 IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/a9b9a7d393cae720c83b7993a0cf74e379e89ea9/builds/expanded-retail/0.1.2-b36-b3cc0fcd5475-34e960b05bd1/OrreAssetFreeProbe-0.1.2-b36-unsigned.ipa)
- **次にやること**。iPhoneで0.1.6パック、新しい移動方式、日本語の字形と行幅、同じ技でのスピーカーとBluetoothの音、音楽・PiPのオン／オフ、復帰とセーブを一度の試験で確認する。 [実機試験](cloud/実機再試験_日本語.md#build-36の一括試験)

## 2026年12月10日（日本時間） — build 37 優先1の調査

- build 36の端末では、FIFOの進行とともにDMAが毎秒195回から30回まで低下し、次の記録まで約14秒開いた。Bluetoothの補充無音は130回、スピーカーは0回だった。合成試験は割り込み許可済みで、通常の割り込み処理の外からMetal待ちの関数を直接呼んでいた。
- 実機では `GSgfxGPUProcessBlock` が割り込み禁止中にGP FIFOを接続する。移植側はその場でFIFOを同期再生するため、描画中のAI期限処理は拒否される。後続ブロックはGXブレークポイント通知から処理され、通常のポーリングの再入禁止にもかかる。ゲームCPU、ゲストAI割り込み、DSP合成は同じ実行権に依存する。AudioQueueの再生側は別に動くが、新しいPCMが届かなくなる。
- 約14秒を使った具体的な処理は未特定。FIFOの合計には命令処理、Metal待ち、実行権が進まない時間が含まれる。
- **次にやること**。原作のCPU側のFIFO接続を終えた境界で、描画中のAI期限だけを処理できるようにする。通常の割り込み、GX完了通知とゲストスレッドの順序は維持する。

- **優先1の実装**。ゲストが記述子を確定したフレームFIFO入口に限り、FIFOとMetalの待ち中にAIを処理する。通常の割り込みの再入は許さず、GX通知を処理中のAI再入も防ぐ。パイプライン作成をMetalの非同期APIへ渡し、既存のシェーダーワーカーの結果も音声の期限ごとに待つ。Bluetoothの待機目標は従来値。
- 合成の負荷試験を毎秒700〜900msの描画負荷4秒と連続14秒の待ちへ拡張した。毎秒DMA200回・PCM32,000フレームを検査し、実機の停止時に独立タイマーでGX処理区分とメモリーを記録する。
- GP FIFOの別スレッド化は次段階。現在はGP側がゲストの頂点・テクスチャーとXFBを直接参照し、GXの完了通知が次のFIFO区間を決める。並行化にはコピー・パレット・トークン・ブレークポイントを順序付きで受け渡し、提示だけを落とせる境界が必要。

- **優先2の実装**。XFBコピー数を原作描画の指標にし、表示数・最大表示間隔・タッチ入力から後続XFBをUIKitへ反映するまでの推定値を記録する。30fpsの表示リンクと1枚分の受け渡し枠で提示する。原作の処理周期は従来どおり。シェーダー・パイプラインにかかった時間も分けた。技280/85での重い順と効果はiPhoneの計測で確認する。

- **優先3の調査**。0.1.15のf0 160/330、f1 7/194は、build 36の資源名による共有RELの探索後も不足している。手元の固定参照ソースは北米版で、GC6J01の本来の資源とf0/f1への登録順は、集計値だけでは特定できない。GC6J01の全字形と行幅の再計算は保留し、18件はbuild 36の計測値として扱う。PC向けの訳文短縮一覧は確定していない。

- **優先4の実装**。縦持ちの移動を固定中心の十字キーに統一した。斜めを含む8方向を等角度でスティック入力へ変換し、指を離さず変更できる。操作群を上寄せし、同じ大きさのA・Bを斜めに配置した。ボタンの表示をタッチ領域より片側4座標分小さくした。以前のカスタム配置は別キーに保持する。合成の方向・配置試験は合格、iPhoneでの押しやすさは未確認。


- **優先5の準備**。build 37の試験を同じセーブ・場所・技によるスピーカーとBluetoothの比較にした。非公開配布とMac検査の結果は完了後に追記する。 [実機試験手順](cloud/実機再試験_日本語.md#build-37の一括試験)

- 優先1の作業ブランチはMacで552単位の厳格リンク（未解決0件）、描画負荷4秒と停止14秒の合成音声試験、無ディスク90秒を通過した。統合後の最初のMac検査では片手配置のSTARTとCのタッチ領域が規定の間隔を満たさず、合成入力で停止した。Cを4座標分下げ、片手右・片手左・両手の配置と8方向の幾何試験を再実行した。統合後のMac検査をやり直す。 [音声変更のMac検査](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/48520693314) [最初の統合検査](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/48521308824)

- Linuxでも、割り込み禁止の描画待ちをホスト時計で模擬した。毎秒700〜900msの負荷4秒は2回とも毎秒200 DMA・32,000 PCMフレーム。実時間の連続14秒は2,789回と2,792回で、それぞれDMA間隔が最大62.3msと44.4ms、時刻再設定が1回だった。14秒の実時間では毎秒200回の安定を確認できていない。iPhoneの技前後と補充無音を再計測する。
- 実機前の互換性点検はbuild 37のXD 552単位を再生成し、コロシアムの既存固定基準1,633単位と合わせて実施。MEM1別名、MMIO、バイト順・語幅、関数表を点検した。XDの77件のアドレス参照、89件の再配置、444件の変換時参照はすべて登録済み。Linuxでのシンボル接続の入力には従来の候補表と今回のFIFO入口を用い、厳格リンクの結果はMacの再検査で確認する。 [点検手順](cloud/実機前の互換性点検_日本語.md)

## 2026年12月10日（日本時間） — build 37のMac検証と非公開配布

- 修正後の `main` の `baccbd4` で、原作552単位と固定Metalの厳格リンクは未解決0件。合成入力、毎秒700〜900msの描画負荷4秒と連続14秒の停止を模擬したDMA・PCM、無ディスク90秒、合成ディスクでの日本語字形・行幅、起動報告68項目が合格した。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/48523042930)
- 本人専用の非公開配布先からIPAを再取得し、版、arm64、縦固定、ZIP CRC、IPAと実行ファイルのSHA-256を照合した。4,696,555バイト、IPA SHA-256 `f9911ff46071fa78f0c92e8f28cccb8ec07c8fff9d2c2851f97304b6a3e5d6e0`。 [本人専用のbuild 37 IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/059d1d070289e07bc9ef909d28591f39e72b49ad/builds/expanded-retail/0.1.2-b37-baccbd45454a-f9911ff46071/OrreAssetFreeProbe-0.1.2-b37-unsigned.ipa)
- **次にやること**。同じ重い技をスピーカーとBluetoothで試し、経路別の補充無音、最小DMA/秒、フレームと入力遅延、停止診断を比較する。GP FIFOの別スレッド化と描画負荷の軽減、GC6J01の本来の字形資源の確定と全字形での行幅再計算は残っている。 [実機試験手順](cloud/実機再試験_日本語.md#build-37の一括試験)

## 2026年12月11日（日本時間） — build 38の起動クラッシュ調査

- `submit` は `mainCmd()` のバッファーを `commit` して `s_inFlight` に載せ、`s_main` を空にする。`waitSerial` は、要求シリアルが未送信なら先に `submit` し、送信済みの一覧から同じシリアルのバッファーを拾う。build 37ではGPU完了前かつAIの期限が有効なとき、そのバッファーに `addCompletedHandler:` を後付けしていた。`writeBP` の描画同期トークンから通る経路で、実機のSIGABRTと一致する。発生に古いバッファーの取り違えや二重コミットは必要ない。
- 修正は `submit` でシリアルごとの完了グループに結びつくハンドラーを `commit` 前に一度登録する。`waitSerial` は同じバッファーとグループを保持して、AI期限までの待ちと完了待ちを行う。完了通知はMetal側からグループだけを解除し、FIFOやゲストの状態は従来の実行権で更新する。
- Macの回帰試験は、固定版の `GSgfxGPUProcessBlock` とブレークポイント通知を実行する。次のブロックに合成のBP同期トークンを置き、コミット済みのMetalバッファーを共有イベントで待たせる。通知中の音声DMAがPCMを2回以上送った時点でイベントを解除し、同期トークンと次のブレークポイントまで進むことをMetal API Validation付きで検査する。
- `waitSerial` に入る前に、最後に届いた起動段階番号・スレッド名・関数名を保存する。音声の段階が待ち中に進んだ場合も更新し、同じ段階の連続待ちで書き込みを繰り返さない。再起動後の報告で前回の事前記録を確認できる。
- 初回のMac実行では、API Validationが有効になったことと厳格リンク未解決0件を確認した。試験の共有イベントを挿入する前に既存エンコーダーを閉じる必要があり、そこで回帰試験が停止した。試験側で描画とblitのエンコーダーを閉じてから待ちを挿入する。 [最初のMac検査](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/48694969826)
- **次にやること**。`main` のMac検査と非公開配布を確認し、iPhoneのスピーカーとBluetoothでロゴ後の音まで起動することを確かめる。 [実機試験手順](cloud/実機再試験_日本語.md#build-38の起動再試験)

## 2026年12月11日（日本時間） — build 38のMac検証と非公開配布

- `main` の `eebea5f` で、552単位と固定Metalの厳格リンクは未解決0件。Metal API Validation有効の回帰試験で、ブレークポイントからのFIFO再入、コミット済みバッファーを待つ間のPCM供給、描画同期と次の通知まで確認した。高負荷・14秒停止の合成音声試験、無ディスク90秒、合成入力・日本語、起動報告70項目も合格した。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/48696033839)
- XD 552単位とコロシアム1,633単位の固定IRで、MEM1別名・MMIO・エンディアンと語幅・関数表を再確認した。変更はホスト描画・記録側で、XDの関数参照77件・再配置89件・変換時参照444件はすべて登録済み。コロシアム側の未登録1件は従来の可変引数コールバック。 [点検手順](cloud/実機前の互換性点検_日本語.md)
- 非公開配布先から未署名IPAを再取得し、版、arm64、縦固定、ZIP CRC、IPAと実行ファイルのSHA-256を照合した。4,697,819バイト、IPA SHA-256 `4659f02aafe907cefb4d761dad1db952a449b6520253ef5717de801899b0e5f2`。 [本人専用のbuild 38 IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/2e10feaf0d08dc0806e97c6719ce006664d2c675/builds/expanded-retail/0.1.2-b38-eebea5f64496-4659f02aafe9/OrreAssetFreeProbe-0.1.2-b38-unsigned.ipa)
- **次にやること**。iPhoneでスピーカー・Bluetoothの両方で別々に起動し、ロゴ後の音まで確認する。両方で通過したら同じ技での音切れ比較、固定十字キーとA・Bの試験に進む。 [実機試験手順](cloud/実機再試験_日本語.md#build-38の起動再試験)

## 2026年12月11日（日本時間） — build 39のフィールド計測と描画同期

- build 38の実機では約261秒の間に強制終了なし。描画が重い区間でもDMAは毎秒約200回。Bluetoothの補充無音0回、スピーカーは起動時の7回だった。フィールドのBGMの音割れを調査する。
- XDの固定版ではAX相当の処理はMusyXの `salCallback` と `dspResumeCallback` から `callUserCallback` に入る。実際にコールバックが呼ばれた回数をDMA回数と並べる。定常の5ms周期は1回対1回が目安で、DSP完了待ちによる次の通知での実行も数える。
- MusyXのストリーム処理でDSPの読取位置と補充位置の循環差を補充前後に記録する。補充後の残りをサンプル数、回数、ソース周波数で換算した最大msで出す。この値は同一周回内で観測できた補充残で、丸一周の取りこぼしや実際に古いPCMを読んだ時間の確定には追加計測が必要。出力の段差候補はホスト音量適用後・変換前の左右いずれかに半スケール以上の隣接差が出たPCMフレーム。DMA境界を別集計し、リミッターのブロック数と並べる。実機で原因を絞り、補充待ちやミックスの変更を判断する。
- GSsndのBGMは手動で半バッファーずつARAMへ転送する。そのため通常の半分未満の補充残と区別し、実際に補充条件を満たした時点で左右の元データが未準備だった回数と、読取位置が半バッファー境界を越えた最大msも記録する。
- 同一GP FIFO区間では、BP同期トークンごとに描画バッチを確定する順序を維持し、GPU完了待ちを区間末尾の一回にまとめた。通知は完了後に元の順序で渡す。EFB・XFBの画素やバッファーの再利用に必要な待ちは維持する。回帰試験ではFIFO再入中に2個のトークンが一回の待ちで順に届くことを検査する。同期トークン数、待ち回数、GPU待ち、commit数、原作時計と実時間の比率を毎秒出す。
- Metalの `waitSerial` の残りの呼び出しを確認した。画素をCPUへ返す `glReadPixels`、転送後のバッファーマップ、GPUが使用中の資源の再利用、クエリ結果・フェンスの明示待機、フレーム資源の巡回が該当する。GPU内だけのコピーは同じコマンド列で順序を保つ。フィールドでどの待ちが支配的かは、build 39の同期トークンと待ち回数を含む実機報告で確認する。
- 固定版の `flooSetFrameRate` は、フロア種別5・6をロック値0（59.94Hzで約60）、種別1〜4と既定を値1（2リトレースで約30）にする。この移植の60fps設定は固定待機を省くため、build 38のXFB数だけでは地点の原作設定を判定できない。時計の比率は原作の丸め済みリトレース時間をNTSC実時間で割った値で、XFB数とは別。
- 移動用十字キーは中心を維持し、標準配置の当たり領域を片手で94→108、両手で92→106にした。上段の補助ボタンを調整し、A・Bの位置と大きさは従来値。
- **その場セーブの実現性**。任意時点の保存にはMEM1・ARAMとゲストCPU／スレッド、GX/FIFO・GPU資源、DSP/AIとストリーム、DVDの保留要求、VIと入力を含む必要がある。実際のGSスレッドの継続にはネイティブの戻り番地、スタック、pthreadやMetal/AudioQueueの状態が混ざる。VI直後にFIFOとDVDが空でも、次回起動でその継続を安全に復元できない。生スタックを保存する実装は見送る。
  - フィールドの区切り限定なら、原作側の再入場に必要なマップ、座標、イベント、パーティー、乱数を論理データとして復元する試作に3〜5開発日程度。既存セーブと独立した3スロット、版・ディスク照合、確認画面、原子的な書込みと破損回復を含む。イベント途中の再現には地点別の検証が必要。
  - 戦闘ラウンドの区切り限定は、コマンド選択、ターン順、状態異常、乱数、演出・音声の再構築も必要で追加1〜2週間程度。任意の演出途中は、再コンパイル側で移植可能な継続状態を用意する設計から必要で、現時点で工数を確定できない。保存先はいずれもアプリ内。
- バックグラウンド移行の世代を計測区間で比較する。復帰後にタイマーが再開しても、その空白にバックグラウンドが含まれたことを表示する。出力切替は既存の安全なキュー再構築経路を使う。既存ログで切替中の破棄・準備・開始を比較し、ブルートゥースとスピーカーの遅延差を測る。
- GC6J01の元のフォント資源と登録順は実データでの照合待ち。27件はbuild 38の診断値として扱い、全字形で再計測してからPC向けの一覧を確定する。
- `main` の `bbaf1deff98cffac1719411fc9fdbba1e4f5b4e8` を無料Mac Actionsで検証した。552単位のiPhone厳格リンクで未解決0件。Metal API Validation付きのFIFO再入・AI期限、描画負荷4秒と停止14秒の音声DMA毎秒200回、無ディスク90秒、合成PAD・日本語と起動報告70項目が合格した。非公開の配布先から取得し直した未署名IPAは4,699,668バイトで、ZIPと実行ファイルの検査に合格した。IPA SHA-256は `49b1ada4f2dd9917e988f9261a1350c76ebfc856d9833f08c086e671212d2701`。実機でのBGM、GPU待ち、描画結果は確認待ち。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/48702204233)
- **次にやること**。同じセーブ地点で60秒、BGMが割れる時刻と新しい音声・描画計測を照合する。 [実機試験手順](cloud/実機再試験_日本語.md#build-39の実機試験)

## 2026年12月11日（日本時間） — build 40

- 基準は `main` の build 39（`2b45d6c`）。実機では約767秒動作し、強制終了なし、ゲーム時計は実時間の98〜102%、BGM補充待ち0回。本人は音割れとカクつきが気にならず、固定十字キーとBを数回押し間違えた。
- 固定十字キーの標準位置を画面の左へ移す。360ポイント幅で右手・両手は32ポイント、左手はAとの判定が重ならないよう5ポイント。表示と判定は同じ矩形から計算する。右手・左手・両手で左端まで50・165・6ポイント残り、Bとの水平方向の判定間隔はそれぞれ9→41、88→83、55→87ポイント。左手のBは元から十字キーの左にある。実画面では操作欄の縮尺が掛かる。A・Bと十字キーの大きさ（片手108、両手106）は従来値。本人確認として、すでに個別編集した有効な配置は保持し、「初期配置に戻す」で新しい位置に切り替わる。
- その場セーブは、原作の `FloorManager::makeSaveData` が作る `ANSW` 状態を使う。フィールドのスクリプト変数・イベント、主人公の再開位置と向き、手持ち・持ち物・フラグを含む固定版の論理データとHSD乱数を採取する。メモリーカードへの書込みは呼ばない。ディスクID・リビジョン・DOLの照合値、版番号、SHA-256を持つ3枠に原子的に保存する。保存先はアプリ内のバックアップ対象外。
- 保存要求は、原作で主人公を操作できるフィールドの区切りに限って処理する。メッセージ、フェード、操作禁止、イベント処理、戦闘、階層が重なったフィールドは対象外。再起動後はアプリメニューで枠を選び、確認後、タイトルから原作の続き用経路で再入場する。本人確認として、枠が一つでもあると起動時にアプリのメニューを表示する。Mac合成試験では新しいゲストの割当てでマップ・位置と向き・手持ち・フラグ・乱数を読み戻し、版・ディスクの違いと破損を拒否し、通常セーブが維持されることを確認する。実ゲームでの再入場はiPhoneで確認する。
- build 41 のターン境界では、入力途中のコマンドと対象、優先度で確定したターン順、倒れた個体・交代・各個体と陣営の状態異常や残りターン、場の効果、戦闘専用と既存HSDの乱数状態を別に採取する。原作の戦闘データにはポインターがあるため、個体・技・対象はIDや配列位置で表し、シーケンス・カメラ・モデル・演出は戦闘の進行と分離して戻す。戦闘開始直後とラウンド終了のどの時点でシーケンサーと演出が空かを確認してから接続する。
- GC6J01の字形は、固定のコロシアムソースの版別シンボルと、端末のDOL・共通REL・FSYS資源番号6の探索を照合した。公開されている固定ソースの設定はGC6E01のみ。DOLの3呼出し、`tableResBiosGetResPtr(1)`、フィールドの `floorReadFontPostFunc` をGC6J01の候補として確認したが、本来の日本語資源は特定できなかった。次は本人のPCでGC6J01の `GSmsgFontOpen` 相当の呼出しを追い、呼出し順、DOLセクション相対位置、FSYSメンバー・資源番号、バンクID・字数を記録する。`0xffff` 終端、バンク連結順、辞書のコード順も照合して、現行の候補探索から取りこぼした理由を切り分ける。ディスクや字形データはPC上で扱う。全字形で再計測してから行幅超過の件数と項目IDだけをまとめる。 [既存の字形調査](docs/build36-japanese-font-sources.md)
- 音声のゲイン・リミッター・補充処理、描画の待ちとcommit、毎秒計測はbuild 39の設定を維持。旧報告の361秒分のPCM段差候補180回・制限383ブロック、描画が重い場面のFIFO最大752ms/秒、BGM補充待ち0回、ゲーム時計98〜102%を次の比較基準にする。本人確認として、同じ場面・音声経路・計測時間で比べ、プレイ時間が異なる場合は段差候補と制限を経過時間でも正規化する。
- build 40の実機手順に3つの枠の再起動後の再入場、戦闘・会話・場面切替の保存制限、通常セーブ、字形と音声・描画の比較を追加。日本語パック0.1.54（4,163件）は非公開側の配置先を確認した。 [実機試験手順](cloud/実機再試験_日本語.md#build-40の実機試験)
- 作業ブランチの `34929ce` は標準無料Mac ActionsでXD全552単位のiPhone厳格リンクが未解決0件。Metalの回帰試験、無ディスク90秒、起動報告70項目、合成カード試験、フィールド保存枠の再起動後の復元、IPA検査に合格。そのコミットを `main` に取り込んだ。アドレス・エンディアン・MMIO・関数表の点検では、XDの固定関数参照77/77、コロシアムの固定北米版384/385（既知の可変引数コールバック1件）で、定数ポインターの未登録呼出しは両方0件。 [作業ブランチのMac検査](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/48741722231)
- `main` の `34929ce07d0537d18977b28ae9e9c3a1d8e43bbc` で同じMac検査が合格し、未署名IPAを非公開に保存した。配布先から取得し直したIPAは4,704,711バイト。ZIP CRC、iPhone用arm64、版とバンドルIDを確認した。SHA-256は `c47dbcb0c0d7df81658b333b8f48414457e51f6b538defdbaeb189d3e5334fe7`。 [配布用のMac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/48743494757)
- **次にやること**。実機で日本語パック0.1.54を入れ、十字キーとBの押しやすさ、3枠のフィールドへの再入場、保存不可の場面、通常セーブを確認する。 [実機試験手順](cloud/実機再試験_日本語.md#build-40の実機試験)

## 2026年12月11日（日本時間） — build 41

- build 40では地点141への読込を2回記録した。旧コードはスクリプトの読込成功とフロア番号で完了を出していた。通常カードの読込は枠の受け渡しより先に終了している。原作の続き用経路では位置の決定が再開位置と度単位の角度に依存し、その後にモジュールとスクリプトを復元する。実機記録だけではどの値がずれたかは判定できない。
- 枠からの再入場に保存時の実座標・向きを明示し、モジュールの再入場処理後、最初に主人公が操作できる境界で位置・向きと乱数を設定して読み返す。マップ・座標・向き・手持ち6枠の種類/HP・持ち物・進行フラグ・乱数の一致判定を記録し、全項目の一致を確認してから読込完了を出す。座標は0.03125、向きは0.002 radを比較許容範囲とした。カード終了前のデータ転送を拒否する合成試験を追加した。本人口頭確認用に、照合情報を持たないbuild 40の枠は端末に残し、build 41の再試験では通常SAVEから新しい枠を作る。
- 日本語は固定版の会話ウィンドウのスプライトと、メニュー・ボタンの描画矩形から幅・高さを取る。行数は使用フォントの高さと行間から計算し、固定寸法が取れないところは、その実行で観測した同種・同フォントの原文最大幅と最大行数を使う。差し込みは名前・数字・資源文字列ごとの長さ枠から上限を見積もる。本人確認として、未知の部品と初見の項目では同種の観測が増えるまで原文相当の上限になる場合がある。起動報告に旧判定との件数比較と項目ごとの上限・出どころ・超過を記録する。合成の84px対90pxは96px枠で採用、88px枠で不採用。build 40の58件すべての再測定には実機で同じ表示箇所を通る必要がある。
- build 40のスピーカーでは621.7秒の復帰後、628.8〜632.8秒だけ補充無音42回。復帰から15秒間、毎秒のストリーム差・BGM補充待ちと同じ行に、その秒の最少キュー深さ、セッション世代、最初のPCM登録、再生開始、補充開始時刻・無音数を出す。既存記録で供給側とキュー側を区別できないため、聴感対策の変更は実機での切り分け待ち。音量と制限はbuild 40の設定を使用する。
- GC6J01の場所の記録を、iPhone上の小さなJSONで受け付ける。DOLまたはFSYS・RELの指定位置でバンクIDと字形数を照合し、登録順に優先する。合成RELで正しい字形数の記録だけが一致し、既存探索も使えることを確認。本人のPCからの実リストはまだ未着。 [場所の記録形式](docs/gc6j01-font-locations.md)
- 戦闘のターン区切りの保存は本人決定どおりbuild 42へ移す。先にbuild 41で通常SAVEと別の地点・向きから復元し、状態の一致判定をiPhoneで確認する。戦闘の設計には「コマンド確定前または演出後の空の状態で採取」「戦闘開始用の個体と現在の状態を別に復元」「乱数の再設定後、演出再構築が乱数を消費する場合はゲーム進行の乱数列から切り離す」「確認画面から再入場するまで通常カードは読取りのみ」を追記する。
- 実機再試験は、配布準備時点の最新0.1.56（4,339件）、通常SAVEと別の地点・向き、枠と通常の「つづきから」の比較、日本語の旧・新判定、復帰後15秒の音声を案内する。build 40の参考値はPCM跳び14回、制限240ブロック、FIFO平均427ms・最大852ms、ゲーム時計95〜105%が348/360秒。 [実機再試験手順](cloud/実機再試験_日本語.md#build-41の実機試験)
- 作業ブランチの `bde0bf54d1f6409d1fc9baeff79b84733c9914b2` で、iPhone arm64の原作552単位と固定Metalの厳格リンク（未解決0）、Macの無ディスク90秒、FIFO再入・AI期限、合成保存枠の再起動・状態照合、日本語の字形と行幅、起動報告70項目が合格した。同じコミットを `main` へ取り込んだ。 [作業ブランチのMac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/48760374401)
- `main` で同じMac検査が合格し、未署名のbuild 41 IPAを本人専用の非公開リポジトリに保存した。配布先から読み直したIPAは4,714,420バイト。ZIP CRC、iPhone arm64、バンドルの版と署名がないことを照合した。SHA-256は `24b0d1187ab69da17889434750a52405430983dd226059ca6664d0251b5ddf9d`。 [配布用Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/48762469837) · [本人専用のbuild 41 IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/6187f75e2fc8b9dcc0428e5274c29b66bcedf6b3/builds/expanded-retail/0.1.2-b41-bde0bf54d1f6-24b0d1187ab6/OrreAssetFreeProbe-0.1.2-b41-unsigned.ipa)

## 2026年12月12日（日本時間） — build 42

- 基準は build 41 の `main`（`2d97339`）。実機は約1206秒で強制終了なし。フィールド枠は地点173で復元を確認。日本語は f0 158/360、f1 8/206、差し替え86件、行幅超過28件、原文照合不一致1件、訳文なし60件。
- 字形の束を調べると、旧実装は字形コード順・寸法・画像範囲のいずれか一つでも不正と扱った時点で束全体を捨てていた。半角・全角空白と画像幅のない項目は絵の検査をせず先へ進む。実画像を持つ非空白項目は従来どおり検査する。起動報告に束ごとの総数・読込数・空白除外数・採用数・束除外理由を記録する。合成400項目×6束で順序外の空白と無効な画像位置を無視し、各束の前後の字が読めることを確認した。不正な非空白項目を含む束は拒否した。実ディスク上の6束の位置と f0/f1 の伸びは実機で確認する。
- 行幅超過の先着10項目を、枠幅、訳文最大幅、差し込みと行数に加え、文字順ごとのピクセル値と測定元（XD字形・GC6J01補助字形・空白送り）で記録する。実字形の幅または高さが0なら未取得扱い。全角空白は描画と測定で同じフォント幅だけ送る。開きかぎ括弧ごとの一律32px加算を、原作の改行時の字下げに合わせた。合成の同一行では幅30pxの文が35pxの枠に収まった。研究所の `0000AC0D/f0` と旧版28件は同じ表示を通って再測定する。
- 片手の移動用十字キーは編集基準360ポイントで、右手・左手とも右19／下25ポイント。大きさ108。Bの当たり判定までの水平の空きは右手22、左手102ポイント。縦の編集範囲を片手だけ242ポイントまで延ばし、狭い場合は操作領域内に縮小する。両手の座標・大きさは従来どおり。編集済みの配置は維持し、「初期配置に戻す」で新しい標準位置を使う。
- **全状態のその場セーブの実現性**。固定再コンパイル版はゲストのPPC PCを毎命令保持せず、原作をARM64の関数・スレッドとして直接実行する。フレーム境界でもメインの呼び出し階層、`os_threads` のpthread（待機・ロック・TLS・ARM64の戻りアドレス）、GS協調スレッドのコンテキストが残る。永続化したアドレスや条件変数を再起動後に戻すと無効になる。ゲストのGX FIFOに加え、Metalのキュー・GPU作業とキャッシュ、DVD/ARQの通知、DSP・ストリームとAudioQueueも管理外のハンドルを持つ。現在のレンダラーとゲスト実行は単一セッションを前提としており、異なる状態を並べて照合する運用もできない。
- **復元可能な境界案**。フィールド操作可能時と戦闘コマンド選択時に、永続化用の継続地点を明示し、DVD・FIFO・GPUの完了と進行中の通知を確認する。ゲスト側状態の参照はID/ゲスト相対番地へ変換し、再起動時はタイトルより前の初期化から正規のスタック・スレッド・Metal・音声を作り直す。起動後に検証して切り替える設計と、失敗時に元へ戻せる検証経路を先に作る。今のフレーム境界だけでは安全性を確認できなかったため、build 42 は既存のフィールド枠を使用する。タイトル前からの復帰と戦闘枠は未実装。戦闘で保存不可の表示を確認する。
- **保存量と時間の計測**。24MiB＋16MiBだけで未圧縮1枠40MiB（3枠120MiB）。実装はメイン領域の予約32MiB、実ゲストArena上端28MiB、追加領域、低位割当て、復元用メタデータも考慮が必要。Cloud上の合成40MiBを5試行したところ、SHA-256計算・同期書込み・置換は中央値79ms（72〜337ms）、読取り・照合は中央値59ms（52〜78ms）。実機の時間、圧縮率、GPU等の待ちの長さは未計測。実データは使用していない。
- アプリの前景・背景の世代を原作のフレーム時計へ渡す。背景中は加算せず、復帰をまたいだ最初の時間差は通常1コマ分で数え直す。再走査の累積差もその計測点で破棄する。音声とFIFOの実時間計測は従来どおり。合成は背景中の計測あり・なしの両経路で検証する。実機では旧90秒1562%、150秒1023%のような復帰直後の跳ね上がりと、音声・映像の再開を比較する。 [build 42の再試験手順](cloud/実機再試験_日本語.md#build-42の実機試験)
- 作業ブランチの `4a52c8d36d7f59aa79a87f00fdb1fe28727b024e` で、iPhone arm64の原作552単位と固定Metalの厳格リンク（未解決0）、Mac無ディスク90秒、FIFO再入・AI期限、合成入力と復帰時計、保存枠、日本語の検査に合格した。実機前の静的一括点検では、XDの固定参照77/77、コロシアム384/385（既知の可変引数コールバック1件）、両作のiOS IRの定数関数引数の未登録0件。 [作業ブランチのMac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/48929752310)
- 同じコミットを `main` に取り込んでMac検証を再実行し、本人専用の非公開リポジトリに未署名IPAを保存した。再取得したIPAは4,716,317バイト。ZIP CRC、iPhone arm64、版、署名がないこと、SHA-256 `8619bc80447949959d11ba07c5e56bbcb2ff044d7bf0a2e059c03beb15b6335b` を照合した。 [配布用Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/48930895576) · [本人専用のbuild 42 IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/4360ec018c3c55ab1004819ff46b76bcaaac9a7d/builds/expanded-retail/0.1.2-b42-4a52c8d36d7f-8619bc804479/OrreAssetFreeProbe-0.1.2-b42-unsigned.ipa)

## 2026年12月13日（日本時間） — build 43

- 基準は `0c898ef`。build 42の実機では、GC6J01がf0 360/360・f1 206/206、差し替え44・行幅超過19・訳文なし53。短い実行で保存枠1・地点141へ戻り、操作段階23.6秒。アプリ復帰後の早送りと聴感上の音切れは本人確認で発生しなかった。
- 保存枠読込は原作画面と操作部を伏せ、PCMを消音する。原作の警告・タイトル・カード・メニューの初期化や読込は実行し、ロゴ前2秒待ち、ロゴのフェード、警告の固定待ちとキー入力、タイトルの演出待ちを短縮する。通常起動は従来経路。保存枠の検証後、操作画面と音を再開する。枠の原作データ形式が同じbuild 42からの引継ぎを許可し、ディスク・版・サイズ・整合性の確認は維持する。
- build 42で照合結果が欠けたのは、汎用の起動段階欄の120字制限で比較行が捨てられたため。専用欄に、保存時と復元後の地点・座標・向き・手持ちとHPのハッシュ・持ち物・フラグ・乱数・所持金、一致または不一致項目を1行で保存する。操作可能までの時間を端末準備、初期化、ロゴ・警告、カード、メニュー、再入場、照合に分けて記録。10秒の達成は実機で確認する。
- メニューの項目定義に明示された幅・高さは、原作が最初に文字寸法を参照する時点から使う。枠を特定できないときだけ観測上限に8pxの余裕を認め、件数と各項目の余裕を記録する。合成の70px対72pxでは、観測上限で採用し、実際の70px枠では英語に戻すことを確認。実ディスクの `0000046D/f1` は固定枠をソースから特定できず、実機の表示経路で確認する。
- 字幅の測定元が `?` だったのは、ゲーム側がビッグエンディアンで書く4バイトの値をアプリ側がリトルエンディアンで読んでいたため。幅と測定元を1つの整数の戻り値にまとめた。行幅の詳細を直近3回分まで端末内に残す。
- 枠を指定した起動の毎秒行には、復元中か復元後何秒か、キューの目標割れ増分、補充無音を既存の描画・FIFO・GPU待ちと一緒に残す。音声のキュー設定と描画経路は従来設定。場面の重さと読込直後の影響の区別は実測待ち。
- 片手は左右とも十字キーの中心をbuild 42から19ポイント下（基準座標 y=207、径108）へ移し、縦の範囲を261にした。Bとの水平の判定間隔は右手22・左手102ポイント。両手と編集中の個別配置は従来どおり。「初期配置に戻す」で新しい位置を使う。
- 戦闘ターン区切りの保存はbuild 44へ回す。実機では戦闘中に保存枠の「今はセーブできません」と無効の保存ボタンを確認する。 [build 43の再試験手順](cloud/実機再試験_日本語.md#build-43の実機試験)
- 作業ブランチの `d91dd41da40829c89cc247fa25ca2e7749eefbf4` で、iPhone arm64の原作552単位と固定Metalの厳格リンク（未解決0）、Macの無ディスク90秒、入力・音声DMA・描画、保存枠のbuild 42→43互換と所持金の照合、行幅の余裕と履歴保存を検証した。静的一括点検はXDの固定関数参照77/77、コロシアム384/385（既知の可変引数コールバック1件）、定数呼出し引数の未登録は両作0件。 [作業ブランチのMac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49053993953)
- 同じコミットを `main` へ取り込み、Mac検証を再実行して本人専用の非公開リポジトリに未署名IPAを保存した。配布先から再取得したIPAは4,720,945バイト。ZIP CRC、iPhone arm64、版番号、未署名、SHA-256 `dca8b13291320f0f6917502d83fc1265b9e6c413aa4f7b974b9efab14db496da` を照合した。 [配布用Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49054998395) · [本人専用のbuild 43 IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/4f71080187ac5120287c044305a638b8a96f2d0d/builds/expanded-retail/0.1.2-b43-d91dd41da408-dca8b1329132/OrreAssetFreeProbe-0.1.2-b43-unsigned.ipa)

## build 43配布後 — エンジンの音声キュー検証

- build 42の枠読込後は毎秒の目標割れが14→60→107→154と増え、補充無音は切替時の2回。キュー実装の目標割れはAudioQueueの返却で深さが目標から1つ下がった回数で、再生中に実際に無音を補う深さ（スピーカー3未満、Bluetooth A2DP 4未満）とは異なる。FIFO 422〜454ms/秒・GPU待ち303〜337msとの因果はこの記録だけでは判定できない。
- エンジンで毎秒のPCM投入数と最大投入間隔、バッファー返却数、最少深さ、目標をまたいだ数、補充域まで減った返却数、全返却、補充無音を記録する。キューを再構築する前の最少深さもその秒の記録に残す。同じ集計を通常起動と保存枠の復元後に出し、復元後の経過、FIFO時間、GPU待ちと並べる。PCM投入数は原作から受け取ったバッファーを数え、補充用に生成した無音は別集計。音量・待機目標・補充条件・描画設定はbuild 43の設定を使う。
- 合成検査は、音声が規則どおりに届く状態での目標割れ47回、キューが空になって無音を補う状態、計測前に旧キューを破棄した状態を再現する。次の実機比較では同じ地点で通常の「つづきから」と保存枠からの復元を行い、目標割れのみか、投入間隔・最少深さ・補充域や空の回数も悪化するかを確認する。
- `41e7591` の無料Mac Actionsで、XD 552単位・固定MetalのiPhone厳格リンク未解決0、Mac無ディスク90秒、Metal API Validation付きのFIFO再入、描画停止14秒でも音声DMA毎秒200回、AudioQueue合成の `queue_pressure_check: true` を確認した。投入が20ms間隔で続く合成では目標割れ47・補充域0・全返却0・補充無音0。空にした合成では補充域4・全返却1・補充無音5を区別した。破棄前の最少深さを翌計測窓に持ち越さないことも検査した。次の実機ビルド向けの作業ブランチへ保存した。配布中のIPAはbuild 43。 [Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49072562797)

## 2026年12月13日（日本時間） — build 43実機の枠復元停止

- 実機2回とも起動194・音声193で止まり、内部描画は約60fps。UIKit反映、PAD、カード読込199、移動入力198はいずれも記録されなかった。固定版を照合すると、build 43はタイトルの状態0からのFlash再生を飛ばし、入力待ちの状態0x20に直接進んでいた。元の入力コールバックはフェード完了かつFlash終端以降にのみ動作する。build 43はそこでタイトルのA入力も送らなかった。この経路だけで報告と同じ受付停止が起きる。
- 警告・タイトルの演出と状態遷移を原作経路へ戻し、各入力コールバックが受理可能になった時点で枠読込だけ自動で進める。原作のカード読込呼出しと戻り値、TITLE・CARD・MENUの受理、枠の作業メモリーへのコピー、再入場、照合、表示と入力の開放を記録する。コピー前は「通常起動へ」または30秒の打ち切りで手動操作へ戻る。コピー後30秒で照合中の場合は状況確認のため表示と入力を開放し、完了判定は照合まで保留する。カード・保存枠の形式と保存先は従来どおり。
- 固定版のタイトル関数を一時ディレクトリで抽出してコンパイルする無ディスク試験を追加した。原作のFlash開始と末尾待ち、タイトル入力、カードの読取り、メニュー、合成枠のコピー、再入場後の状態照合の順を通り、コピー前に待機を解除した場合と初回からの通常起動でカード側の内容が保持されることを確認した。本試験はゲームの実ディスクやiPhoneを使用しない。
- 警告の入力も固定版から抽出した関数を合成試験で実行し、受付前は自動で進まず、受付後に枠ありは自動、通常起動は手動で進むことを確認した。
- タイトルの修正だけをbuild 43に戻した対照試験では、Flash開始前に入力ウィンドウへ入り、合成検査が失敗した。修正コミット `ecc71a5` はMacの原作552単位・固定MetalのiPhone厳格リンクで未解決0件。無ディスク90秒、合成枠、起動報告72項目、AudioQueueと描画停止14秒の音声DMA毎秒200回を確認した。 [枠復元のMac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49083607761)

## 2026年12月13日（日本時間） — build 43実機の行幅2項目

- `00003B39/f1` はPCのボックス名。固定版は `msgctrlSetValue(0x34, i + 1)` 後に名前を生成し、終端を除き8 GSchar分を確保する。原作の `msgctrlMenuDigit` に展開された数字を現在のフォントで測り、字形・番号の送り幅と格納領域の両方で判定する。旧来の差し込み見積り、展開した字数・幅、展開後の行幅、格納上限超過を報告する。合成では旧見積り27px超過から採用に変わり、枠や格納領域を実際に超える場合は不採用になることを確認した。
- `00009C4C/f0` だけ、実測の会話枠に空き行があり、句読点や小書き文字が行頭に来ない位置で折り返せる場合に、同じページへ改行を1つ加える。再計算で最大幅と行数が両方収まったときだけ使う。既存のページ区切りと差し込み制御は保持する。合成では605pxを535px枠内の2行に収め、空き行や実測幅がない場合は従来の判定を選んだ。実機では折り返し位置とページ送りを確認し、枠寸法調整の必要性を判断する。
- iPhoneでの確認は待機中。既存の枠1での復元と照合、取消後の通常起動、対象の2項目を確認する。 [実機試験手順](cloud/実機再試験_日本語.md#枠復元と行幅のエンジン修正を含む候補の実機試験)
- `92e0b58` は、無料Mac Actionsで原作552単位・固定MetalのiPhone厳格リンク未解決0件。警告・タイトル・合成カード・枠の復元、無ディスク90秒、Metal API Validation付きのFIFO再入とAI期限、音声キュー、描画停止14秒で音声DMA毎秒200回、合成日本語の2項目、起動報告72項目が合格した。コードの検証は作業ブランチで行った。 [枠復元と行幅のMac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49084068417)

## 2026年12月13日（日本時間） — build 44の準備とbuild 43からの差分

- `codex/xd-engine-audio-audit` の音声キュー計測は `41e7591`、その変更を含む `codex/xd-resume-width-regression` の枠復元・行幅修正は `92e0b58` で無料Mac検証済み。後続は検証結果と実機手順の文書だけなので、両ブランチを含む `55d747c` を土台にした。対象ブランチに未検証のコード変更はない。実機での再確認はbuild 44で行う。 [音声検証](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49072562797) · [統合検証](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49084068417)
- build 44は GXXE01 を実行し、端末に登録された GXXJ01 から文章と字形を読む。絵・動画・日本語キーボードは実機で文章が動いた後の対象。
- build 44のGXXJ01素材登録を追加。専用の `xd-official-source/selected-xd-jp.json` へ保存し、実行用選択は従来の北米版に限定する。ID・disc 0・rev 0・論理サイズ・構造を検査し、固定ハッシュは置かず登録時に計算したDOL識別値を再照合する。合成GXXJ01の用途分離と既存のGC6J01・GXXE01参照が維持される試験を追加した。次は原作から文章バンクの出所を渡し、日本版バンクと字形の優先読込に接続する。
- 日本版XDの素材用リーダーは端末内で開く。原作の文章バンク登録点からDOL・common_rel・FSYSを渡し、FSYSでは北米版の資源IDから名前を引いて日本版の同一アーカイブ・同名メンバーを探す。JP・グループ・キー・フォントが一致する一意のバンクを採る。日本版バンクは必要になったものだけをメモリーで保持する。制御の順序と引数を照合し、実測枠の幅・行数か字形で拒否した場合も自前パックから英語の順に戻す。
- GXXJ01のDOL・FSYSの字形検査に既存の空白除外を流用。正式文は日本版XDの実字形で測り、枠寸法が判明した箇所で実測幅・行数を判定する。差し込みは推定と区別し、幅が取れない箇所に一律の枠を設定しない。診断は出所別集計と各30件までのIDを、バックアップ対象外の実行別ファイルに保存する。
- 合成のDOL・common_rel・FSYSで同じ番号の出所分離、別メンバーと欠番の拒否、制御不一致と終端の照合、GXXJ01の字形収集を確認した。Macで全体を検査し、実機ではRVZ登録、町の会話・メニュー・戦闘、行幅・欠字、実行をまたぐ履歴、保存枠を確認する。 [build 44の実機手順](cloud/実機再試験_日本語.md#build-44の実機試験)
- 同一出所・同一グループに異なるキーのバンクが複数ある場合に備え、出所ごとに必要なバンクをまとめて保持し、キーが一意のときだけ採用する。合成DOLで、同じグループの別バンクのキーは採用し、キーまで重複する場合は予備へ戻すことを確認した。
- 最終コミット `4c2e71adceb35227ccb9ed0d4d22686f345b6c8a` は、無料Mac Actionsで原作552単位・固定MetalのiPhone厳格リンク未解決0件。無ディスク90秒、合成ディスク取り込み184項目、ディスク選択27項目、公式文の番号・制御・出所の照合と合成字形、既存枠、起動報告74項目に合格した。同じコミットを `main` に取り込み、配布用Mac Actionsでも再検証した。 [作業ブランチのMac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49090134646) · [配布用Mac Actions](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49091279774)
- 本人専用の非公開リポジトリからIPAを再取得し、4,733,514バイト、ZIP CRC、iPhone arm64、build 44、未署名、SHA-256 `0e808f2eecd5184f878a2ed52bea8ac8e074da3f65c38dd531d394e6fe075f85` を照合した。実機はGXXJ01の登録から、町・メニュー・戦闘で出所別の件数と欠字、実行をまたぐ履歴を確認する。絵・動画・名前入力は実機で文章を確認した後のbuild 45で扱う。 [本人専用のbuild 44 IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/c46b91672c94f19788fd4547c15b20d53d46ab76/builds/expanded-retail/0.1.2-b44-4c2e71adceb3-0e808f2eecd5/OrreAssetFreeProbe-0.1.2-b44-unsigned.ipa)

## 2026年12月13日（日本時間） — build 45

- build 44の実機ではGXXJ01の登録・照合が成功し、番号なしはFSYSの1件。制御不一致はDOL 5件・FSYS 16件。旧パック側の13件は行幅で戻り、たとえば `00009D23/f0` は実幅478px・枠535pxでも差し込み見積りで戻った。正式文側と予備パック側で別の判定を通るため、旧集計には正式文が含まれていなかった。
- 正式文は差し込み見積りを行わず、実測幅が枠を超えても表示を選び、超過量だけを記録する。表示に必要な字形はGXXJ01・実行版・GC6J01から確認する。意味やゲーム状態に関わる制御は種類・個数・引数を照合し、位置や順序、改行・改ページ・装飾・待ちの差は許す。不一致はコード番号と両版の個数、または引数不一致を記録する。合成で装飾差と並べ替えを許し、実幅超過を記録して表示を選ぶこと、制御差と欠字を拒否することを確認した。次は字形の採用元と描画の記録、出所の集計を修正する。
- 採用束0は、採用数を先着96件の診断配列内だけで数えていたため。実機では診断の範囲外に読込候補が1592束あり、合成済みの字形はf0 3403・f1 1624字だった。診断枠と独立したIDで、採用された字形の元の束を数える。原作のFontBlock／FontEntryは幅・高さが符号なし1バイトで、64pxの制限は探索側にだけあった。GXXJ01は原作の寸法表現で、順序・画像範囲と描画用アトラスの境界を確認する。DOLおよびFSYS内の字形資源・common_relを合成で検証し、先着上限後の65×66px字形も採用できた。候補は成功分を優先し、最大10束の字数・セル寸法・形式欄の生値・先頭コードを報告する。正式文の幅検査は描画と同じ日本版→原作→補助の字形探索を使う。実機上の採用元と描画は次回確認する。
- 照会ごとに返す出所を正式文・自前パック・英語のいずれか一つとして数える。制御差、欠字、はみ出しなどは理由の記録で、表示元の合計へ加算しない。診断画面と起動報告を同じ集計から作る。最後の正式文IDは照会時点ではなく、原作の字形描画で正式文のバッファーを使った時点で記録する。合成で同じ出所の反復と3種の返却を検査した。
- 日本語の変更は先行の無料Mac検証で合格した。実機では0.1.59（5,089件）を取り込み直し、「はじめから」で研究所の最初の会話まで進める。診断の写真と起動報告で正式文の描画を照合する。絵・ムービー・かな入力は、この実機確認後のbuildに回す。 [先行Mac検証](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49097526326) [build 45の実機試験手順](cloud/実機再試験_日本語.md#build-45の実機試験)

### build 45の最優先修正 — 保存枠の読込

- build 44の3回で画面を隠したまま進行が止まった。起動199はローカルファイルの読込完了で、その後に原作のカード処理の完了判定と、Flashの `menu_end` を待つ処理があり、いずれも195より前にある。従来の報告だけではどちらで止まったか確定できない。カード処理の戻り値・カード画面の要求種別・メニュー演出の開始を分けて記録する。
- 警告とタイトルは原作の受付条件に合わせる。195以降は原作のアクティブなメニューの入力処理で、「つづきから」とデータ確認の「はい」にだけAを送る。未受理なら750ms以上空けて押し直し、各段階で初回を含め最大4回。原作が「はい」を返したところで枠を渡し、197の移動、198の入力、操作可能時点の照合を進める。通常起動は原作のカードから再入場する。
- 同じ段階で前景の15秒が経過したら、停止段階と時刻を報告し、目隠しを外して操作を本人へ返す。枠を保持するので手動の「つづきから」で復元と照合を続けられる。停止した箇所がタイトルのFlash演出なら、演出を終端まで進めて操作を返す。
- ディスクなしの合成で、タイトルの受付前のA、受理されなかったAの750ms後の再試行、12秒遅れのデータ確認、15秒でのデータ確認と演出の手動移行、手動確認後の枠照合、通常起動と取消を検査した。無料Mac Actionsで合成カード、正式文・字形・制御コード、552単位の厳格リンク（未解決0）、Metalと無ディスク90秒、実機向けIPAの検査に合格した `760b908` を `main` に取り込んだ。実機では枠1（地点141）と新規枠で再試験する。 [取り込み前のMac検証](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49099789958) [build 45の実機試験手順](cloud/実機再試験_日本語.md#build-45の実機試験)
- `main` の無料Mac Actionsで再検査して、未署名IPAを `orre-ios-device-builds` に保存した。非公開リポジトリから再取得し、4,738,009バイト、ZIP CRC、iPhone arm64、build 45、未署名、SHA-256 `e15e8ad6688c24206cb810e8c9b6e4328c1befc6bf41984726e20350ede415a2` を照合した。次はiPhoneでの枠復元とGXXJ01正式文の描画確認。 [mainのMac検証と配布](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49100901245) [本人専用のbuild 45 IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/cc80328c3798ff2d4b4c8f0f5ee51ea67a20da6f/builds/expanded-retail/0.1.2-b45-760b908c1483-e15e8ad6688c/OrreAssetFreeProbe-0.1.2-b45-unsigned.ipa)

## 2026年12月13日（日本時間） — build 46

- 本人のbuild 45試験で正式文・ふりがな・選択肢・戦闘文・HP枠の名前の表示を確認した。英語戻し0、制御不一致0、GXXJ01のマップ別FSYSから166束採用、欠字0。
- 保存枠を止めた種別12は原作カードの読込・検査後の成功通知（メッセージID `00000081`）。選択肢を表示する分岐には入らない。枠読込時はこの通知の入力待ちでAを送る。旧報告の23.439秒での開放は15秒のタイムアウトより早く、取消の記録と一致する。アプリのボタンを「手動で続ける」に替え、枠を保持する。原作で新規開始を確認した場合に読込を取り消す。
- 手動でもデータ確認から保存枠を原作の再入場処理に渡し、移動入力時点で照合する。build 45の「保存時」行は書込成功時だけ出るため、報告の二行は両方とも書込成功を示す。旧形式の行に枠番号がなく、どの枠にどちらが残ったかは特定できない。保存操作番号を付けた書込確定行、実際に読み込んだ枠の保存時行、同形式の読込後行を追加した。
- 合成で通知の入力待ち前、別ID、一時停止中の誤入力がないことと、自動・手動それぞれの承認後に同じ枠が復元されることを確認した。先行する保存枠修正のMac検査は合格（原作552単位の厳格リンク、未解決0）。終了待ち制御を表示中のカーソルが出ない場合にも認識する試験を後続のチェックに追加した。 [保存枠の先行Mac検査](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49111674855)
- 短い矩形内の正式文ラベルは和文字幅で行ごとに横中央に置き、複数行を縦中央にする。行間を詰めても収まらない高さでは縦方向だけ縮める。説明と会話は実測枠幅で改行を追加し、ページ送りとふりがなのまとまりを保つ。行数を使い切る場合は最大4pxの字間調整を試し、収まらなければ残る超過を記録する。はみ出し・該当なしなどは出所別に項目IDとフォントの組を一度だけ数える。合成で二行の幅、ふりがなを分割しない改行、ページ制御の保持、行数上限と字間を検査した。次はトレーナー名のデータ表との接続。
- 対戦のトレーナー名は `DECK/DTNR` の行にある文章番号を使っていた。同じFSYSとメンバーの日本版の行を読み、表の件数、行番号、トレーナー種別と実行版の元の名前番号を照合する。日本版の名前番号を元の名前の文章バンクに対応する日本版バンクで引き、コピー先の上限に合わせて10文字までの制御なしの名前を採用する。デッキの戦闘数値は原作値を使う。起動報告に表名と採用件数・従来名の件数を出す。表の照合と長さの拒否は合成で合格。実機のバーチャルトレーナーで確認する。
- タイトル素材 `1FE03000` のGSWを対象に、同じアーカイブ・同名メンバーから内部画像IDを照合する。両版で枚数、同じIDの形式と寸法、ミップとパレットの領域が合う場合だけ画像データを入れ替え、元のタイトルの演出・座標を使う。差し替え枚数と従来表示のID（最大30）を報告する。合成で同名の照合、互換画像のコピー、寸法違いと切れたデータの拒否を確認した。ほかの絵への適用はタイトルの実機確認後。ムービーとかな入力は次のbuildに回す。
- build 42〜45の枠はbuild 46でも読める。次は無料Mac Actionsで厳格リンク・無ディスク起動・合成の保存枠と素材照合・IPAを検証し、合格したコミットを `main` に取り込んで非公開配布する。 [build 46の実機再試験](cloud/実機再試験_日本語.md#build-46の実機試験)
- 折り返しの追加だけで行数を超えるページは、既存の改行位置を組み直してから字間を検討する。旧枠のbuild 46での読込と、新規開始を確定した場合だけ保留中の枠を取り消す条件も回帰検査に含めた。
- 無料Mac Actionsで原作552単位の厳格リンク（未解決0）、Metalと無ディスク90秒、原作の入力順序を使った保存枠の自動・手動復元、日本語の組版、合成の名前表・タイトル画像、実機向けIPAの検査に合格した `5fea1a2` を `main` に取り込んだ。 [取り込み前のMac検証](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49113424718)
- `main` の無料Mac Actionsでも再検査が通り、未署名IPAを非公開リポジトリに保存した。配布先から再取得し、4,744,106バイト、ZIP CRC、iPhone arm64、build 46、未署名、SHA-256 `8ecf5fa84e3d67a701511ecb58826087c31dcbac6d102516b995cf741e33a8e4` を照合した。次はiPhoneで保存枠の自動・手動読込、二行ラベル、バーチャルトレーナー名、互換条件を満たすタイトル画像の表示を確認する。 [mainのMac検証と配布](https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/49114817158) [本人専用のbuild 46 IPA](https://github.com/kyomasakilapi-create/orre-ios-device-builds/blob/e6f1fe7a6cf2c5da05408a4a96c1513bf66ac994/builds/expanded-retail/0.1.2-b46-5fea1a2992f1-8ecf5fa84e3d/OrreAssetFreeProbe-0.1.2-b46-unsigned.ipa)
