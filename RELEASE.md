## NV601 Viewer v0.1.4

全画面でマウスを3秒間動かさないと、映像上のカーソルが隠れます。マウスを動かすとすぐに再表示されます。設定画面や AI パネルを開いている間、またはほかのアプリがアクティブな間は、最前面表示がオンでもカーソルは隠れません。最後のパネルを閉じたときや Viewer に戻ったときから、再び3秒を数えます。

**Assets の `NV601Viewer-v0.1.4-windows-x64.zip`** をすべて展開し、`NV601Viewer.exe` を起動してください。[操作マニュアル](https://github.com/kbt-tesc/NV601Viewer/blob/v0.1.4/README.md)

- F2 で映像・デバイス音量・アプリケーション音量・USB 接続速度を確認
- F3 で AI Pixel+ を調整（対応する NEXiCONNector のインストールが必要）
- F4 でボード選択、F8 で常に手前に表示、F11 で全画面
- 4K 144 fps の MJPEG と HDR10 の P010 は別モードです。初期設定の MJPEG には対応する NVIDIA GPU が必要です。

カーソルの動作は疑似操作で確認しました。実機での全画面操作、複数台の切り替え、HDR の実表示、モニターの VRR 動作、OBS 連携はこの版では未検証です。

### 配布物の検証

実行ファイルは Windows コード署名なしです。ZIP には GitHub Actions の署名付きビルド来歴があり、SHA-256 は `SHA256SUMS.txt` と照合できます。

```powershell
gh attestation verify .\NV601Viewer-v0.1.4-windows-x64.zip --repo kbt-tesc/NV601Viewer
```

開発クレジット（作者申告）　GPT-6.3 Astra Effort medium
