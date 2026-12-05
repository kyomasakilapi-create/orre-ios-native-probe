# Windows x64でのOrre Probe XDの起動

## 確認できている範囲

別の作業環境では公開版 `c72ede68` のWindows x64向け基盤試験が5本合格しました。`c28ca24` でも5本が合格し、共有MEM1のキャッシュあり・なしの両番地で同じデータを読み書きできることと、領域を解放して再確保できることを合成試験で確認しました。今回の作業環境ではWindows向けPEをWineで実行し、協調スレッド、VI再走査待ち、可変引数の回帰試験と、SDL2/OpenGLを使った合成画面の表示、PADの接続・切断、PCMのキュー送出を確認しました。いずれも原作ディスクなしの試験です。

エンジンコミット `e9d86ae` で、原作552単位と接続3オブジェクトをWin64 PEへ厳格リンクしました。未解決・重複は0件です。原作とホストSDKの320件の呼び出し型を照合し、Wine上の別プロセスでカード書込み、再読込み、プロファイル分離を確認しました。最終PEもWineで実行し、CLI、合成ISO/RVZを使った版照合の拒否、報告ファイルの上書き防止を確認しました。

本人のディスクを使うWindows実機試験では、北米版XD `GXXE01 rev0` の起動、90秒以上の継続、タイトルから操作可能な場面への進行、保存と再起動後の復帰を確認します。この手順の対象はXDです。

## PowerShellでビルドする

Windows x64、Git、GNU `patch`、Python 3.11以降、LLVM-MinGW 19.1.6、CMake 3.24以降、Ninja、SDL2のx64 MinGW開発用一式を使います。`patch` は `Get-Command patch` で確認します。Probeの `codex/windows-x64-runtime` をチェックアウトしたリポジトリのルートで実行します。ツールの展開先に合わせて変数を変更し、作業先にはリポジトリ外の短いパスを使います。コマンドが失敗した場合はその段階で止め、成功した段階から続けます。

```powershell
$Work = 'D:/orre-pc-work'
$Llvm = 'D:/tools/llvm-mingw/bin'
$Sdl = 'D:/tools/SDL2/x86_64-w64-mingw32'
$Cache = "$Work/cache"
$Aot = "$Work/xd-aot"
$Zstd = "$Work/zstd"
$RendererSource = "$Work/renderer-source"
$Renderer = "$Work/renderer-build"
$Runtime = "$Work/runtime"
$Probe = "$Work/probe"
$env:Path = "$Llvm;$env:Path"

py -3 scripts/cloud_bootstrap.py --cache $Cache --assets none
$Port = "$Cache/repos/pokemon-colosseum"
py -3 native-ios/tools/check_windows_runtime.py --clang "$Llvm/clang.exe" --cc "$Llvm/clang.exe" `
  --port $Port --output "$Work/runtime-checks"
py -3 scripts/prepare_xd_static.py --root $Aot --cache $Cache
py -3 native-ios/tools/build_windows_xd_objects.py `
  --root $Aot --clang "$Llvm/clang.exe" --linker "$Llvm/lld-link.exe" --jobs 4
```

最初の生成では `$Aot` と `$RendererSource` に未作成のディレクトリーを指定します。固定XD `919b71308ac76bf788b5ad8b67c8f7830793eaf1` と固定port `8e2c11e1cfd86ba7ccf0b26bc30808ed4449b316` が照合されます。原作552単位と接続用3オブジェクトの生成結果は `$Aot/reports/windows-xd-objects.json` に残ります。`prelink.log` はホストSDK接続前の診断です。

```powershell
py -3 native-ios/tools/fetch_zstd.py --output $Zstd
py -3 native-ios/tools/build_windows_runtime.py `
  --clang "$Llvm/clang.exe" --clangxx "$Llvm/clang++.exe" --ar "$Llvm/llvm-ar.exe" `
  --zstd $Zstd --port $Port --output $Runtime

py -3 native-ios/tools/prepare_windows_renderer.py --output $RendererSource
cmake -S native-ios/renderer-check/windows -B $Renderer -G Ninja `
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_SYSTEM_NAME=Windows -DCMAKE_SYSTEM_PROCESSOR=x86_64 `
  "-DCMAKE_C_COMPILER=$Llvm/clang.exe" "-DCMAKE_CXX_COMPILER=$Llvm/clang++.exe" `
  -DCMAKE_C_COMPILER_TARGET=x86_64-w64-windows-gnu -DCMAKE_CXX_COMPILER_TARGET=x86_64-w64-windows-gnu `
  "-DCMAKE_AR=$Llvm/llvm-ar.exe" "-DCMAKE_RANLIB=$Llvm/llvm-ranlib.exe" `
  "-DORRE_RENDERER_SOURCE=$RendererSource" "-DORRE_SDL2_INCLUDE_DIR=$Sdl/include/SDL2" `
  "-DORRE_SDL2_IMPORT=$Sdl/lib/libSDL2.dll.a" "-DORRE_SDL2_DLL=$Sdl/bin/SDL2.dll"
cmake --build $Renderer --target OrreWindowsRenderer OrreWindowsRendererSmoke

$Targets = Get-Content "$Renderer/windows-renderer-targets.json" -Raw | ConvertFrom-Json
py -3 native-ios/tools/link_windows_xd.py `
  --cc "$Llvm/clang.exe" --cxx "$Llvm/clang++.exe" --aot-root $Aot `
  --runtime "$Runtime/libOrreWindowsRuntime.a" --renderer $Targets.renderer --renderer $Targets.gx `
  --sdl $Sdl --output $Probe
```

最終リンクの終了コードが `0` で、`$Probe/result.json` の `strict_link` が `passed` なら、`$Probe/OrreProbeXD.exe` と同じ場所の `SDL2.dll` を使います。合成画面の動作確認だけを行う場合は、`SDL2.dll` を `$Renderer/OrreWindowsRendererSmoke.exe` と同じ場所にコピーして、その実行ファイルを開きます。

Linux側でZig 0.14.1のClangを使って原作オブジェクトを生成するときは、`COLO_CLANG_INC` にZigの展開先の `lib/include` を指定し、`--clang 'zig clang' --linker 'zig lld-link'` を渡します。PowerShellの手順ではLLVM-MinGWの組み込みヘッダーを使います。

## 原作の起動・保存・復帰を通す

手元の北米版XDのISOまたはRVZを指定します。ディスクは読み取り専用で開きます。`--profile` には試験専用の新しいフォルダーを指定します。`--report-dir` は実行ごとに変えます。各実行が新しい `events.jsonl` を作るためです。

```powershell
$Disc = 'D:/discs/xd-usa.rvz'
$Profile = "$Work/xd-test-profile"
$Reports = "$Work/reports"

& "$Probe/OrreProbeXD.exe" --disc $Disc --profile $Profile --report-dir "$Reports/01-new-game" --seconds 600
$LASTEXITCODE
```

1. ウィンドウを選択し、警告画面からタイトルへ進みます。SpaceまたはZがA、EnterがSTART、XがB、矢印が十字キー、W/A/S/Dが左スティックです。通常のキーボードやコントローラーを試す際は `--input-file` を指定せずに起動します。
2. タイトルで `New Game` を選び、通常の名前選択画面で名前を確定します。最初に操作できる場面で入力に合わせて主人公が移動することを確認します。画面と音の更新が続く状態で、起動から90秒以上の経過を確認します。
3. 原作のセーブを実行し、ゲーム画面で保存完了を確認します。その後ウィンドウを閉じ、プロセスが終了したことを確認します。試験プロファイル内のカードは `roaming/colo-port/xd/card-a` に保持されます。
4. 同じ `--profile` で次のコマンドを実行し、タイトルで `Continue` を選びます。保存した名前、場面、進行が復元され、操作できることを確認します。

```powershell
& "$Probe/OrreProbeXD.exe" --disc $Disc --profile $Profile --report-dir "$Reports/02-continue" --seconds 600
$LASTEXITCODE
```

`--seconds` の指定時間に達するかウィンドウを閉じると、原作ループの協調終了地点で終了します。報告には `title-menu`、`new-game-initializing`、`player-update`、`card-write-applied`、`continue-request`、`card-read-complete` などが残ります。操作・保存・復帰の判定には画面での結果も使います。特にカード書込みには部分書込みも含まれるため、保存完了は原作の表示で判定します。

PC監視ツールからPAD入力を渡す場合は、起動引数に `--input-file D:/orre-pc-work/input.txt` を追加します。UTF-8で `読取り番号:ボタンの16進値` または `開始-終了:ボタンの16進値:X:Y` を1行ずつ指定します。読取り番号は1から始まります。`120:0100` は120回目から6回の読取りでAを返し、`300-320:0000:70:0` は300〜319回目に左スティックを右へ倒します。押下の間隔は `events.jsonl` の `pad_reads` と画面で照合します。保存前と復帰後で別々の入力ファイルと報告ディレクトリーを使います。

共有は2回分をまとめて1回で十分です。タイトル、最初の操作、90秒継続、保存、復帰の各結果、最後に到達したイベント、経過秒、終了コードを記載します。ディスク、カード、生成物、ログ原文はPC内に置きます。
