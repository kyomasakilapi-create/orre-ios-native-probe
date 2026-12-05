Orre iOS ネイティブ移植：初期の技術検証
更新：2026年12月1日

現在の到達点（工程25。0.15.0の通知保存128項目・非公開配置とIPA取得検査に成功）
  XDのCPU記録とGP実行を分けるFIFO基盤を追加。変換32bit CのAPI/MMIO書込を記録し、既存GX/FIFO/TEV・Metalへ渡す。
  BE記述子、32バイト整列、リング折り返し、PI write/wrap、通知の保留・取消、未完命令/未読上書きの拒否を実装した。
  64×64のRGBAを直接描画と全画素比較。行列を8px動かした折り返し記録も同じプロセスで2巡し、246項目成功。
  遅延通知から独自ARM64スタック上の変換済み自作Cを呼び、BE出力・局所変数アドレス・再入拒否を確認した。
  同じMac26/arm64で原作初期化GX188、行列ABI214/拒否6、GPU42/メモリー54とiPhone SDKの厳格リンクも成功。
  固定552単位の全IRとSDKヘッダー2件をSHA256照合。参照FIFO SDK17種類・直接call49か所の宣言/呼出型が全て一致した。
  FIFO基盤は単独検証まで。実ゲームのSDK名/関数表、retail callback、MMIO読取、原作のアセットは未接続。
  既存0.13.0は工程22でビルド・同梱15ファイル/8許諾文・未署名arm64/iOS・書込実行兼用なしをCI内部で確認済み。
  0.13.0の基盤965項目×2も工程22で成功。本人のiPhone画像で既存Metal42項目と原作初期化GX188項目、合成三角形の表示も確認した。新規の分離FIFOのiPhone実行はまだ。
  工程23の分離FIFOは0.13.0アプリへ追加していない。現在はSDKのポインター/状態フラグ出力へ適応する工程24を進めている。
  0.13.0は本人の保存承認後、工程22の固定タグから再ビルドし、本人専用の非公開置き場へ保存・取得照合済み。
  取得IPAは2,083,195バイト。SHA256/CRC、15同梱ファイル、8個別許諾文、依存先と必要シンボルを照合した。
  実行ファイルは初回の成功した0.13.0とSHA256一致。目視済み合成PNG4枚もバイト一致。
  保存と取得の確認：https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46529310807
  本人画像は各画面の成功を確認したもの。同じボタンの連続操作や切替順は画像だけで断定しない。試験内部の再初期化2巡は188項目に含む。
  公開は独自コード・診断・合成画像だけ。IPAは非公開の本人専用配置であり、公開成果物へ含めない。
  Apple認証/署名情報はCIへ渡さず、導入時はSideStoreで既存dev.orre.nativeprobeへ上書きする。
  上流本体/sms_gxと逆コンパイル側の包括許諾は未確認。個別許諾文の同梱と区別する。
  ゲーム全体の起動、音声・操作・保存・日本語統合は未完成。工程14の全体未解決522件の解消とは扱わない。
  FIFO検証：https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46497711090
  FIFO検証ソース：23c4f149d0e47cc1c69674e267a00fd960013ed5。
  導入候補0.13.0の固定タグ：orre-probe-0.13.0-cloud-checked（d926ab5ca589fa33ce3e2d191a027516f0c15df7）。
  詳細はローカルreports/native-ios-stage23-status.json、「FIFO接続仕様_日本語.txt」、「ネイティブ移植_現在の工程_日本語.txt」。

実装内容
  probes/guest_probe.c：原作素材を含まない検証用関数。
  tools/build_guest_probe.py：x32 IR生成→固定版befix→iOS向け適応→静的オブジェクト。
  tools/rewrite_ios_ir.py：固定1TiBのデータ基点を、実行時に予約するデータ領域の基点へ変更。
  core/guest_window.c：4GiB境界にデータ領域を予約し、MEM1の24MiB、追加データ、保護付きスタックを読み書き可能にする。
    0.1.2ではDarwinのvm_mapへ境界を直接指定し、予約量を2GiB+24MiBへ削減した。
    0.1.1以前の8GiB仮予約による位置合わせは、Darwinでは使わない。
    CPUコードへ書き込み実行権限は付けない。mprotectはデータ領域のREAD/WRITEだけ。
    0.1.1のiPhone実機では8GiB方式の予約が失敗した。0.1.2の方式では実機の11項目が成功した。
  app/main.m：Metalのクリア表示、静的関数の自己検証、ファイル選択とヘッダー確認。
    ファイルアクセスはsecurity-scoped URLとNSFileCoordinatorを使う。
    保存するのは検証ログ・選択情報・ブックマーク。原作ファイルを改変しない。
    RVZの非圧縮・Zstandardによる内部展開、DOL/FST・MEM1配置とDOL版照合に対応する。ゲーム起動は未実装。

重要な制限
  IR適応器は固定版XDの全552単位でコード生成を確認した。全体のリンク・実行の成立は未確認。
  0.2.0では登録済みのグローバルデータ2か所と、静的関数テーブルによる間接呼出しを追加した。
  追加初期値の配置・再配置、初期化登録、単一の同期スタックと可変引数を検証した。原作OSのスレッド・例外・全体実行は未実装。
  配置未登録のグローバルや未対応の初期化は停止する。登録済みグローバルの宣言のみ、原作アドレスのデータ参照へ変換する。
  元の移植本体・逆コンパイル元の固定コミットは変更しない。新規コードはここへ隔離した。
  JITを呼ばない構成でも、iPhoneへ導入するアプリのApple署名と期限更新は別途必要。

Windowsで再検証
  開発環境をO:に参照している場合、PowerShellで以下を実行する。
    & O:\tools\windows\msys64\mingw64\bin\python.exe -X utf8 O:\native-ios\tools\check_probe.py --root O:/
  結果：../reports/native-ios-probe-result.json
  CMakeによるホスト側ビルドも実施済み。現在のCTestは4件成功（既存45項目×2、読取基盤8、追加配置22、スタック拒否4）。
  全XDのMach-Oはコンパイル検証成果物であり、全ゲームのIPAではない。別途、自作試験を中心にした検証アプリのIPAを生成する。

Macが使える場合
  Xcodeの初回セットアップとiOS SDK、CMake、Pythonを用意する。
  開発環境のルートから以下を実行する。
    bash scripts/build-native-ios-macos.sh
  Release-iphoneos/OrreNativeProbe.appを作る未署名ビルドである。
  Windowsではこの手順を直接実行しない。GitHubのMac環境では同等のCMakeビルドが成功した。

Windowsだけの場合の候補
  ci/build-ios.ymlに、GitHub Actionsの標準Mac環境でビルドするテンプレートを用意した。
  独立した公開リポジトリ用。privateではジョブを実行しないように制限した。
  本人の明示的承認を得て、新規コードのみを以下へ公開した。
  https://github.com/kyomasakilapi-create/orre-ios-native-probe
  Mac CIはリンク設定を1か所修正した後に成功し、未署名IPAを生成できた。
  本人によるGitHub CLI認可が完了。認証情報はWindows資格情報ストアを利用。
  Appleのパスワード・署名鍵はCIへ渡していない。
  ビルドに必要な上流変換器は、固定コミットとSHA-256を検証して取得する。
  テンプレートの未署名IPAは、後で本人のSideStore等で署名するための候補である。
  App Storeへの提出工程はない。

ライセンス
  このフォルダーの新規コードにはMITを付けた。既存ゲーム・上流コードへの許諾を意味しない。
  上流befix.pyはここへ同梱していない。既存の個人用取得環境または固定URLから利用する。
  原作ROM・言語パック・AppleのSDK・署名鍵・ペアリングファイルをこのパッケージへ含めない。
  上流移植本体にはルートの包括的LICENSEが見つかっていない点を引き続き保持する。

次の判断点
  1. Mac環境でUIKit/Metalアプリをビルドし、未署名IPAを生成する。完了。
  2. 個人用に署名してiPhoneへ導入し、4GiB境界のデータ領域確保と自己検証を確認する。0.1.2で完了。
  3. 成功後、グローバルデータ再配置・関数テーブル・ゲストスタックを実装する。
  4. 原作関数を少数ずつ統合し、ゲーム全体のリンクと描画・音声へ進む。
  5. タイトル・移動・戦闘・通常セーブが成立してからXD・日本語パックを統合する。
  現在の日本語版Colosseumディスクが、米国版前提のOrreへそのまま使えるとは判断していない。

一次資料
  https://git.softwareauralabs.com/chase/pokemon-colosseum/-/tree/8e2c11e1cfd86ba7ccf0b26bc30808ed4449b316
  https://developer.apple.com/documentation/uikit/uidocumentpickerviewcontroller
  https://cmake.org/cmake/help/latest/manual/cmake-toolchains.7.html
  https://docs.github.com/en/actions/concepts/billing-and-usage
  https://docs.github.com/en/billing/concepts/product-billing/github-actions

0.1.2の変更理由
  iOS 27で大きな連続仮想領域が確保できなくなる報告を参考に、予約量と境界指定を変更した。
  同じ原因だと断定したものではなく、失敗時にはvm_map/protectの戻り値を表示する。
  https://github.com/dotnet/runtime/issues/136569

0.2.0：原作関数の限定統合
  固定版pkmn-colosseum（c2684d5dfc059603c7cb4c0063a9c383b5de8111）の
  src/hsd/random.c、src/game/gs_math_random_exact_800E0C54.cを、内容を改変せず変換して利用する。
  型ヘッダー、アドレス設定、MIT LICENSEを含めた5ファイルを、固定SHA-256で確認する。
  これらの原作公開ソース自体はこのリポジトリへ同梱せず、取得用スクリプトを追加した。
  変換後のアプリにはPKMN_COLOSSEUM_LICENSE.txtを同梱する。
  原作ROMのデータや任天堂のSDKは含めない。

  検証項目：基本処理11、原作関数・データ参照・間接呼出し22、合成ディスクヘッダー12。
  WindowsとMacで45項目をそれぞれ2回成功。iPhone向け0.2.0のビルドも成功。
  iPhoneでも0.2.0の45項目すべて成功。本人の実機画面で確認した（2026-11-30）。
  実ROMの識別・展開とゲーム全体の実行は別途未確認。
  OSGetTimeとメモリー解放判定は限定試験用の固定応答であり、ゲーム用OS全体の実装ではない。
  データ初期値は検証用に設定しており、原作ディスクからDOLや初期データを展開したものではない。
  ディスクのバイナリ一致やゲーム全体の動作を証明する試験とは区別する。

  ISO/RVZはGameCubeヘッダーからゲームIDと地域を識別する。
  RVZは申告されたファイル長と実ファイル長も照合する。全データのハッシュや展開は未実装。
  ファイル全体をPCへ送らず、本人のiPhone内で先頭512バイトを読み取る。
  現行Orreの米国版入力候補かを表示するが、そのゲームを既に実行できるという意味ではない。

  取得・検証（PowerShell、O:の環境）：
    & O:\tools\windows\msys64\mingw64\bin\python.exe -X utf8 O:\native-ios\tools\check_game_subset.py --root O:/
  CMakeのホスト側ビルドとCTestでも同じ経路を検証できる。

  RVZ形式の根拠：repos/dolphin-ios/docs/WiaAndRvz.md、Source/Core/DiscIO/WIABlob.h。
  https://github.com/dolphin-emu/dolphin/blob/master/docs/WiaAndRvz.md
  公開原作ソースの取得元：
  https://github.com/chasem-dev/pkmn-colosseum/tree/c2684d5dfc059603c7cb4c0063a9c383b5de8111

次段階の開発用参照実装（iPhoneアプリへの組み込み前）
  本人のiPhone上で、XDの実RVZがGXXE01・米国として識別できた（2026-11-30）。
  これは0.2.0のヘッダー確認の結果であり、圧縮ブロックの読み取り・全内容の検証ではない。
  既存Orreのhost/dvd.cはISO/GCM向けのため、RVZのランダム読み取り経路が別途必要である。

  tools/disc_reference.pyはPython 3.14以降の標準ライブラリーを使う独自の開発用参照実装。
  GameCubeのISOとRVZ（非圧縮・BZIP2・LZMA・LZMA2・Zstandard）に対応する。
  RVZの2ヘッダーのSHA-1、物理ファイル長、表の件数、参照範囲を検査し、
  最大32MiBのブロックを必要な位置だけ展開する。キャッシュは直近2ブロックまで。
  パディングの復元を含め、ディスクのバイト列を読む。ディスク内容を実行・書換・送信しない。
  DOLのセクション・開始アドレス・BSSと、FSTの親子構造・名前・ファイル範囲を確認する。
  メタデータのSHA-1はRVZ内の記録との照合であり、原版との一致や真正性の証明ではない。
  Wii、32MiB超のチャンクや辞書、原作ゲーム全体の実行は対象外。

  合成ISO/RVZによる26件の試験を用意した。ROM・SDKを使わず試験できる。
  PRNGは固定版DolphinのCC0ソースを未改変で別途C++コンパイルした出力と40000バイト一致し、
  その出力のSHA-256を回帰試験の既知値に使う。
  Dolphin本体のGPLコードは、この参照実装や配布アプリへ取り込んでいない。
  この参照実装はiPhone用アプリにはまだ組み込まれていない。実ROMを使った展開も未検証。

  PowerShellでの試験：
    & O:\tools\windows\msys64\mingw64\bin\python.exe -X utf8 O:\native-ios\tests\test_disc_reference.py
  PC内の本人のディスクを確認する場合：
    & O:\tools\windows\msys64\mingw64\bin\python.exe -X utf8 O:\native-ios\tools\disc_reference.py 'ディスクの実パス'
  iPhone上のROMを、この試験のためにPCやGitHubへ送る必要はない。
  次は、この読み取り経路をiOSのファイル参照と圧縮ライブラリーへ接続する。

0.3.0：iPhone用のディスク内部読み取り（実機検証前）
  core/disc_reader.c/.hで、独自のGameCube ISO/RVZ読み取り器をC言語へ実装した。
  アプリは選択したファイルの同じ参照先から読み、ディスクのコピーや抽出物を保存しない。
  RVZの2ヘッダーのSHA-1、物理ファイル長、表・ブロックの範囲を検査する。
  DOLのコード・データの全セクションを読み取り、開始アドレスとMEM1範囲を検査する。
  コードを実行するものではない。FSTの名前・親子構造・ファイル範囲も確認する。
  確認したメタデータと結果だけを本人のアプリ内へ記録する。
  長い結果は画面内でスクロールでき、確認処理中は重複操作を防ぐ。

  iPhone版はRVZの非圧縮・Zstandardに対応する。圧縮方式2/3/4は未対応と明示する。
  BZIP2・LZMA・LZMA2は開発用Python参照版で検証済みだが、iPhone版にはまだ統合していない。
  Zstandardは固定版facebook/zstd f8745da6ff1ad1e7bab384bd1f9d742439278e99の
  C展開用ソース・ヘッダー・LICENSE計35ファイルを、tools/zstd-pins.jsonのSHA-256で確認する。
  BSD-3-Clauseを選択し、ZSTD_LICENSE.txtをアプリへ同梱する。GPL許諾のDolphin読み取り器は取り込まない。
  SHA-1はRVZ仕様に沿ったヘッダー照合にだけ使い、AppleはCommonCrypto、WindowsはBCryptを利用する。
  1ブロック・展開要求は32MiB以下、キャッシュは直近1ブロックのみ。

  WindowsではC読み取り器の19件の比較試験、Python参照26件、既存の45項目が成功した。
  C側の自己検証8項目をアプリのボタンへ追加した（合計53項目）。
  MacでもC読み取り器19件・Python参照26件・既存45項目を2回成功し、iPhone向け0.3.0のビルドに成功した。
  0.3.0は本人のiPhoneでXD米国版GXXE01のRVZ展開・内部読み取り成功を確認した。
  DOLは4332800バイト、FSTは2565項目・2562ファイル。ゲーム起動の成功ではない。
  ビルド記録：https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46292832620
  IPAのSHA-256：50e05488d7bd084a02e27aa2979f829020f7548cf548c468a716dddedfacac1e。
  原版との内容の完全一致・全ファイルの内容検査・ゲーム全体の起動は未実装。
  日本版コロシアムGC6J01が米国版前提Orreの入力条件へ適合したことは意味しない。

  Windowsの比較試験：
    python native-ios/tools/fetch_zstd.py --output build/native-ios-zstd/source --local-root repos/dolphin-ios/Externals/zstd/zstd
    python native-ios/tools/build_disc_library.py --native native-ios --zstd build/native-ios-zstd/source --output build/native-ios-disc-reader --root O:/
    環境変数ORRE_DISC_LIBRARYへ生成DLL、ORRE_MINGW_BINへ取得済みmingw64/binを指定し、
    python native-ios/tests/test_native_disc.py を実行する。

0.4.0開発時の記録：MEM1配置と全XD単位の静的コンパイル検査
  この節は開発途中の履歴。現在は0.4.0のMEM1実機成功を確認し、0.5.0まで進んでいる。
  orre_disc_reader_load_mem1は、呼出側が新規に確保した24MiBの読み書き領域へDOLを原作アドレスのまま置く。
  BSSを含めて先にゼロ化し、初期値入りセクションを後で配置する。重なった初期値は消さない。
  範囲・セクション重複・起動情報領域を検査し、失敗時は配置先をゼロへ戻す。
  PowerPCの命令を実行可能にする処理はない。アリーナは原作相当の範囲であり、
  上流の拡張ヒープ・OS・実行用スタック・描画・音声まで完成したものではない。
  WindowsとMacで、C読み取り・MEM1配置25件、IR回帰6件、既存45項目を2回成功した。
  Python参照26件もMacで成功。実ROMを用いた新規配置APIのiPhone実行は未検証。

  固定版XDの550単位へ、上流の除外と追加指定を反映した552単位を検査した。
  既存パッチを別の固定コミット作業用コピーへ適用し、初回は全単位のフロントエンドとARM64変換を実施。
  Windowsでは、作業用のパッチだけCRLFをLFへ統一して適用した。取得済み原本は変更しない。
  追加のデータ配置などが不要な単位では、iOS ARM64 Mach-Oを236個生成できた。
  定数GEP・ポインター式内の動的基点と、C++のCOMDAT anyの扱いを修正し、
  同じ生成済みIRから再検査した結果、275個へ増えた。該当39件のバックエンド失敗は解消した。
  定数アドレスを関数入口へ計算することで、PHI入力にも正しく値を渡す。
  COMDATはODR関数のanyだけを扱い、Mach-OのODRリンケージで重複を統合する。それ以外は拒否する。
  生成した275個すべてでARM64とiOS指定を確認。最終リンク・実行にはまだ成功していない。
  残り277単位には、追加データ配置275、初期値ポインター再配置37、コンストラクター23、
  可変引数9、未登録外部データ4の課題がある（同じ単位に複数の課題があるため件数は重複）。
  単位数は完成率や実行できる機能の割合ではない。
  全ゲームの生成済みIR・オブジェクト・ROMは公開せず、新規の検証ツールだけを公開する。

  Mac検証：https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46323924483
  準備済み作業コピーの再検査：
    python native-ios/tools/audit_xd_static.py --root O:/ --port O:/build/native-port-xd-pin --jobs 4
  同じ固定版ソース・設定の生成済みIRを使う場合のみ、--reuse-irでiOS適応とバックエンドを再検査できる。
  検査結果はreports/native-ios-xd-static-audit.jsonへ、オブジェクトはローカルのbuild以下へ保存する。
  次は、追加データのアドレス割当てと初期値の再配置を実装し、初期化・スタック・最終リンクへ進む。

追加配置の実装とリンク診断（2026年11月30日）
  extra_data.pyは固定版befixのpacked big-endian初期値を解析し、未知の型や未登録のデータ参照は拒否する。
  データは0x10000000からの16MiBへ割り当て、MEM1と分離した読み書き可能・実行不可の領域へコピーする。
  原作アドレスを持たない関数には0x12000000から独自IDを付け、明示的なネイティブ関数表で扱う。
  未提供の外部関数は宣言のまま残し、リンク時の未解決として検出する。数値0の代用品は作らない。
  C++の共有ODRデータは上流リンク順の最初の定義と初期値を選び、単位間参照にも同じアドレスを使う。
  初期化はデータコピーと分離し、準備完了後の明示呼び出しに限定する。二重実行と古い領域世代を拒否する。
  自作コードを32bit Cからbefixで変換した実行試験で、2つの初期化の順序、1回だけの実行、
  ポインター再配置、追加関数経由の呼び出しなど22項目がWindows・Macで成功した。
  初期値解析11件、IR回帰12件、読み取り/MEM1配置25件、Python参照26件、既存45項目の2回実行も成功。
  WindowsのCMake/CTestは3件成功（内部で既存45項目×2、RVZ基盤8項目、追加配置22項目）。

  LLVMのinrange付き定数GEPは、動的基点の命令にする際に最適化用の範囲制約を外す。
  引用型名に含まれる括弧も解析する。音声処理が使う64bitフラグ0x10000000000と
  データ基点を混同せず、befixが生成したSSA名のアドレス式だけを変換する。
  再検査した540オブジェクトすべてでiOS指定とARM64 Mach-Oを確認した。
  残り12単位には、可変引数9単位、未登録データ4単位がある（1単位は両方に該当）。

  audit_static_link.pyは成功済み540単位と追加登録Cを厳格にリンクした。
  リンクは未成功で、未解決895シンボルと数学関数等の強い重複定義を検出した。
  この数字には未提供のOS・描画等と、未対応単位から来る参照を含む。
  未解決をスタブやdynamic_lookupで隠したり、重複定義を無条件に許可する処理はない。
  次は未対応12単位、重複関数の内容照合とプロバイダー選択、OS・スタック・描画等の統合が必要。

  0.4.0アプリの自己検証は自作の追加データを使う。上記1919定義と23初期化関数はアプリに同梱・実行しない。
  ROM選択後は、新規24MiB領域へDOLを配置して起動情報を確認し、その領域を解放する。
  原作ファイルの書換・抽出物の保存・PowerPC命令の実行は行わない。
  全体のコード生成数はゲームの完成率や遊べる機能の割合ではない。

0.5.0：専用スタック・可変引数・DOLの版照合
  core/guest_stack_arm64.Sは元のSPと保存レジスターを維持し、静的に組み込んだコードで切替・復帰する。
  0x20000000から4MiB、両端16KiBずつ保護。既存予約内にあり、読み書き領域に実行権限は付けない。
  単一の同期実行だけが対象。再入・実行中の解放を拒否する。例外・longjmp・OSスレッドは未対応。
  自作variadic_probe.cをx32からbefixで変換し、Apple ARM64 Macの専用スタック上で18項目成功した。
  Windowsでは4項目の拒否試験とiOSオブジェクト生成だけを確認し、可変引数の実行成功とは扱わない。
  単位内ローカル参照を登録し、配列として宣言された2関数アドレスを固定版の関数IDとして解決した。
  全552単位のiOSオブジェクトを生成できたが、全体リンクは605未解決と12関数名の重複で未成功。
  コンパイル成功は完成率でもゲーム起動の証拠でもない。全XD生成物は引き続きローカルにだけ保存する。

  orre_disc_reader_revisionはDOLヘッダーから最後のセクション末尾までを、隙間も含めてSHA-1照合する。
  32MiBを上限とし、計算後のバッファは解放する。ROM・抽出したDOLはアプリ内へ保存しない。
  期待値は固定版Pokemon-XD-Decomp 919b71308ac76bf788b5ad8b67c8f7830793eaf1の
  config/GXXE01/build.sha1：ff9e752ead9914af0b363ae6c831a34ccce189d2。
  GXXE01・ディスク番号0・版番号0・ハッシュの一致を条件とする。不一致を破損と即断しない。
  全ディスクや全アセットの照合、日本語版への自動対応を実現する処理ではない。
  ゲーム全体を起動するAPIはまだ提供していない。将来の起動処理ではこの照合結果を前提条件に使う。

  0.5.0はアプリの自己検証に18項目を追加し合計93項目。ディスク確認に版照合結果を表示・記録する。
  MacでPython参照26件、IR回帰12件、初期値解析11件、単位参照3件、追加配置22項目、
  スタック18項目、C読み取り/配置/版照合29件、既存45項目×2が成功。WindowsのCTestは4件成功。
  IPAのARM64/iOS・版・新規関数・3ライセンス原文と、成果物のSHA-256・CRCも照合した。
  本人のiPhoneの0.5.0で自己検証93項目の成功と、XDのDOL版一致・MEM1配置成功を確認した。

全体リンクの前処理：既知の重複関数を明示的に解決
  上流の固定版link.py/link_macos.pyでは、ELFリンクの--allow-multiple-definitionにより
  リンク順で最初の強い定義を使う。iOS版でも同じ定義を選ぶ方針を明示した。
  function_providers.pyは12関数の提供元と強い定義数を固定リストで確認する。
  呼出規約・型・引数属性が一致することも確認し、それ以外の重複や順序変更は拒否する。
  選択しない64定義を宣言へ置換した35単位だけ再コンパイルした。元の552オブジェクトは変更しない。
  関数本文が等価と仮定して弱い定義へ変更する処理や、未解決を代用品で埋める処理はない。
  別単位で異なる本文を持つ自作C関数を使い、双方の呼出しが選択した提供元へ揃う実行試験を含め、
  Windowsの6件が成功した。Macは次のCIで確認する。
  --prepared指定の厳格なリンク診断で重複・その他のエラーは0件。未解決605シンボルが残るためリンク未成功。
  生成した全ゲームのIR・オブジェクト・登録表は引き続きローカルだけに保管し、公開しない。
  現行0.5.0アプリの内容に変更はない。この作業のための追加インストールは不要。

  再検証：
    python native-ios/tests/test_function_providers.py
    python native-ios/tools/prepare_static_link.py --root O:/
    python native-ios/tools/audit_static_link.py --root O:/ --prepared O:/build/native-ios-xd-link-prepared

  工程7のMac確認：提供元選択の6件が成功。参照26件、IR回帰12件、初期値11件、単位参照3件、
  読み取り/配置/版照合29件、追加配置22項目、スタック18項目、既存45項目×2も成功した。
  記録：https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46350650822

工程8：型付きの名称接続・静的関数表・ディスク内のファイル読取
  原作アドレスが一致する51関数を、CodeWarrior名からC++のネイティブ名へ接続した。
  戻り値やboolの幅が異なる9件は、明示したリストに限定して整数の型を適応する。
  符号不明の拡張、ポインターと整数の暗黙変換、未対応の呼出規約・集約型・可変引数は拒否する。
  floorReadの2つのUnload呼出しは、元の資源コールバックが受け取るポインターを渡すよう修正した。
  別単位の表から参照する4つのODR関数は、compiler.usedで最適化による消去から保持する。
  3単位を追加で再生成し、元IR・元オブジェクト・提供元規則・出力ハッシュを検査する。
  新規の静的接続コードと11,603件の関数登録表を加えた厳格リンクで、未解決は554件、その他エラーは0件。
  全ゲームのIR・表・オブジェクトはローカルbuild内だけに置き、公開しない。

  core/function_dispatch.cは、原作アドレスまたはゲスト領域のポインターから静的関数を検索する。
  範囲・並び・実体・世代・浮動小数引数の分類を確認する。未知の関数をデータ領域として実行しない。
  36か所は複数候補があり保留した。起動時の表の設定・OSとの統合はまだ行っていない。
  ディスパッチャそのものは実行試験とiOSオブジェクト生成までで、全ゲームの診断リンクへは未追加。

  orre_disc_reader_find/entry/read_fileは、検査済みFSTを保持し、名前・項目番号でファイルを読める。
  '/'、'.'、'..'、ASCIIの大文字小文字に対応する。相対パスも現時点ではルート基準。
  Shift-JISの後続バイトをASCIIの大文字小文字として変換せず、ファイル末尾を越える読み取りを拒否する。
  ホストのファイルパスへ変換したり、ゲームファイルを書き換える処理ではない。
  DVDのSDK互換API、非同期完了通知、割り込み・OSスレッドはまだ接続していない。

  Windowsで型付き接続7件、静的関数表の実行23項目、C読取/配置/版照合/ファイル探索35件が成功。
  Macでも接続7件・関数表23項目・C読取35件が成功し、iPhone SDKのarm64コンパイルも成功した。
  既存0.5.0の実機検証は93項目成功済みだが、
  工程8の変更を本人のiPhoneで実行したという意味ではない。アプリの更新操作は今は不要。

  工程8の確認：https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46353422628
  ゲーム起動・描画・音声・入力・保存は未完成。次はOSとDVDのSDK互換APIへの接続を進める。

工程9開発中：OSの時刻・アリーナ・割り込みとDVD API
  guest_accessはMEM1・追加データ・保護付きスタックを検査し、32bitアドレスとホストのポインターを対応させる。
  runtime_coreは単一実行スレッド用の時刻（40.5MHz）、アリーナ確保、割り込み状態、FIFOの遅延通知を提供する。
  通知は割り込み禁止中に保留し、再入を防ぎ、poll開始時に存在した分だけ処理する。
  メモリー領域・runtime・DVDの依存関係を管理し、使用中の解放を拒否する。
  ここまでの実装は、OSThreadのスケジューラーやOS全体の完成を意味しない。
  DVDOpen/ReadPrio/ReadAsyncPrio/SeekAsyncPrio等を、検査済みFSTと読み取り器へ接続した。
  非同期APIはI/Oを同期で行い、完了通知を安全なpoll地点まで遅延する。物理I/O用の別スレッドは作らない。
  DVDFileInfoとCommandBlockは原作のオフセットでビッグエンディアンに読み書きする。
  64ハンドル・128通知が上限。範囲外・不明なコールバック・通知待ちの解放や再利用を拒否する。
  Windowsの合成ISO試験は198項目が成功した（128項目は通知キュー容量の境界検査）。
  Macでは、さらに変換済みの自作コードをゲストスタックで呼び、SDK経由の通知を確認する予定。
  自作SDK基盤と固定版ZstandardだけのiOS静的ライブラリーをMacでビルドし、ローカルのリンク診断へ使う。
  このライブラリーにもゲーム本体・ROM・署名情報・全ゲームの生成物は含めない。

0.6.0準備：自作SDK基盤を合成ISOで実機検証する
  時刻・アリーナ・割り込み・DVD APIをアプリへ統合し、従来の限定関数用モックは別名に分離した。
  Windowsの204項目を同一プロセスで2回実行し、再初期化と保留通知の解放も確認した。
  Macでは変換コードを独自のpthreadスタックでも実行し、DVD完了通知を確認する。
  原作データを含まない128KiBの合成ISOを同梱する。ROMや全ゲームの変換物は公開しない。
  ゲーム用OSThreadスケジューラー・タイトル起動・描画・音声・操作・保存は未完成。
  本人のiPhoneでの0.6.0実行は、まだ確認していない。

0.6.0ビルド結果
  MacでSDK基盤215項目が同一プロセスで2回成功。独自スタックのpthread・変換コード・DVD完了通知を確認。
  従来の全検証も通り、IPA内のCPU/iOS、版、合成ISO、署名の不在、3許諾文を照合した。
  自作SDKアーカイブ内20オブジェクトも、CPU/iOS、ソースとオブジェクトのハッシュを照合した。
  本人のiPhoneで0.6.0を実行する確認は未実施。ゲーム用OSThreadの完成や原作ゲーム起動ではない。

工程10・0.7.0準備：拡張メモリーと協調OSスレッド
  本人の0.6.0画像で308項目、XDのDOL版一致とMEM1配置を確認した。
  移植版の32MiBデータ窓と28MiBまでのアリーナを実装。DOLの配置検査は24MiBのまま維持する。
  16枠のスレッドスタックは各1MiB、両端16KiBをアクセス不可にする。使用中の解放を拒否する。
  OSCreateThread/Resume/Suspend/Yield/Sleep/Wakeup/Join等を、実行権が常に一つの協調方式で接続した。
  TCBの0x318バイトと待機キューをビッグエンディアンで保持し、関数は静的登録表から取得する。
  4KiBの要求スタック情報を保持しつつ、実際のネイティブ実行は保護付きの別スタックで行う。
  Macでメモリー・独立スレッド151項目、OSスレッド60項目、アリーナ追加後のSDK222項目が成功した。
  各試験を同一プロセスで2回実行。iPhone SDKでのコンパイルも成功した。
  Windowsではメモリー保護132項目とSDK211項目が成功。OSスレッド実行の成功扱いはしない。
  タイマー割り込み、全員待機時の処理、OSCancelThread、優先度継承、全体初期化とゲーム起動は未完成。
  0.7.0は同じバンドルIDで、合計526項目の検証をiPhoneへ追加する準備中。本人の実機結果は未確認。

0.7.0ビルド結果
  Macの全検証とiPhone SDKのコンパイル・アプリ生成に成功した。
  メモリー保護の検査はMac専用mach_vm_regionからvm_region_64へ変更し、iPhone SDKでも確認した。
  新規OS API 8件の提供を診断で確認。追加された標準SDK参照18件も検証IPAで実際にリンク済み。
  全ゲームの厳格リンクは未成功。本人のiPhoneで0.7.0を実行する確認も未実施。
  ゲームを一つずつ実行する協調方式までであり、タイマー割り込みや全員待機時の処理は未完成。

工程11・0.8.0準備：アラーム通知と全員待機からの起床
  本人の0.7.0画像で全526項目の自動2回検証と、XD固定版DOL一致・MEM1配置に成功した。
  単発・絶対時刻・周期アラーム、取消、タグ、40バイトの互換構造体と通知順を実装。
  OSContextの配置・現在の文脈・FPU所有者情報を保持し、スレッド切替で元の文脈へ戻す。
  全員待機時は専用の待機文脈へ移り、次の通知まで待ってから起床したスレッドへ戻す。
  通知中の再入やスレッド切替を防ぎ、周期の遅延では過去分をまとめて呼び続けない。
  通知はpoll/wait地点で処理する。命令途中への非協調割り込みやPowerPC機械レジスターの再現ではない。
  Windowsでアラーム60項目、Macで同60項目と変換後の待機・起床70項目が各2回成功した。
  アプリと同じC入口で全656項目を2回実行する統合試験も追加した。0.8.0の実機結果は未確認。
  原作の全体初期化、VI・描画・音声・操作・保存・ゲーム起動は未完成。

0.8.0ビルド結果
  アプリと同じ統合試験で665項目を2回実行し、iPhone SDKでのコンパイル・IPA生成にも成功した。
  原作の現在スレッド参照800000E4を切替・待機・復帰に合わせて保持する検査も追加した。
  今回の全員待機試験は77項目、従来OSスレッド試験は62項目へ増えた。
  文脈/アラームのOS関数6件を提供し、追加された標準SDK参照2件も検証IPAでリンク済み。
  全ゲームの厳格リンクとゲーム起動は未成功。本人の0.8.0実機確認も未実施。

工程12・0.9.0：画面更新待機と合成XFBの表示経路
  本人の画面で0.8.0固有のアラーム・全員待機試験を含む全665項目の自動2回成功を確認した。
  VIの更新前/後通知、フラッシュ後のバッファー切替、黒表示、NTSC/PALの公称周期を実装。
  SDKの設定構造体は原作ヘッダーのコンパイルで60バイト、主要配列オフセット26/50を照合した。
  Y0/Cb/Y1/Cr形式のXFBをRGBAへ変換し、合成カラーバーと白黒の帯をMetalで表示する経路を追加した。
  画像は通知中にコピーして保持し、ゲスト領域を解放した後は借用ポインターを表示側で読まない。
  VIWaitForRetraceの待機フレームが残る間は基盤の解放を拒否し、子の停止時に待機を後始末する。
  Macの変換コード試験と統合試験が成功。Windowsの画面更新・色変換65項目、CTest全7試験も成功。
  iPhone用GPUシェーダーは事前コンパイルし、アプリに同梱する。ゲームのGX/3D描画やゲーム起動は未実装。
  シェーダーのビルド方法：Apple公式「Building a shader library by precompiling source files」
  https://developer.apple.com/documentation/metal/building-a-shader-library-by-precompiling-source-files
  iOS最低版の指定：Apple担当者の説明 https://developer.apple.com/forums/thread/105719

0.9.0ビルド結果と実機確認
  Macで画面更新・色変換132項目、同じC入口の全797項目を2回実行し成功した。
  iPhone用シェーダーの事前コンパイル、IPA、自作SDK基盤27オブジェクトを生成・照合した。
  本人の0.9.0実機結果は未確認。合成カラーバーと白黒の帯の表示は、原作の描画成功とは区別する。
  ZIPをiPhoneで解凍し、SideStoreの＋からIPAを選んで既存アプリを上書きする。
  「静的コードとSDKを検証」を1回押す。PC/USB接続・ROMの再選択は不要。
  成果物：https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46399643991/artifacts/15367979105
  成果物の保存期間はビルド後1日。期限後は同じコミットの無料ワークフローで再生成する。
  全ゲームの未解決538件、その他エラー0件。ゲーム起動・GX/3D描画・音声・入力・保存は未実装。

USA版XDの日本語化
  上流OrreのPC版はGXXE01向け日本語パックを読む方式を持つ。
  取得済みパックはGXXJ01由来の9,665行・7差替ファイルを宣言し、公開SHA256と一致した。
  iOSでの組み込みは未実装。DolphiniOS向けのROM変換パッチではない。
  ROM・日本語パック・全ゲーム生成物は、この公開検証リポジトリへ含めない。

工程13・0.10.0：EFBコピーと描画完了通知
  RGBA8色と24bit深度を保持する自作EFBバックエンドを追加した。頂点/FIFO/TEVは未接続。
  等倍・非AA・ガンマ1.0・プログレッシブの範囲で、表示先へYUYVを書き、VIへ渡す。
  コピー後の色/深度クリア、部分領域、表示先の行間隔、非AAの縦フィルターを扱う。
  BT.601の限定範囲はソフトウェア方針であり、実機の全画素形式・丸めの再現ではない。
  完了/トークン通知はpoll/waitで処理し、通知文脈・割り込み状態・再入・終了時の取消を検査する。
  今回のGXDrawDone/Flush/PixModeSyncは同期CPUのコピー用。未実装のGPU描画完了を表すものではない。
  追加試験とiOSビルドをクラウドで検証する。0.10.0の結果はまだ未確認。
  参照仕様：devkitPro/libogcのAPI宣言 https://github.com/devkitPro/libogc/blob/master/gc/ogc/gx.h
  コピーの呼出順：https://github.com/devkitPro/gamecube-examples/blob/master/graphics/gx/gxSprites/source/gxsprites.c

0.10.0ビルド結果
  新規85項目・統合882項目の2回実行がMacで成功し、iPhone用IPAとSDK基盤28オブジェクトも生成した。
  変換済みコードのfloat引数・BEの色/深度出力・静的コールバックを実行して確認した。
  ハッシュ、CRC、形式、版/ID、GPUライブラリー、同梱許諾文、ソース対応を照合済み。
  未解決は530件、その他エラー0件。8件の減少は完了/同期API。原作の頂点/FIFO/TEVとの接続は未完成。
  0.10.0/0.11.0の成功表示は本人のiPhoneで確認済み。今後IPAを更新するときはSideStoreの＋から既存アプリへ上書きする。
  「静的コードとSDKを検証」を1回押すと全体を自動で2回実行し、EFBコピー85項目の結果が追加される。
  表示は自作の合成カラーパターン。PC/USB接続・ROMの再選択は不要。
  https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46407586556/artifacts/15373531437
  成果物はビルド後1日保存。期限後は同じコミットの無料ワークフローで再生成する。

工程14・0.11.0：頂点列の読取と三角形への展開
  本人の0.10.0画面で全882項目の成功を確認。合成パターンの見た目は今回の画像に含まれない。
  NOPと基本プリミティブを分割入力から読み、位置・色の直接値/配列参照を三角形リストへ展開する。
  位置の整数/固定小数点/float、RGB565/RGB8/RGBX8/RGBA4/RGBA6/RGBA8を扱う。
  頂点列をすべて検証してから、一つの三角形リストを受信側へ渡す。非有限値や領域外参照は拒否する。
  未完の頂点列が残る間は、EFBコピーと描画完了通知の成功を拒否する。
  受信側はモデル座標を受け取り、原作の行列/クリップ/TEV等を実装する責任を持つ。今回そこは未完成。
  試験専用の画面座標による参照描画で、合成三角形をEFB→XFB→VI→Metalの表示画像へ渡す。
  参照描画を原作GPUの代用品として全ゲームへ結合しない。CP/BP/XF・法線・UV・TEV・テクスチャーは未対応。
  原作のvolatileな書込と同じ形の自作コードをbefixで変換し、実際のcolo_wgpipe_i8/i16/i32へ接続して検証する。
  Windowsの67項目は2回成功。変換済みコードとiPhoneビルドのクラウド検証をこれから行う。
  API宣言：https://github.com/devkitPro/libogc/blob/master/gc/ogc/gx.h
  命令値の参照：https://github.com/dolphin-emu/dolphin/blob/master/Source/Core/VideoCommon/OpcodeDecoding.h

0.11.0ビルド結果
  静的変換したvolatile書込から位置・色を読み、合成三角形/四角形を受信する83項目がMacで成功した。
  アプリと同じC入口の全965項目を2回実行し、iPhone用IPAとSDK基盤29オブジェクトを生成・照合した。
  Windowsの実C処理から画像を取得し、RGBの補間された合成三角形を目視確認。本人の0.11.0画像でも成功と合成三角形の表示を確認済み。
  未解決は522件、その他エラー0件。原作CP/BP/XF・行列・TEV・テクスチャーとゲーム全体は未完成。
  ZIPをiPhoneで解凍し、SideStoreの＋からIPAを選んで上書きする。アプリは削除しない。
  「静的コードとSDKを検証」を1回押すと2回検証し、頂点読取83項目と合成三角形の表示経路を確認する。
  https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46416952566/artifacts/15378195561
  成果物はビルド後1日保存。PC接続・ROMの再選択は不要。

既存Metal描画部の再利用調査
  固定版ext/sms_gx/src/mtlにMetal/QuartzCoreの描画部と、SDLなしの初期化APIがある。
  CMakeのSMS_GX_METALはglslang/SPIRV-Crossを使う。iPhone SDKでのコンパイルと独立した厳格リンクは工程15で成功。既存描画部の実機GPU実行は未確認。
  行列・TEV・テクスチャーを一から追加する前に、この既存描画部のiOS対応範囲を確認する。
  上流移植本体の包括ライセンスが不明な点を保持し、ここにそのソースや全ゲーム生成物を同梱しない。

工程15：既存Metal描画部のiPhone SDK検証結果
  tools/metal-renderer-pins.jsonに固定151ファイルと2依存を記録。fetch_metal_renderer.pyがサイズ/SHA256を検査する。
  check_metal_renderer.pyが元ファイルのSHA256と置換数を確認し、クラウドの一時ディレクトリーだけでiOS向け適応を行う。
  SDLヘッダー/メニュー、Objective-Cヘッダー、macOS専用表示同期、MSLの対象設定を適応した。
  実際のhost/bundle.cを使用し、素材バンドルの読取を仮の成功に置き換えない。DCFlushRangeも描画キャッシュ無効化へ接続する。
  renderer-checkの独立した検証ターゲットでライブラリー全体をforce_loadし、undefined errorで厳格リンクした。
  結果は構成0、ビルド/リンク0、36オブジェクト、arm64/iOS形式確認済み。元ソース/ライブラリー/結合バイナリーの配布は行わない。
  ci/check-metal-renderer.ymlは手動実行。標準macos-15を使用し、独自診断JSONと日本語説明だけを1日保持する。
  先行ビルドの配置検査で.app内の実行ファイルを見落とした点を修正し、CMakeのTARGET_FILEから実際の配置を取得して最終検証した。
  最終成功：https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46423542842
  対応ツールコミット：c3c99aba2c5826848f81f86100649819ad44a17d。
  今回のアプリコード変更・IPA更新はない。次はCAMetalLayer、動的メモリー基点、既存GX名との衝突解消を進める。
  原作ゲーム全体のリンク/起動と、既存描画部の実機GPU実行は未成功のまま。

工程16：UIKit入口と動的メモリーの接続結果
  外部CAMetalLayerを渡す入口と専用UIView/CADisplayLinkを追加。画面所有・present・停止はメインスレッド。
  固定1TiB基点を既存guest_windowの動的基点へ適応し、PTR32の4バイト配置を維持する。
  runtime_usersで使用中解放を拒否。取得/解放は同じ所有スレッドで行い、描画終了後に保持を解除する。
  限定GX試験の31 APIに分離用の名前設定を追加。上流GXBeginが別名で生成されたことを実シンボルで確認した。
  iPhone SDKのビルド/厳格リンクとarm64/iOS形式確認に成功。Macのarm64でも構成/ビルド/実行が成功。
  実際の上流GXTexObj/PTR32と物理アドレス、メモリー寿命、再初期化などを2巡して合計54項目成功。
  別プロセスの領域外ポインターは既存診断とSIGABRT（終了コード-6）で拒否した。
  元の限定GX試験と原作関数登録表の全呼出先を切り替えたわけではない。
  新規UIViewの合成クリアとpresentはコンパイル/結合まで。iPhone GPUでの実行、合成三角形/テクスチャー描画は未検証。
  ソース固定151ファイルと2依存を照合。診断ZIPも公式SHA256/サイズ/CRC一致、JSONと日本語説明の2ファイルのみ。
  検証：https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46427848039
  対象コミット：61bbc4802d19ec96dac42bdd5f6827b7a7bac13d。
  原作全体のリンク/ゲーム起動は未完成。アプリは0.11.0のまま。本人の追加操作は不要。
  package_source.py --label stage16-toolsでアプリ版と別のソースZIPを作り、過去のZIPは上書きしない。

工程17：既存Metal描画部のGPU実画素
  Apple Paravirtual deviceで自作三角形の色補間と2x2テクスチャーの色・向きをRGBA読戻しで照合。
  同じプロセスで終了/再初期化を2巡し、合計42項目が成功。メモリー接続54項目も成功した。
  自作合成PNGの見た目と公式SHA256/サイズ/CRCも照合。原作ゲーム画面ではない。
  https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46430264399

工程18：本人専用iPhoneアプリへの統合
  ORRE_INTEGRATED_RENDERER=ONの場合だけ既存描画部を組み込む。Info-renderer.plist.inは0.12.0ビルド15、従来と同じdev.orre.nativeprobe。
  既定の公開検証アプリは従来の0.11.0。既存描画部の生成物を公開成果物へ含めない。
  従来の基盤/ディスク確認を残して「既存Metalで描画を検証」を追加し、試験成功後に専用UIViewへ三角形を表示する。
  UIKitのpoolをフレーム間で保持せず、停止時にGPU・メモリーを順に解放してから別の検証へ切り替える。
  Xcodeの複数構成による診断ファイル名の衝突を解消。検証用の全GX関数を保持し、旧GX/新GXが同じ実行ファイルに存在することも確認。
  既存965項目×2、GPU42項目、メモリー54項目、iPhone向けビルドとIPA形式/版/ID/CRC等の検査が成功。
  build-device.ymlは標準公開Macランナーだけを使い、診断と自作画像のみを公開する。IPAはCIの一時領域だけに生成した。
  本人専用の非公開配置は初期状態では無効。deliverを明示し、限定された専用鍵を構成した場合だけpublish_device_build.pyを実行する。
  工程18当時は配置鍵が未設定。鍵なしで配置開始前に停止することを確認した。工程19で本人承認後に設定済み。Apple認証情報や署名鍵はCIへ渡さない。
  個別依存の許諾文を同梱。元ソース・生成バイナリー・ROM・言語パック・SDK・署名情報は公開しない。
  0.12.0のGPU/表示は工程19で本人確認済み。原作GX/FIFO・タイトル/全ゲーム起動は未確認。
  https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46436301015

工程19：本人専用の非公開受渡し
  限定配置鍵の生成・GitHub Actions Secret保存について本人のOK後に設定し、deliver=trueで実行した。
  非公開置き場へ0.12.0を保存し、GitHub APIから取得した実体とCIのSHA256/CRC/版/ID/依存許諾原文を照合した。
  Windows一時秘密鍵は登録後に削除。Appleの署名/認証情報を扱わず、Macは標準公開ランナーだけ。
  既存アプリを削除せず、SideStoreから同じdev.orre.nativeprobeへ上書きする。新規GPU42項目と追加UIViewの三角形を本人提出画面で確認済み。
  原作のタイトル/ゲーム全体の起動とは別工程。配置・取得だけで完成扱いにしない。
  https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46448375398

工程20：変換コードから既存GX行列ラッパーへの接続検証
  host/gx_wrap.cppを固定コミット/サイズ/SHA256で照合し、行列と出力floatの8関数だけをCIの一時領域へ抽出する。
  自作の32bit Cをbefixで静的変換し、Apple ARM64の独自スタックから位置・法線・2x4/3x4テクスチャー行列と投影を渡す。
  既存のXF状態、BEの出力メモリー、領域末端の32バイト入力、終了/再初期化、境界/型/所有スレッドの拒否を検証する構成。
  WindowsでiPhone用静的オブジェクト生成とC++構文確認後、Macで合計214項目（2巡）と拒否6条件が成功。
  iPhone SDKでもコンパイル/厳格リンク成功。実際の原作552単位の型調査も、対象6APIの直接call42か所で試験と一致した。
  全ゲーム登録表は未切替。この試験の変換Cは自作であり、原作ゲーム関数の実行や全体起動の証拠とは扱わない。
  iPhoneへ新たに入れ直す操作は不要。原作行列/FIFOの本接続・頂点/TEVの描画は引き続き別工程。
  GPU42/メモリー54も再確認。新規行列ABIのiPhone実行は未確認。
  https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46461973075

工程24：SDK出力を32bit BEへ接続
  xd_fifo_sdkは13種類のSDK型を分離名へ接続する。原作全体の関数登録表はまだ切り替えない。
  GXGetFifoPtrsのvoid**出力はBE u32、GXBool出力はu8として扱い、Apple側の64bitポインターを直接書かない。
  全出力先を先に検査する。領域外、非整列、記述子改変、不正watermark、未bind、別スレッドの呼出しは停止する。
  原作と同じ32bit ABIで自作Cを変換し、SDK getter/setter・7引数の状態取得・番兵・独自スタックを試験する構成。
  既存FIFOの実画素/折り返し試験の前後でもSDK出力を読み、残量と状態変化を照合する。
  WindowsでC++構文とiPhone向け静的オブジェクト生成、13種類の宣言型を照合。無料Mac15/arm64でSDK236項目と6種類の実際のSIGABRT拒否が成功。
  同じ検証でFIFO246項目、原作初期化GX188、行列214/拒否6、GPU42、メモリー54も成功した。
  nullable出力と7引数のフラグ取得も変換コードから実行。番兵とMEM1最終4バイトの出力を照合した。
  0.14.0ビルド17へ「FIFOとSDK接続を検証」を追加。既存ボタンと同じバンドルIDを維持し、処理中は全ボタンを無効化する。
  iPhone用の同じC入口をMacで実行し、RGBA画像を受け取るところまで成功。iPhone SDKの厳格リンクと未署名IPAの16同梱ファイル/8許諾文も確認。
  https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46545359665
  このビルドはdeliver=false。取得したのは独自診断と合成画像の12ファイルだけ。0.14.0のiPhone実行は未確認。
  GXInit、保存用FIFOスナップショット、retail callback、MMIO読取、全ゲーム登録表への接続は残っている。
  GP statusは同期式のソフトウェアFIFOの残量/停止状態を返す。GC実機の非同期ハードウェア状態の完全再現とは扱わない。

工程24：本人専用0.14.0の配置・取得
  本人が今回と今後の同条件の無料更新版の保存を承認した。同じ非公開保存先で、ROM/Apple認証/署名情報を含めない条件。
  0.14.0を非公開配置し、取得IPAのSHA256/CRC・16同梱ファイル・8許諾原文・arm64/iOS・書込実行兼用なし・SDKの分離名参照を照合した。
  実行ファイルは初回の成功した0.14.0とSHA256一致。診断画像6枚も目視済み画像とバイト一致。過去版を保持した。
  https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46548753066
  検証済みソース：0f59c35e054ea40bbee4717a64e250d644d48c1b、orre-probe-0.14.0-cloud-checked。
  次はiPhoneで「FIFOとSDK接続を検証」を押し、FIFO246/SDK236項目と合成三角形、繰り返し実行を確認する。
  同じdev.orre.nativeprobeへ上書きし、アプリは削除しない。ゲーム全体の起動は未実装。

工程25開発中：SDK通知とFIFO保存/復元
  SDKを19種類へ拡張し、CPU/GP状態の保存、breakpoint通知の登録/有効化/取消、flushを接続する。
  保存コピーを登録し、CPU/GPを外してから再接続できる。リングへの新しい書込で古いコピーを失効させ、同じリングの別記述子の同時接続を拒否する。
  SDKが保持しているFIFOのcloseを拒否し、SDK unbindと通知取消を先に行う。
  通知先は明示した関数表の32bitアドレスを解決する。未登録アドレスや引数付き登録を拒否し、コードをデータ領域から実行しない。
  自作のno-args関数をゲームと同じアドレス形式で登録して検証する。原作ゲームの実際のretail callback本体を実行した証拠ではない。
  hostからpollした場合は独自ARM64スタックへ切替え、既にゲストスタック上なら再入せずそのまま呼ぶ。
  callbackの差替え、保留中の取消、null解除、割込マスク、callback中のunbind/close拒否を試験する構成。
  WindowsでC++構文とSDK19種類の型/iOS静的変換が成功。無料Mac15/arm64でも通知/保存112項目、SDK236項目、拒否10条件と従来のFIFO246項目が成功した。
  https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46574653244
  SDK19種類は固定IRで参照される15種類・直接call46か所の型と一致する。全ゲーム呼出先は未切替。
  0.15.0ビルド18へ同じボタンで統合する。本人専用の非公開保存と今後の同条件更新は本人から承認済み。
  新たに、画像保存に失敗した後でも所有資源を解放して同じ入口を再実行できるか検証する。これは現在の追加確認で、初回112項目と区別する。
  GXInit、GXAbortFrame、MMIO読取、FIFOの任意再初期化と全ゲームの登録表切替は残っている。

工程25追加修正：poll中の取消と再登録
  OrreRuntimeはpoll中に物理的なキュー削除をしないため、古い通知が残ったまま再登録される経路を追加調査した。
  FIFOの通知に内部世代番号を付け、保留中の最新世代と一致するものだけを実行する。利用側のtoken値と内部世代を分離した。
  callback内で登録→取消→再登録し、古い通知と新しい通知を同じpollに残しても新しい通知だけを呼ぶ試験を追加した。
  修正前の0.15.0候補46575482548はiPhone構築中に取消し、配置工程はskippedだった。未署名IPAの非公開保存は行っていない。
  この追加条件と失敗後再初期化は、修正した0.15.0の保存前にクラウドで確認する。

工程25：修正後0.15.0の保存と実体照合
  無料Mac15/arm64で通知保存128項目、SDK236項目・19種類/拒否10条件、FIFO246項目が成功。
  poll中の取消→再登録でも古い通知は新しい登録先へ届かず、画像保存失敗後の所有資源解放と再初期化も成功した。
  iPhone用の厳格リンクと16同梱ファイル/8許諾文を検査し、本人専用非公開置き場へ保存した。公開IPAなし。
  取得IPAのSHA256/CRC・未署名arm64/iOS・書込実行兼用なし・シンボル/依存先・許諾原文も照合済み。
  https://github.com/kyomasakilapi-create/orre-ios-native-probe/actions/runs/46576213044
  固定ソース：3762e56f71d7f04bb54cef57f0b964d8682b1839、orre-probe-0.15.0-cloud-checked。
  次はiPhoneで同じ「FIFOとSDK接続を検証」を押し、通知保存128項目の追加と繰り返し実行を確認する。
  0.15.0のiPhone新規実行とゲーム全体の起動は未確認。0.14.0の本人成功と区別する。

Windows x64の原作起動基盤（合成試験）
  Windows向けの試験はMicrosoft x64 ABIとPE/COFFを選び、Probeの既存MEM1、ゲスト関数表、
  動的な4GiB整列基点を使う。この構成は ORRE_WINDOWS_RUNTIME を指定したビルドで有効。
  LLVM-MinGWのClangとPython、固定版port 8e2c11e1cfd86ba7ccf0b26bc30808ed4449b316 の
  作業コピーで、次をWindowsのPowerShellから実行する。ROMは必要ない。

  py -3 native-ios/tools/check_windows_runtime.py --clang 'D:/tools/llvm-mingw/bin/clang.exe' --port 'D:/tools/pokemon-colosseum' --output 'D:/tools/orre-checks/runtime'

  guest-stack は64KiBのスタックプローブと変換済みポインター・メモリー読み書き、
  stack-abi はMicrosoft x64の引数ホーム領域・ワーカーの中断・再取得、
  native-worker は変換コードを実行するホストスレッドの保護領域、
  os-scheduler は優先度と待機・起床・終了待ち、gs-coroutine は引数と復帰を検査する。
  各検査を個別プロセスで実行し、件数ごとの結果を出力先の result.json に書く。
  クロスリンクだけを調べる場合は --compile-only を付ける。

  ワーカーの中断とGS協調スレッド切替では、Windowsのシャドウスタック状態を確認する。
  有効な場合や取得できない場合は切替を拒否する。ゲストスタック境界を越えるSEH/C++例外の伝播は未検証。
  Windowsの全原作COFF生成、厳格リンク、VI待機とPCの描画・音声・入力を含む原作起動試験は別途接続する。
  PCから実行する手順と原作ランナーの引き継ぎは cloud/PC起動引き継ぎ_日本語.md を参照。
