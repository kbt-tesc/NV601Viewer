## NV601 Viewer v0.2.0

NV12・P010 の映像を読み取る際、対応するバッファを直接参照して余分なコピーを省きます。**通常起動で有効**です。直接参照できない場合は従来の方式に自動で切り替わります。

NV601 と RTX 5080 で各条件を約5秒間計測したところ、4K 60 fps NV12 で受信から Present 直前までの平均時間が **2.398 ms から 0.634 ms** に短縮されました。ボード内部、受信前の USB 転送、モニターの表示待ちは含みません。

遅延を調べたい場合は PowerShell で `.\NV601Viewer.exe --debug-mode` を実行してください。この起動時だけ「遅延計測」メニューと F6 が使えます。

**Assets の `NV601Viewer-v0.2.0-windows-x64.zip`** をすべて展開し、`NV601Viewer.exe` を起動してください。[操作マニュアル](https://github.com/kbt-tesc/NV601Viewer/blob/v0.2.0/README.md)

- F2 で映像・デバイス音量・アプリケーション音量・USB 接続速度を確認
- F3 で AI Pixel+ を調整（対応する NEXiCONNector のインストールが必要）
- F4 でボード選択、F8 で常に手前に表示、F11 で全画面
- 4K 144 fps の MJPEG と HDR10 の P010 は別モードです。初期設定の MJPEG には対応する NVIDIA GPU が必要です。

NV12 と P010 で従来方式と読み取りデータが一致することを確認しました。HDR モニターでの実表示は未検証です。

### 配布物の検証

実行ファイルは Windows コード署名なしです。ZIP には GitHub Actions の署名付きビルド来歴があり、SHA-256 は `SHA256SUMS.txt` と照合できます。

```powershell
gh attestation verify .\NV601Viewer-v0.2.0-windows-x64.zip --repo kbt-tesc/NV601Viewer
```

開発クレジット（作者申告）　GPT-6.3 Astra Effort medium
