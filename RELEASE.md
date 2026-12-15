## NV601 Viewer v0.1.5

ゲーム中に PC を操作しなくても画面が消えないよう、Viewer の起動中は画面の自動消灯と自動スリープを抑制します。**初期設定はオン**です。最小化中や映像入力がないときも有効です。

**F2 の設定画面下部**でチェックを外すとすぐに解除できます。設定は通常終了時に保存されます。Windows の電源プランは変更せず、手動でのロック・スリープ・休止は引き続き使えます。

Viewer が前面のときは通常のスクリーンセーバーも抑制します。ほかのアプリが前面のときや、Windows のセキュリティ設定によっては起動することがあります。

同梱の README に配布 ZIP 内の各ファイルの説明も追加しました。

**Assets の `NV601Viewer-v0.1.5-windows-x64.zip`** をすべて展開し、`NV601Viewer.exe` を起動してください。[操作マニュアル](https://github.com/kbt-tesc/NV601Viewer/blob/v0.1.5/README.md)

- F2 で映像・デバイス音量・アプリケーション音量・USB 接続速度を確認
- F3 で AI Pixel+ を調整（対応する NEXiCONNector のインストールが必要）
- F4 でボード選択、F8 で常に手前に表示、F11 で全画面
- 4K 144 fps の MJPEG と HDR10 の P010 は別モードです。初期設定の MJPEG には対応する NVIDIA GPU が必要です。

電源抑制のオン・オフと設定の保存・復元を確認しました。長時間放置した場合の動作は未検証です。

### 配布物の検証

実行ファイルは Windows コード署名なしです。ZIP には GitHub Actions の署名付きビルド来歴があり、SHA-256 は `SHA256SUMS.txt` と照合できます。

```powershell
gh attestation verify .\NV601Viewer-v0.1.5-windows-x64.zip --repo kbt-tesc/NV601Viewer
```

開発クレジット（作者申告）　GPT-6.3 Astra Effort medium
