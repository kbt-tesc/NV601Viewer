## NV601 Viewer v0.2.3

**映像を右クリック → 画面サイズ変更** で、取り込み解像度を変えずに映像の表示領域を選べるようになりました。

- 720p（1280 × 720）
- 1080p（1920 × 1080）
- 1440p（2560 × 1440）
- 2160p（3840 × 2160）

サイズにウィンドウ枠・タイトルバー・メニューは含みません。全画面や最大化中にサイズを選ぶと通常のウィンドウに戻ります。4K モニターに 2160p の映像をぴったり表示したい場合は、**フルスクリーン（F11）** を使ってください。

右クリックメニューには **画面サイズ変更・フルスクリーン・設定** の 3 項目があります。設定を直接開くには **F2** を押してください。

映像の上下が横にずれて見える場合（ティアリング）の対処方法を README の「困ったとき」に追加しました。

遅延を調べたい場合は PowerShell で `.\NV601Viewer.exe --debug-mode` を実行してください。この起動時だけ「遅延計測」メニューと F6 が使えます。

**Assets の `NV601Viewer-v0.2.3-windows-x64.zip`** をすべて展開し、`NV601Viewer.exe` を起動してください。[操作マニュアル](https://github.com/kbt-tesc/NV601Viewer/blob/v0.2.3/README.md)

- F2 で映像・デバイス音量・アプリケーション音量・USB 接続速度を確認
- F3 で AI Pixel+ を調整（対応する NEXiCONNector のインストールが必要）
- F4 でボード選択、F8 で常に手前に表示、F11 で全画面
- 4K 144 fps の MJPEG と HDR10 の P010 は別モードです。初期設定の MJPEG には対応する NVIDIA GPU が必要です。

### 配布物の検証

実行ファイルは Windows コード署名なしです。ZIP には GitHub Actions の署名付きビルド来歴があり、SHA-256 は `SHA256SUMS.txt` と照合できます。

```powershell
gh attestation verify .\NV601Viewer-v0.2.3-windows-x64.zip --repo kbt-tesc/NV601Viewer
```

開発クレジット（作者申告）　GPT-6.3 Astra Effort medium
