## NV601 Viewer v0.2.1

**1080p・1440p の映像を NVIDIA Image Scaling（NIS）で 4K に拡大**できるようになりました。取り込み解像度を維持したまま、PC の GPU で 3840 × 2160 に拡大します。NVIDIA App の設定変更や SDK のインストールは不要です。

1. **F2** で 1920 × 1080 または 2560 × 1440 を選びます。
2. **NIS で 4K に拡大** をオンにし、鮮鋭度を調整します。初期設定はオフ、鮮鋭度は 30% です。
3. **適用** または **OK** を押します。動作中はタイトルバーに「NIS 4K 30%」のように表示されます。

4K 入力では拡大を休止します。GPU で NIS を利用できるかは有効化時に確認し、初期化に失敗した場合は「NIS 利用不可」と表示して通常表示を続けます。

遅延を調べたい場合は PowerShell で `.\NV601Viewer.exe --debug-mode` を実行してください。この起動時だけ「遅延計測」メニューと F6 が使えます。

**Assets の `NV601Viewer-v0.2.1-windows-x64.zip`** をすべて展開し、`NV601Viewer.exe` を起動してください。[操作マニュアル](https://github.com/kbt-tesc/NV601Viewer/blob/v0.2.1/README.md)

- F2 で映像・デバイス音量・アプリケーション音量・USB 接続速度を確認
- F3 で AI Pixel+ を調整（対応する NEXiCONNector のインストールが必要）
- F4 でボード選択、F8 で常に手前に表示、F11 で全画面
- 4K 144 fps の MJPEG と HDR10 の P010 は別モードです。初期設定の MJPEG には対応する NVIDIA GPU が必要です。

NV601 と RTX 5080 で、NIS 有効時に 1080p・1440p の NV12 と 1440p の MJPEG で受信・描画とも 120 fps を確認しました。各条件約 4 秒の測定です。HDR モニターでの実表示は未検証です。

### 配布物の検証

実行ファイルは Windows コード署名なしです。ZIP には GitHub Actions の署名付きビルド来歴があり、SHA-256 は `SHA256SUMS.txt` と照合できます。

```powershell
gh attestation verify .\NV601Viewer-v0.2.1-windows-x64.zip --repo kbt-tesc/NV601Viewer
```

開発クレジット（作者申告）　GPT-6.3 Astra Effort medium
