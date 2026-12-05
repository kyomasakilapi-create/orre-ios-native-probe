# Windows x64でのOrre Probe起動に向けた引き継ぎ

## ディスクなしで確認できる範囲

公開ブランチ `codex/windows-x64-runtime` の最初の検証済みコミットは `c72ede68b64b142ea50ae8ce9462d6e25ebb4fea`。固定portは `8e2c11e1cfd86ba7ccf0b26bc30808ed4449b316`。PowerShellでProbeのルートから実行する。CMake、Ninja、SDL2は次の描画・ウィンドウ接続で使用する。このコマンドにはPython 3とLLVM-MinGWのClangが必要。

```powershell
git fetch origin codex/windows-x64-runtime
git switch --detach c72ede68b64b142ea50ae8ce9462d6e25ebb4fea
py -3 native-ios/tools/check_windows_runtime.py `
  --clang 'D:/tools/pc-autoplay/llvm-mingw/bin/clang.exe' `
  --port 'D:/tools/pc-autoplay/pokemon-colosseum' `
  --output 'D:/tools/pc-autoplay/orre-checks/runtime'
```

パスは展開先に合わせる。既存のLLVM-MinGW 19.1.6を使う。各PE実行ファイルの結果は `result.json` に記録される。Wine 10で `guest-stack`、`stack-abi`、`native-worker`、`os-scheduler`、`gs-coroutine` の5本が合格した。Windows実機の終了コードとシャドウスタック状態は別途確認が必要。リンクだけを行う場合は `--compile-only` を加える。WSLから同じWindows向け試験をクロスリンクする場合も `--compile-only` を使い、LinuxのClangドライバーに加え必要に応じて `--cc` にWindows GNU向けのライブラリーを探索できるドライバーを指定する。WSLネイティブのELF版Probeの原作起動は未実装。

共有MEM1を取り入れた追試は `c28ca24`。Wine 10で上記5本が再度合格し、別途 `native-ios/tests/guest_memory_alias_runner.c` でキャッシュあり・なしの両番地からの読み書きと、2回の確保・解放を確認した。

## 原作を起動するまでに確認する項目

| 項目 | 確認済みの範囲と次の検証 |
| --- | --- |
| AOTとリンク | XDのiOS向けキャッシュIR 552単位をLinux上のZig Clangでx64 COFFへ変換できた。Windows向けの可変引数、構造体の受け渡し、重複提供元、関数表、CRTの型を照合し、Windows ABIを選んだ全体厳格リンクで検証する。コロシアムはDOLとRELの入口・再配置・提供元を含めて別のリンク結果を記録する。 |
| 起動と終了 | `orre_xd_boot_retail` のディスク検証、SDK登録、ゲスト起動、逆順での終了処理を使う。WindowsではVI再走査の待機とホスト終了要求を接続する。PCの継続試験は指定時間か指定フレームまで動かし、最初の有色フレームを途中経過として記録する。 |
| 画面・音声・入力 | GX/FIFOの後段にSDL2/OpenGLのアダプターを用意した。Linux/Mesaの合成試験とWindows向けアダプターおよび一部の提供元のCOFF生成まで確認。WindowsでのSDL2/OpenGLの統合実行、PCM出力とPADの接続、フレームの提供中に終了した場合の解放順を検証する。 |
| 原作試験 | PC上の実ディスクを使い、タイトル入力、最初に移動できる場面、保存確認、プロセス再起動、つづきからの読込みを確認する。合成試験の報告やフレーム更新の有無だけで到達を判定しない。 |

上流固定portを参照用に動かす場合、WindowsはMSYS2 MINGW64のGCC・CMake・Ninja・SDL2を使う `build.cmd` と `run.cmd <ISO>`、Linuxは固定版の `tools/ci/linux-build.sh` と `run.sh <ISO>` が入口。通常の `build.sh` の場合は、ローカルの `DECOMP` に固定版かつ準備済みのコロシアムを指定する。 [上流固定版の手順](https://git.softwareauralabs.com/chase/pokemon-colosseum/-/blob/8e2c11e1cfd86ba7ccf0b26bc30808ed4449b316/README.md)

## 新プロジェクトから起動する契約案

以下は本体の厳格リンクと起動が成立した後に接続する引数。上記の合成試験は既に実行できる。

| 引数 | 内容 |
| --- | --- |
| `--disc <path>` | PC上のISOまたはRVZを既存のディスク読み取り器で検証して開く。入力先のファイルは読み取り専用。 |
| `--profile <path>` / `--card-dir <path>` | 試験専用のプロファイルとカード保存先。再起動試験の2回だけ同じカード保存先を使う。 |
| `--input-file <path>` | フレーム番号またはPAD読取り回数を指定する入力記録。GCボタンのビット値、符号付きスティック、押下と解除を記述する。上流の `COLO_INPUT` のPAD読取り形式を初期の参照にする。 |
| `--report-dir <path>` | 実行ID、時刻、到達イベント、エラー、件数を保存する。ログ、画像、音声、メモリー、ディスク、カードの実データはPC内に置く。 |
| `--seconds <n>` / `--max-frames <n>` | 監視側が指定する終了条件。終了時にカードをフラッシュし、最後の到達イベントと終了理由を出力する。 |

技術ハートビートの項目はプロセスの生存、VI、描画完了、音声、PAD読取り。進行の項目はタイトル入力、原作の移動入力処理と位置更新、原作の保存完了、再起動後の保存読込み。移動入力の処理開始だけで成功にせず、入力後の位置変化も確認する。共有用の結果には到達した項目、時間、件数、失敗分類を使う。
